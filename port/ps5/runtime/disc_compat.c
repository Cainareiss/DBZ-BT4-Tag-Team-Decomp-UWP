/* CRI DVD callbacks for the PS5 port's extracted-disc data.
 *
 * The BT4 desktop installer stores loose ISO files under disc/ and AFS members
 * under pzs4usN/. These callbacks can read the loose files through the same
 * cache and mod resolution as ADXF. They cannot recreate an AFS container from
 * its split members. The PS2 handle pool is 40 records of 0x48 bytes; keeping
 * that layout lets the other DVCI callbacks use the same handle when ported.
 */
#include <ctype.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define DISC_SECTOR 2048u
#define DVD_HANDLES 40u
#define DVD_PATH_CAP 128u

extern long Port_FileSize(const char *rel);
extern size_t Port_FileReadAt(const char *rel, long offset, void *buf, size_t bytes);
extern unsigned char D_002D4060[DVD_HANDLES * 0x48];
extern uint32_t D_002D3FF0;

typedef struct DvCiHandle {
    uint8_t open;                 /* 0x00: free/used in the original pool */
    uint8_t direct;               /* 0x01 */
    uint8_t state;                /* 0x02: 1 completed, 2 in flight */
    uint8_t pad03;
    int32_t byte_size;            /* 0x04 */
    int32_t sector_size;          /* 0x08 */
    int32_t sector_pos;           /* 0x0c */
    int32_t requested;            /* 0x10 */
    int32_t completed;            /* 0x14 */
    uint32_t buffer;              /* 0x18: PS2 pointer, unused for a completed read */
    uint32_t request_id;          /* 0x1c */
    uint32_t lsn;                 /* 0x20: unavailable for extracted files */
    int32_t extent_size;          /* 0x24 */
    uint8_t rest[0x48 - 0x28];
} DvCiHandle;

_Static_assert(sizeof(DvCiHandle) == 0x48, "DVCI handle ABI");
_Static_assert(offsetof(DvCiHandle, sector_pos) == 0x0c, "DVCI position ABI");
_Static_assert(offsetof(DvCiHandle, lsn) == 0x20, "DVCI extent ABI");

/* The PS2 record is 36 bytes. Disc_Identify checks only the return value,
 * but callers also receive the actual loose-file size and ISO filename. An
 * extracted file has no physical LSN; zero marks that virtual extent. */
typedef struct SceCdlFile {
    uint32_t lsn;
    uint32_t size;
    char name[16];
    uint8_t date[8];
    uint8_t flag;
    uint8_t reserved[3];
} SceCdlFile;
_Static_assert(sizeof(SceCdlFile) == 0x24, "sceCdlFILE ABI");

static char sDvdPaths[DVD_HANDLES][DVD_PATH_CAP];

/* The original callback receives (user context, message, offending handle).
 * Keep native pointers at their full width instead of writing them into the
 * PS2 executable's adjacent 32-bit data words. */
typedef void (*DvCiErrorFn)(void *, const char *, void *);
static DvCiErrorFn sDvdErrorFn;
static void *sDvdErrorContext;

static void dvd_null_handle_error(void)
{
    if (sDvdErrorFn)
        sDvdErrorFn(sDvdErrorContext, "E0092912:handl is null.", NULL);
}

static int prefix_ci(const char *p, const char *prefix)
{
    while (*prefix) {
        if (!*p || toupper((unsigned char)*p++) != toupper((unsigned char)*prefix++)) {
            return 0;
        }
    }
    return 1;
}

/* cdrom0:\\DATA\\FILE;1, \\SLUS_219.78;1 and relative disc names all
 * resolve inside the installer's disc/ directory. Never pass traversal or
 * an arbitrary host path to the desktop file cache. */
static int disc_rel(const char *name, char out[DVD_PATH_CAP])
{
    const char *p;
    size_t n = 5;
    size_t segment = 5;

    if (!name) return 0;
    p = name;
    if (prefix_ci(p, "cdrom0:")) p += 7;
    else if (prefix_ci(p, "cdrom:")) p += 6;
    memcpy(out, "disc/", 5);
    while (*p == '/' || *p == '\\') ++p;
    for (; *p && *p != ';'; ++p) {
        unsigned char c = (unsigned char)*p;
        if (c == '/' || c == '\\') {
            if (n == segment) continue;
            if ((n - segment == 1 && out[segment] == '.') ||
                (n - segment == 2 && out[segment] == '.' && out[segment + 1] == '.')) return 0;
            if (n >= DVD_PATH_CAP - 1) return 0;
            out[n++] = '/';
            segment = n;
        } else {
            if (c < 0x21 || c > 0x7e || c == ':') return 0;
            if (n >= DVD_PATH_CAP - 1) return 0;
            out[n++] = (char)toupper(c);
        }
    }
    if (n == segment ||
        (n - segment == 1 && out[segment] == '.') ||
        (n - segment == 2 && out[segment] == '.' && out[segment + 1] == '.')) return 0;
    if (*p == ';') {
        ++p;
        if (!isdigit((unsigned char)*p)) return 0;
        while (isdigit((unsigned char)*p)) ++p;
        if (*p) return 0;
    }
    out[n] = '\0';
    return 1;
}

static DvCiHandle *dvd_slot(void *ptr, size_t *index)
{
    uintptr_t base = (uintptr_t)D_002D4060;
    uintptr_t addr = (uintptr_t)ptr;
    uintptr_t delta;
    if (addr < base || addr >= base + sizeof(D_002D4060)) return NULL;
    delta = addr - base;
    if (delta % sizeof(DvCiHandle)) return NULL;
    *index = (size_t)(delta / sizeof(DvCiHandle));
    return (DvCiHandle *)ptr;
}

/* CRI can name a raw disc extent as LLLLLLLL.SSSSSSSS (hex LSN and sector
 * count). The extracted-file backend cannot open that extent, but its size
 * and existence queries must retain the original 32-bit sector arithmetic.
 */
static int extent_size(const char *name, int32_t *size)
{
    uint32_t sectors = 0;
    if (!name || strlen(name) != 17 || name[8] != '.') return 0;
    for (size_t i = 0; i < 17; ++i) {
        unsigned char c = (unsigned char)name[i];
        uint32_t digit;
        if (i == 8) continue;
        if (c >= '0' && c <= '9') digit = c - '0';
        else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
        else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
        else return 0;
        if (i > 8) sectors = (sectors << 4) | digit;
    }
    *size = (int32_t)(sectors << 11);
    return 1;
}

int32_t dvCiGetFileSize(const char *name)
{
    char rel[DVD_PATH_CAP];
    long size;
    int32_t encoded_size;
    if (name && strcmp(name, "DVD-ROM") == 0) return -1;
    if (extent_size(name, &encoded_size) && encoded_size != 0) return encoded_size;
    if (!disc_rel(name, rel)) return 0;
    size = Port_FileSize(rel);
    return size < 0 || size > INT32_MAX ? 0 : (int32_t)size;
}

/* PS2 CRI signature: filename, unused option, rw (zero for reads). */
void *dvCiOpen(const char *name, int32_t option, int32_t rw)
{
    char rel[DVD_PATH_CAP];
    long size;
    size_t i;
    DvCiHandle *h;
    (void)option;
    if (rw != 0 || !disc_rel(name, rel)) return NULL;
    size = Port_FileSize(rel);
    if (size < 0 || size > INT32_MAX) return NULL;
    for (i = 0; i < DVD_HANDLES; ++i) {
        h = (DvCiHandle *)(void *)(D_002D4060 + i * sizeof(DvCiHandle));
        if (h->open) continue;
        memset(h, 0, sizeof(*h));
        memcpy(sDvdPaths[i], rel, strlen(rel) + 1);
        h->byte_size = (int32_t)size;
        h->sector_size = (int32_t)(((uint64_t)size + DISC_SECTOR - 1) / DISC_SECTOR);
        h->extent_size = (int32_t)size;
        h->open = 1;
        return h;
    }
    return NULL;
}

/* Request nsct 2048-byte sectors at the handle's current position. The
 * desktop cache completes reads synchronously, including zero padding the
 * last partial sector; a short host read is an error, not a successful read. */
int32_t dvCiReqRd(void *handle, int32_t nsct, void *buffer)
{
    size_t index;
    DvCiHandle *h = dvd_slot(handle, &index);
    size_t offset, requested, available, got;
    int32_t sectors;
    if (!h || !h->open || !sDvdPaths[index][0] || nsct < 0 ||
        (nsct > 0 && !buffer) || h->sector_pos < 0 || h->sector_pos > h->sector_size) return 0;
    if (nsct == 0) {
        h->state = 1;
        h->completed = 0;
        return 0;
    }
    sectors = h->sector_size - h->sector_pos;
    if (nsct < sectors) sectors = nsct;
    if (sectors == 0) return 0;
    offset = (size_t)h->sector_pos * DISC_SECTOR;
    requested = (size_t)sectors * DISC_SECTOR;
    available = (size_t)h->byte_size - offset;
    if (available > requested) available = requested;
    got = Port_FileReadAt(sDvdPaths[index], (long)offset, buffer, available);
    if (got != available) return 0;
    memset((uint8_t *)buffer + got, 0, requested - got);
    h->requested = sectors;
    h->completed = sectors;
    h->sector_pos += sectors;
    h->state = 1;
    return sectors;
}

int32_t sceCdSearchFile(SceCdlFile *file, const char *name)
{
    char rel[DVD_PATH_CAP];
    const char *base;
    size_t length;
    long size;
    if (!file || !disc_rel(name, rel)) return 0;
    size = Port_FileSize(rel);
    if (size < 0 || (uint64_t)size > UINT32_MAX) return 0;
    base = strrchr(rel, '/');
    base = base ? base + 1 : rel;
    length = strlen(base);
    if (length + 2 > sizeof(file->name)) return 0;
    memset(file, 0, sizeof(*file));
    file->size = (uint32_t)size;
    memcpy(file->name, base, length);
    memcpy(file->name + length, ";1", 2);
    return 1;
}

/* CRI DVCI table callbacks at 0x27C148..0x27C4E8. The PS2 implementation
 * stores positions and completed reads in 2048-byte sectors. These match the
 * five original routines' observable behavior while rejecting stale pointers.
 */
int32_t func_0027C148(void *handle, int32_t delta, int32_t whence)
{
    size_t index;
    DvCiHandle *h = dvd_slot(handle, &index);
    int32_t position;
    (void)index;
    if (!h || !h->open) return 0;

    position = h->sector_pos;
    if (whence == 0) position = delta;
    else if (whence == 1) position = (int32_t)((uint32_t)position + (uint32_t)delta);
    else if (whence == 2) position = (int32_t)((uint32_t)h->sector_size + (uint32_t)delta);
    h->completed = 0;
    if (position >= h->sector_size) position = h->sector_size;
    if (position < 0) position = 0;
    h->sector_pos = position;
    return position;
}

int32_t func_0027C1E0(void *handle)
{
    size_t index;
    DvCiHandle *h = dvd_slot(handle, &index);
    (void)index;
    return h && h->open ? h->sector_pos : 0;
}

int32_t func_0027C4A8(void *handle)
{
    size_t index;
    DvCiHandle *h = dvd_slot(handle, &index);
    (void)index;
    return h && h->open ? (int8_t)h->state : 0;
}

int32_t func_0027C4E0(void)
{
    return DISC_SECTOR;
}

int32_t func_0027C4E8(void *handle)
{
    size_t index;
    DvCiHandle *h = dvd_slot(handle, &index);
    (void)index;
    if (!h || !h->open || (int8_t)h->state != 1) return 0;
    return (int32_t)((uint32_t)h->completed << 11);
}

/* dvCiEntryErrFunc (0x27BD48): both arguments are saved for the DVCI error
 * callback. PS5 pointers need native-width storage, unlike the PS2 words. */
void func_0027BD48(DvCiErrorFn callback, void *context)
{
    sDvdErrorFn = callback;
    sDvdErrorContext = context;
}

/* dvCiIsExistFile (0x27BDD8): a zero-length file still exists. */
int32_t func_0027BDD8(const char *name)
{
    char rel[DVD_PATH_CAP];
    int32_t size;
    if (!name) return 0;
    if (strcmp(name, "DVD-ROM") == 0) return 1;
    if (extent_size(name, &size) && size != 0) return 1;
    return disc_rel(name, rel) && Port_FileSize(rel) >= 0;
}

/* dvCiStopTr (0x27C3C0). Reads through Port_FileReadAt complete before
 * dvCiReqRd returns, so there is no live PS2 request to wait for or cancel.
 * Preserve a completed transfer; clear only an in-flight record. */
void func_0027C3C0(void *handle)
{
    size_t index;
    DvCiHandle *h = dvd_slot(handle, &index);
    (void)index;
    if (!h) {
        if (!handle) dvd_null_handle_error();
        return;
    }
    if (!h->open || h->state < 2) return;
    h->request_id = 0;
    h->buffer = 0;
    h->completed = 0;
    h->state = 0;
}

/* dvCiClose (0x27C0F0): release the record and its native path. */
void func_0027C0F0(void *handle)
{
    size_t index;
    DvCiHandle *h = dvd_slot(handle, &index);
    if (!h) return;
    if (h->state >= 2) func_0027C3C0(handle);
    memset(h, 0, sizeof(*h));
    sDvdPaths[index][0] = '\0';
}

/* dvCiFinish (0x27BCD0) drained outstanding PS2 disc requests and cleared
 * the DVCI init flag. Native reads complete synchronously, so finalization
 * releases every open file record and its path before allowing reinitialization.
 */
void func_0027BCD0(void)
{
    for (size_t i = 0; i < DVD_HANDLES; ++i) {
        DvCiHandle *h = (DvCiHandle *)(void *)(D_002D4060 + i * sizeof(DvCiHandle));
        if (h->open) {
            func_0027C0F0(h);
        }
    }
    D_002D3FF0 = 0;
}

/* dvCiOptFn1 (0x27C680). Codes 0xCB and 0xCD take a filename, not a handle;
 * all other handle-dependent codes read fields already maintained above. */
int32_t func_0027C680(void *arg, int32_t code)
{
    size_t index;
    DvCiHandle *h;
    uint64_t transferred;
    if (!arg) return 0;
    switch (code) {
    case 0xCB:
    case 0xCD:
        return dvCiGetFileSize((const char *)arg);
    case 0xCA:
    case 0xCC:
    case 0x12D:
        return 0;
    case 0x12B:
        return 1; /* original capability query */
    case 0xC8:
    case 0xC9:
    case 0x12E:
        h = dvd_slot(arg, &index);
        (void)index;
        if (!h || !h->open) return 0;
        if (code == 0x12E) return h->byte_size;
        transferred = (uint64_t)((int64_t)h->completed * DISC_SECTOR);
        return code == 0xC8 ? (int32_t)(transferred >> 32) : (int32_t)transferred;
    default:
        return 0;
    }
}

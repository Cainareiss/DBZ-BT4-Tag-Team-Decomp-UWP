/* CRI HTCI host-file callbacks for the extracted BT4 game data.
 *
 * SLUS_219.78: 0x28B7C0..0x28C3A0. HTCI has thirteen 0x30-byte records,
 * 2048-byte logical sectors, and asynchronous PS2 host requests. The native
 * backend queues a request in htCiReqRd and performs Port_FileReadAt when
 * func_0028B7C0 pumps it, retaining the observable pending/completed states.
 *
 * The PS2 fields are retained in D_002E6FD0 so table clients see the same
 * offsets. Native paths and the error callback live outside that 32-bit
 * data image, because native pointers must not be truncated into it.
 */
#include <ctype.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum { HTCI_HANDLES = 13, HTCI_SECTOR = 2048, HTCI_PATH = 256 };

extern unsigned char D_002E6FD0[HTCI_HANDLES * 0x30];
extern long Port_FileSize(const char *rel);
extern size_t Port_FileReadAt(const char *rel, long offset, void *buf, size_t bytes);

typedef struct HtCiHandle {
    uint8_t open;              /* +00 */
    uint8_t cached;            /* +01: original cache-file flag */
    uint8_t state;             /* +02: 0 idle, 1 complete, 2 busy, 3 error */
    uint8_t reserved03;
    uint32_t reserved04;
    uint64_t byte_size;        /* +08 */
    int32_t sector_count;      /* +10 */
    int32_t reserved14;
    int32_t descriptor;        /* +18: backend slot, never a native pointer */
    int32_t sector_pos;        /* +1c */
    uint32_t reserved20;      /* +20: PS2 destination pointer */
    int32_t requested;         /* +24 */
    int32_t completed;         /* +28: last completed sector count */
    int32_t request_id;        /* +2c */
} HtCiHandle;

_Static_assert(sizeof(HtCiHandle) == 0x30, "HTCI record size");
_Static_assert(offsetof(HtCiHandle, byte_size) == 8, "HTCI size offset");
_Static_assert(offsetof(HtCiHandle, sector_pos) == 0x1c, "HTCI position offset");
_Static_assert(offsetof(HtCiHandle, completed) == 0x28, "HTCI completion offset");

typedef void (*HtCiErrorFn)(void *context, const char *message, void *handle);
static HtCiErrorFn sErrorFn;
static void *sErrorContext;
static char sPaths[HTCI_HANDLES][HTCI_PATH];
static void *sBuffers[HTCI_HANDLES];
static int32_t sReadPos[HTCI_HANDLES];
static int sPumping;

void func_0028C028(void *handle);

static void ht_error(const char *message, void *handle)
{
    if (sErrorFn) sErrorFn(sErrorContext, message, handle);
}

static HtCiHandle *ht_slot(void *pointer, size_t *index)
{
    const uintptr_t base = (uintptr_t)D_002E6FD0;
    const uintptr_t addr = (uintptr_t)pointer;
    uintptr_t delta;
    if (addr < base || addr >= base + sizeof(D_002E6FD0)) return NULL;
    delta = addr - base;
    if (delta % sizeof(HtCiHandle) != 0) return NULL;
    *index = (size_t)(delta / sizeof(HtCiHandle));
    return (HtCiHandle *)(void *)pointer;
}

static HtCiHandle *ht_at(size_t index)
{
    return (HtCiHandle *)(void *)(D_002E6FD0 + index * sizeof(HtCiHandle));
}

static int begins_ci(const char *text, const char *prefix)
{
    while (*prefix) {
        if (!*text || tolower((unsigned char)*text++) !=
                       tolower((unsigned char)*prefix++)) return 0;
    }
    return 1;
}

/* The original 0x27D5B8 canonicalizes device names and slash directions.
 * Here names must stay below gamedata. ISO ;1 suffixes are accepted, but
 * arbitrary device prefixes and traversal are rejected before the host cache
 * sees the path. */
static int normalize_name(const char *name, char out[HTCI_PATH])
{
    const char *p;
    size_t n = 0, segment = 0;
    if (!name || !*name) return 0;
    p = name;
    if (begins_ci(p, "host0:")) p += 6;
    else if (begins_ci(p, "host:")) p += 5;
    else if (begins_ci(p, "cdrom0:")) p += 7;
    else if (begins_ci(p, "cdrom:")) p += 6;
    else if (isalpha((unsigned char)p[0]) && p[1] == ':') return 0;

    while (*p == '/' || *p == '\\') ++p;
    while (*p && *p != ';') {
        unsigned char c = (unsigned char)*p++;
        if (c == '/' || c == '\\') {
            if (n == segment) continue;
            if (n - segment == 1 && out[segment] == '.') {
                n = segment;
                continue;
            }
            if (n - segment == 2 && out[segment] == '.' &&
                out[segment + 1] == '.') return 0;
            if (n >= HTCI_PATH - 1) return 0;
            out[n++] = '/';
            segment = n;
        } else {
            if (c < 0x21 || c > 0x7e || c == ':') return 0;
            if (n >= HTCI_PATH - 1) return 0;
            out[n++] = (char)c;
        }
    }
    if (n == segment) return 0;
    if (n - segment == 1 && out[segment] == '.') return 0;
    if (n - segment == 2 && out[segment] == '.' &&
        out[segment + 1] == '.') return 0;
    if (*p == ';') {
        ++p;
        if (!isdigit((unsigned char)*p)) return 0;
        while (isdigit((unsigned char)*p)) ++p;
        if (*p) return 0;
    }
    out[n] = '\0';
    return 1;
}

static void ascii_case(char *text, int upper)
{
    for (; *text; ++text)
        *text = upper ? (char)toupper((unsigned char)*text)
                      : (char)tolower((unsigned char)*text);
}

static int try_path(const char *candidate, char out[HTCI_PATH], long *size)
{
    long bytes = Port_FileSize(candidate);
    if (bytes < 0 || bytes > INT32_MAX) return 0;
    memcpy(out, candidate, strlen(candidate) + 1);
    *size = bytes;
    return 1;
}

/* Files copied from the disc retain upper-case ISO names; split AFS members
 * use lower-case pzs4usN/NNNNN.bin. Try direct paths first for host files,
 * then the ISO root and its DATA directory for CRI relative names. */
static int ht_resolve(const char *name, char out[HTCI_PATH], long *size)
{
    char raw[HTCI_PATH], candidate[HTCI_PATH];
    size_t n;
    if (!normalize_name(name, raw)) return 0;
    if (begins_ci(raw, "disc/")) {
        memcpy(candidate, "disc/", 5);
        n = strlen(raw + 5);
        if (n > HTCI_PATH - 6) return 0;
        memcpy(candidate + 5, raw + 5, n + 1);
        ascii_case(candidate + 5, 1);
        return try_path(candidate, out, size);
    }
    if (begins_ci(raw, "pzs4us")) {
        ascii_case(raw, 0);
        return try_path(raw, out, size);
    }
    if (begins_ci(raw, "DATA/") || begins_ci(raw, "BIN/") ||
        begins_ci(raw, "SLUS_")) {
        n = strlen(raw);
        if (n > HTCI_PATH - 6) return 0;
        memcpy(candidate, "disc/", 5);
        memcpy(candidate + 5, raw, n + 1);
        ascii_case(candidate + 5, 1);
        return try_path(candidate, out, size);
    }
    if (try_path(raw, out, size)) return 1;
    n = strlen(raw);
    if (n <= HTCI_PATH - 6) {
        memcpy(candidate, "disc/", 5);
        memcpy(candidate + 5, raw, n + 1);
        ascii_case(candidate + 5, 1);
        if (try_path(candidate, out, size)) return 1;
    }
    if (n <= HTCI_PATH - 11) {
        memcpy(candidate, "disc/DATA/", 10);
        memcpy(candidate + 10, raw, n + 1);
        ascii_case(candidate + 10, 1);
        if (try_path(candidate, out, size)) return 1;
    }
    return 0;
}

static void ht_complete(size_t i)
{
    HtCiHandle *h = ht_at(i);
    size_t offset, bytes, available, got;
    if (!h->open || h->state != 2 || !sBuffers[i] ||
        sReadPos[i] < 0 || h->requested <= 0) return;
    offset = (size_t)sReadPos[i] * HTCI_SECTOR;
    bytes = (size_t)h->requested * HTCI_SECTOR;
    if (offset > h->byte_size) {
        h->state = 3;
        h->request_id = 0;
        sBuffers[i] = NULL;
        return;
    }
    available = (size_t)h->byte_size - offset;
    if (available > bytes) available = bytes;
    got = available ? Port_FileReadAt(sPaths[i], (long)offset, sBuffers[i],
                                      available) : 0;
    if (got != available) {
        h->state = 3;
        h->request_id = 0;
        sBuffers[i] = NULL;
        return;
    }
    memset((uint8_t *)sBuffers[i] + got, 0, bytes - got);
    /* 0x28B760 updates the current sector position at completion. */
    h->sector_pos = (int32_t)((uint32_t)h->sector_pos +
                              (uint32_t)h->requested);
    h->completed = h->requested;
    h->state = 1;
    h->request_id = 0;
    sBuffers[i] = NULL;
}

/* 0x28B7C0: poll each live request and publish completed reads. The PS2
 * callback at 0x28B6F8 performs this same per-handle completion step. */
void func_0028B7C0(void)
{
    if (sPumping) return;
    sPumping = 1;
    for (size_t i = 0; i < HTCI_HANDLES; ++i) {
        if (ht_at(i)->open && ht_at(i)->state == 2) ht_complete(i);
    }
    sPumping = 0;
}

/* 0x28B838: CRI error callback + context, retained at native pointer width. */
void func_0028B838(HtCiErrorFn callback, void *context)
{
    sErrorFn = callback;
    sErrorContext = context;
}

/* 0x28B850: htCiIsExistFile. A zero-length file exists. */
int32_t func_0028B850(const char *name)
{
    char path[HTCI_PATH];
    long size;
    return ht_resolve(name, path, &size);
}

/* 0x28B8F0: htCiGetFileSize. The original sceLseek result is signed 32-bit. */
int32_t func_0028B8F0(const char *name)
{
    char path[HTCI_PATH];
    long size;
    if (!name) {
        ht_error("E0092704:fname is null.(htCiGetFileSize)", NULL);
        return 0;
    }
    if (!ht_resolve(name, path, &size)) {
        ht_error("E0092705:sceOpen fail.(htCiGetFileSize).", NULL);
        return 0;
    }
    return (int32_t)size;
}

/* 0x28BBB0: htCiOpen(name, option, rw). rw=0 is read-only. */
void *htCiOpen(const char *name, int32_t option, int32_t rw)
{
    char path[HTCI_PATH];
    long size;
    HtCiHandle *slot = NULL;
    size_t slot_index = 0;
    (void)option;
    if (!name) {
        ht_error("E0092708:fname is null.(htCiOpen)", NULL);
        return NULL;
    }
    if (rw != 0) {
        ht_error("E0092709:rw is illigal.(htCiOpen)", NULL);
        return NULL;
    }
    /* 0x28BB58 keeps the highest-numbered free record. */
    for (size_t remaining = HTCI_HANDLES; remaining != 0; --remaining) {
        size_t i = remaining - 1;
        HtCiHandle *h = ht_at(i);
        if (h->open) continue;
        slot = h;
        slot_index = i;
        break;
    }
    if (!slot) {
        ht_error("E0092710:not enough handle resource.(htCiOpen)", NULL);
        return NULL;
    }
    if (!ht_resolve(name, path, &size)) {
        ht_error("E0092711:sceOpen fail.(htCiOpen)", NULL);
        return NULL;
    }
    memset(slot, 0, sizeof(*slot));
    memcpy(sPaths[slot_index], path, strlen(path) + 1);
    slot->open = 1;
    slot->cached = 1; /* Port_FileReadAt owns the host file/cache object. */
    slot->byte_size = (uint64_t)size;
    slot->sector_count = (int32_t)(((uint64_t)size + HTCI_SECTOR - 1) /
                                   HTCI_SECTOR);
    slot->descriptor = (int32_t)slot_index;
    sBuffers[slot_index] = NULL;
    return slot;
}

/* 0x28BD28: htCiClose waits for a pending read, then releases its record. */
void func_0028BD28(void *handle)
{
    size_t i;
    HtCiHandle *h = ht_slot(handle, &i);
    if (!h || !h->open) return;
    if (h->state >= 2) func_0028C028(handle);
    memset(h, 0, sizeof(*h));
    sPaths[i][0] = '\0';
    sBuffers[i] = NULL;
}

/* 0x28BDC8: htCiSeek, positions and clamps in sectors. */
int32_t func_0028BDC8(void *handle, int32_t delta, int32_t whence)
{
    size_t i;
    HtCiHandle *h = ht_slot(handle, &i);
    int32_t pos;
    (void)i;
    if (!h || !h->open) {
        if (!handle) ht_error("E0092712:handl is null.", NULL);
        return 0;
    }
    pos = h->sector_pos;
    if (whence == 0) pos = delta;
    else if (whence == 1) pos = (int32_t)((uint32_t)pos + (uint32_t)delta);
    else if (whence == 2)
        pos = (int32_t)((uint32_t)h->sector_count + (uint32_t)delta);
    if (pos < 0) pos = 0;
    if (pos > h->sector_count) pos = h->sector_count;
    h->completed = 0;
    h->sector_pos = pos;
    return pos;
}

/* 0x28BE60: htCiTell. */
int32_t func_0028BE60(void *handle)
{
    size_t i;
    HtCiHandle *h = ht_slot(handle, &i);
    (void)i;
    if (!h || !h->open) {
        if (!handle) ht_error("E0092712:handl is null.", NULL);
        return 0;
    }
    return h->sector_pos;
}

/* 0x28BE98: queue up to nsct sectors. The last sector is zero padded on
 * completion, as in 0x28B698. */
int32_t htCiReqRd(void *handle, int32_t nsct, void *buffer)
{
    size_t i;
    HtCiHandle *h = ht_slot(handle, &i);
    int32_t sectors;
    if (!h || !h->open || !sPaths[i][0]) {
        if (!handle) ht_error("E0092712:handl is null.", NULL);
        return 0;
    }
    if (nsct < 0) {
        ht_error("E0092713:nsct < 0.(htCiReqRd)", handle);
        return 0;
    }
    if (!buffer) {
        ht_error("E0092714:buf is null.(htCiReqRd)", handle);
        return 0;
    }
    if (h->state == 2 || h->sector_pos < 0 ||
        h->sector_pos > h->sector_count) return 0;
    /* 0x28B5E0 permits only one outstanding host request in the pool. */
    for (size_t pending = 0; pending < HTCI_HANDLES; ++pending) {
        HtCiHandle *other = ht_at(pending);
        if (other->open && other->state == 2) return 0;
    }
    if (nsct == 0) {
        h->state = 1;
        return 0;
    }
    sectors = h->sector_count - h->sector_pos;
    if (nsct < sectors) sectors = nsct;
    if (sectors == 0) {
        h->state = 1;
        return 0;
    }
    sBuffers[i] = buffer;  /* full-width native pointer, not PS2 +0x20 */
    sReadPos[i] = h->sector_pos;
    h->state = 2;
    h->requested = sectors;
    h->request_id = (int32_t)i + 1;
    return sectors;
}

/* 0x28C028: wait for a pending transfer, then clear its result/state. */
void func_0028C028(void *handle)
{
    size_t i;
    HtCiHandle *h = ht_slot(handle, &i);
    if (!h || !h->open) {
        if (!handle) ht_error("E0082401:handl is null.", NULL);
        return;
    }
    if (h->state < 2) return;
    if (h->state == 2) ht_complete(i);
    sBuffers[i] = NULL;
    h->requested = 0;
    h->request_id = 0;
    h->completed = 0;
    h->state = 0;
}

/* 0x28C120, 0x28C158, 0x28C160: status, sector bytes, completed bytes. */
int32_t func_0028C120(void *handle)
{
    size_t i;
    HtCiHandle *h = ht_slot(handle, &i);
    (void)i;
    if (!h || !h->open) {
        if (!handle) ht_error("E0092712:handl is null.", NULL);
        return 0;
    }
    return (int8_t)h->state;
}

int32_t func_0028C158(void)
{
    return HTCI_SECTOR;
}

int32_t func_0028C160(void *handle)
{
    size_t i;
    HtCiHandle *h = ht_slot(handle, &i);
    (void)i;
    if (!h || !h->open) {
        if (!handle) ht_error("E0092712:handl is null.", NULL);
        return 0;
    }
    return h->state == 1 ? (int32_t)((uint32_t)h->completed << 11) : 0;
}

/* 0x28C288: CRI opt callback. C8/C9 query the last transfer's actual
 * byte count; CA/CC and CB/CD query size by filename; 12D/12E query
 * the open handle's file size. High/low words follow the original table.
 */
int32_t func_0028C288(void *arg, int32_t code)
{
    size_t i;
    HtCiHandle *h;
    uint64_t value;
    if (!arg) return 0;
    if (code == 0xCA || code == 0xCB ||
        code == 0xCC || code == 0xCD) {
        value = (uint32_t)func_0028B8F0((const char *)arg);
        return code == 0xCA || code == 0xCC
            ? (int32_t)(value >> 32) : (int32_t)value;
    }
    if (code == 0x12B) return 1;
    h = ht_slot(arg, &i);
    (void)i;
    if (!h || !h->open) return 0;
    switch (code) {
    case 0xC8:
    case 0xC9:
        value = (uint64_t)(uint32_t)h->completed * HTCI_SECTOR;
        if (value > h->byte_size) value = h->byte_size;
        return code == 0xC8 ? (int32_t)(value >> 32) : (int32_t)value;
    case 0x12D:
    case 0x12E:
        value = h->byte_size;
        return code == 0x12D
            ? (int32_t)(value >> 32) : (int32_t)value;
    default:
        return 0;
    }
}

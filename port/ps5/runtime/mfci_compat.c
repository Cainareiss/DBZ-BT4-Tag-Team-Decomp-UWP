/* CRI MFCI: memory-backed sector file callbacks.
 *
 * Recovered from the retail PS2 ELF at 0x27F7A0..0x27FF24. The original
 * filename is a hexadecimal memory address followed by '.' and a hexadecimal
 * byte count (usually eight digits each). A 64-bit native address needs up to
 * sixteen digits. The handle remains opaque to CRI; its first 0x38 bytes keep
 * the PS2 field offsets while the native pointer lives after that prefix.
 *
 * MFCI does not open a host file. The caller owns the referenced memory and
 * must keep it alive until close. There is no safe way for this interface to
 * validate an arbitrary in-process address before copying from it.
 */
#include <limits.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define MFCI_HANDLES 40
#define MFCI_SECTOR 2048
#define MFCI_NAME_CAP 28

typedef struct MfCiHandle {
    uint8_t open;              /* +0x00 */
    uint8_t state;             /* +0x01: stopped=0, complete=1, reading=2 */
    uint8_t reserved[2];
    int32_t sector_size;       /* +0x04 */
    int32_t byte_size;         /* +0x08 */
    int32_t sector_count;      /* +0x0c */
    int32_t sector_pos;        /* +0x10 */
    int32_t completed_bytes;   /* +0x14 */
    int32_t completed_sectors; /* +0x18 */
    char name[MFCI_NAME_CAP];  /* +0x1c */
    const uint8_t *memory;     /* native-width extension */
} MfCiHandle;

_Static_assert(offsetof(MfCiHandle, name) == 0x1c, "MFCI name offset");
_Static_assert(offsetof(MfCiHandle, memory) >= 0x38, "MFCI native extension");

typedef void (*MfCiErrorFn)(void *context, const char *message, void *handle);

static MfCiHandle sHandles[MFCI_HANDLES];
static pthread_mutex_t sLock = PTHREAD_MUTEX_INITIALIZER;
static MfCiErrorFn sErrorFn;
static void *sErrorContext;

static void mfci_error(const char *message, void *handle)
{
    MfCiErrorFn callback;
    void *context;
    pthread_mutex_lock(&sLock);
    callback = sErrorFn;
    context = sErrorContext;
    pthread_mutex_unlock(&sLock);
    if (callback) callback(context, message, handle);
}

static int mfci_digit(unsigned char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/* Parse only the source format actually used by CRI. Strict termination
 * prevents a malformed name from becoming an unintended host pointer. */
static int mfci_parse(const char *name, const uint8_t **memory,
                      int32_t *byte_size, size_t *name_len)
{
    uintptr_t address = 0;
    uint32_t size = 0;
    size_t index = 0;
    size_t digits = 0;
    int digit;

    if (!name) return 0;
    while (index < MFCI_NAME_CAP && (digit = mfci_digit((unsigned char)name[index])) >= 0) {
        if (++digits > sizeof(uintptr_t) * 2 || address > (UINTPTR_MAX >> 4)) return 0;
        address = (address << 4) | (unsigned)digit;
        ++index;
    }
    if (!digits || index >= MFCI_NAME_CAP || name[index++] != '.') return 0;
    digits = 0;
    while (index < MFCI_NAME_CAP && (digit = mfci_digit((unsigned char)name[index])) >= 0) {
        if (++digits > 8 || size > (UINT32_MAX >> 4)) return 0;
        size = (size << 4) | (unsigned)digit;
        ++index;
    }
    if (!digits || index >= MFCI_NAME_CAP || name[index] != '\0' ||
        size > INT32_MAX ||
        address > UINTPTR_MAX - (uintptr_t)size) return 0;
    if (memory) *memory = (const uint8_t *)address;
    if (byte_size) *byte_size = (int32_t)size;
    if (name_len) *name_len = index;
    return 1;
}

static MfCiHandle *mfci_slot(void *ptr)
{
    const uintptr_t base = (uintptr_t)&sHandles[0];
    const uintptr_t address = (uintptr_t)ptr;
    const uintptr_t bytes = sizeof(sHandles);
    uintptr_t delta;
    if (address < base || address - base >= bytes) return NULL;
    delta = address - base;
    if (delta % sizeof(sHandles[0])) return NULL;
    return &sHandles[delta / sizeof(sHandles[0])];
}

/* mfCiInit: initialise native handle ownership. A PS2 helper called by the
 * retail init loop is empty; resetting the native pool gives reinitialisation
 * defined behaviour without ever freeing memory owned by the caller. */
void func_0027F7A0(void)
{
    pthread_mutex_lock(&sLock);
    memset(sHandles, 0, sizeof(sHandles));
    pthread_mutex_unlock(&sLock);
}

/* mfCiEntryErrFunc */
void func_0027F7F8(MfCiErrorFn callback, void *context)
{
    pthread_mutex_lock(&sLock);
    sErrorFn = callback;
    sErrorContext = context;
    pthread_mutex_unlock(&sLock);
}

/* mfCiGetFileSize: the second hexadecimal field denotes bytes. */
int32_t func_0027F810(const char *name)
{
    int32_t bytes = 0;
    (void)mfci_parse(name, NULL, &bytes, NULL);
    return bytes;
}

/* mfCiOpen(filename, option, rw). The original uses a 40-record pool and
 * rejects nonzero rw, since the memory file interface is read-only. */
void *mfCiOpen(const char *name, int32_t option, int32_t rw)
{
    const uint8_t *memory;
    int32_t bytes;
    size_t name_len;
    MfCiHandle *handle = NULL;
    (void)option;
    if (!name) {
        mfci_error("E01100301:fname is null.(mfCiOpen)", NULL);
        return NULL;
    }
    if (rw) {
        mfci_error("E01100302:rw is illigal.(mfCiOpen)", NULL);
        return NULL;
    }
    if (!mfci_parse(name, &memory, &bytes, &name_len) || (bytes && !memory)) {
        mfci_error("MFCI: invalid encoded memory range.(mfCiOpen)", NULL);
        return NULL;
    }
    pthread_mutex_lock(&sLock);
    for (size_t i = 0; i < MFCI_HANDLES; ++i) {
        if (sHandles[i].open) continue;
        handle = &sHandles[i];
        memset(handle, 0, sizeof(*handle));
        handle->sector_size = MFCI_SECTOR;
        handle->byte_size = bytes;
        handle->sector_count = (int32_t)(((uint64_t)(uint32_t)bytes + MFCI_SECTOR - 1) / MFCI_SECTOR);
        handle->memory = memory;
        memcpy(handle->name, name, name_len + 1);
        handle->open = 1;
        break;
    }
    pthread_mutex_unlock(&sLock);
    if (!handle) mfci_error("E01100303:not enough handle resource.(mfCiOpen)", NULL);
    return handle;
}

/* mfCiClose */
void func_0027F9B8(void *handle)
{
    MfCiHandle *h;
    pthread_mutex_lock(&sLock);
    h = mfci_slot(handle);
    if (h && h->open) memset(h, 0, sizeof(*h));
    pthread_mutex_unlock(&sLock);
}

/* mfCiSeek: sector offsets, with 0=SET, 1=CUR, 2=END. */
int32_t func_0027FA00(void *handle, int32_t delta, int32_t whence)
{
    MfCiHandle *h;
    int64_t pos;
    if (!handle) {
        mfci_error("E01100305:handl is null.", NULL);
        return 0;
    }
    pthread_mutex_lock(&sLock);
    h = mfci_slot(handle);
    if (!h || !h->open) {
        pthread_mutex_unlock(&sLock);
        return 0;
    }
    pos = h->sector_pos;
    if (whence == 0) pos = delta;
    else if (whence == 1) pos += delta;
    else if (whence == 2) pos = (int64_t)h->sector_count + delta;
    if (pos < 0) pos = 0;
    if (pos > h->sector_count) pos = h->sector_count;
    h->sector_pos = (int32_t)pos;
    pthread_mutex_unlock(&sLock);
    return (int32_t)pos;
}

/* mfCiTell: current position in sectors. */
int32_t func_0027FAC0(void *handle)
{
    int32_t pos = 0;
    MfCiHandle *h;
    if (!handle) {
        mfci_error("E01100306:handl is null.", NULL);
        return 0;
    }
    pthread_mutex_lock(&sLock);
    h = mfci_slot(handle);
    if (h && h->open) pos = h->sector_pos;
    pthread_mutex_unlock(&sLock);
    return pos;
}

/* mfCiReqRd: synchronous copy of complete 2048-byte sectors. The last
 * partial sector is zero-padded, matching the original memcpy + memset path. */
int32_t mfCiReqRd(void *handle, int32_t nsct, void *buffer)
{
    MfCiHandle *h;
    int32_t sectors;
    size_t offset, requested, available;
    if (!handle) {
        mfci_error("E01100307:handl is null.", NULL);
        return 0;
    }
    if (nsct < 0) {
        mfci_error("E01100308:nsct < 0.(mfCiReqRd)", handle);
        return 0;
    }
    if (!buffer) {
        mfci_error("E01100309:buf is null.(mfCiReqRd)", handle);
        return 0;
    }
    pthread_mutex_lock(&sLock);
    h = mfci_slot(handle);
    if (!h || !h->open || h->state == 2 ||
        h->sector_pos < 0 || h->sector_pos > h->sector_count) {
        pthread_mutex_unlock(&sLock);
        return 0;
    }
    h->completed_bytes = 0;
    sectors = h->sector_count - h->sector_pos;
    if (sectors > nsct) sectors = nsct;
    h->completed_sectors = sectors;
    if (sectors) {
        h->state = 2;
        offset = (size_t)h->sector_pos * (size_t)h->sector_size;
        requested = (size_t)sectors * (size_t)h->sector_size;
        available = (size_t)h->byte_size - offset;
        if (available > requested) available = requested;
        memcpy(buffer, h->memory + offset, available);
        memset((uint8_t *)buffer + available, 0, requested - available);
        h->sector_pos += sectors;
        h->completed_bytes = (int32_t)((uint32_t)sectors * (uint32_t)h->sector_size);
    }
    h->state = 1;
    pthread_mutex_unlock(&sLock);
    return sectors;
}

/* mfCiStopTr: there is no outstanding transfer after a synchronous read. */
void func_0027FC80(void *handle)
{
    MfCiHandle *h;
    if (!handle) {
        mfci_error("E0092912:handl is null.", NULL);
        return;
    }
    pthread_mutex_lock(&sLock);
    h = mfci_slot(handle);
    if (h && h->open) h->state = 0;
    pthread_mutex_unlock(&sLock);
}

/* mfCiGetStat */
int32_t func_0027FCD0(void *handle)
{
    int32_t state = 0;
    MfCiHandle *h;
    if (!handle) {
        mfci_error("E0092912:handl is null.", NULL);
        return 0;
    }
    pthread_mutex_lock(&sLock);
    h = mfci_slot(handle);
    if (h && h->open) state = (int8_t)h->state;
    pthread_mutex_unlock(&sLock);
    return state;
}

/* mfCiGetSctLen */
int32_t func_0027FD08(void *handle)
{
    int32_t sector_size = 0;
    MfCiHandle *h;
    if (!handle) {
        mfci_error("E0040301:handl is null.", NULL);
        return 0;
    }
    pthread_mutex_lock(&sLock);
    h = mfci_slot(handle);
    if (h && h->open) sector_size = h->sector_size;
    pthread_mutex_unlock(&sLock);
    return sector_size;
}

/* mfCiSetSctLen: preserve the byte offset across sector-size changes,
 * re-round the file length, and recalculate the last completed byte count. */
void func_0027FD40(void *handle, int32_t sector_size)
{
    MfCiHandle *h;
    uint64_t byte_pos;
    uint64_t pos;
    if (!handle) {
        mfci_error("E0040302:handl is null.", NULL);
        return;
    }
    if (sector_size <= 0) {
        mfci_error("MFCI: sector length must be positive.", handle);
        return;
    }
    pthread_mutex_lock(&sLock);
    h = mfci_slot(handle);
    if (h && h->open) {
        byte_pos = (uint64_t)(uint32_t)h->sector_pos * (uint32_t)h->sector_size;
        h->sector_size = sector_size;
        h->sector_count = (int32_t)(((uint64_t)(uint32_t)h->byte_size +
                                      (uint32_t)sector_size - 1) / (uint32_t)sector_size);
        pos = byte_pos / (uint32_t)sector_size;
        if (pos > (uint32_t)h->sector_count) pos = (uint32_t)h->sector_count;
        h->sector_pos = (int32_t)pos;
        h->completed_bytes = (int32_t)((uint32_t)h->completed_sectors *
                                        (uint32_t)sector_size);
    }
    pthread_mutex_unlock(&sLock);
}

/* mfCiGetReadSize: bytes reported by the last completed sector read. */
int32_t func_0027FDC0(void *handle)
{
    int32_t bytes = 0;
    MfCiHandle *h;
    if (!handle) {
        mfci_error("E0092912:handl is null.", NULL);
        return 0;
    }
    pthread_mutex_lock(&sLock);
    h = mfci_slot(handle);
    if (h && h->open) bytes = h->completed_bytes;
    pthread_mutex_unlock(&sLock);
    return bytes;
}

/* mfCiOptFn1. The original dispatch recognises these exact codes. C9
 * uses a handle, CB/CD use an encoded filename; 191 is the capability
 * query for a nonnull argument. */
int32_t func_0027FE80(void *arg, int32_t code)
{
    int32_t result = 0;
    MfCiHandle *h;
    if (!arg) return 0;
    if (code == 0xCB || code == 0xCD) return func_0027F810((const char *)arg);
    if (code == 0x191) return 1;
    if (code != 0xC9) return 0;
    pthread_mutex_lock(&sLock);
    h = mfci_slot(arg);
    if (h && h->open) result = h->completed_bytes;
    pthread_mutex_unlock(&sLock);
    return result;
}

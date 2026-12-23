/* The 27 CRI SJ vtable targets retained in cod_1C3400.data.s.
 *
 * Contracts and 32-bit layouts were recovered from SLUS_219.78 (B14 Rev2):
 * 0x2826a0..0x282cf8 = memory stream, 0x283278..0x283a48 = ring,
 * 0x283e98..0x284730 = four-line chunk queue. The old object pools and
 * vtables contain 32-bit addresses, even in this native 64-bit process.
 * Game allocations and the fixed title image must therefore be in the
 * game's low-address arena. No pointer is silently truncated here.
 *
 * This file implements methods on existing CRI objects. Their constructors
 * and the legacy vtable layout are separate integration work.
 */
#include <limits.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum { SJ_ERR_PARAMETER = -3, SJ_UNI_LINES = 4 };

typedef struct {
    uint32_t data;
    int32_t len;
} SjChunk32;

typedef void (*SjErrorFn)(void *context, int32_t error);

typedef struct {
    uint32_t vtable;
    uint32_t used;
    uint32_t uuid;
    int32_t available;
    int32_t cursor;
    uint32_t buffer;
    int32_t size;
    uint32_t error_fn;
    uint32_t error_context;
} SjMem32;

typedef struct {
    uint32_t vtable;
    uint32_t used;
    uint32_t uuid;
    int32_t data_available;
    int32_t free_available;
    int32_t free_cursor;
    int32_t data_cursor;
    uint32_t buffer;
    int32_t size;
    int32_t extra;
    int32_t free_get_total;
    int32_t free_put_total;
    int32_t data_get_total;
    int32_t data_put_total;
    uint32_t error_fn;
    uint32_t error_context;
} SjRing32;

typedef struct {
    uint32_t next;
    uint32_t reserved;
    SjChunk32 chunk;
} SjNode32;

typedef struct {
    uint32_t vtable;
    uint8_t used;
    uint8_t mode;
    uint16_t reserved;
    uint32_t uuid;
    uint32_t work;
    int32_t node_count;
    uint32_t free_head;
    uint32_t line[SJ_UNI_LINES];
    uint32_t error_fn;
    uint32_t error_context;
} SjUni32;

_Static_assert(sizeof(SjChunk32) == 8, "PS2 SJCK ABI");
_Static_assert(sizeof(SjMem32) == 0x24, "PS2 SJMEM ABI");
_Static_assert(sizeof(SjRing32) == 0x40, "PS2 SJRBF ABI");
_Static_assert(sizeof(SjNode32) == 0x10, "PS2 SJUNI node ABI");
_Static_assert(sizeof(SjUni32) == 0x30, "PS2 SJUNI ABI");
_Static_assert(offsetof(SjRing32, error_fn) == 0x38, "ring callback offset");
_Static_assert(offsetof(SjUni32, line) == 0x18, "queue heads offset");

static pthread_mutex_t sSjLock = PTHREAD_MUTEX_INITIALIZER;

static void sj_error(uint32_t function, uint32_t context)
{
    if (function)
        ((SjErrorFn)(uintptr_t)function)((void *)(uintptr_t)context, SJ_ERR_PARAMETER);
}

static int sj_address(uint32_t base, int64_t offset, uint32_t *out)
{
    int64_t value = (int64_t)base + offset;
    if (value < 0 || value > UINT32_MAX) return 0;
    *out = (uint32_t)value;
    return 1;
}

static int32_t sj_min(int32_t a, int32_t b)
{
    return a < b ? a : b;
}

static void sj_empty(SjChunk32 *chunk)
{
    if (chunk) {
        chunk->data = 0;
        chunk->len = 0;
    }
}

/* SJMEM is a read-only view over caller-owned memory. PutChunk on valid
 * lines deliberately has no effect in the original PS2 code (0x282b08).
 */
void func_002826A0(SjMem32 *stream)
{
    if (!stream) return;
    pthread_mutex_lock(&sSjLock);
    memset(stream, 0, sizeof(*stream));
    pthread_mutex_unlock(&sSjLock);
}

void *func_00282758(SjMem32 *stream)
{
    return stream ? (void *)(uintptr_t)stream->uuid : NULL;
}

void func_002827E8(SjMem32 *stream, SjErrorFn callback, void *context)
{
    if (!stream || (uintptr_t)callback > UINT32_MAX ||
        (uintptr_t)context > UINT32_MAX) return;
    pthread_mutex_lock(&sSjLock);
    stream->error_fn = (uint32_t)(uintptr_t)callback;
    stream->error_context = (uint32_t)(uintptr_t)context;
    pthread_mutex_unlock(&sSjLock);
}

void func_00282898(SjMem32 *stream)
{
    if (!stream) return;
    pthread_mutex_lock(&sSjLock);
    stream->cursor = 0;
    stream->available = stream->size;
    pthread_mutex_unlock(&sSjLock);
}

int32_t func_00282930(SjMem32 *stream, int32_t line)
{
    int32_t result = 0;
    uint32_t error_fn = 0, error_context = 0;
    if (!stream) return 0;
    pthread_mutex_lock(&sSjLock);
    if (line == 1) result = stream->available;
    else if (line != 0) {
        error_fn = stream->error_fn;
        error_context = stream->error_context;
    }
    pthread_mutex_unlock(&sSjLock);
    sj_error(error_fn, error_context);
    return result;
}

void func_00282978(SjMem32 *stream, int32_t line, int32_t requested, SjChunk32 *chunk)
{
    uint32_t error_fn = 0, error_context = 0;
    sj_empty(chunk);
    if (!stream || !chunk) return;
    pthread_mutex_lock(&sSjLock);
    if (line == 1 && requested >= 0 && stream->available >= 0 &&
        stream->cursor >= 0 && stream->size >= 0 &&
        stream->cursor <= stream->size &&
        stream->available <= stream->size - stream->cursor &&
        sj_address(stream->buffer, stream->cursor, &chunk->data)) {
        chunk->len = sj_min(requested, stream->available);
        stream->cursor += chunk->len;
        stream->available -= chunk->len;
    } else if (line != 0) {
        error_fn = stream->error_fn;
        error_context = stream->error_context;
    }
    pthread_mutex_unlock(&sSjLock);
    sj_error(error_fn, error_context);
}

void func_00282AB8(SjMem32 *stream, int32_t line, SjChunk32 *chunk)
{
    uint32_t error_fn = 0, error_context = 0;
    if (!stream || !chunk || chunk->len <= 0 || !chunk->data) return;
    pthread_mutex_lock(&sSjLock);
    if (line != 0 && line != 1) {
        sj_empty(chunk);
        error_fn = stream->error_fn;
        error_context = stream->error_context;
    }
    pthread_mutex_unlock(&sSjLock);
    sj_error(error_fn, error_context);
}

void func_00282BA8(SjMem32 *stream, int32_t line, SjChunk32 *chunk)
{
    uint32_t error_fn = 0, error_context = 0;
    if (!stream || !chunk || chunk->len <= 0 || !chunk->data) return;
    pthread_mutex_lock(&sSjLock);
    if (line == 1 && stream->size >= 0 && stream->cursor >= 0 &&
        stream->available >= 0 && stream->cursor <= stream->size) {
        int32_t previous = stream->cursor;
        int32_t rewind = sj_min(chunk->len, previous);
        int64_t restored = (int64_t)stream->available + chunk->len;
        stream->cursor -= rewind;
        stream->available = restored > stream->size ?
            stream->size : (int32_t)restored;
        uint32_t expected;
        if (!sj_address(stream->buffer, stream->cursor, &expected) ||
            expected != chunk->data) {
            error_fn = stream->error_fn;
            error_context = stream->error_context;
        }
    } else {
        if (line != 0) sj_empty(chunk);
        error_fn = stream->error_fn;
        error_context = stream->error_context;
    }
    pthread_mutex_unlock(&sSjLock);
    sj_error(error_fn, error_context);
}

int32_t func_00282CF8(SjMem32 *stream, int32_t line, int32_t requested,
                       int32_t *receivable)
{
    int32_t result = 0;
    uint32_t error_fn = 0, error_context = 0;
    if (!receivable) return 0;
    *receivable = 0;
    if (!stream) return 0;
    pthread_mutex_lock(&sSjLock);
    if (line == 1 && requested >= 0 && stream->available >= 0)
        *receivable = sj_min(requested, stream->available);
    else if (line != 0) {
        error_fn = stream->error_fn;
        error_context = stream->error_context;
    }
    result = *receivable == requested;
    pthread_mutex_unlock(&sSjLock);
    sj_error(error_fn, error_context);
    return result;
}

/* SJRBF has two lines: free space (0) and committed data (1). The extra
 * allocation past the ring's logical end makes a crossing chunk contiguous.
 * PutChunk(1) mirrors those bytes into both sides of the wrap boundary.
 */
static int sj_ring_valid(const SjRing32 *ring)
{
    return ring && ring->buffer && ring->size > 0 && ring->extra >= 0 &&
           ring->extra < ring->size &&
           ring->size <= INT32_MAX - ring->extra &&
           ring->free_cursor >= 0 && ring->free_cursor < ring->size &&
           ring->data_cursor >= 0 && ring->data_cursor < ring->size &&
           ring->free_available >= 0 && ring->free_available <= ring->size &&
           ring->data_available >= 0 && ring->data_available <= ring->size;
}

static int32_t sj_ring_contiguous(const SjRing32 *ring, int32_t line)
{
    int32_t available = line == 0 ? ring->free_available : ring->data_available;
    int32_t cursor = line == 0 ? ring->free_cursor : ring->data_cursor;
    return sj_min(available, ring->size - cursor + ring->extra);
}

void func_00283278(SjRing32 *ring)
{
    if (!ring) return;
    pthread_mutex_lock(&sSjLock);
    memset(ring, 0, sizeof(*ring));
    pthread_mutex_unlock(&sSjLock);
}

void *func_00283330(SjRing32 *ring)
{
    return ring ? (void *)(uintptr_t)ring->uuid : NULL;
}

void func_00283338(SjRing32 *ring, SjErrorFn callback, void *context)
{
    if (!ring || (uintptr_t)callback > UINT32_MAX ||
        (uintptr_t)context > UINT32_MAX) return;
    pthread_mutex_lock(&sSjLock);
    ring->error_fn = (uint32_t)(uintptr_t)callback;
    ring->error_context = (uint32_t)(uintptr_t)context;
    pthread_mutex_unlock(&sSjLock);
}

void func_00283348(SjRing32 *ring)
{
    if (!ring) return;
    pthread_mutex_lock(&sSjLock);
    ring->data_available = 0;
    ring->free_available = ring->size;
    ring->free_cursor = 0;
    ring->data_cursor = 0;
    ring->free_get_total = 0;
    ring->free_put_total = 0;
    ring->data_get_total = 0;
    ring->data_put_total = 0;
    pthread_mutex_unlock(&sSjLock);
}

int32_t func_002833F8(SjRing32 *ring, int32_t line)
{
    int32_t result = 0;
    uint32_t error_fn = 0, error_context = 0;
    if (!ring) return 0;
    pthread_mutex_lock(&sSjLock);
    if (line == 0) result = ring->free_available;
    else if (line == 1) result = ring->data_available;
    else {
        error_fn = ring->error_fn;
        error_context = ring->error_context;
    }
    pthread_mutex_unlock(&sSjLock);
    sj_error(error_fn, error_context);
    return result;
}

void func_00283448(SjRing32 *ring, int32_t line, int32_t requested,
                   SjChunk32 *chunk)
{
    uint32_t error_fn = 0, error_context = 0;
    sj_empty(chunk);
    if (!ring || !chunk) return;
    pthread_mutex_lock(&sSjLock);
    if ((line == 0 || line == 1) && requested >= 0 && sj_ring_valid(ring)) {
        int32_t *cursor = line == 0 ? &ring->free_cursor : &ring->data_cursor;
        int32_t *available = line == 0 ? &ring->free_available : &ring->data_available;
        int32_t *total = line == 0 ? &ring->free_get_total : &ring->data_get_total;
        int32_t len = sj_min(sj_ring_contiguous(ring, line), requested);
        if (sj_address(ring->buffer, *cursor, &chunk->data)) {
            chunk->len = len;
            *cursor = (*cursor + len) % ring->size;
            *available -= len;
            *total = (int32_t)((uint32_t)*total + (uint32_t)len);
        } else {
            sj_empty(chunk);
            error_fn = ring->error_fn;
            error_context = ring->error_context;
        }
    } else {
        error_fn = ring->error_fn;
        error_context = ring->error_context;
    }
    pthread_mutex_unlock(&sSjLock);
    sj_error(error_fn, error_context);
}

void func_00283648(SjRing32 *ring, int32_t line, SjChunk32 *chunk)
{
    uint32_t error_fn = 0, error_context = 0;
    if (!ring || !chunk || chunk->len <= 0 || !chunk->data) return;
    pthread_mutex_lock(&sSjLock);
    if ((line == 0 || line == 1) && sj_ring_valid(ring)) {
        int64_t offset = (int64_t)chunk->data - ring->buffer;
        int64_t end = offset + chunk->len;
        int32_t *available = line == 0 ? &ring->free_available : &ring->data_available;
        int32_t *total = line == 0 ? &ring->free_put_total : &ring->data_put_total;
        if (offset < 0 || end > (int64_t)ring->size + ring->extra ||
            end < offset || chunk->len > ring->size + ring->extra ||
            *available > ring->size - chunk->len) {
            error_fn = ring->error_fn;
            error_context = ring->error_context;
        } else {
            if (line == 1) {
                uint8_t *const buffer = (uint8_t *)(uintptr_t)ring->buffer;
                if (offset < ring->extra) {
                    int32_t n = sj_min(chunk->len, ring->extra - (int32_t)offset);
                    memmove(buffer + ring->size + offset, buffer + offset, (size_t)n);
                }
                if (end > ring->size) {
                    int32_t n = sj_min(chunk->len, (int32_t)(end - ring->size));
                    memmove(buffer, buffer + end - n, (size_t)n);
                }
            }
            *available += chunk->len;
            *total = (int32_t)((uint32_t)*total + (uint32_t)chunk->len);
        }
    } else if (line != 0 && line != 1) {
        sj_empty(chunk);
        error_fn = ring->error_fn;
        error_context = ring->error_context;
    } else {
        error_fn = ring->error_fn;
        error_context = ring->error_context;
    }
    pthread_mutex_unlock(&sSjLock);
    sj_error(error_fn, error_context);
}

void func_00283818(SjRing32 *ring, int32_t line, SjChunk32 *chunk)
{
    uint32_t error_fn = 0, error_context = 0;
    if (!ring || !chunk || chunk->len <= 0 || !chunk->data) return;
    pthread_mutex_lock(&sSjLock);
    if ((line == 0 || line == 1) && sj_ring_valid(ring) &&
        chunk->len <= ring->size + ring->extra) {
        int32_t *cursor = line == 0 ? &ring->free_cursor : &ring->data_cursor;
        int32_t *available = line == 0 ? &ring->free_available : &ring->data_available;
        int32_t *total = line == 0 ? &ring->free_get_total : &ring->data_get_total;
        int64_t offset = (int64_t)chunk->data - ring->buffer;
        int32_t expected = (int32_t)(((int64_t)*cursor + ring->size -
                            (chunk->len % ring->size)) % ring->size);
        if (offset >= 0 && offset < (int64_t)ring->size + ring->extra &&
            (offset % ring->size) == expected &&
            *available <= ring->size - chunk->len) {
            *cursor = expected;
            *available += chunk->len;
        } else {
            error_fn = ring->error_fn;
            error_context = ring->error_context;
        }
        /* The PS2 function changes this accounting even on a bad address. */
        *total = (int32_t)((uint32_t)*total - (uint32_t)chunk->len);
    } else if (line != 0 && line != 1) {
        sj_empty(chunk);
        error_fn = ring->error_fn;
        error_context = ring->error_context;
    } else {
        error_fn = ring->error_fn;
        error_context = ring->error_context;
    }
    pthread_mutex_unlock(&sSjLock);
    sj_error(error_fn, error_context);
}

int32_t func_00283A48(SjRing32 *ring, int32_t line, int32_t requested,
                       int32_t *receivable)
{
    uint32_t error_fn = 0, error_context = 0;
    int32_t result;
    if (!receivable) return 0;
    *receivable = 0;
    if (!ring) return 0;
    pthread_mutex_lock(&sSjLock);
    if ((line == 0 || line == 1) && requested >= 0 && sj_ring_valid(ring))
        *receivable = sj_min(requested, sj_ring_contiguous(ring, line));
    else {
        error_fn = ring->error_fn;
        error_context = ring->error_context;
    }
    result = *receivable == requested;
    pthread_mutex_unlock(&sSjLock);
    sj_error(error_fn, error_context);
    return result;
}

/* SJUNI stores four FIFO lines in caller-owned 16-byte nodes. Mode 1 joins
 * adjacent chunks and permits a shorter GetChunk; mode 0 preserves chunk
 * boundaries. The original executable uses the same low-address node pool.
 */
static int sj_uni_work_valid(const SjUni32 *queue)
{
    return queue && queue->work && queue->node_count > 0 &&
           queue->node_count <= (INT32_MAX / (int32_t)sizeof(SjNode32)) &&
           (uint64_t)queue->work +
               (uint64_t)queue->node_count * sizeof(SjNode32) <= UINT32_MAX;
}

static SjNode32 *sj_uni_node(const SjUni32 *queue, uint32_t address)
{
    uint64_t delta;
    if (!address || !sj_uni_work_valid(queue) || address < queue->work)
        return NULL;
    delta = (uint64_t)address - queue->work;
    if (delta >= (uint64_t)queue->node_count * sizeof(SjNode32) ||
        delta % sizeof(SjNode32)) return NULL;
    return (SjNode32 *)(uintptr_t)address;
}

static SjNode32 *sj_uni_take_free(SjUni32 *queue)
{
    SjNode32 *node = sj_uni_node(queue, queue->free_head);
    if (node) queue->free_head = node->next;
    return node;
}

static void sj_uni_release(SjUni32 *queue, uint32_t address, SjNode32 *node)
{
    node->next = queue->free_head;
    node->chunk.data = 0;
    node->chunk.len = 0;
    queue->free_head = address;
}

void func_00283E98(SjUni32 *queue)
{
    if (!queue) return;
    pthread_mutex_lock(&sSjLock);
    memset(queue, 0, sizeof(*queue));
    pthread_mutex_unlock(&sSjLock);
}

void *func_00283F50(SjUni32 *queue)
{
    return queue ? (void *)(uintptr_t)queue->uuid : NULL;
}

void func_00283FE0(SjUni32 *queue, SjErrorFn callback, void *context)
{
    if (!queue || (uintptr_t)callback > UINT32_MAX ||
        (uintptr_t)context > UINT32_MAX) return;
    pthread_mutex_lock(&sSjLock);
    queue->error_fn = (uint32_t)(uintptr_t)callback;
    queue->error_context = (uint32_t)(uintptr_t)context;
    pthread_mutex_unlock(&sSjLock);
}

void func_00284090(SjUni32 *queue)
{
    uint32_t error_fn = 0, error_context = 0;
    if (!queue) return;
    pthread_mutex_lock(&sSjLock);
    if (sj_uni_work_valid(queue)) {
        SjNode32 *nodes = (SjNode32 *)(uintptr_t)queue->work;
        for (int32_t i = 0; i < queue->node_count; ++i) {
            nodes[i].next = i + 1 < queue->node_count ?
                queue->work + (uint32_t)(i + 1) * sizeof(SjNode32) : 0;
            nodes[i].chunk.data = 0;
            nodes[i].chunk.len = 0;
        }
        queue->free_head = queue->work;
        memset(queue->line, 0, sizeof(queue->line));
    } else {
        error_fn = queue->error_fn;
        error_context = queue->error_context;
    }
    pthread_mutex_unlock(&sSjLock);
    sj_error(error_fn, error_context);
}

int32_t func_00284198(SjUni32 *queue, int32_t line)
{
    int32_t result = 0;
    uint32_t error_fn = 0, error_context = 0;
    if (!queue) return 0;
    pthread_mutex_lock(&sSjLock);
    if ((uint32_t)line < SJ_UNI_LINES && sj_uni_work_valid(queue)) {
        uint32_t address = queue->line[line];
        for (int32_t i = 0; address && i < queue->node_count; ++i) {
            SjNode32 *node = sj_uni_node(queue, address);
            if (!node || node->chunk.len < 0 ||
                result > INT32_MAX - node->chunk.len) {
                error_fn = queue->error_fn;
                error_context = queue->error_context;
                result = 0;
                break;
            }
            result += node->chunk.len;
            address = node->next;
        }
        if (address && !error_fn) {
            error_fn = queue->error_fn;
            error_context = queue->error_context;
            result = 0;
        }
    } else {
        error_fn = queue->error_fn;
        error_context = queue->error_context;
    }
    pthread_mutex_unlock(&sSjLock);
    sj_error(error_fn, error_context);
    return result;
}

void func_00284298(SjUni32 *queue, int32_t line, int32_t requested,
                   SjChunk32 *chunk)
{
    uint32_t error_fn = 0, error_context = 0;
    sj_empty(chunk);
    if (!queue || !chunk) return;
    pthread_mutex_lock(&sSjLock);
    if ((uint32_t)line < SJ_UNI_LINES && requested >= 0 &&
        sj_uni_work_valid(queue)) {
        uint32_t address = queue->line[line];
        SjNode32 *node = sj_uni_node(queue, address);
        if (node && node->chunk.len >= 0) {
            if (requested >= node->chunk.len) {
                *chunk = node->chunk;
                queue->line[line] = node->next;
                sj_uni_release(queue, address, node);
            } else if (queue->mode == 1 &&
                       (uint64_t)node->chunk.data + requested <= UINT32_MAX) {
                chunk->data = node->chunk.data;
                chunk->len = requested;
                node->chunk.data += (uint32_t)requested;
                node->chunk.len -= requested;
            }
        } else if (address) {
            error_fn = queue->error_fn;
            error_context = queue->error_context;
        }
    } else {
        error_fn = queue->error_fn;
        error_context = queue->error_context;
    }
    pthread_mutex_unlock(&sSjLock);
    sj_error(error_fn, error_context);
}

void func_00284448(SjUni32 *queue, int32_t line, SjChunk32 *chunk)
{
    uint32_t error_fn = 0, error_context = 0;
    if (!queue || !chunk) return;
    pthread_mutex_lock(&sSjLock);
    if ((uint32_t)line >= SJ_UNI_LINES || !sj_uni_work_valid(queue)) {
        error_fn = queue->error_fn;
        error_context = queue->error_context;
    } else if (chunk->len > 0 && chunk->data) {
        uint32_t *link = &queue->line[line];
        SjNode32 *tail = NULL;
        int32_t traversed = 0;
        while (*link && traversed++ < queue->node_count) {
            tail = sj_uni_node(queue, *link);
            if (!tail) break;
            link = &tail->next;
        }
        if (*link || traversed > queue->node_count) {
            error_fn = queue->error_fn;
            error_context = queue->error_context;
        } else if (queue->mode == 1 && tail &&
                   (uint64_t)tail->chunk.data + tail->chunk.len == chunk->data &&
                   tail->chunk.len <= INT32_MAX - chunk->len) {
            tail->chunk.len += chunk->len;
        } else {
            SjNode32 *node = sj_uni_take_free(queue);
            if (!node) {
                error_fn = queue->error_fn;
                error_context = queue->error_context;
            } else {
                uint32_t address = (uint32_t)(uintptr_t)node;
                node->chunk = *chunk;
                node->next = 0;
                *link = address;
            }
        }
    }
    pthread_mutex_unlock(&sSjLock);
    sj_error(error_fn, error_context);
}

void func_002845C0(SjUni32 *queue, int32_t line, SjChunk32 *chunk)
{
    uint32_t error_fn = 0, error_context = 0;
    if (!queue || !chunk) return;
    pthread_mutex_lock(&sSjLock);
    if ((uint32_t)line >= SJ_UNI_LINES || !sj_uni_work_valid(queue)) {
        error_fn = queue->error_fn;
        error_context = queue->error_context;
    } else if (chunk->len > 0 && chunk->data) {
        SjNode32 *head = sj_uni_node(queue, queue->line[line]);
        if (queue->line[line] && !head) {
            error_fn = queue->error_fn;
            error_context = queue->error_context;
        } else if (queue->mode == 1 && head &&
                   (uint64_t)chunk->data + chunk->len == head->chunk.data &&
                   head->chunk.len <= INT32_MAX - chunk->len) {
            head->chunk.data = chunk->data;
            head->chunk.len += chunk->len;
        } else {
            SjNode32 *node = sj_uni_take_free(queue);
            if (!node) {
                error_fn = queue->error_fn;
                error_context = queue->error_context;
            } else {
                uint32_t address = (uint32_t)(uintptr_t)node;
                node->chunk = *chunk;
                node->next = queue->line[line];
                queue->line[line] = address;
            }
        }
    }
    pthread_mutex_unlock(&sSjLock);
    sj_error(error_fn, error_context);
}

int32_t func_00284730(SjUni32 *queue, int32_t line, int32_t requested,
                       int32_t *receivable)
{
    uint32_t error_fn = 0, error_context = 0;
    int32_t result = 0;
    if (!receivable) return 0;
    *receivable = 0;
    if (!queue) return 0;
    pthread_mutex_lock(&sSjLock);
    if ((uint32_t)line < SJ_UNI_LINES && requested >= 0 &&
        sj_uni_work_valid(queue)) {
        SjNode32 *head = sj_uni_node(queue, queue->line[line]);
        if (head && head->chunk.len >= 0) {
            *receivable = head->chunk.len;
            result = queue->mode == 1 ? head->chunk.len >= requested :
                      head->chunk.len == requested;
        } else if (queue->line[line]) {
            error_fn = queue->error_fn;
            error_context = queue->error_context;
        }
    } else {
        error_fn = queue->error_fn;
        error_context = queue->error_context;
    }
    pthread_mutex_unlock(&sSjLock);
    sj_error(error_fn, error_context);
    return result;
}

/* Portable forms of the libkernl copy/search routines retained by the PS2
 * patch tables. Their original MIPS bodies are at 0x2BA2D0, 0x2BA308,
 * 0x2BA518, 0x2BA688, 0x2BA938 and 0x2BC748 in SLUS_219.78.
 *
 * The native title never installs PS2 exception or syscall vectors, but the
 * data tables still reference these routines. Keep their observable memory
 * operations instead of linking fatal missing-symbol traps into the tables.
 */
#include <stdint.h>

static int32_t copy_words(void *destination, const void *source, uint32_t byte_count)
{
    uint32_t *out = (uint32_t *)destination;
    const uint32_t *in = (const uint32_t *)source;
    uint32_t words = byte_count >> 2;
    for (uint32_t i = 0; i < words; ++i) {
        out[i] = in[i];
    }
    return 0;
}

int32_t func_002BA2D0(void *destination, const void *source, uint32_t byte_count)
{
    return copy_words(destination, source, byte_count);
}

/* Search the half-open word range [begin, end) for value. The source returns
 * a pointer to the first matching word and zero when none exists. */
uint32_t *func_002BA308(uint32_t *begin, const uint32_t *end, uint32_t value)
{
    while ((uintptr_t)begin < (uintptr_t)end) {
        if (*begin == value) {
            return begin;
        }
        ++begin;
    }
    return 0;
}

int32_t func_002BA518(void *destination, const void *source, uint32_t byte_count)
{
    return copy_words(destination, source, byte_count);
}

int32_t func_002BA688(void *destination, const void *source, uint32_t byte_count)
{
    uint8_t *out = (uint8_t *)destination;
    const uint8_t *in = (const uint8_t *)source;
    for (uint32_t i = 0; i < byte_count; ++i) {
        out[i] = in[i];
    }
    return 0;
}

int32_t func_002BA938(void *destination, const void *source, uint32_t byte_count)
{
    return copy_words(destination, source, byte_count);
}

int32_t func_002BC748(void *destination, const void *source, uint32_t byte_count)
{
    return copy_words(destination, source, byte_count);
}

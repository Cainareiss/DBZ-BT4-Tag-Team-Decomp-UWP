/*
 * Sony kernel, SIF and CD/DVD calls of the game on PC. There is no second processor, no modules to load and no
 * drive: these report success. (Files are served by plat_file.c.)
 */
#include <stdint.h>
#ifdef BT4_PS5_BUILD
#include <wchar.h>

/* Wide-string routines absent from the native Prospero libc link set. */
size_t wcsnlen(const wchar_t *s, size_t maxlen) {
    size_t len = 0;
    while (len < maxlen && s[len] != L'\0') {
        ++len;
    }
    return len;
}

size_t wcslcpy(wchar_t *dst, const wchar_t *src, size_t dstsize) {
    size_t srclen = 0;
    size_t copied = 0;
    while (src[srclen] != L'\0') {
        ++srclen;
    }
    if (dstsize != 0) {
        while (copied + 1 < dstsize && src[copied] != L'\0') {
            dst[copied] = src[copied];
            ++copied;
        }
        dst[copied] = L'\0';
    }
    return srclen;
}

size_t wcslcat(wchar_t *dst, const wchar_t *src, size_t dstsize) {
    size_t dstlen = 0;
    size_t srclen = 0;
    size_t copied = 0;
    while (dstlen < dstsize && dst[dstlen] != L'\0') {
        ++dstlen;
    }
    while (src[srclen] != L'\0') {
        ++srclen;
    }
    if (dstlen == dstsize) {
        return dstsize + srclen;
    }
    while (copied < srclen && dstlen + copied + 1 < dstsize) {
        dst[dstlen + copied] = src[copied];
        ++copied;
    }
    dst[dstlen + copied] = L'\0';
    return dstlen + srclen;
}
#endif

int GetThreadId(void) { return 1; }
int ChangeThreadPriority(int tid, int prio) { (void)tid; (void)prio; return 0; }
void FlushCache(int mode) { (void)mode; }

void sceSifInitRpc(uint32_t mode) { (void)mode; }
int sceSifRebootIop(char *img) { (void)img; return 1; }
int sceSifSyncIop(void) { return 1; }
int sceSifLoadModule(char *name, int argLen, char *args) { (void)name; (void)argLen; (void)args; return 0; }
int sceFsReset(void) { return 0; }

int sceCdInit(int mode) { (void)mode; return 1; }
int sceCdMmode(int media) { (void)media; return 1; }

/* func_002BB390: the library call whose result seeds libc rand at start-up (Rand_Init; a clock or time value on
   the PS2, not identified). Fixed here so that a run is repeatable; BT3_SEED overrides it. */
#include <stdlib.h>
long func_002BB390(void) {
    const char *s = getenv("BT3_SEED");
    return s != NULL ? strtol(s, NULL, 0) : 0x12345678;
}

/*
 * The game's C library random generator, as in the PS2 executable (rand 0x2A9C78, srand 0x2A9C60: newlib's
 * 64-bit generator). Part of the simulation state. include/port_libm.h renames the game's rand / srand to these.
 */
unsigned long long gPortRandNext = 1;
void Port_Srand(unsigned seed) { gPortRandNext = seed; }
int Port_Rand(void) {
    gPortRandNext = gPortRandNext * 6364136223846793005ull + 1;
    return (int)((gPortRandNext >> 32) & 0x7FFFFFFF);
}

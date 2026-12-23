/* Small POSIX/FreeBSD interfaces missing from the public PS5 title runtime.
 * Keep these implementations independent of SDL's internal build options.
 */
#include "native.h"

#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <unistd.h>
#include <wchar.h>

/* The SDK has the FreeBSD syscall numbers, but does not export these libc
 * wrappers.  On x86-64 FreeBSD, a failed syscall sets carry and puts errno
 * in rax; returning that positive value would mislead SDL's privilege check.
 */
static int ps5_getresid(long number, void *real, void *effective, void *saved)
{
    long result;
    unsigned char failed;

    __asm__ volatile("syscall\n\tsetc %1"
                     : "=a"(result), "=q"(failed)
                     : "0"(number), "D"(real), "S"(effective), "d"(saved)
                     : "rcx", "r11", "memory");
    if (failed) {
        errno = (int)result;
        return -1;
    }
    return (int)result;
}

int getresuid(uid_t *real, uid_t *effective, uid_t *saved)
{
    return ps5_getresid(SYS_getresuid, real, effective, saved);
}

int getresgid(gid_t *real, gid_t *effective, gid_t *saved)
{
    return ps5_getresid(SYS_getresgid, real, effective, saved);
}

/* The SDK's bundled tmpfile source uses /user/temp and an invalid fdopen
 * mode.  Use the same writable data directory selected for the title.
 */
FILE *tmpfile(void)
{
    char path[192];
    const int length = snprintf(path, sizeof(path), "%sbt4-tmp-XXXXXX",
                                Bt4PS5_DataPath());
    if (length < 0 || (size_t)length >= sizeof(path)) {
        errno = ENAMETOOLONG;
        return NULL;
    }

    const int fd = mkstemp(path);
    if (fd < 0) {
        return NULL;
    }
    if (unlink(path) != 0) {
        const int saved_errno = errno;
        close(fd);
        (void)unlink(path);
        errno = saved_errno;
        return NULL;
    }

    FILE *stream = fdopen(fd, "w+b");
    if (!stream) {
        const int saved_errno = errno;
        close(fd);
        errno = saved_errno;
    }
    return stream;
}

size_t wcsnlen(const wchar_t *string, size_t maximum)
{
    size_t length = 0;
    while (length < maximum && string[length] != L'\0') {
        ++length;
    }
    return length;
}

size_t wcslcpy(wchar_t *destination, const wchar_t *source, size_t size)
{
    const size_t source_length = wcslen(source);
    if (size != 0) {
        const size_t copied = source_length < size - 1 ? source_length : size - 1;
        for (size_t index = 0; index < copied; ++index) {
            destination[index] = source[index];
        }
        destination[copied] = L'\0';
    }
    return source_length;
}

size_t wcslcat(wchar_t *destination, const wchar_t *source, size_t size)
{
    const size_t destination_length = wcsnlen(destination, size);
    const size_t source_length = wcslen(source);
    if (destination_length == size) {
        return size + source_length;
    }

    const size_t available = size - destination_length - 1;
    const size_t copied = source_length < available ? source_length : available;
    for (size_t index = 0; index < copied; ++index) {
        destination[destination_length + index] = source[index];
    }
    destination[destination_length + copied] = L'\0';
    return destination_length + source_length;
}

/* execv preserves the current environment and has the same success/failure
 * contract as execl.  The target executable must still be runnable by PS5.
 */
int execl(const char *path, const char *arg, ...)
{
    va_list arguments;
    size_t count = 1;
    const char *current = arg;

    va_start(arguments, arg);
    while (current != NULL) {
        if (count == SIZE_MAX / sizeof(char *)) {
            va_end(arguments);
            errno = E2BIG;
            return -1;
        }
        ++count;
        current = va_arg(arguments, char *);
    }
    va_end(arguments);

    char **argv = malloc(count * sizeof(*argv));
    if (!argv) {
        return -1;
    }

    size_t index = 0;
    current = arg;
    va_start(arguments, arg);
    while (current != NULL) {
        argv[index++] = (char *)current;
        current = va_arg(arguments, char *);
    }
    va_end(arguments);
    argv[index] = NULL;

    const int result = execv(path, argv);
    const int saved_errno = errno;
    free(argv);
    errno = saved_errno;
    return result;
}

/* Native Prospero startup and writable data-path selection for BT4decomp. */
#include "native.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <ps5platform/klog.h>

static char sDataPath[128];

static const char *const sDataCandidates[] = {
    "/download0/BT4decomp",
    "/data/BT4decomp",
    "/data/homebrew/PPSA99854",
    "/tmp/BT4decomp", /* Last resort: saves and shader cache are volatile. */
};

enum { STARTUP_FIXED_COUNT = 6, STARTUP_EXTRA_LIMIT = 32 };

typedef struct StartupLog {
    char path[160];
    unsigned written;
    bool started;
} StartupLog;

/* The sidecar is beside PPSA99854.exfat, never inside the read-only image. */
static StartupLog sSidecarLog = { "/data/homebrew/PPSA99854-startup.log", 0, false };
static StartupLog sDataLog;
static char sDataCheckpoint[192];
static const char *const sFixedCheckpoints[] = {
    NULL,
    "[BT4decomp] 001 before static constructors\n",
    "[BT4decomp] 002 process setup entered\n",
    "[BT4decomp] 003 stderr klog capture attempted\n",
    sDataCheckpoint,
    "[BT4decomp] 005 crash report path registered\n",
    "[BT4decomp] 006 process setup complete\n",
};
static char sExtraCheckpoints[STARTUP_EXTRA_LIMIT][160];
static bool sFixedSeen[STARTUP_FIXED_COUNT + 1];
static unsigned sLastCheckpoint;
static unsigned sExtraCount;
static bool sNoDataPath;
static bool sLimitReported;

static bool writable_directory(const char *path)
{
    if (mkdir(path, 0777) != 0 && errno != EEXIST) {
        return false;
    }
    char probe[160];
    const int n = snprintf(probe, sizeof(probe), "%s/.bt4-write-check", path);
    if (n <= 0 || (size_t)n >= sizeof(probe)) {
        return false;
    }
    const int fd = open(probe, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) {
        return false;
    }
    const bool ok = write(fd, "ok", 2) == 2;
    close(fd);
    unlink(probe);
    return ok;
}

static const char *startup_line(unsigned number)
{
    if (number <= STARTUP_FIXED_COUNT) {
        return sFixedSeen[number] ? sFixedCheckpoints[number] : NULL;
    }
    return sExtraCheckpoints[number - STARTUP_FIXED_COUNT - 1];
}

static void startup_flush(StartupLog *log)
{
    if (!log->path[0] || log->written >= sLastCheckpoint) {
        return;
    }
    const int flags = O_WRONLY | O_CREAT | (log->started ? O_APPEND : O_TRUNC);
    const int fd = open(log->path, flags, 0666);
    if (fd < 0) {
        return;
    }
    for (unsigned number = log->written + 1; number <= sLastCheckpoint; ++number) {
        const char *line = startup_line(number);
        if (line) {
            const size_t length = strlen(line);
            if (write(fd, line, length) != (ssize_t)length) {
                (void)close(fd);
                log->written = 0; /* Truncate and replay on the next checkpoint. */
                log->started = false;
                return;
            }
        }
        log->written = number;
    }
    (void)fsync(fd);
    (void)close(fd);
    log->started = true;
}

static void startup_data_log_path(const char *directory, const char *separator)
{
    char path[sizeof(sDataLog.path)];
    const int n = snprintf(path, sizeof(path), "%s%sbt4_startup.log", directory, separator);
    if (n <= 0 || (size_t)n >= sizeof(path) || strcmp(path, sDataLog.path) == 0) {
        return;
    }
    memcpy(sDataLog.path, path, (size_t)n + 1);
    sDataLog.written = 0;
    sDataLog.started = false;
}

static void startup_early_fallback(void)
{
    if (sDataLog.path[0]) {
        return;
    }
    (void)mkdir(sDataCandidates[0], 0777);
    startup_data_log_path(sDataCandidates[0], "/");
    startup_flush(&sDataLog);
    if (!sDataLog.started) {
        (void)mkdir(sDataCandidates[3], 0777);
        startup_data_log_path(sDataCandidates[3], "/");
    }
}

static void startup_fixed_checkpoint(unsigned number)
{
    if (number == 0 || number > STARTUP_FIXED_COUNT || sFixedSeen[number]) {
        return;
    }
    sFixedSeen[number] = true;
    if (number > sLastCheckpoint) {
        sLastCheckpoint = number;
    }
    (void)sceKernelDebugOutText(0, sFixedCheckpoints[number]);
    startup_flush(&sSidecarLog);
    if (!sSidecarLog.started && !sDataLog.path[0]) {
        startup_early_fallback();
    }
    startup_flush(&sDataLog);
    if (number == STARTUP_FIXED_COUNT && !sSidecarLog.started) {
        (void)sceKernelDebugOutText(0, sDataLog.started
            ? "[BT4decomp] sidecar log unavailable; startup log is in the data directory\n"
            : "[BT4decomp] no writable startup log file; klog only\n");
    }
}

static void startup_before_constructors(void)
{
    startup_fixed_checkpoint(1);
}

/* app_crt._init runs this after _start and _init_env, before .init_array. */
__attribute__((used, section(".preinit_array")))
static void (*const sBeforeConstructors)(void) = startup_before_constructors;

/* Called from the memory constructor after Bt4PS5_ProcessSetup returns. */
void Bt4PS5_Checkpoint(const char *stage)
{
    if (!sFixedSeen[STARTUP_FIXED_COUNT]) {
        (void)sceKernelDebugOutText(0, "[BT4decomp] checkpoint requested before process setup completed\n");
        return;
    }
    if (sExtraCount == STARTUP_EXTRA_LIMIT) {
        if (!sLimitReported) {
            (void)sceKernelDebugOutText(0, "[BT4decomp] checkpoint limit reached (32 stages)\n");
            sLimitReported = true;
        }
        return;
    }
    const unsigned number = STARTUP_FIXED_COUNT + sExtraCount + 1;
    char *line = sExtraCheckpoints[sExtraCount];
    const int prefix = snprintf(line, sizeof(sExtraCheckpoints[0]), "[BT4decomp] %03u ", number);
    if (prefix <= 0 || (size_t)prefix >= sizeof(sExtraCheckpoints[0]) - 2) {
        return;
    }
    ++sExtraCount;
    size_t length = (size_t)prefix;
    const char *source = stage ? stage : "unknown stage";
    while (*source && length < sizeof(sExtraCheckpoints[0]) - 2) {
        const char c = *source++;
        line[length++] = (c == '\n' || c == '\r') ? ' ' : c;
    }
    line[length++] = '\n';
    line[length] = '\0';
    sLastCheckpoint = number;
    (void)sceKernelDebugOutText(0, line);
    startup_flush(&sSidecarLog);
    startup_flush(&sDataLog);
}

const char *Bt4PS5_DataPath(void)
{
    if (!sDataPath[0]) {
        for (size_t i = 0; i < SDL_arraysize(sDataCandidates); ++i) {
            if (writable_directory(sDataCandidates[i])) {
                SDL_snprintf(sDataPath, sizeof(sDataPath), "%s/", sDataCandidates[i]);
                break;
            }
        }
    }
    if (!sDataPath[0]) {
        sNoDataPath = true;
        (void)sceKernelDebugOutText(0, "[BT4decomp] FATAL: no writable data directory, including /tmp/BT4decomp\n");
        fprintf(stderr, "native PS5 startup: no writable data directory\n");
        Bt4PS5_Exit(3);
    }
    return sDataPath;
}

void Bt4PS5_MissingSymbol(const char *name)
{
    char line[160];
    (void)snprintf(line, sizeof(line), "[BT4decomp] FATAL: missing implementation: %.80s\n", name ? name : "unknown");
    (void)sceKernelDebugOutText(0, line);
    fprintf(stderr, "BT4 native: missing implementation: %s\n", name ? name : "unknown");
    Bt4PS5_Exit(3);
}

void Bt4PS5_Exit(int status)
{
    char line[128];
    (void)snprintf(line, sizeof(line), "[BT4decomp] EXIT status=%d after checkpoint %03u\n", status, sLastCheckpoint);
    (void)sceKernelDebugOutText(0, line);
    if (sFixedSeen[STARTUP_FIXED_COUNT]) {
        char stage[64];
        (void)snprintf(stage, sizeof(stage), "exit status=%d", status);
        Bt4PS5_Checkpoint(stage);
    }
    fprintf(stderr, "game requested exit (status %d); returning control to the shell\n", status);
    fflush(NULL);
    if (sNoDataPath || (status != 0 && !sSidecarLog.started && !sDataLog.started)) {
        (void)sceKernelDebugOutText(0, "[BT4decomp] fatal error; returning to shell in 5 seconds\n");
        (void)sceKernelUsleep(5000000);
    }
    (void)sceSystemServiceLoadExec("exit", NULL);
    for (;;) {
        (void)sceKernelUsleep(100000);
    }
}

void __wrap_exit(int status)
{
    Bt4PS5_Exit(status);
}

void Bt4PS5_ProcessSetup(void)
{
    extern void Port_CrashSetPath(const char *directory);

    startup_fixed_checkpoint(2);
    (void)ps5_klog_capture_stderr("[BT4decomp] ");
    startup_fixed_checkpoint(3);
    (void)sceSystemServiceHideSplashScreen();
    (void)setenv("BT3_DATA", "/app0/gamedata", 0);
    const char *const data_path = Bt4PS5_DataPath();
    startup_data_log_path(data_path, "");
    (void)snprintf(sDataCheckpoint, sizeof(sDataCheckpoint),
                   "[BT4decomp] 004 data=%s%s\n", data_path,
                   strcmp(data_path, "/tmp/BT4decomp/") == 0 ? " (volatile saves and cache)" : "");
    startup_fixed_checkpoint(4);
    Port_CrashSetPath(data_path);
    startup_fixed_checkpoint(5);
    char settings[192];
    SDL_snprintf(settings, sizeof(settings), "%sbt3_settings.txt", data_path);
    (void)setenv("BT3_SETTINGS", settings, 0);
    (void)setenv("SDL_VIDEODRIVER", "ps5", 1);
    (void)setenv("SDL_AUDIODRIVER", "ps5", 1);

    char cache_root[160], cache[192];
    SDL_snprintf(cache_root, sizeof(cache_root), "%scache", data_path);
    (void)mkdir(cache_root, 0777);
    SDL_snprintf(cache, sizeof(cache), "%s/radv", cache_root);
    (void)mkdir(cache, 0777);
    (void)setenv("MESA_SHADER_CACHE_DIR", cache, 1);
    fprintf(stderr, "native PS5 startup; data=%s\n", data_path);
    startup_fixed_checkpoint(6);
}

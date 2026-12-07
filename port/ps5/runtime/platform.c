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

const char *Bt4PS5_DataPath(void)
{
    if (!sDataPath[0]) {
        static const char *const candidates[] = {
            "/data/BT4decomp",
            "/data/homebrew/PPSA99854",
            "/download0/BT4decomp",
        };
        for (size_t i = 0; i < SDL_arraysize(candidates); ++i) {
            if (writable_directory(candidates[i])) {
                SDL_snprintf(sDataPath, sizeof(sDataPath), "%s/", candidates[i]);
                break;
            }
        }
    }
    return sDataPath[0] ? sDataPath : "/app0/";
}

void Bt4PS5_MissingSymbol(const char *name)
{
    fprintf(stderr, "BT4 native: missing implementation: %s\n", name ? name : "unknown");
    Bt4PS5_Exit(3);
}

void Bt4PS5_Exit(int status)
{
    fprintf(stderr, "game requested exit (status %d); returning control to the shell\n", status);
    fflush(NULL);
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
    (void)ps5_klog_capture_stderr("[BT4decomp] ");
    (void)sceSystemServiceHideSplashScreen();
    (void)setenv("BT3_DATA", "/app0/gamedata", 0);
    char settings[192];
    SDL_snprintf(settings, sizeof(settings), "%sbt3_settings.txt", Bt4PS5_DataPath());
    (void)setenv("BT3_SETTINGS", settings, 0);
    (void)setenv("SDL_VIDEODRIVER", "ps5", 1);
    (void)setenv("SDL_AUDIODRIVER", "ps5", 1);

    char cache_root[160], cache[192];
    SDL_snprintf(cache_root, sizeof(cache_root), "%scache", Bt4PS5_DataPath());
    (void)mkdir(cache_root, 0777);
    SDL_snprintf(cache, sizeof(cache), "%s/radv", cache_root);
    (void)mkdir(cache, 0777);
    (void)setenv("MESA_SHADER_CACHE_DIR", cache, 1);
    fprintf(stderr, "native PS5 startup; data=%s\n", Bt4PS5_DataPath());
}

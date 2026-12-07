// Derived from the Star Fox Enhanced PS5 SDL backend, commit
// a7619a5d1f81b2f413e1499faa5e3e775e669a1d. SDL zlib license; modified for
// BT4decomp and marked as an altered source version.
// Console paths are independent of the launcher working directory; the
// current directory still comes from SDL's POSIX filesystem operations.
#include "SDL_internal.h"
#include "filesystem/SDL_sysfilesystem.h"
#include "native.h"
#include <errno.h>
#include <sys/stat.h>

char *SDL_SYS_GetBasePath(void) { return SDL_strdup("/app0/"); }
char *SDL_SYS_GetExeName(void) { return SDL_strdup("BT4decomp"); }
char *SDL_SYS_GetPrefPath(const char *org, const char *app)
{
    (void)org; (void)app;
    const char *data = Bt4PS5_DataPath();
    if (mkdir(data, 0777) != 0 && errno != EEXIST) {
        SDL_SetError("Cannot create %s: %s", data, strerror(errno));
        return NULL;
    }
    return SDL_strdup(data);
}
char *SDL_SYS_GetUserFolder(SDL_Folder folder)
{
    (void)folder;
    return SDL_strdup(Bt4PS5_DataPath());
}

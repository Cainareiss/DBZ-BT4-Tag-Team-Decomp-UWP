# Native PS5 port

This target builds the recompiled BT4 code as a native x86-64 Prospero title.
It does not invoke a Windows executable, Wine, or Prospero Win. The rendering
path is SDL3 GPU over statically linked PS5 RADV/Vulkan, presentation uses
VideoOut, controller input and rumble use `scePad`, and sound output uses
`sceAudioOut`.

## Build

Use the `dbz-ps5-native-build` Fedora Distrobox with Clang/LLVM, CMake, Ninja,
Meson, Python, and the Mesa/RADV build dependencies installed. From the repo:

```sh
BUILD_JOBS=2 port/ps5/build.sh
```

The first build fetches pinned public toolchain sources into the ignored
`port/build/ps5-deps/` cache and builds SDL3, PS5 RADV, the payload SDK runtime,
then the BT4 title. Later builds reuse these artifacts. Build outputs remain
under ignored `port/build/`.

Set `BT4_PS5_GAME_DATA=/path/to/gamedata` to stage extracted files under
`/app0/gamedata`. For this checkout, the user's English B14 Rev2 image was
verified and its 116,686 game files were extracted with the profile CRC table
into the ignored `port/build/ps5/user-gamedata/` folder. The image and extracted
game files are user-provided and must not be committed or redistributed.

The native app folder is `port/build/ps5/PPSA99854`. Its current linker uses a fixed
`ET_EXEC` base of `0x20000000` to retain the source port's 32-bit absolute
pointers, then converts that to `ET_SCE_EXEC` before SELF signing. The current
recorded local build includes the verified game data and has 119 fail-fast
stubs (95 game routines and 3 DVD services). The source now implements the
boot-time `sceCdSearchFile` lookup and three missing wide-string libc helpers,
but the title has not been rebuilt to update that count. It is experimental
and has not been validated on the target console; do not treat it as a playable
release.

## Current limits

The first native milestone prioritizes local gameplay. TLS/Supabase, WebRTC
voice, and secure TAG TEAM relay transport are deliberately compiled as
unavailable until a native network stack is implemented and tested. The
recompiler also emits diagnostic stubs for any unimplemented game/SDK symbols;
the list is saved as `port/build/ps5/unimplemented-native-symbols.txt`.

## Third-party code and licenses

The SDL PS5 backend files in `runtime/` adapt the SDL zlib-licensed PS5 backend
from [Star Fox Enhanced](https://github.com/kandowontu2/starfox-enhanced),
revision `a7619a5d1f81b2f413e1499faa5e3e775e669a1d`. Original notices are
retained in `runtime/ps5_abi.h`; changes are marked in the adapted files.
See the repository's `THIRD_PARTY_NOTICES.md` for the license implications of
the PS5 Vulkan/RADV stack.

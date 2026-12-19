# Native PS5 port

This target builds the recompiled BT4 code as a native x86-64 Prospero title.
It does not invoke a Windows executable, Wine, or Prospero Win. The rendering
path is SDL3 GPU over statically linked PS5 RADV/Vulkan, presentation uses
VideoOut, controller input and rumble use `scePad`, and sound output uses
`sceAudioOut`.

## Xbox v0.1.40.0-R4 baseline

The [release tag](https://github.com/YTReviveMe/DBZ-BT4-Tag-Team-Decomp-UWP/releases/tag/v0.1.40.0-R4)
points to source commit `85d8c625e67708b82e59cf88b34fa73478d62fd6`,
which is the common ancestor of this PS5 branch. Its gameplay source is already
the port baseline; the Xbox `bt4.msix` itself is a Windows UWP x64 package and
cannot run as a PS5 title. The native build imports only its portable data
folders through `extract-release-assets.py`.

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

The Xbox `v0.1.40.0-R4` MSIX also carries portable content folders that are not
part of the PS5 executable. Extract only those folders with
`python3 port/ps5/extract-release-assets.py bt4.msix /path/to/bt4-r4-content`,
then set `BT4_PS5_RELEASE_CONTENT=/path/to/bt4-r4-content` when building. The
native package always stages the repository's `port/tbo/` and
`port/translations/`, and merges the extracted `fonts/`, `tbo/`, and
`translations/` folders when supplied. The extractor checks the release MSIX's
SHA-256 before extracting. It supplies 118 `tbo/ui/` images; this checkout has
24, so the extracted content fills the 94 missing images and also stages
costume, audio, and bundled-mod data. The UWP executable, DLLs, and manifest
are excluded. Copying assets does not enable PS5-disabled network services or
the Lua mod runtime. Keep the extracted release assets local and out of Git.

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

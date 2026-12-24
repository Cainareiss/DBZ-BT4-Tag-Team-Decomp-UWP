# Native PS5 port

This target builds the recompiled BT4 code as a native x86-64 Prospero title.
It does not invoke a Windows executable, Wine, or Prospero Win. The rendering
path is SDL3 GPU over statically linked PS5 RADV/Vulkan, presentation uses
VideoOut, controller input and rumble use `scePad`, and sound output uses
`sceAudioOut`.

## Build

Use a Linux toolchain with Clang/LLVM, CMake, Ninja, Meson, Python, and the
Mesa/RADV build dependencies installed. WSL1 Ubuntu 24.04 works for compiling
the title. From the repo:

```sh
BUILD_JOBS=1 BT3_SKELETON=1 \
  BT4_PS5_GAME_DATA=/path/to/extracted/gamedata \
  port/ps5/build.sh
```

The first build fetches pinned public toolchain sources into the ignored
`port/build/ps5-deps/` cache and builds SDL3, PS5 RADV, the payload SDK runtime,
then the BT4 title. Later builds reuse these artifacts. Build outputs remain
under ignored `port/build/`.

Set `BT4_PS5_GAME_DATA=/path/to/gamedata` to stage extracted files under
`/app0/gamedata`. The image and extracted game files are user-provided and
must not be committed or redistributed.

The native app folder is `port/build/ps5/PPSA99854`. Its linker uses a fixed
`ET_EXEC` base of `0x20000000` to retain the source port's 32-bit absolute
pointers, then converts that to `ET_SCE_EXEC` before SELF signing. The latest
local link has zero unresolved native symbols. CRI disc, memory, host-file and
stream callbacks, kernel table helpers and MPEG entries are now provided by
native code. The ELF passes structural checks, and the opening and ending
movies decode in host tests. The first PS5 firmware 13.60 test closed
immediately after launch. The subsequent diagnostic build has not yet been
tested on the console, so gameplay, input, audio and firmware loader
compatibility remain unverified.

The diagnostic image was then tested on firmware 13.60. It reached startup
checkpoint 009 (game-memory reservation) and exited with status 2. The PS2
heap began at `0x003BE000`, which is not aligned to the PS5's 16 KiB page
size. The native mapping now includes its containing page while the game's
heap addresses stay unchanged. Each mapping logs its result and `errno` on
failure. The corrected image still needs a console test.

## exFAT image on WSL1

WSL1 has no loop device for `make-exfat-image.sh`. Install MkPFS 1.1.0 in a
Python environment and pass its interpreter with `BT4_MKPFS_PYTHON` (the local
default is `/home/dbz-ps5-tools-venv/bin/python`). The following creates a raw
exFAT image with the title files at its root on the host's exFAT D: drive:

```sh
port/ps5/make-exfat-wsl.sh /mnt/d/PPSA99854.exfat
```

The packager refuses to produce an image while native symbols are unresolved
or source files are newer than the executable. The script builds on the
internal drive, checks free space, copies the image sequentially
to D:, checks the filesystem there, verifies the local payload against the
source tree, and compares both images byte for byte before the final rename.
It also validates the game-data markers. It requires `sce_sys/icon0.png` and
refuses to overwrite an existing output.

## Launch diagnostics

The exFAT image is mounted read-only. Startup checkpoints therefore go to
`/data/homebrew/PPSA99854-startup.log` when that directory is writable, and
also to `bt4_startup.log` in the selected data directory. Crash details go to
`bt4_crash.txt` in that directory. Data-directory candidates include
`/download0/BT4decomp`, `/data/BT4decomp`, and a temporary fallback. The
temporary location loses saves and cache on restart.

Run `capture-ps5-logs.ps1 -Ps5Address <PS5 IPv4 address>` on a Windows PC to
capture ShadowMountPlus's debug and kernel logs before and after a test launch.
This is needed when the app closes before its own startup code can write a log.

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

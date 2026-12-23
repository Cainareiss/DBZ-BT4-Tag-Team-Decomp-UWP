# Native PS5 port status

## Scope

The target is a native Prospero title containing the existing recompiled
Dragon Ball Z Budokai Tenkaichi 4 code. The title must not start the Windows
build through Wine or Prospero Win. The SDL3 GPU/Vulkan renderer is retained;
PS5-specific presentation, audio, input, storage paths, CRT and signing are
provided by the native runtime and public PS5 toolchain.

## Implemented in source

- `BT3_CC=ps5` compile variant and 64-bit target object generation, including
  the existing 32-bit game-pointer transformation.
- SDL3 PS5 backend registration for Vulkan/VideoOut, AudioOut, `scePad`
  polling, rumble and application file paths.
- A fixed-address native linker: the title is linked as `ET_EXEC` at
  `0x20000000` so the game's 32-bit absolute pointers stay valid. The pinned
  converter emits the corresponding `ET_SCE_EXEC` SELF image. A build gate
  checks the converted ELF's load segments and entry point before signing.
- Platform startup, writable settings storage and explicit native Vulkan-only
  rendering.
- Build-time disabling of online services whose desktop curl/WebRTC transport
  has no native Prospero implementation yet.

## Build and local data

Run `BUILD_JOBS=1 BT3_SKELETON=1 BT4_PS5_GAME_DATA=/path/to/gamedata
port/ps5/build.sh` in the prepared WSL1 Ubuntu 24.04 environment. Pinned SDK,
SDL and Mesa sources stay in ignored `port/build/`. The three base program
files in the local extracted English B14 Rev2 tree have SHA-1 hashes equal to
their copies in the user's ISO. The data and image remain local and are not
committed.

The current signed SELF links with zero unresolved native symbols. The 89
previously missing references comprise 27 SJ, 14 MFCI, 14 HTCI, 26 MPEG,
one DVCI finalizer, six kernel helpers and the non-callable PS2 text-base
reference. Four MPEG extension entries preserve the original library's error
behavior for unsupported extension IDs; they are not general MPEG decoders.
The native MPEG path decoded 30 opening frames and 100 ending frames in host
tests. The SELF has not been launched on the PS5, so a successful console
startup or complete fight is not claimed.

WSL1 has no loop device, so `port/ps5/make-exfat-wsl.sh` uses MkPFS 1.1.0 to
build a raw 64 KiB-cluster exFAT image on the internal drive, copy it
sequentially to D:, check the filesystem on D:, verify the local image
against the source tree, and compare the two images byte for byte before
publication. It checks available space on D: before copying. It requires
the app root to contain `eboot.bin`, `sce_sys/param.json`, `sce_sys/icon0.png`,
`BT4decomp.dat` for skeleton builds, and the extracted `gamedata/` tree. It
checks the image filesystem and payload before final rename. The packager
refuses to produce a new image while native symbols remain unresolved. The
older experimental image has been moved out of the external drive's scan
path so it cannot be mistaken for a complete build.

## Acceptance gates

1. Build SDL, RADV and the native ELF/FSELF without unresolved platform calls.
2. Launch under ShadowMountPlus on the user's exact console firmware.
3. Confirm the first rendered frame, audio, DualSense buttons/axes and rumble.
4. Validate at least one complete local fight, menus, saves and sustained
   performance.

No successful console boot is claimed yet. The current target disables
Supabase signaling, WebRTC voice and secure online TAG TEAM relay. Native
network services and console validation remain required work.

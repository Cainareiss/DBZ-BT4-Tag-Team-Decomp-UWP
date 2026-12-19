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
  converter emits the corresponding `ET_SCE_EXEC` SELF image.
- Platform startup, writable settings storage and explicit native Vulkan-only
  rendering.
- `sceCdSearchFile` resolves the boot-time disc identity lookup against the
  extracted files under the configured game-data root.
- PS5-only implementations of the missing `wcsnlen`, `wcslcpy`, and `wcslcat`
  libc helpers.
- Build-time disabling of online services whose desktop curl/WebRTC transport
  has no native Prospero implementation yet.

## Build and local data

Run `BUILD_JOBS=2 port/ps5/build.sh` inside the prepared `dbz-ps5-native-build`
Distrobox. Pinned SDK, SDL and Mesa sources stay in ignored `port/build/`.
Existing extracted data can be staged with `BT4_PS5_GAME_DATA=/path/to/gamedata`;
the title copies it under `/app0/gamedata`.

The user's English B14 Rev2 image is available locally and passed the profile
SHA-1 checks. Its 116,686 extracted game files passed the matching size and
CRC-32 table and are staged under the ignored
`port/build/ps5/user-gamedata/`. The app folder was relinked with those files.
The data and image remain local and are not committed. The last recorded SELF
is structurally signed and contains 119 fail-fast stubs: 95 unresolved
game-address functions, 3 CRI DVD services, and 21 other libc/HID/CRI functions.
The source now implements the boot-time `sceCdSearchFile` lookup, but the native
title has not been rebuilt to refresh that count. It is experimental and has
not been launched on the PS5. The current official
upstream port documents Windows, Linux, and macOS targets; it does not supply
these PS5 implementations.

The prior file `port/build/ps5/PPSA99854.partial.img` is not a game image: its
root contains only `gamedata/`, without `eboot.bin` or `sce_sys/param.json`.
ShadowMountPlus therefore cannot register it. Build a correctly rooted image
with `port/ps5/make-exfat-image.sh`; it places the image at
`port/build/ps5/PPSA99854.exfat`, where the USB scanner
looks. It stages the many small game files inside a local image, validates the
root metadata, then copies the finished image to the external drive. While fail-fast
symbols remain, image generation is blocked by default. The explicit
`ALLOW_UNIMPLEMENTED_FOR_REGISTRATION_TEST=1` override is only for checking
whether ShadowMountPlus detects the title; it does not make the game playable.
The generated image uses 32 KiB clusters for this mixed payload, which consists
of over 116,000 split AFS entries.

On 2026-12-03, a 12 GiB registration-test image was generated at the path above.
`fsck.exfat -n` reported a clean filesystem with 11 directories and 116,691 files;
`dump.exfat` confirmed `eboot.bin` and `sce_sys/param.json` directly at the image
root. The image structure is verified locally, but title discovery/registration
has not yet been confirmed on the PS5. The payload still has all 119 fail-fast
symbols, so it is not a playable native build.

## Acceptance gates

1. Build SDL, RADV and the native ELF/FSELF without unresolved platform calls.
2. Launch under ShadowMountPlus on the user's exact console firmware.
3. Confirm the first rendered frame, audio, DualSense buttons/axes and rumble.
4. Validate at least one complete local fight, menus, saves and sustained
   performance.

No successful console boot is claimed yet. The current target disables
Supabase signaling, WebRTC voice and secure online TAG TEAM relay. Native
network services and console validation remain required work.

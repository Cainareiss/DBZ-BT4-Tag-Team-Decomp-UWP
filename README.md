# BT4decomp native PS5 port

This repository tracks an **experimental native PS5 homebrew port** of
[NauTaro's BT4decomp](https://github.com/NauTaro/DBZ-BT4-Tag-Team-Decomp),
using its 0.1.40.0 R4.7 source as the base. The game code is recompiled for
the PS5's x86-64 runtime; the app does not launch a Windows executable.

## Current status

- The native executable builds and links with zero unresolved symbols.
- A complete `PPSA99854.exfat` image has passed exFAT, source-content, and
  byte-for-byte copy checks on the build machine.
- A PS5 firmware 13.60 test of the diagnostic image reached checkpoint 009
  (`reserving game memory`) and exited with status 2. The PS2 heap's 4 KiB
  start was not aligned to the PS5's 16 KiB virtual-memory page size.
- The heap mapping is now page-aligned and each mapping writes a startup
  checkpoint. **The corrected image still needs a console test; gameplay is
  not yet confirmed.**
- Native rendering uses SDL3 GPU and PS5 RADV/Vulkan. Controller input,
  vibration, and audio use the PS5 platform APIs. Their runtime behavior
  remains subject to hardware testing.
- Online signaling, voice, and relay services are unavailable in this port.

See [the PS5 build and packaging guide](port/ps5/README.md) for toolchain,
game-data staging, and image validation instructions. The guide also describes
the current limitations. The
[log capture script](port/ps5/capture-ps5-logs.ps1) reads ShadowMountPlus logs
over the local network when direct filesystem access is unavailable.

## Game data and credits

This repository does not contain a game disc, extracted game data, or a PS5
image. Building an image requires your own compatible **BT4 B14 Rev2** game
data. Do not commit those files or distribute them with this source tree.

BT4decomp and the underlying Tenkaichi3Decomp remain credited to their
original authors. See [third-party notices](THIRD_PARTY_NOTICES.md) and the
[upstream project](https://github.com/NauTaro/DBZ-BT4-Tag-Team-Decomp) for
the desktop project and its documentation.

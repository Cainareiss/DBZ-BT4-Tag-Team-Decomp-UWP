# Third-party notices

## SDL 3

The PS5 runtime adapts SDL3 backend code from Star Fox Enhanced, revision
`a7619a5d1f81b2f413e1499faa5e3e775e669a1d`, under SDL's zlib license. The
adapted files identify their source and changes. The original license notice
is retained in `port/ps5/runtime/ps5_abi.h`.

SDL is distributed under the zlib license:
<https://www.libsdl.org/license.php>

## PS5 Vulkan / RADV

The native renderer is designed to link the public PS5_Vulkan / PS5_Mesa stack
and the PS5 Payload SDK. Their source licenses and required notices must be
included with any redistribution of a resulting executable or package. The
Mesa-derived RADV archive is GPL-3.0-or-later; a binary containing it must be
distributed in compliance with that license. This project does not bundle or
redistribute those third-party binaries.

## Project code

The BT4decomp project is licensed under AGPL-3.0-or-later, with additional
MIT-licensed files as marked in the source tree.

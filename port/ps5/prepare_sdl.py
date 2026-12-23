#!/usr/bin/env python3
"""Apply the pinned SDL3 PS5 backend registration and RADV compatibility edits."""
from __future__ import annotations

import pathlib
import sys


def replace_once(path: pathlib.Path, old: str, new: str) -> None:
    text = path.read_text()
    if new in text:
        return
    count = text.count(old)
    if count != 1:
        raise SystemExit(f"unsupported SDL source at {path}: expected one anchor, found {count}")
    path.write_text(text.replace(old, new, 1))


def main() -> None:
    if len(sys.argv) != 2:
        raise SystemExit("usage: prepare_sdl.py <SDL-3.4.14-source>")
    root = pathlib.Path(sys.argv[1]).resolve()
    marker = root / "include/SDL3/SDL.h"
    if not marker.is_file() or "3.4.14" not in (root / "CMakeLists.txt").read_text():
        raise SystemExit("this backend is pinned to SDL 3.4.14")

    replace_once(
        root / "CMakeLists.txt",
        'dep_option(SDL_VIRTUAL_JOYSTICK    "Enable the virtual-joystick driver" ON SDL_HIDAPI OFF)',
        'dep_option(SDL_VIRTUAL_JOYSTICK    "Enable the virtual-joystick driver" ON "SDL_HIDAPI OR PS5" OFF)',
    )
    replace_once(
        root / "CMakeLists.txt",
        "    if(FREEBSD OR NETBSD OR OPENBSD OR BSDI)\n      CheckUSBHID()",
        "    if((FREEBSD AND NOT PS5) OR NETBSD OR OPENBSD OR BSDI)\n      CheckUSBHID()",
    )
    replace_once(
        root / "CMakeLists.txt",
        "# General SDL subsystem options, valid for all platforms",
        '''# BT4decomp native Prospero drivers (SDL zlib-licensed backend).
if(PS5)
  if(NOT BT4_PS5_RUNTIME_DIR)
    message(FATAL_ERROR "PS5: BT4_PS5_RUNTIME_DIR must name port/ps5/runtime")
  endif()
  sdl_include_directories(PRIVATE "${BT4_PS5_RUNTIME_DIR}")
  sdl_compile_definitions(PRIVATE "BT4_PS5_BUILD=1")
  if(SDL_AUDIO)
    set(SDL_AUDIO_DRIVER_PS5 1)
    sdl_sources("${BT4_PS5_RUNTIME_DIR}/sdl_audio.c")
    set(HAVE_SDL_AUDIO TRUE)
  endif()
  if(SDL_VIDEO)
    set(SDL_VIDEO_DRIVER_PS5 1)
    sdl_sources(
      "${BT4_PS5_RUNTIME_DIR}/sdl_video.c"
      "${BT4_PS5_RUNTIME_DIR}/sdl_filesystem.c"
      "${BT4_PS5_RUNTIME_DIR}/gamepad.c"
    )
    set(HAVE_SDL_VIDEO TRUE)
  endif()
endif()

# General SDL subsystem options, valid for all platforms''',
    )

    replace_once(
        root / "include/build_config/SDL_build_config.h.cmake",
        "#cmakedefine SDL_AUDIO_DRIVER_PS2 1",
        "#cmakedefine SDL_AUDIO_DRIVER_PS2 1\n#cmakedefine SDL_AUDIO_DRIVER_PS5 1",
    )
    replace_once(
        root / "include/build_config/SDL_build_config.h.cmake",
        "#cmakedefine SDL_VIDEO_DRIVER_PS2 1",
        "#cmakedefine SDL_VIDEO_DRIVER_PS2 1\n#cmakedefine SDL_VIDEO_DRIVER_PS5 1",
    )
    replace_once(
        root / "src/audio/SDL_sysaudio.h",
        "extern AudioBootStrap PS2AUDIO_bootstrap;",
        "extern AudioBootStrap PS2AUDIO_bootstrap;\nextern AudioBootStrap PS5AUDIO_bootstrap;",
    )
    replace_once(
        root / "src/audio/SDL_audio.c",
        "#ifdef SDL_AUDIO_DRIVER_PS2\n    &PS2AUDIO_bootstrap,\n#endif",
        "#ifdef SDL_AUDIO_DRIVER_PS5\n    &PS5AUDIO_bootstrap,\n#endif\n#ifdef SDL_AUDIO_DRIVER_PS2\n    &PS2AUDIO_bootstrap,\n#endif",
    )
    replace_once(
        root / "src/video/SDL_sysvideo.h",
        "extern VideoBootStrap PS2_bootstrap;",
        "extern VideoBootStrap PS2_bootstrap;\nextern VideoBootStrap PS5_bootstrap;",
    )
    replace_once(
        root / "src/video/SDL_video.c",
        "#ifdef SDL_VIDEO_DRIVER_PS2\n    &PS2_bootstrap,\n#endif",
        "#ifdef SDL_VIDEO_DRIVER_PS5\n    &PS5_bootstrap,\n#endif\n#ifdef SDL_VIDEO_DRIVER_PS2\n    &PS2_bootstrap,\n#endif",
    )

    filesystem = root / "src/filesystem/unix/SDL_sysfilesystem.c"
    source = filesystem.read_text()
    if "#if !defined(BT4_PS5_BUILD)" not in source:
        start = "#ifdef SDL_FILESYSTEM_UNIX\n"
        end = "#endif // SDL_FILESYSTEM_UNIX\n"
        if source.count(start) != 1 or source.count(end) != 1:
            raise SystemExit(f"unsupported SDL filesystem source: {filesystem}")
        source = source.replace(start, "#if !defined(BT4_PS5_BUILD)\n" + start, 1)
        source = source.replace(end, end + "#endif /* !BT4_PS5_BUILD */\n", 1)
        filesystem.write_text(source)

    vulkan = root / "src/gpu/vulkan/SDL_gpu_vulkan.c"
    replace_once(
        vulkan,
        "            isConformant = (physicalDeviceDriverProperties.conformanceVersion.major >= 1);",
        """#if defined(BT4_PS5_BUILD)
            isConformant = (physicalDeviceDriverProperties.conformanceVersion.major >= 1) ||
                           (physicalDeviceDriverProperties.driverID == VK_DRIVER_ID_MESA_RADV);
#else
            isConformant = (physicalDeviceDriverProperties.conformanceVersion.major >= 1);
#endif""",
    )
    print("Prepared SDL 3.4.14 for the BT4decomp PS5 VideoOut/AudioOut SDL GPU backend")


if __name__ == "__main__":
    main()

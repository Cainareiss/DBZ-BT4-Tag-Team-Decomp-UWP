#!/usr/bin/env bash
# Build the desktop recompiler as a native x86-64 Prospero title.
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
deps="$root/port/build/ps5-deps"
vk="$deps/PS5_Vulkan"
sdl="$deps/SDL"
sdk_fork="$deps/PS5_PayloadSDK"
mesa_fork="$deps/PS5_Mesa"
sdk="$vk/.deps/native/ps5-payload-sdk"
sdl_build="$root/port/build/ps5-sdl"
jobs=${BUILD_JOBS:-2}

if [[ -n ${BT4_PS5_GAME_DATA:-} && ! -d $BT4_PS5_GAME_DATA ]]; then
    echo "BT4_PS5_GAME_DATA is unavailable: $BT4_PS5_GAME_DATA" >&2
    exit 2
fi

for command in git python3 cmake ninja clang clang++ llvm-ar llvm-ranlib pkg-config; do
    command -v "$command" >/dev/null || { echo "missing build tool: $command" >&2; exit 2; }
done

checkout_revision() {
    local path=$1 url=$2 revision=$3
    if [[ ! -d $path/.git ]]; then
        git clone --filter=blob:none --no-checkout "$url" "$path"
    fi
    if [[ $(git -C "$path" rev-parse HEAD 2>/dev/null || true) != "$revision" ]]; then
        git -C "$path" fetch --depth=1 origin "$revision"
        git -C "$path" checkout --detach "$revision"
    fi
}

# Keep all native SDK sources and build outputs inside the ignored cache.
checkout_revision "$vk" https://github.com/mihawk-99/PS5_Vulkan.git \
    3f3ee69607013b345d2baa6d6a37c86745649a08
checkout_revision "$sdk_fork" https://github.com/mihawk-99/PS5_PayloadSDK.git \
    95c08f27386fc698f6bbe21dde3030140a41d10b
checkout_revision "$mesa_fork" https://github.com/mihawk-99/PS5_Mesa.git \
    0b2d6d1a61d9bbf89cf8beb88a696144f67c61f8
checkout_revision "$sdl" https://github.com/libsdl-org/SDL.git \
    147a8ee32dbf9ac02f3794964490687b6bbda1bc

export BUILD_JOBS="$jobs"
export NINJA="$root/port/ps5/ninja-limited.sh"
export PS5_PAYLOAD_SDK_FORK="$sdk_fork"
export PS5_MESA_FORK="$mesa_fork"
bash "$vk/tools/setup-native-dependencies.sh"
export PS5_PAYLOAD_SDK="$sdk"
python3 "$root/port/ps5/prepare_fixed_exec.py" "$vk"

# RADV is the statically linked native Vulkan driver used by SDL GPU.
bash "$vk/tools/build-radv.sh" release

# Build the host-side PS5 ELF/FSELF packager and the matching runtime module.
zlib_root="$vk/.deps/native/zlib/root"
zlib_archive=$(find "$zlib_root" -type f -name libz.a -print -quit)
tool="$vk/build/host/ps5-native-tool"
mkdir -p "$(dirname "$tool")"
native="$vk/tooling/native"
if [[ ! -x $tool || $native/native_app_builder.cpp -nt $tool || $native/self_container.cpp -nt $tool ||
      $native/elf_object.cpp -nt $tool || $native/sce_module_writer.cpp -nt $tool ]]; then
    clang++ -std=c++20 -O2 -Wall -Wextra -Werror -I "$zlib_root/usr/include" \
        "$native/native_app_builder.cpp" "$native/self_container.cpp" \
        "$native/elf_object.cpp" "$native/sce_module_writer.cpp" "$zlib_archive" -o "$tool"
fi
[[ -f $vk/runtime/libc.prx ]] || bash "$vk/tools/rebuild-libc.sh"

python3 "$root/port/ps5/prepare_sdl.py" "$sdl"
cmake -S "$sdl" -B "$sdl_build" -G Ninja \
    -DCMAKE_SYSTEM_NAME=FreeBSD -DCMAKE_SYSTEM_PROCESSOR=x86_64 \
    -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
    -DCMAKE_C_COMPILER="$root/port/ps5/prospero-clang.sh" \
    -DCMAKE_CXX_COMPILER="$root/port/ps5/prospero-clang.sh" \
    -DCMAKE_AR="$(command -v llvm-ar)" -DCMAKE_RANLIB="$(command -v llvm-ranlib)" \
    -DPS5=ON -DBT4_PS5_RUNTIME_DIR="$root/port/ps5/runtime" \
    -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF \
    -DSDL_EXAMPLES=OFF -DSDL_INSTALL=OFF -DSDL_AUDIO=ON -DSDL_VIDEO=ON \
    -DSDL_UNIX_CONSOLE_BUILD=ON \
    -DSDL_GPU=ON -DSDL_RENDER=OFF -DSDL_VULKAN=ON -DSDL_JOYSTICK=ON \
    -DSDL_HIDAPI=OFF -DSDL_HIDAPI_JOYSTICK=OFF -DSDL_VIRTUAL_JOYSTICK=ON \
    -DSDL_HAPTIC=OFF -DSDL_SENSOR=OFF -DSDL_CAMERA=OFF -DSDL_POWER=OFF \
    -DSDL_TRAY=OFF -DSDL_DIALOG=OFF -DSDL_STORAGE=OFF -DSDL_LOADSO=OFF \
    -DSDL_DUMMYVIDEO=OFF -DSDL_DUMMYAUDIO=OFF -DSDL_OFFSCREEN=OFF \
    -DSDL_ALSA=OFF -DSDL_OSS=OFF -DSDL_PULSEAUDIO=OFF -DSDL_PIPEWIRE=OFF \
    -DSDL_JACK=OFF -DSDL_SNDIO=OFF -DSDL_X11=OFF -DSDL_WAYLAND=OFF \
    -DSDL_KMSDRM=OFF -DSDL_OPENGL=OFF -DSDL_OPENGLES=OFF \
    -DSDL_PTHREADS=ON -DSDL_DEPS_SHARED=OFF
cmake --build "$sdl_build" --parallel "$jobs"

export BT3_CC=ps5
export BT3_PS5_SDL_SOURCE="$sdl"
export BT3_PS5_SDL_BUILD="$sdl_build"
export BT3_PS5_RUNTIME_DIR="$root/port/ps5/runtime"
export BT3_BUILD_JOBS="$jobs"
python3 "$root/port/tools/undefined.py" > "$root/port/build/compile_ps5.txt" 2>&1 || {
    tail -100 "$root/port/build/compile_ps5.txt" >&2
    exit 1
}
if grep -q '^FAILED' "$root/port/build/compile_ps5.txt"; then
    { grep -n -A8 '^FAILED' "$root/port/build/compile_ps5.txt" | head -160 >&2; } || true
    exit 1
fi
python3 "$root/port/tools/link.py"

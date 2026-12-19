#!/usr/bin/env bash
# Link and package the BT4 recompiler as a native Prospero title using the
# public PS5_Vulkan / PS5 Payload SDK toolchain.
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
deps="$root/port/build/ps5-deps"
vk="$deps/PS5_Vulkan"
sdk="$vk/.deps/native/ps5-payload-sdk"
radv="$vk/.deps/native/radv-release/lib/libvulkan_radeon.ps5.a"
build="$root/port/build/ps5"
work="$build/work"
native="$vk/tooling/native"
tool="$vk/build/host/ps5-native-tool"
runtime="$vk/runtime/libc.prx"
sdl_build="${BT3_PS5_SDL_BUILD:-$root/port/build/ps5-sdl}"
sdl_archive="$sdl_build/libSDL3.a"
title_id=PPSA99854
app="$build/$title_id"

[[ $# == 1 && -f $1 ]] || { echo "usage: link-title.sh <NUL-separated object list>" >&2; exit 2; }
for file in "$sdk/bin/prospero-lld" "$radv" "$tool" "$native/app_crt.cpp" "$runtime" "$sdl_archive" "$root/port/ps5/runtime/platform.c"; do
    [[ -f $file ]] || { echo "missing native link input: $file" >&2; exit 2; }
done

mapfile -d '' -t objects < "$1"
((${#objects[@]} > 0)) || { echo "no BT4 objects were supplied" >&2; exit 2; }
mkdir -p "$work/obj" "$work/stubs" "$work/gen"

param="$root/port/ps5/sce_sys/param.json"
python3 - "$param" <<'PY'
import json, re, sys
data = json.load(open(sys.argv[1], encoding="utf-8"))
assert re.fullmatch(r"PPSA\d{5}", data["titleId"])
assert data["contentId"].split("_00-")[0].endswith(data["titleId"])
assert data["localizedParameters"]["en-US"]["titleName"]
PY

cxx=${CXX:-$(command -v clang++ || command -v clang++-18 || true)}
cc=${CC:-$(command -v clang || command -v clang-18 || true)}
[[ -n $cc && -n $cxx ]] || { echo "Clang is required to link the native title" >&2; exit 2; }
export PS5_PAYLOAD_SDK="$sdk"
clang_wrapper="$vk/tooling/prospero-clang18"

"$cc" -std=c11 -O2 -fPIC -ffunction-sections -fdata-sections \
    -c "$vk/vendor/ps5/sdk/stubs/agc_canary_link_stub.c" -o "$work/obj/libSceAgc_stub.o"
"$sdk/bin/prospero-lld" --shared -soname libSceAgc.prx \
    -o "$work/stubs/libSceAgc.so" "$work/obj/libSceAgc_stub.o"
"$cc" -std=c11 -O2 -fPIC -ffunction-sections -fdata-sections \
    -c "$vk/vendor/ps5/sdk/stubs/agc_driver_canary_link_stub.c" -o "$work/obj/libSceAgcDriver_stub.o"
"$sdk/bin/prospero-lld" --shared -soname libSceAgcDriver.prx \
    -o "$work/stubs/libSceAgcDriver.so" "$work/obj/libSceAgcDriver_stub.o"

PS5_PAYLOAD_SDK="$sdk" sh "$clang_wrapper" -std=c++20 -O2 -fno-exceptions -fno-rtti \
    -ffunction-sections -fdata-sections -c "$native/app_crt.cpp" -o "$work/obj/app_crt.o"
PS5_PAYLOAD_SDK="$sdk" sh "$clang_wrapper" -std=c++20 -O2 -fno-exceptions -fno-rtti \
    -ffunction-sections -fdata-sections -c "$native/app_cpp_runtime.cpp" -o "$work/obj/app_cpp_runtime.o"
PS5_PAYLOAD_SDK="$sdk" sh "$clang_wrapper" -std=c11 -O2 -ffunction-sections -fdata-sections \
    -I"$root/port/ps5/runtime" -I"$root/port/build/ps5-deps/SDL/include" -I"$sdl_build/include" \
    -c "$root/port/ps5/runtime/platform.c" -o "$work/obj/bt4_platform.o"

python3 "$root/port/ps5/prepare_radv_link.py" "$vk/tools/radv-link.sh"
source "$vk/tools/radv-link.sh"
radv_link_recipe "$vk" "$sdk" "$radv"
fixed_linker_script="$work/ps5-fixed.ld"
python3 - "$native/ps5-pie.ld" "$fixed_linker_script" <<'PY'
from pathlib import Path
import sys
source = Path(sys.argv[1]).read_text()
anchor = ".text 0 : ALIGN(CONSTANT(MAXPAGESIZE))"
if source.count(anchor) != 1:
    raise SystemExit("unsupported PS5 linker script: expected one PIE text base")
source = source.replace(anchor, ".text 0x20000000 : ALIGN(CONSTANT(MAXPAGESIZE))", 1)
source += """
PROVIDE(__eh_frame_start = ADDR(.eh_frame));
PROVIDE(__eh_frame_end = ADDR(.eh_frame) + SIZEOF(.eh_frame));
PROVIDE(__eh_frame_hdr_start = ADDR(.eh_frame_hdr));
PROVIDE(__eh_frame_hdr_end = ADDR(.eh_frame_hdr) + SIZEOF(.eh_frame_hdr));
PROVIDE(__data_start = ADDR(.data));
PROVIDE(_end = ADDR(.bss) + SIZEOF(.bss));
"""
Path(sys.argv[2]).write_text(source)
PY
radv_linker_script=(-T "$fixed_linker_script" -L "$native")
symbol_map="$work/gen/native-local.map"
printf '{\n    local: *;\n};\n' > "$symbol_map"
link_title() {
    local missing_object=${1:-}
    local link_objects=("$work/obj/app_crt.o" "$work/obj/app_cpp_runtime.o" "$work/obj/bt4_platform.o")
    [[ -z $missing_object ]] || link_objects+=("$missing_object")
    link_objects+=("${objects[@]}")
    "$sdk/bin/prospero-lld" --no-pie "${radv_linker_script[@]}" --error-limit=0 --eh-frame-hdr \
        "${radv_link_flags[@]}" --version-script "$symbol_map" --exclude-libs=ALL \
        --wrap=main --wrap=exit --wrap=Progress_Main --defsym=D_3BE71C=0x3BE71C \
        -e _start -o "$work/llvm-fixed.elf" "${link_objects[@]}" \
        "$work/stubs/libSceAgc.so" "$work/stubs/libSceAgcDriver.so" "$sdl_archive" \
        "${radv_link_inputs[@]}" --as-needed "$sdk/target/lib"/*.so
}

link_log="$work/link.log"
if ! link_title >"$link_log" 2>&1; then
    mapfile -t missing < <(python3 - "$link_log" <<'PY'
import re, sys
text = open(sys.argv[1], errors="replace").read()
names = set(re.findall(r"undefined symbol:\s*([A-Za-z_][A-Za-z0-9_]*)", text))
names.update(re.findall(r"undefined reference to [`']([A-Za-z_][A-Za-z0-9_]*)", text))
for name in sorted(names):
    print(name)
PY
)
    if ((${#missing[@]} == 0)); then
        cat "$link_log" >&2
        exit 1
    fi
    stub_source="$work/gen/missing_symbols.S"
    : > "$stub_source"
    for index in "${!missing[@]}"; do
        symbol=${missing[$index]}
        printf '.globl %s\n.type %s,@function\n%s:\n    leaq .Lbt4_missing_%u(%%rip), %%rdi\n    jmp Bt4PS5_MissingSymbol\n.section .rodata\n.Lbt4_missing_%u:\n    .asciz "%s"\n.text\n' \
            "$symbol" "$symbol" "$symbol" "$index" "$index" "$symbol" >> "$stub_source"
    done
    PS5_PAYLOAD_SDK="$sdk" sh "$clang_wrapper" -c -x assembler "$stub_source" -o "$work/obj/missing_symbols.o"
    printf '%s\n' "${missing[@]}" > "$build/unimplemented-native-symbols.txt"
    link_title "$work/obj/missing_symbols.o" >"$link_log" 2>&1 || { cat "$link_log" >&2; exit 1; }
else
    : > "$build/unimplemented-native-symbols.txt"
fi

"$tool" link --in "$work/llvm-fixed.elf" --out "$work/eboot.elf" \
    --stub-dir "$sdk/target/lib" --stub "$work/stubs/libSceAgc.so" \
    --stub "$work/stubs/libSceAgcDriver.so" --module-sdk 0x02000009 \
    --companion-sdk 0x08050001 --file-name eboot.elf

rm -rf -- "$app"
mkdir -p "$app/sce_sys" "$app/sce_module"
"$tool" self --sign --in "$work/eboot.elf" --out "$app/eboot.bin" --magic 0x1D3D154F
cp "$param" "$app/sce_sys/param.json"
for asset in icon0.png pic0.dds pic1.dds snd0.at9; do
    [[ ! -f $root/port/ps5/sce_sys/$asset ]] || cp "$root/port/ps5/sce_sys/$asset" "$app/sce_sys/$asset"
done
cp "$runtime" "$app/sce_module/libc.prx"

game_data=${BT4_PS5_GAME_DATA:-$root/gamedata}
if [[ -d $game_data ]]; then
    mkdir -p "$app/gamedata"
    cp -a "$game_data/." "$app/gamedata/"
    echo "Native title package: $app (game data staged locally)"
else
    echo "Native code package: $app (no game data; it will not boot into gameplay until your extracted game data is staged)"
fi

for asset in tbo translations; do
    source_dir="$root/port/$asset"
    if [[ -d $source_dir ]]; then
        mkdir -p "$app/$asset"
        cp -a "$source_dir/." "$app/$asset/"
    fi
done

release_content=${BT4_PS5_RELEASE_CONTENT:-}
if [[ -n $release_content ]]; then
    [[ -d $release_content ]] || { echo "missing Xbox release content folder: $release_content" >&2; exit 2; }
    for asset in fonts tbo translations; do
        if [[ -d $release_content/$asset ]]; then
            mkdir -p "$app/$asset"
            cp -a "$release_content/$asset/." "$app/$asset/"
        else
            echo "warning: Xbox release content has no $asset/ folder" >&2
        fi
    done
    echo "Xbox v0.1.40 content staged from $release_content"
fi

"$tool" self --inspect --file "$app/eboot.bin" >/dev/null
"$tool" self --inspect --file "$app/sce_module/libc.prx" >/dev/null
printf 'eboot.bin: %s bytes; unimplemented native symbols: %s\n' \
    "$(stat -c %s "$app/eboot.bin")" "$(wc -l < "$build/unimplemented-native-symbols.txt")"

#!/usr/bin/env bash
# Build a raw exFAT PS5 title image on WSL1, without mounting or admin rights.
set -euo pipefail

usage() {
    echo "Usage: $0 /mnt/d/path/PPSA99854.exfat [app_dir]" >&2
    echo "       $0 /mnt/d/existing-output-dir [app_dir]" >&2
    exit 2
}

[[ $# -ge 1 && $# -le 2 ]] || usage
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
python=${BT4_MKPFS_PYTHON:-/home/dbz-ps5-tools-venv/bin/python}
app=${2:-"$root/port/build/ps5/PPSA99854"}
app=$(realpath -e -- "$app") || { echo "app directory does not exist: $app" >&2; exit 2; }
[[ -d $app ]] || { echo "app is not a directory: $app" >&2; exit 2; }

for tool in powershell.exe findmnt mktemp mv rmdir rm dd df fsck.exfat tune.exfat; do
    command -v "$tool" >/dev/null || { echo "missing required tool: $tool" >&2; exit 2; }
done
[[ -x $python ]] || { echo "missing mkpfs Python: $python" >&2; exit 2; }
[[ -f $root/port/ps5/verify-image-copy.py ]] || { echo "missing image-copy verifier" >&2; exit 2; }
"$python" -c 'import importlib.metadata; assert importlib.metadata.version("mkpfs") == "1.1.0", "mkpfs 1.1.0 required"'

required=(
    eboot.bin
    sce_sys/param.json
    sce_sys/icon0.png
    sce_module/libc.prx
    gamedata/.bt4-language
    gamedata/.installed-bt4-b14rev2
    gamedata/disc/SLUS_219.78
    gamedata/disc/BIN/DBZP.BIN
    gamedata/disc/BIN/DBZ4.BIN
    gamedata/pzs4us0/00000.bin
    gamedata/pzs4us1/00000.bin
    gamedata/pzs4us2/00000.bin
    gamedata/pzs4us3/00000.bin
)
for rel in "${required[@]}"; do
    [[ -s $app/$rel && ! -L $app/$rel ]] || {
        echo "missing, empty or symlinked app file: $app/$rel" >&2; exit 2;
    }
done
if [[ -f $root/port/build/obj_data_ps5/SKELETON ]]; then
    [[ -s $app/BT4decomp.dat && ! -L $app/BT4decomp.dat ]] || {
        echo "skeleton build requires BT4decomp.dat beside eboot.bin" >&2; exit 2;
    }
elif [[ -e $app/BT4decomp.dat && ! -s $app/BT4decomp.dat ]]; then
    echo "BT4decomp.dat is empty" >&2; exit 2
fi
[[ $(tr -d '\r\n' < "$app/gamedata/.bt4-language") == en ]] || {
    echo "gamedata language marker is not 'en'" >&2; exit 2;
}
[[ $(tr -d '\r\n' < "$app/gamedata/.installed-bt4-b14rev2") == 'BT4 B14 Rev2 ENG; SLUS_219.78; native profile 7' ]] || {
    echo "gamedata installation marker is not BT4 B14 Rev2 ENG, profile 7" >&2; exit 2;
}

title_id=$("$python" - "$app/sce_sys/param.json" <<'PY'
import json, sys
with open(sys.argv[1], encoding="utf-8") as fh:
    param = json.load(fh)
title = param.get("titleId")
if title != "PPSA99854":
    raise SystemExit("param.json titleId must be PPSA99854")
if not str(param.get("contentId", "")).startswith("UP9000-PPSA99854_00-"):
    raise SystemExit("param.json contentId does not match PPSA99854")
print(title)
PY
)

output_arg=$1
if [[ -d $output_arg ]]; then
    output_arg=$output_arg/$title_id.exfat
fi
output=$(realpath -m -- "$output_arg")
[[ $(basename -- "$output") == "$title_id.exfat" ]] || {
    echo "output filename must be $title_id.exfat" >&2; exit 2;
}
out_dir=$(dirname -- "$output")
[[ -d $out_dir ]] || { echo "output directory does not exist: $out_dir" >&2; exit 2; }
[[ $output != "$app"/* ]] || { echo "output must be outside the app directory" >&2; exit 2; }
case "$output" in /mnt/d/*) ;; *) echo "output must be under /mnt/d (drive D:)" >&2; exit 2;; esac
[[ $(findmnt -T "$out_dir" -no TARGET) == /mnt/d ]] || {
    echo "output directory is not on mounted drive D:" >&2; exit 2;
}
host_fs=$(powershell.exe -NoProfile -NonInteractive -Command '(Get-Volume -DriveLetter D).FileSystem' | tr -d '\r\n')
[[ $host_fs == exFAT ]] || { echo "Windows drive D: is not exFAT: $host_fs" >&2; exit 2; }
[[ ! -e $output && ! -L $output ]] || { echo "output already exists: $output" >&2; exit 2; }

missing=$root/port/build/ps5/unimplemented-native-symbols.txt
[[ -f $missing && ! -L $missing ]] || {
    echo "missing native link report: $missing" >&2; exit 3;
}
[[ $app/eboot.bin -nt $missing ]] || {
    echo "native link report is newer than eboot.bin; rebuild the title" >&2; exit 3;
}
newer_source=$(find "$root/port/src" "$root/port/data" "$root/port/ps5/runtime" \
    "$root/port/ps5/link-title.sh" -type f -newer "$app/eboot.bin" -print -quit)
[[ -z $newer_source ]] || {
    echo "native source changed after eboot.bin: $newer_source; rebuild the title" >&2; exit 3;
}
missing_count=$(awk 'NF {n++} END {print n+0}' "$missing")
printf 'Unimplemented native symbols: %s\n' "$missing_count"
if ((missing_count)); then
    echo "refusing exFAT image: $missing_count native functions remain unimplemented" >&2
    exit 3
fi

# Build the many small files on the internal drive. WSL1 writes them to an
# external exFAT drive very slowly. Copy the finished raw image to the target
# sequentially, then validate it there before the final same-volume rename.
local_dir=$(mktemp -d -- "$root/port/build/ps5/.$title_id.local.XXXXXXXX")
local_stage=$local_dir/$title_id.exfat
publish_dir=$(mktemp -d -- "$out_dir/.$title_id.building.XXXXXXXX")
stage=$publish_dir/$title_id.exfat
on_exit() {
    status=$?
    if ((status != 0)); then
        [[ ! -d ${local_dir:-} ]] || echo "inspect local staging directory: $local_dir" >&2
        [[ ! -d ${publish_dir:-} ]] || echo "inspect USB staging directory: $publish_dir" >&2
    fi
}
trap on_exit EXIT

"$python" -m mkpfs pack exfat --cluster-size 65536 --no-progress "$app" "$local_stage"
tune.exfat -L "$title_id" "$local_stage"
image_bytes=$(stat -c %s "$local_stage")
free_bytes=$(df -B1 --output=avail "$out_dir" | awk 'NR == 2 {print $1}')
[[ $free_bytes =~ ^[0-9]+$ ]] || { echo "cannot determine free space on D:" >&2; exit 2; }
((free_bytes >= image_bytes)) || {
    echo "insufficient free space on D: need $image_bytes bytes, have $free_bytes" >&2
    exit 2
}
dd if="$local_stage" of="$stage" bs=4M conv=fdatasync status=progress
[[ $(stat -c %s "$local_stage") == $(stat -c %s "$stage") ]] || {
    echo "USB copy size differs from local image" >&2; exit 2;
}
label=$(tune.exfat -l "$stage" | sed -n 's/^label: //p' | tr -d '\r\n')
[[ $label == "$title_id" ]] || { echo "exFAT volume label is wrong: $label" >&2; exit 2; }
fsck.exfat -n "$stage"
"$python" -m mkpfs verify --format exfat --source-dir "$app" "$local_stage"
"$python" "$root/port/ps5/verify-image-copy.py" "$local_stage" "$stage"

# MkPFS 1.1.0 omits dotfiles from its source comparison; verify the two game
# markers explicitly, including their bytes inside the image.
"$python" - "$app" "$local_stage" <<'PY'
import hashlib
import pathlib
import sys
from mkpfs.exfat import ExfatReader

app = pathlib.Path(sys.argv[1])
with open(sys.argv[2], "rb") as image:
    reader = ExfatReader(image)
    entries = {entry.rel_path: entry for entry in reader.iter_files()}
    for rel in ("gamedata/.bt4-language", "gamedata/.installed-bt4-b14rev2"):
        entry = entries.get(rel)
        if entry is None:
            raise SystemExit(f"missing game-data marker in image: {rel}")
        expected = hashlib.sha256((app / rel).read_bytes()).digest()
        actual_hash = hashlib.sha256()
        for chunk in reader.read_file(entry):
            actual_hash.update(chunk)
        if actual_hash.digest() != expected:
            raise SystemExit(f"game-data marker differs in image: {rel}")
PY

sync -f "$stage"
[[ ! -e $output && ! -L $output ]] || { echo "output appeared during packaging: $output" >&2; exit 2; }
mv --no-clobber --no-copy -T -- "$stage" "$output"
[[ ! -e $stage ]] || { echo "output already exists; staging image preserved: $stage" >&2; exit 2; }
rmdir -- "$publish_dir"
publish_dir=
rm -- "$local_stage"
rmdir -- "$local_dir"
local_dir=
printf 'Created %s (%s bytes).\n' "$output" "$(stat -c %s "$output")"

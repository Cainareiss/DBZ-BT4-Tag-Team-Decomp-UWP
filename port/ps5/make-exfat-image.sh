#!/usr/bin/env bash
# Build a ShadowMountPlus-scannable exFAT image from the native PS5 app root.
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
app=${1:-"$root/port/build/ps5/PPSA99854"}
output=${2:-"$root/port/build/ps5/PPSA99854.exfat"}

for command in python3 mkfs.exfat udisksctl rsync fsck.exfat dump.exfat; do
    command -v "$command" >/dev/null || { echo "missing required tool: $command" >&2; exit 2; }
done
[[ -d $app && -f $app/eboot.bin && -f $app/sce_sys/param.json ]] || {
    echo "game root must contain eboot.bin and sce_sys/param.json: $app" >&2; exit 2;
}
[[ -f $app/gamedata/disc/SLUS_219.78 && -f $app/gamedata/disc/BIN/DBZP.BIN &&
   -f $app/gamedata/disc/BIN/DBZ4.BIN ]] || {
    echo "game root needs extracted BT4 B14 Rev2 data, not just the native executable: $app/gamedata" >&2; exit 2;
}
if [[ -f $root/port/build/obj_data_ps5/SKELETON && ! -s $app/BT4decomp.dat ]]; then
    echo "skeleton title needs BT4decomp.dat beside eboot.bin: $app" >&2; exit 2
fi

title_id=$(python3 - "$app/sce_sys/param.json" <<'PY'
import json, re, sys
data=json.load(open(sys.argv[1], encoding="utf-8"))
title=data.get("titleId", "")
if not re.fullmatch(r"PPSA[0-9]{5}", title):
    raise SystemExit("param.json titleId must match PPSA#####")
if not data.get("contentId", "").startswith("UP9000-"+title+"_00-"):
    raise SystemExit("contentId does not match titleId")
print(title)
PY
)
[[ $(basename -- "$output") == "$title_id.exfat" ]] || {
    echo "output filename must be $title_id.exfat to match param.json" >&2; exit 2;
}

missing="$root/port/build/ps5/unimplemented-native-symbols.txt"
[[ -f $missing && ! -L $missing && $app/eboot.bin -nt $missing ]] || {
    echo "native link report is missing or newer than eboot.bin; rebuild the title" >&2
    exit 3
}
newer_source=$(find "$root/port/src" "$root/port/data" "$root/port/ps5/runtime" \
    "$root/port/ps5/link-title.sh" -type f -newer "$app/eboot.bin" -print -quit)
[[ -z $newer_source ]] || {
    echo "native source changed after eboot.bin: $newer_source; rebuild the title" >&2
    exit 3
}
missing_count=$(awk 'NF {n++} END {print n+0}' "$missing")
if ((missing_count)); then
    echo "refusing an exFAT image: $missing_count native symbols still fail-fast." >&2
    exit 3
fi

out_dir=$(dirname -- "$output")
[[ -d $out_dir ]] || { echo "output folder does not exist: $out_dir" >&2; exit 2; }
[[ $(findmnt -n -o FSTYPE -T "$out_dir") == exfat ]] || {
    echo "output must be on the mounted exFAT drive: $out_dir" >&2; exit 2;
}
building="$output.building"
[[ ! -e $output && ! -e $building ]] || {
    echo "output or previous build already exists; inspect it before removing: $output" >&2; exit 2;
}
local_building=${BT4_PS5_REUSE_STAGING_IMAGE:-"$root/port/build/ps5/$title_id.$$.staging.exfat"}

image_bytes=$(python3 - "$app" <<'PY'
import os, sys
root=sys.argv[1]
cluster=32768
allocated=cluster  # volume root directory
for base, dirs, files in os.walk(root):
    allocated += len(dirs)*cluster
    for name in files:
        size=os.path.getsize(os.path.join(base, name))
        allocated += ((size+cluster-1)//cluster)*cluster if size else 0
# Reserve 20% for exFAT metadata, directory growth, and file replacement.
recommended=(allocated*120+99)//100
# Use a 12 GiB minimum image size; round up to 64 MiB.
size=max(recommended, 12*1024**3)
alignment=64*1024**2
print(((size+alignment-1)//alignment)*alignment)
PY
)
available=$(df -B1 --output=avail "$out_dir" | tail -1 | tr -d ' ')
((available > image_bytes + 2*1024**3)) || {
    echo "not enough free space for image and copy headroom" >&2; exit 2;
}
local_available=$(df -B1 --output=avail "$root/port/build/ps5" | tail -1 | tr -d ' ')
((local_available > image_bytes + 2*1024**3)) || {
    echo "not enough free space for local image staging" >&2; exit 2;
}

if [[ -e $local_building ]]; then
    [[ $(stat -c %s "$local_building") == "$image_bytes" ]] || {
        echo "staging image size does not match this build; inspect it: $local_building" >&2; exit 2;
    }
else
    python3 - "$local_building" "$image_bytes" <<'PY'
import os, sys
fd=os.open(sys.argv[1], os.O_CREAT|os.O_EXCL|os.O_RDWR, 0o644)
try:
    os.ftruncate(fd, int(sys.argv[2]))
finally:
    os.close(fd)
PY
    mkfs.exfat -c 32K -L "$title_id" "$local_building"
fi

loopdev=
mounted=
keep_local=0
cleanup() {
    if [[ -n ${loopdev:-} ]]; then
        [[ -z ${mounted:-} ]] || udisksctl unmount -b "$loopdev" --no-user-interaction >/dev/null 2>&1 || true
        udisksctl loop-delete -b "$loopdev" --no-user-interaction >/dev/null 2>&1 || true
    fi
}
trap cleanup EXIT

loopdev=$(udisksctl loop-setup --file="$local_building" --no-user-interaction | sed -n 's/.* as \(\/dev\/loop[0-9][0-9]*\)\./\1/p')
[[ -n $loopdev ]] || { echo "udisksctl did not return a loop device" >&2; exit 2; }
udisksctl mount -b "$loopdev" --no-user-interaction
mounted=$(findmnt -n -o TARGET -S "$loopdev")
[[ -n $mounted ]] || { echo "could not find mounted exFAT image" >&2; exit 2; }

echo "Copying native PS5 app to $mounted (includes the extracted game data)."
title_files=("$app/eboot.bin" "$app/sce_sys" "$app/sce_module")
[[ ! -f $app/BT4decomp.dat ]] || title_files+=("$app/BT4decomp.dat")
rsync -r --times --modify-window=2 --no-perms --no-owner --no-group \
    "${title_files[@]}" "$mounted/"
mkdir -p "$mounted/gamedata"
shopt -s dotglob nullglob
game_entries=("$app"/gamedata/*)
shopt -u dotglob nullglob
sync_pids=()
for entry in "${game_entries[@]}"; do
    rsync -r --times --modify-window=2 --no-perms --no-owner --no-group \
        "$entry" "$mounted/gamedata/" &
    sync_pids+=("$!")
done
sync_status=0
for pid in "${sync_pids[@]}"; do
    wait "$pid" || sync_status=1
done
((sync_status == 0)) || { echo "one or more game-data trees failed to copy" >&2; exit 2; }
[[ -f $mounted/eboot.bin && -f $mounted/sce_sys/param.json ]] || {
    echo "copied image is missing root-level title files" >&2; exit 2;
}
cmp "$app/eboot.bin" "$mounted/eboot.bin"
[[ ! -f $app/BT4decomp.dat ]] || cmp "$app/BT4decomp.dat" "$mounted/BT4decomp.dat"
python3 - "$mounted/sce_sys/param.json" "$title_id" <<'PY'
import json, sys
assert json.load(open(sys.argv[1], encoding="utf-8"))["titleId"] == sys.argv[2]
PY
sync
udisksctl unmount -b "$loopdev" --no-user-interaction
mounted=
udisksctl loop-delete -b "$loopdev" --no-user-interaction >/dev/null 2>&1 || true
if losetup -j "$local_building" | grep -q .; then
    echo "loop device remains attached; preserving local staging image at $local_building" >&2
    keep_local=1
fi
loopdev=

dump.exfat -d /eboot.bin "$local_building" >/dev/null
dump.exfat -d /sce_sys/param.json "$local_building" >/dev/null
[[ ! -f $app/BT4decomp.dat ]] || dump.exfat -d /BT4decomp.dat "$local_building" >/dev/null
# The destination is itself an exFAT volume. Sparse output files are not
# supported there, so copy the raw image sequentially instead of asking cp to
# seek over zero ranges (which made large images crawl on external HDDs).
dd if="$local_building" of="$building" bs=4M conv=fdatasync status=progress
truncate -s "$image_bytes" "$building"
sync
fsck.exfat -n "$building"
dump.exfat -d /eboot.bin "$building" >/dev/null
dump.exfat -d /sce_sys/param.json "$building" >/dev/null
[[ ! -f $app/BT4decomp.dat ]] || dump.exfat -d /BT4decomp.dat "$building" >/dev/null
mv -- "$building" "$output"
sha256sum "$output" > "$output.sha256"
if ((keep_local == 0)); then python3 - "$local_building" <<'PY'
import os, sys
os.unlink(sys.argv[1])
PY
fi
printf '\nCreated %s (%s bytes).\n' "$output" "$(stat -c %s "$output")"
if ((missing_count)); then
    printf 'Registration-test image only: %s fail-fast symbols remain; launching can crash.\n' "$missing_count" >&2
fi

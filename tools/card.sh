#!/usr/bin/env bash
# Files on the boot partition of the emulated SD card, as if it were in the card slot of your computer.
#   card.sh get NAME... | put NAME | del NAME
set -euo pipefail
export MTOOLS_SKIP_CHECK=1
cd /pi
start=$((8 << 20)) size=$((512 << 20))
partition="json:{'driver': 'raw', 'offset': $start, 'size': $size, 'file': {'driver': 'qcow2', 'file': {'driver': 'file', 'filename': 'card.qcow2'}}}"
tmp=$(mktemp -d -p /dev/shm)                            # in memory: about 80 MB, the rest of the partition is empty
trap 'rm -r "$tmp"' EXIT
qemu-img convert -O raw "$partition" "$tmp/now"
case $1 in
  get) shift; mcopy -n -o -i "$tmp/now" "${@/#/::}" . ;;
  put | del)
    cp --sparse=always "$tmp/now" "$tmp/new"
    if [ "$1" = put ]; then mcopy -o -i "$tmp/new" "$2" "::$2"; else mdel -i "$tmp/new" "::$2"; fi
    # Write only the blocks that changed back into the card
    /usr/bin/python3 -I - "$tmp" "$start" <<'PY'
import subprocess, sys
tmp, at, size, commands = sys.argv[1], int(sys.argv[2]), 65536, []
with open(f"{tmp}/now", "rb") as now, open(f"{tmp}/new", "rb") as new:
    while (a := now.read(size)):
        if (b := new.read(size)) != a:
            block = f"{tmp}/block{at}"
            with open(block, "wb") as f:
                f.write(b)
            commands += ["-c", f"write -q -s {block} {at} {size}"]
        at += size
if commands:
    subprocess.run(["qemu-io", "-f", "qcow2", *commands, "card.qcow2"], check=True)
PY
    ;;
esac

#!/usr/bin/env bash
# Part of the docker build: Debian's arm64 kernel, and an initramfs with the few drivers that QEMU's "virt" machine needs.
set -euo pipefail
cd /opt/virt
package=$(apt-cache depends linux-image-arm64:arm64 | sed -n 's/.*Depends: //p')
mkdir -p tmp root/bin root/modules root/proc root/sys root/dev root/new
chown _apt tmp
(cd tmp && apt-get download "$package" busybox-static:arm64 && for d in *.deb; do dpkg-deb -x "$d" x; done)
cp tmp/x/boot/vmlinuz-* Image
cp "$(find tmp/x -path '*bin/busybox' -type f)" root/bin/busybox
[ "$(head -c 4 root/bin/busybox | tail -c 3)" = ELF ] || { echo "busybox is not a program" >&2; exit 1; }
all=$(echo tmp/x/usr/lib/modules/* | cut -d' ' -f1)
[ -f "$all/modules.dep" ] || { depmod -b tmp/x/usr "$(basename "$all")" 2>/dev/null || true; }
/usr/bin/python3 -I - "$all" <<'PY'
import lzma, os, pathlib, sys
base = pathlib.Path(sys.argv[1])
wanted = "virtio_pci virtio_blk virtio_net virtio_gpu virtio_input evdev crc32c_generic ext4 vfat nls_cp437 nls_ascii nls_utf8 af_packet".split()
files = {p.name.split(".")[0].replace("-", "_"): p for p in base.rglob("*.ko*")}
def needs(p):   # "depends=" in the module itself, so that no modules.dep is needed
    data = lzma.open(p).read() if p.suffix == ".xz" else p.read_bytes()
    dep = [x for x in data.split(b"\0") if x.startswith(b"depends=")]
    return data, [d for d in dep[0][8:].decode().replace("-", "_").split(",") if d] if dep else []
order = []
def add(name):
    if name in order: return
    if name not in files: return print("built into the kernel:", name)
    data, dep = needs(files[name])
    for d in dep: add(d)
    if name not in order:
        order.append(name)
        open(f"/opt/virt/root/modules/{name}.ko", "wb").write(data)
for w in wanted: add(w)
open("/opt/virt/root/modules/order", "w").write("\n".join(order) + "\n")
print("drivers:", " ".join(order))
PY
install -m 755 virt-init.sh root/init
(cd root && find . | cpio -o -H newc --quiet | gzip -1) > initrd.gz
echo "$package" > version
rm -r tmp root
ls -l

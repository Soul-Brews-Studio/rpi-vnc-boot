#!/usr/bin/env bash
# Runs in the tool box as an ordinary user: official image in, our image out. It edits the two file systems inside the image
# file directly (mtools for the boot partition, debugfs for the root partition), so it needs no root, no mount, no emulator.
set -euo pipefail
export MTOOLS_SKIP_CHECK=1
from=/work/dl/$BASE_NAME out=/work/out/rpi-vnc-boot.img tmp=/work/build/image arm=/work/build/arm64
new=$out.part
mkdir -p /work/out "$tmp"

echo "1. compile the viewer, unpack the official image"
/lab/tools/compile.sh "$arm" > "$tmp/compiled.txt" & compile=$!
base=/work/build/base-${BASE_SHA256:0:12}.img                # unpacked once and never written to again
[ -f "$base" ] || { xz -dc -T0 --memlimit-mt-decompress=1GiB "$from" > "$base.part" && chmod 444 "$base.part" && mv "$base.part" "$base"; } & unpack=$!
wait $compile; wait $unpack
cp --sparse=always "$base" "$new" && chmod 644 "$new"

part() { sfdisk -J "$new" | python3 -Ic 'import json,sys; print(json.load(sys.stdin)["partitiontable"]["partitions"][int(sys.argv[1])]["start"] * 512)' "$1"; }
boot="$new@@$(part 0)" root="$new?offset=$(part 1)"
# The first start of Raspberry Pi OS gives the card a new disk ID, and writes it into cmdline.txt and fstab. The three reach the card
# seconds apart: a power cut in between, and it never finds its partitions again. The IDs of the file systems stay as they are.
name() { blkid -p --offset "$(part "$1")" -s UUID -o value "$new"; }
by_name=(-e "s#PARTUUID=[0-9a-f]+-01\b#UUID=$(name 0)#" -e "s#PARTUUID=[0-9a-f]+-02\b#UUID=$(name 1)#")

echo "2. root partition: the viewer, its libraries, two services, and links that switch other services off"
script=$tmp/debugfs.txt
: > "$script"
put() {   # FILE FOLDER NAME MODE
  printf 'cd %s\nwrite %s %s\nsif %s mode 0100%s\ncd /\n' "$2" "$1" "$3" "$3" "$4" >> "$script"
}
link() { printf 'symlink %s %s\n' "$1" "$2" >> "$script"; }
units=/etc/systemd/system
printf 'mkdir /opt/vnc-boot\nmkdir /opt/vnc-boot/lib\n' >> "$script"
put "$arm/vnc-boot" /opt/vnc-boot vnc-boot 755
for l in "$arm"/lib/*; do put "$l" /opt/vnc-boot/lib "$(basename "$l")" 644; done
for p in libvncclient1 liblzo2-2 libxkbcommon0; do           # whose they are, and under which licence
  put "/opt/arm64/root/usr/share/doc/$p/copyright" /opt/vnc-boot/lib "$p.copyright" 644
done
put /lab/LICENCES.md /opt/vnc-boot LICENCES.md 644
sed -n '\#^//#!q; s#^// \{0,1\}##p' /work/cat-lab/src/core/shapes.c > "$tmp/LICENCE-font.txt"       # of the letters: the comment at the top
put "$tmp/LICENCE-font.txt" /opt/vnc-boot LICENCE-font.txt 644
put /lab/image/etc/systemd/system/vnc-boot-wifi.service $units vnc-boot-wifi.service 644     # started by "vnc-boot setup" only
for u in vnc-boot.service vnc-boot-net.service; do
  put "/lab/image/etc/systemd/system/$u" $units "$u" 644
  link "$units/multi-user.target.wants/$u" "$units/$u"
done
put /lab/image/etc/ssh/sshd_config.d/10-vnc-boot.conf /etc/ssh/sshd_config.d 10-vnc-boot.conf 644
printf 'made by rpi-vnc-boot\n' > "$tmp/cloud-init.disabled"
put "$tmp/cloud-init.disabled" /etc/cloud cloud-init.disabled 644
# With the cable in and Wi-Fi, each card answers for its own address only. Else the picture may come through the air.
printf 'net.ipv4.conf.all.arp_ignore = 1\n' > "$tmp/sysctl.conf"
put "$tmp/sysctl.conf" /etc/sysctl.d 90-vnc-boot.conf 644
printf '[Main]\nMechanism=none\n' > "$tmp/swap.conf"
printf 'mkdir /etc/rpi/swap.conf.d\n' >> "$script"
put "$tmp/swap.conf" /etc/rpi/swap.conf.d vnc-boot.conf 644
# After the first start the boot partition is only read: nothing to repair after a power cut, and no check of it at every start
debugfs -R "dump /etc/fstab $tmp/fstab.old" "$root" 2>/dev/null
sed -E -e 's#^(PARTUUID=\S+-01\s+/boot/firmware\s+vfat\s+)defaults\s+0\s+2#\1defaults,ro  0  0#' "${by_name[@]}" "$tmp/fstab.old" > "$tmp/fstab"
[ "$(grep -cE '^UUID=\S+\s+(/boot/firmware\s+vfat\s+defaults,ro|/\s+ext4)\s' "$tmp/fstab")" = 2 ] || { echo "fstab is not as expected" >&2; exit 1; }
printf 'cd /etc\nrm fstab\n' >> "$script"
put "$tmp/fstab" /etc fstab 644
# "/usr did not change since /etc and /var were made": saves rebuilding the library and hardware lists at the first start
printf '# made by rpi-vnc-boot, see systemd-update-done.service(8)\n' > "$tmp/updated"
put "$tmp/updated" /etc .updated 644
put "$tmp/updated" /var .updated 644
grep -v '^#' /lab/image/services-off.txt | awk 'NF { print $1 }' | while read -r unit; do link "$units/$unit" /dev/null; done
link $units/default.target /usr/lib/systemd/system/multi-user.target
debugfs -w -f "$script" "$root" > "$tmp/debugfs.log" 2>&1
# debugfs goes on after an error, and says so only in its output
if grep -vE '^debugfs|^Allocated inode|^$' "$tmp/debugfs.log"; then echo "debugfs had errors, see above" >&2; exit 1; fi

echo "3. boot partition: vnc.txt, and a quiet start with our kitten"
mcopy -i "$boot" ::cmdline.txt "$tmp/cmdline.old" && mcopy -i "$boot" ::config.txt "$tmp/config.old"
# Boot messages go to the text console 3 instead of the screen. The serial port still has them. On the screen the kernel shows our kitten
# (tools/start-picture.c) until our program does, and what is left of the text console there has white paper (vt.default_...), as she has.
sed -E "${by_name[@]}" -e 's/console=tty1/console=tty3/' \
    -e 's/$/ quiet loglevel=3 vt.global_cursor_default=0 consoleblank=0 systemd.show_status=no systemd.getty_auto=no/' \
    -e 's/$/ fullscreen_logo=1 fullscreen_logo_name=catlab.tga vt.default_red=255 vt.default_grn=255 vt.default_blu=255/' \
    "$tmp/cmdline.old" > "$tmp/cmdline.txt"
grep -q ' root=UUID=' "$tmp/cmdline.txt" || { echo "cmdline.txt is not as expected" >&2; exit 1; }
# The display driver sets 256 MB aside for its pictures, and one of ours has 9. With that, Ubuntu ran out of memory at the start of a 3A+,
# and with cma-128 it did not: https://bugs.launchpad.net/bugs/2060300
sed '/^dtoverlay=vc4-kms-v3d$/a \
# rpi-vnc-boot: less memory for the display on the models that have 512 MB (3A+, and with it 3B+; Zero 2 W)\
[pi3+]\
dtparam=cma-128\
[pi02]\
dtparam=cma-128\
[all]' "$tmp/config.old" > "$tmp/config.new"
[ "$(grep -c '^dtparam=cma-128$' "$tmp/config.new")" = 2 ] || { echo "config.txt is not as expected" >&2; exit 1; }
{ cat "$tmp/config.new"; printf '\n# rpi-vnc-boot: no rainbow picture, no wait at the start\ndisable_splash=1\nboot_delay=0\n'; } > "$tmp/config.txt"
sed 's/$/\r/' /lab/image/boot/vnc.txt > "$tmp/vnc.txt"       # line ends that Windows, macOS and Linux all show well
mcopy -o -i "$boot" "$tmp/cmdline.txt" "$tmp/config.txt" "$tmp/vnc.txt" ::
# The kernel looks for her in the initramfs. It reads one archive after the other, so ours goes behind the one that is there
mkdir -p "$tmp/start/usr/lib/firmware" && cp "$arm/start.tga" "$tmp/start/usr/lib/firmware/catlab.tga"
(cd "$tmp/start" && echo usr/lib/firmware/catlab.tga | cpio -o -H newc -R 0:0 --quiet | gzip -9n) > "$tmp/start.gz"
for i in initramfs8 initramfs_2712; do
  mcopy -n -o -i "$boot" "::$i" "$tmp/$i" && truncate -s %4 "$tmp/$i" && cat "$tmp/start.gz" >> "$tmp/$i" && mcopy -o -i "$boot" "$tmp/$i" ::
done

echo "4. check the result"
python3 -Ic 'import sys; d = open(sys.argv[1], "rb").read()[18:]; n = len({d[i:i + 3] for i in range(0, len(d), 3)}); sys.exit(0 if n <= 224 else f"the kernel takes 224 colours, and our kitten has {n}")' "$arm/start.tga"
e2fsck -fn "$root" > "$tmp/fsck.log" 2>&1 || { cat "$tmp/fsck.log" >&2; exit 1; }
have() { debugfs -R "stat $1" "$root" 2>/dev/null | grep -q 'Inode:' || { echo "missing in the image: $1" >&2; exit 1; }; }
have /usr/share/common-licenses/GPL-3                        # that of the finished viewer
grep -q "SIL OPEN FONT LICENSE" "$tmp/LICENCE-font.txt" || { echo "the licence of the letters is not where it was" >&2; exit 1; }
have /usr/sbin/dhcpcd
have /usr/sbin/wpa_supplicant
have /usr/sbin/iw
for f in "$arm/vnc-boot" "$arm"/lib/*; do                    # every library that ours need: from us, or from Raspberry Pi OS
  aarch64-linux-gnu-readelf -d "$f" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p'
done | sort -u | while read -r l; do
  [ -f "$arm/lib/$l" ] && have "/opt/vnc-boot/lib/$l" || have "/usr/lib/aarch64-linux-gnu/$l"
done
aarch64-linux-gnu-readelf -d "$arm/vnc-boot" | grep -q '(RPATH)' || { echo "the viewer has no path to its libraries" >&2; exit 1; }
debugfs -R "dump /opt/vnc-boot/vnc-boot $tmp/readback" "$root" 2>/dev/null && cmp "$tmp/readback" "$arm/vnc-boot"
mv "$new" "$out"
{
  echo "from    $BASE_URL/$BASE_NAME"
  echo "sha256  $BASE_SHA256"
  echo "viewer  $(sha256sum < "$arm/vnc-boot" | cut -d' ' -f1)"
  echo "desktop https://github.com/Soul-Brews-Studio/rpi-vnc-baremetal/tree/$CAT_LAB"
  echo "image   $(sha256sum < "$out" | cut -d' ' -f1), $(stat -c %s "$out") bytes"
} | tee /work/out/rpi-vnc-boot.txt

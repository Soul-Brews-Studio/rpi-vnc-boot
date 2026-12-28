#!/usr/bin/env bash
# Runs in the tool box. Compiles vnc-boot for every 64-bit Pi (tuned for the slowest, the Pi 3) into the folder given. The desktop comes from
# Cat Lab OS, .work/cat-lab: six files, not changed, and its pictures.
set -euo pipefail
to=$1 cat=/work/cat-lab
mkdir -p "$to/lib" "$to/art"
for i in cable look connect alone; do
  [ "$to/art/$i.art" -nt "$cat/src/art/$i.jpg" ] || python3 -I "$cat/tools/make-art.py" "$cat/src/art/$i.jpg" "$to/art/$i.art"
done
# --disable-new-dtags: the path also counts for the libraries that libvncclient needs, not only for our own
aarch64-linux-gnu-gcc -std=gnu17 -O3 -mcpu=cortex-a53 -g -Wall -Wextra -Werror -Wno-stringop-truncation -Wno-format-truncation \
  -fstack-protector-strong -D_FORTIFY_SOURCE=3 -D_GNU_SOURCE -DRASPBERRY_PI_OS -I/usr/include/libdrm -I"$cat/src/core" -Wa,-I"$to/art" \
  -o "$to/vnc-boot.debug" /lab/src/*.c /lab/src/art.S "$cat"/src/core/{desk,shell,paint,shapes,cat,text}.c \
  -lvncclient -lgcrypt -lxkbcommon -ldrm -lz -lm -Wl,-rpath,/opt/vnc-boot/lib -Wl,--disable-new-dtags -Wl,-z,relro,-z,now
aarch64-linux-gnu-strip -o "$to/vnc-boot" "$to/vnc-boot.debug"
# Libraries that Raspberry Pi OS Lite does not have, from Debian's packages of the same release
for l in libvncclient.so.1 liblzo2.so.2 libxkbcommon.so.0; do
  cp -L "/opt/arm64/root/usr/lib/aarch64-linux-gnu/$l" "$to/lib/$l"
done
ls -l "$to" "$to/lib" | awk 'NF > 5 { print $5, $9 }'

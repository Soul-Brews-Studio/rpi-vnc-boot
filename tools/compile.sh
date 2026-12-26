#!/usr/bin/env bash
# Runs in the tool box. Compiles vnc-boot for every 64-bit Pi (tuned for the slowest, the Pi 3) into the folder given.
set -euo pipefail
to=$1
mkdir -p "$to/lib"
# --disable-new-dtags: the path also counts for the libraries that libvncclient needs, not only for our own
aarch64-linux-gnu-gcc -std=gnu17 -O3 -mcpu=cortex-a53 -g -Wall -Wextra -Werror -Wno-stringop-truncation -Wno-format-truncation \
  -fstack-protector-strong -D_FORTIFY_SOURCE=3 -D_GNU_SOURCE -I/usr/include/libdrm \
  -o "$to/vnc-boot.debug" /lab/src/*.c \
  -lvncclient -lgcrypt -lxkbcommon -ldrm -lz -lm -Wl,-rpath,/opt/vnc-boot/lib -Wl,--disable-new-dtags -Wl,-z,relro,-z,now
aarch64-linux-gnu-strip -o "$to/vnc-boot" "$to/vnc-boot.debug"
# Libraries that Raspberry Pi OS Lite does not have, from Debian's packages of the same release
for l in libvncclient.so.1 liblzo2.so.2 libxkbcommon.so.0; do
  cp -L "/opt/arm64/root/usr/lib/aarch64-linux-gnu/$l" "$to/lib/$l"
done
ls -l "$to" "$to/lib" | awk 'NF > 5 { print $5, $9 }'

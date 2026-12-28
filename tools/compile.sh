#!/usr/bin/env bash
# Runs in the tool box. Compiles vnc-boot for every 64-bit Pi (tuned for the slowest, the Pi 3) into the folder given. The desktop comes from
# Cat Lab OS, .work/cat-lab: six files, not changed, and its pictures.
set -euo pipefail
to=$1 cat=/work/cat-lab
mkdir -p "$to/lib" "$to/art"
for i in cable look connect alone; do
  python3 -I "$cat/tools/make-art.py" "$cat/src/art/$i.jpg" "$to/art/$i.art" & jobs+=($!)
done
for i in "${jobs[@]}"; do wait "$i"; done
desktop=("$cat"/src/core/{desk,shell,paint,shapes,cat,text}.c)
# The kitten for the kernel, drawn by the same code
{ aarch64-linux-gnu-gcc -std=gnu17 -O2 -Wall -Wextra -Werror -DRASPBERRY_PI_OS -I"$cat/src/core" -static -o "$to/start-picture" /lab/tools/start-picture.c "${desktop[@]}" -lz -lm \
  && qemu-aarch64 "$to/start-picture" > "$to/start.tga"; } & start=$!
# --disable-new-dtags: the path also counts for the libraries that libvncclient needs, not only for our own
# 843419 and 835769: two faults of the processor of the Pi 3. Compiler and linker keep away from them
aarch64-linux-gnu-gcc -std=gnu17 -O3 -mcpu=cortex-a53 -mfix-cortex-a53-835769 -g -Wall -Wextra -Werror -Wno-stringop-truncation -Wno-format-truncation \
  -fstack-protector-strong -D_FORTIFY_SOURCE=3 -D_GNU_SOURCE -DRASPBERRY_PI_OS -I/usr/include/libdrm -I"$cat/src/core" -Wa,-I"$to/art" \
  -o "$to/vnc-boot.debug" /lab/src/*.c /lab/src/art.S "${desktop[@]}" \
  -lvncclient -lgcrypt -lxkbcommon -ldrm -lz -lm -Wl,-rpath,/opt/vnc-boot/lib -Wl,--disable-new-dtags -Wl,-z,relro,-z,now,--fix-cortex-a53-843419,--fix-cortex-a53-835769
aarch64-linux-gnu-strip -o "$to/vnc-boot" "$to/vnc-boot.debug"
wait $start
# Libraries that Raspberry Pi OS Lite does not have, from Debian's packages of the same release
for l in libvncclient.so.1 liblzo2.so.2 libxkbcommon.so.0; do
  cp -L "/opt/arm64/root/usr/lib/aarch64-linux-gnu/$l" "$to/lib/$l"
done
ls -l "$to" "$to/lib" | awk 'NF > 5 { print $5, $9 }'

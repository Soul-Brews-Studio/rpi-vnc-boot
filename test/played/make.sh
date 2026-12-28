#!/usr/bin/env bash
# make.sh OUT CHECKER: the viewer for this computer, with played hardware (fake.c). CHECKER: address,undefined or thread
set -euo pipefail
cat=/work/cat-lab/src/core
gcc -std=gnu17 -O1 -g -fno-omit-frame-pointer -fsanitize="$2" -fno-sanitize-recover=undefined -Wall -Wextra -Wno-format-truncation -Wno-stringop-truncation \
  -Wno-maybe-uninitialized -D_GNU_SOURCE -DRASPBERRY_PI_OS -I/usr/include/libdrm -I"$cat" -Wa,-I/work/build/arm64/art \
  -o "$1" /lab/src/*.c /lab/src/art.S "$cat"/{desk,shell,paint,shapes,cat,text}.c /lab/test/played/fake.c \
  -Wl,--wrap=ioctl,--wrap=net_state,--wrap=net_still_ours,--wrap=find_servers,--wrap=screen_show -lvncclient -lgcrypt -lxkbcommon -ldrm -lz -lm -lpthread

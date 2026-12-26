#!/bin/busybox sh
# The first program on QEMU's "virt" machine: loads the drivers, then starts the image from the card as it is.
b=/bin/busybox
$b mount -t proc proc /proc; $b mount -t sysfs sys /sys; $b mount -t devtmpfs dev /dev
for m in $($b cat /modules/order); do $b insmod /modules/$m.ko || echo "no driver $m"; done
i=0; while [ ! -b /dev/vda2 ] && [ $i -lt 100 ]; do $b sleep 0.1; i=$((i + 1)); done
$b mount -t ext4 -o ro /dev/vda2 /new || exec $b sh
$b umount /proc /sys
$b mount --move /dev /new/dev
exec $b switch_root /new /sbin/init

#!/usr/bin/env bash
# Does what the Pi's firmware does, then becomes the Pi: takes kernel, initramfs, device tree and the kernel's command line
# from the boot partition of the SD card, as they are now. The card changes them itself on its first start.
#   power-on.sh raspi3b    a Raspberry Pi 3 with its own kernel
#   power-on.sh raspi3ap   a Raspberry Pi 3 Model A+, with 512 MB and a hub in its only USB socket
#   power-on.sh raspi4b    a Raspberry Pi 4 Model B with its own kernel; cable and keyboard on a USB port, see pi4-tree.py
#   power-on.sh virt       no Raspberry Pi: QEMU's general arm64 machine with Debian's kernel. The rest of the image is the same.
#                          It has a network card that notices the cable, and a display driver of the kind a real Pi has (KMS).
#   power-on.sh ... log    with the messages of the start on the screen
set -euo pipefail
machine=$1 log=${2:-}
cd /pi
IFS=x read -r width height < monitor
rm -f qmp.sock
/lab/tools/card.sh get cmdline.txt kernel8.img initramfs8 bcm2710-rpi-3-b.dtb bcm2710-rpi-3-b-plus.dtb bcm2711-rpi-4-b.dtb

# What QEMU needs and a real Pi must not have:
extra=(
  systemd.mask=fstrim.service                       # takes minutes on an emulated card
  systemd.default_device_timeout_sec=900            # on a busy computer the card may take longer than systemd waits
)
cmdline=$(tr -d '\n' < cmdline.txt)
if [ "$log" ]; then                                   # everything goes through the kernel's log: to the screen and to the serial port
  cmdline=$(sed -E 's/console=tty3/console=tty1/; s/ (quiet|loglevel=3|(fullscreen_logo|vt\.default_)[^ ]*)\b//g' <<< "$cmdline")
  extra+=(ignore_loglevel printk.devkmsg=on systemd.journald.forward_to_kmsg=1 systemd.journald.max_level_kmsg=info)
else
  extra+=(systemd.journald.forward_to_console=1)      # the log of the services goes to the serial port too
fi
if [ -f wifi ]; then                                  # two simulated radios, see radio.sh. The unit goes in through the kernel's command line
  cp /lab/tools/radio.sh .                            # wifi.txt: name and password of the access point
  /lab/tools/card.sh put radio.sh; /lab/tools/card.sh put wifi.txt
  unit=$(printf '[Unit]\nDefaultDependencies=no\nRequiresMountsFor=/boot/firmware\nBefore=vnc-boot-net.service vnc-boot.service\n[Service]\nType=oneshot\nRemainAfterExit=yes\nExecStart=/bin/bash /boot/firmware/radio.sh\n' | base64 -w0)
  extra+=("systemd.set_credential_binary=systemd.extra-unit.radio.service:$unit" systemd.wants=radio.service)
fi
case $machine in raspi3ap) memory=512M ;; raspi4b) memory=2G ;; *) memory=1G ;; esac
options=(
  -m $memory -smp 4 -accel tcg,thread=multi -netdev tap,id=cable,ifname=tap0,script=no,downscript=no
  -serial file:serial.log -no-reboot -display none -vnc "$([ ! -f /pi/only ] || echo 127.0.0.1):1,share=force-shared" -qmp unix:qmp.sock,server=on,wait=off
)
case $machine in
  raspi3b | raspi3ap | raspi4b)
    port=() never=
    case $machine in
      raspi3b) tree=bcm2710-rpi-3-b.dtb serial=ttyAMA1 ;;
      raspi3ap)
        tree=bcm2710-rpi-3-b-plus.dtb serial=ttyAMA1  # the firmware takes this one for the A+ too: Raspberry Pi OS has none of its own
        never=,bcm2835_power_driver_init              # QEMU's A+ has not the registers that this driver looks at, and it stops halfway
        extra+=(cma=128M)                             # what config.txt asks for on this model
        port=(-device usb-hub,port=1) ;;              # the "cable" goes to the access point, see radio.sh: a real one has no use for it
      raspi4b)
        tree=bcm2711-rpi-4-b.dtb serial=ttyAMA1
        python3 -I /lab/tools/pi4-tree.py "$tree"
        # QEMU's Pi 4 has no hardware random numbers. Without them the first start of Raspberry Pi OS stops halfway through giving
        # the card its own disk ID. A second archive behind the first one: the start-up script reads every file in conf/conf.d
        mkdir -p more/conf/conf.d
        echo 'ln -sf urandom /dev/hwrng' > more/conf/conf.d/qemu
        truncate -s %512 initramfs8
        (cd more && find . | cpio -o -H newc --quiet) >> initramfs8 ;;
    esac
    extra+=(
      console="$serial,115200"                          # the serial port
      initcall_blacklist=bcm2835_wdt_driver_init$never      # QEMU resets the Pi as soon as anything starts the watchdog
      dwc_otg.fiq_fsm_enable=0 dwc_otg.lpm_enable=0   # QEMU's USB has no fast interrupts
      bcm2708_fb.fbwidth=$width bcm2708_fb.fbheight=$height bcm2708_fb.fbdepth=32    # on a real Pi the firmware asks the monitor
    )
    options+=(
      -M "$machine" -kernel kernel8.img -initrd initramfs8 -dtb "$tree"
      -drive if=sd,format=qcow2,file=card.qcow2,cache=unsafe
      "${port[@]}" -device usb-net,netdev=cable,mac=00:00:5e:00:53:01 -device usb-kbd,id=keyboard -device usb-tablet,id=tablet
    ) ;;
  virt)
    extra+=(console=ttyAMA0,115200)
    options+=(
      -M virt -cpu cortex-a72 -kernel /opt/virt/Image -initrd /opt/virt/initrd.gz
      -drive if=none,id=card,format=qcow2,file=card.qcow2,cache=unsafe -device virtio-blk-pci,drive=card
      -device virtio-net-pci,netdev=cable,mac=00:00:5e:00:53:01,romfile=
      -device virtio-gpu-pci,"xres=$width,yres=$height" -device virtio-keyboard-pci -device virtio-tablet-pci
    ) ;;
esac
exec qemu-system-aarch64 "${options[@]}" -append "$cmdline ${extra[*]}" > qemu.log 2>&1

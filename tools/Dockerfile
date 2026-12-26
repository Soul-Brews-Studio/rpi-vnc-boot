# The tool box of rpi-vnc-boot. Nothing gets installed on the host, and only the three libraries in /opt/arm64 go into the
# Pi image. Debian 13 "trixie", the same release as the Raspberry Pi OS image, so that library versions fit.
FROM debian:trixie-slim@sha256:faa19aad47c2bab02ff384beff2e98af8a452d6a089015a639b502e123d48979
RUN dpkg --add-architecture arm64 && apt-get update \
 && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      qemu-system-arm qemu-utils qemu-user novnc websockify \
      mtools e2fsprogs fdisk xz-utils \
      gcc libc6-dev gcc-aarch64-linux-gnu libc6-dev-arm64-cross libvncserver-dev:arm64 libxkbcommon-dev:arm64 libdrm-dev:arm64 zlib1g-dev:arm64 \
      tigervnc-standalone-server tigervnc-tools openbox python3-tk fonts-tlwg-loma-ttf hsetroot xinput x11-xserver-utils python3 python3-pil fonts-dejavu-core \
      avahi-daemon dnsmasq-base cpio iproute2 procps file binutils-aarch64-linux-gnu \
 && mkdir -p /opt/arm64/debs && cd /opt/arm64/debs && chown _apt . \
 && apt-get download libvncclient1:arm64 liblzo2-2:arm64 libxkbcommon0:arm64 \
 && for d in *.deb; do dpkg-deb -x "$d" /opt/arm64/root; done \
 && rm -rf /var/lib/apt/lists/*
# For QEMU's "virt" machine only: Debian's kernel, because the Pi's has no driver for that hardware
COPY virt-kernel.sh virt-init.sh /opt/virt/
RUN apt-get update && /opt/virt/virt-kernel.sh && rm -rf /var/lib/apt/lists/*
ENV HOME=/tmp MTOOLS_SKIP_CHECK=1
WORKDIR /lab

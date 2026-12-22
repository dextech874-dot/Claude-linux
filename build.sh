#!/bin/bash
# Construye claude.iso (i686): kernel Linux con configuración propia + BusyBox.
set -euo pipefail
BB=1.36.1
W=$PWD/work; mkdir -p "$W/root" "$W/iso/boot/grub"; cd "$W"

# Ultimo kernel LTS publicado en kernel.org
URL=$(curl -fsSL https://www.kernel.org/releases.json | jq -r '[.releases[]|select(.moniker=="longterm")][0].source')
curl -fsSL "$URL" -o linux.tar.xz
curl -fsSL "https://busybox.net/downloads/busybox-$BB.tar.bz2" -o busybox.tar.bz2
mkdir -p linux busybox
tar xf linux.tar.xz -C linux --strip-components=1
tar xf busybox.tar.bz2 -C busybox --strip-components=1

cd linux
make ARCH=i386 defconfig
scripts/config --set-str LOCALVERSION "-claude" --set-str DEFAULT_HOSTNAME claude \
  -e BLK_DEV_INITRD -e DEVTMPFS
make ARCH=i386 olddefconfig
make ARCH=i386 -j"$(nproc)" bzImage
cp arch/x86/boot/bzImage ..

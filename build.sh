#!/bin/bash
# claude.iso (i686): kernel Linux propio + programas de Alpine + Claude Desktop.
set -euo pipefail
{
[ "$(id -u)" = 0 ] || exec sudo bash "$0"
test -s shell.c || { echo "FALTA el archivo shell.c"; exit 1; }
SRC=$PWD
OUT=$PWD/claude.iso
W=$PWD/work; R=$W/root
mkdir -p "$R" "$W/iso/boot/grub" "$W/linux"; cd "$W"

# 1. Kernel
URL=$(curl -fsSL https://www.kernel.org/releases.json | jq -r '[.releases[]|select(.moniker=="longterm")][0].source')
curl -fsSL "$URL" -o linux.tar.xz
tar xf linux.tar.xz -C linux --strip-components=1
cd linux
make ARCH=i386 defconfig
scripts/config --set-str LOCALVERSION "-claude" --set-str DEFAULT_HOSTNAME claude \
  -e BLK_DEV_INITRD -e DEVTMPFS -e INPUT_EVDEV -e FB -e SYSFB_SIMPLEFB \
  -e DRM -e DRM_FBDEV_EMULATION -e DRM_SIMPLEDRM -e DRM_BOCHS \
  -e DRM_CIRRUS_QEMU -e DRM_VMWGFX -e FRAMEBUFFER_CONSOLE
make ARCH=i386 olddefconfig
make ARCH=i386 -j"$(nproc)" bzImage
cp arch/x86/boot/bzImage "$W/iso/boot/vmlinuz"
cd "$W"

# 2. Sistema base y programas
BASE=https://dl-cdn.alpinelinux.org/alpine/latest-stable/releases/x86
FILE=$(curl -fsSL $BASE/latest-releases.yaml | grep -o 'alpine-minirootfs-[0-9.]*-x86\.tar\.gz' | head -n1)
curl -fsSL "$BASE/$FILE" -o rootfs.tar.gz
tar xzf rootfs.tar.gz -C "$R"
cp /etc/resolv.conf "$R/etc/resolv.conf"
mount -t proc proc "$R/proc"
mount --bind /dev "$R/dev"
chroot "$R" /sbin/apk add --no-cache xorg-server xinit eudev \
  xf86-input-libinput xf86-video-vesa xf86-video-fbdev \
  font-misc-misc font-cursor-misc xterm pcmanfm mousepad dillo ca-certificates

# 3. Escritorio
chroot "$R" /sbin/apk add --no-cache --virtual .build gcc musl-dev libx11-dev
sed 's/"poweroff"}/"poweroff -f"}/' "$SRC/shell.c" > "$R/tmp/shell.c"
chroot "$R" /usr/bin/gcc -std=gnu11 -Os /tmp/shell.c -o /usr/bin/claude-shell -lX11
chroot "$R" /sbin/apk del .build
rm "$R/tmp/shell.c"
umount "$R/dev" "$R/proc"

printf '%s\n' '#!/bin/sh' \
  'export PATH=/usr/sbin:/usr/bin:/sbin:/bin HOME=/root LANG=en_US.UTF-8' \
  'mount -t proc proc /proc' \
  'mount -t sysfs sys /sys' \
  'mount -t devtmpfs dev /dev' \
  'mkdir -p /dev/pts /dev/shm /run' \
  'mount -t devpts devpts /dev/pts' \
  'mount -t tmpfs tmpfs /dev/shm' \
  'udevd --daemon' \
  'udevadm trigger --action=add' \
  'udevadm settle' \
  'ifconfig eth0 up && udhcpc -i eth0 -b' \
  'cd /root' \
  'xinit /usr/bin/claude-shell -- :0 vt1' \
  'echo "El escritorio se cerro. Error: /var/log/Xorg.0.log"' \
  'exec setsid cttyhack sh' > "$R/init"
chmod +x "$R/init"

# 4. ISO
(cd "$R" && find . | cpio -o -H newc | gzip -9 > "$W/iso/boot/initrd.gz")
printf '%s\n' 'set timeout=3' \
  'insmod all_video' \
  'set gfxmode=1024x768,800x600,auto' \
  'set gfxpayload=keep' \
  'menuentry "Claude Linux" {' \
  '  linux /boot/vmlinuz quiet' \
  '  initrd /boot/initrd.gz' \
  '}' > iso/boot/grub/grub.cfg
grub-mkrescue -o "$OUT" iso
test -s "$OUT"
ls -lh "$OUT"
}

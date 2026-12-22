#!/bin/bash
# Construye claude.iso (i686): kernel Linux con configuración propia + BusyBox.
set -euo pipefail
{
OUT=$PWD/claude.iso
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
cp arch/x86/boot/bzImage ../iso/boot/vmlinuz

cd ../busybox
make defconfig
sed -i 's/.*CONFIG_STATIC[= ].*/CONFIG_STATIC=y/; s/^CONFIG_TC=y/# CONFIG_TC is not set/' .config
sed -i 's/^CONFIG_EXTRA_CFLAGS=.*/CONFIG_EXTRA_CFLAGS="-m32"/; s/^CONFIG_EXTRA_LDFLAGS=.*/CONFIG_EXTRA_LDFLAGS="-m32"/' .config
make -j"$(nproc)"
make CONFIG_PREFIX="$W/root" install

cd ../root
mkdir -p proc sys dev tmp
printf '%s\n' '#!/bin/sh' \
  'mount -t proc proc /proc' \
  'mount -t sysfs sys /sys' \
  'mount -t devtmpfs dev /dev' \
  'clear' \
  'echo "Bienvenido a Claude Linux $(uname -r)"' \
  'exec setsid cttyhack sh' > init
chmod +x init
find . | cpio -o -H newc -R 0:0 | gzip -9 > ../iso/boot/initrd.gz

printf '%s\n' 'set timeout=3' \
  'menuentry "Claude Linux" {' \
  '  linux /boot/vmlinuz quiet' \
  '  initrd /boot/initrd.gz' \
  '}' > ../iso/boot/grub/grub.cfg
grub-mkrescue -o "$OUT" ../iso
test -s "$OUT"
ls -lh "$OUT"
}

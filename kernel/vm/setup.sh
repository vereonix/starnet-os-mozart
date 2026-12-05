# Job: make the work disk once (format it, put Alpine on it, install the build tools). Run again, it only adds
# what is missing. The packages were agreed with Vereonix on 2 Dec (Alpine 3.24, about 182 MB; dtc-dev and libfdt,
# 0.1 MB, came in as the emulator's need).
PKGS="build-base gcc-arm-none-eabi binutils-arm-none-eabi bison flex bc perl linux-headers openssl-dev openssl coreutils findutils diffutils grep sed gawk tar xz gzip e2fsprogs python3 ncurses-dev util-linux kmod cpio meson ninja-build glib-dev pixman-dev libslirp-dev zlib-dev dtc dtc-dev libfdt"
if ! mount /dev/vda /w 2>/dev/null; then
  say "formatting the work disk"
  apk add -q e2fsprogs || die "no e2fsprogs"
  mkfs.ext4 -q -F -L kbuild /dev/vda && mount /dev/vda /w || die "the disk would not format"
fi
if [ ! -x /w/root/bin/busybox ]; then
  say "putting Alpine on the work disk"
  mkdir -p /w/root && get minirootfs /tmp/mr.tgz && tar xzf /tmp/mr.tgz -C /w/root || die "the mini system would not unpack"
fi
umount /w; work || die "the work disk did not come up"
say "installing the build tools"
chroot /w/root /bin/sh -c "ln -sfn /var/cache/apk /etc/apk/cache; apk update -q && apk add -q $PKGS" || die "the packages would not install"
say "$(chroot /w/root apk info | wc -l) packages, $(chroot /w/root arm-none-eabi-gcc -dumpversion) arm compiler, disk $(df -h /w | awk 'NR==2{print $3" used of "$2}')"

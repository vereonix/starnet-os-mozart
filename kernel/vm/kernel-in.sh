# Inside the work disk's Alpine: the kernel built from the Leo Revival Project's tree (commit 17e4827, Linux 7.1.6)
# with Starnet's files laid over it (kernel/src), Starnet OS as its /init, then Starnet's loader put in
# front of it. Sends back starnet-mozart.bin (for the phone, once flashed: not yet), starnet-hd2.bin (for
# qemu-hd2), the plain zImage and trees, the config and the build's log.
export ARCH=arm CROSS_COMPILE=arm-none-eabi- KBUILD_BUILD_USER=starnet KBUILD_BUILD_HOST=kbuild
S=/src/linux O=/src/out
mkdir -p /src && cd /src || die "no /src"
if [ ! -f $S/.unpacked ]; then
  say "unpacking the kernel source (Leo Revival Project, 17e4827)"
  rm -rf $S && mkdir -p $S
  wget -q -O- "http://$H/f/leo-linux" | tar xz --strip-components=1 -C $S || die "the source would not unpack"
  touch $S/.unpacked
fi
cd $S
wget -q -O /tmp/src.tar "http://$H/tar/src" && tar xf /tmp/src.tar -C $S || die "Starnet's files would not lay over"
# Starnet's patches to the kernel's own files (3 Dec): each kept as applied inside the tree, so a changed patch
# takes the old one off first and an unchanged one is left alone
mkdir -p $S/.starnet-applied
for p in brcmfmac-2010-firmware pinctrl-qsd8250-bank6 pinctrl-qsd8250-level msm-proc_comm-timeout pinctrl-qsd8250-direct reset-qcom-pcom-noradio ci-hdrc-msm-vbus-always brcmfmac-per-chan-info g-serial-composite i2c-qsd8250-pin-mux brcmfmac-native-80211; do
  getk patches/$p.patch /tmp/$p.patch
  cmp -s /tmp/$p.patch $S/.starnet-applied/$p.patch && continue
  if [ -f $S/.starnet-applied/$p.patch ]; then patch -p1 -R -s -f -d $S < $S/.starnet-applied/$p.patch >/src/patch.log 2>&1 || die "patch $p would not come off: $(tail -3 /src/patch.log)"; fi
  patch -p1 -s -f -d $S < /tmp/$p.patch >/src/patch.log 2>&1 || die "patch $p would not go on: $(tail -3 /src/patch.log)"
  cp /tmp/$p.patch $S/.starnet-applied/$p.patch
  say "patch $p on"
done
grep -q 'starnet/' drivers/Makefile || printf 'obj-y\t\t\t\t+= starnet/\n' >> drivers/Makefile
grep -q 'htc-mozart' arch/arm/boot/dts/qcom/Makefile || printf 'dtb-$(CONFIG_ARCH_QCOM) += qcom-qsd8250-htc-mozart.dtb qcom-qsd8250-starnet-hd2.dtb\n' >> arch/arm/boot/dts/qcom/Makefile
# the HD2 test tree with the Mozart's WiFi pins, charger and battery link (4 Dec), for the moz job
grep -q 'starnet-hd2m' arch/arm/boot/dts/qcom/Makefile || printf 'dtb-$(CONFIG_ARCH_QCOM) += qcom-qsd8250-starnet-hd2m.dtb\n' >> arch/arm/boot/dts/qcom/Makefile

get init /src/starnet-init
chmod 755 /src/starnet-init
# the WiFi chip's firmware and radio settings (NVRAM), the Mozart's own from its ROM (3 Dec), under the names
# brcmfmac asks for; laid in kbuild\rom on the PC, which stays off the share. Since 8 Dec the firmware is the one
# Windows Phone really loads, 4.218.234.15, cut out of bcmsddhd.dll (rtecdc1.bin, used until then, is a factory
# test build that never joined a network; kept as brcmfmac4329-sdio-mfgtest-4.218.234.4.bin)
mkdir -p /src/fw
for f in brcmfmac4329-sdio.bin brcmfmac4329-sdio.txt; do wget -q -O /src/fw/$f "http://$H/rom/$f" || die "no $f in kbuild\\rom"; done
cat > /src/initramfs.list <<'EOF'
dir /dev 0755 0 0
nod /dev/console 0600 0 0 c 5 1
dir /proc 0755 0 0
dir /sys 0755 0 0
dir /tmp 1777 0 0
dir /lib 0755 0 0
dir /lib/firmware 0755 0 0
dir /lib/firmware/brcm 0755 0 0
file /lib/firmware/brcm/brcmfmac4329-sdio.bin /src/fw/brcmfmac4329-sdio.bin 0644 0 0
file /lib/firmware/brcm/brcmfmac4329-sdio.txt /src/fw/brcmfmac4329-sdio.txt 0644 0 0
file /init /src/starnet-init 0755 0 0
EOF
# a WiFi network built into the image (4 Dec), for the Mozart's first start: Starnet OS there cannot be told a
# password (no touch driver) or keep one (the card is locked), so it uses /etc/starnet/wifi when its settings device
# gives none (os/wifi.c). The block is the one Setup-Handset-WiFi.cmd wrote on the PC's own disk
# (kernel/wifi-block.mjs): it holds the network's key, so only its name is ever said here, and the kernel
# and the NBH made with it must stay off the share
rm -f /src/fw/wifi.blk
if wget -q -O /src/fw/wifi.blk "http://$H/secret/wifi" 2>/dev/null && [ "$(wc -c < /src/fw/wifi.blk)" = 512 ]; then
  printf 'dir /etc 0755 0 0\ndir /etc/starnet 0755 0 0\nfile /etc/starnet/wifi /src/fw/wifi.blk 0600 0 0\n' >> /src/initramfs.list
  W="$(dd if=/src/fw/wifi.blk bs=1 skip=8 count=32 2>/dev/null | tr -d '\000')"
  say "A WIFI NETWORK IS BUILT IN: \"$W\". This kernel and any NBH made from it hold its key: keep them on this PC"
  printf '%s' "$W" > /src/wifi-built-in		# its name, for the dark job to know what to expect
else
  rm -f /src/fw/wifi.blk /src/wifi-built-in
  say "no WiFi network built in (none laid by Setup-Handset-WiFi.cmd)"
fi
# the cable over WiFi's key (6 Dec, os/cable.c): made on the PC's own disk and kept there
# (kbuild\secret\cable.key); with it Starnet OS listens on TCP 8795 for whoever proves it holds the key. Never said here
rm -f /src/fw/cable.key
if wget -q -O /src/fw/cable.key "http://$H/secret/cable" 2>/dev/null && [ "$(wc -c < /src/fw/cable.key)" = 65 ]; then
  grep -q '^dir /etc/starnet ' /src/initramfs.list || printf 'dir /etc 0755 0 0\ndir /etc/starnet 0755 0 0\n' >> /src/initramfs.list
  printf 'file /etc/starnet/cable-key /src/fw/cable.key 0600 0 0\n' >> /src/initramfs.list
  say "THE CABLE OVER WIFI IS BUILT IN (TCP 8795, with this PC's key): keep this kernel and its NBH on this PC"
else
  rm -f /src/fw/cable.key
  say "no cable over WiFi built in (no key)"
fi
# this kernel's version (8 Dec, kbuild.mjs /release): its number and when it was made, which Starnet OS shows on the
# lock screen as SOS <n>. With no number (an older kbuild.mjs, or its versions.json unreadable) the build goes on without one
rm -f /src/fw/release
if wget -q -O /src/fw/release "http://$H/release" 2>/dev/null && head -1 /src/fw/release | grep -qE '^[0-9]+$'; then
  grep -q '^dir /etc/starnet ' /src/initramfs.list || printf 'dir /etc 0755 0 0\ndir /etc/starnet 0755 0 0\n' >> /src/initramfs.list
  printf 'file /etc/starnet/release /src/fw/release 0644 0 0\n' >> /src/initramfs.list
  say "THIS IS SOS $(head -1 /src/fw/release).0, made $(sed -n 2p /src/fw/release)"
else
  rm -f /src/fw/release
  say "no version number (kbuild.mjs gave none)"
fi
say "Starnet OS for /init:$(wc -c < /src/starnet-init) bytes; WiFi firmware $(wc -c < /src/fw/brcmfmac4329-sdio.bin) and NVRAM $(wc -c < /src/fw/brcmfmac4329-sdio.txt)"

say "configuring: qsd8250_defconfig, then starnet.config"
mkdir -p $O
make -s O=$O qsd8250_defconfig >/src/config.log 2>&1 || die "qsd8250_defconfig: $(tail -3 /src/config.log)"
scripts/kconfig/merge_config.sh -m -O $O $O/.config arch/arm/configs/starnet.config >>/src/config.log 2>&1 || die "merge: $(tail -3 /src/config.log)"
make -s O=$O olddefconfig >>/src/config.log 2>&1 || die "olddefconfig: $(tail -3 /src/config.log)"
# every line of starnet.config must have come through as asked
miss=0
while read -r l; do
  case "$l" in
    CONFIG_*=*) k=${l%%=*}; grep -qxF "$l" $O/.config || { say "  not as asked: $l (got: $(grep -E "^$k=|^# $k is not set" $O/.config || echo nothing))"; miss=$((miss+1)); } ;;
    "# CONFIG_"*" is not set") k=${l#\# }; k=${k%% *}; grep -qE "^$k=" $O/.config && { say "  not as asked: $l (got: $(grep -E "^$k=" $O/.config))"; miss=$((miss+1)); } ;;
  esac
done < arch/arm/configs/starnet.config
say "config: $miss lines not as asked"

say "building on $(nproc) cores"
T0=$(date +%s)
if ! make -j$(nproc) O=$O zImage qcom/qcom-qsd8250-htc-mozart.dtb qcom/qcom-qsd8250-starnet-hd2.dtb qcom/qcom-qsd8250-starnet-hd2m.dtb >/src/build.log 2>&1; then
  grep -E 'error|Error' /src/build.log | head -20 | while read -r l; do say "  $l"; done
  put /src/build.log build.log
  die "the kernel did not build"
fi
say "built in $(( $(date +%s) - T0 )) s: zImage $(wc -c < $O/arch/arm/boot/zImage) bytes"
grep -E 'warning:' /src/build.log | grep -E 'starnet' | head -10 | while read -r l; do say "  $l"; done

B=$O/arch/arm/boot D=$B/dts/qcom
getk shim.S /src/shim.S
for b in mozart:qcom-qsd8250-htc-mozart starnet-hd2:qcom-qsd8250-starnet-hd2 starnet-hd2m:qcom-qsd8250-starnet-hd2m; do
  n=${b%%:*} t=${b#*:}
  cat $B/zImage $D/$t.dtb > /src/zImage-$n
  z=$(wc -c < /src/zImage-$n)
  arm-none-eabi-gcc -c -march=armv7-a -mfpu=vfpv3 -mfloat-abi=softfp -Wa,--defsym,SIZE=$z -o /src/shim-$n.o /src/shim.S || die "the loader would not assemble"
  arm-none-eabi-objcopy -O binary /src/shim-$n.o /src/shim-$n.bin
  [ "$(wc -c < /src/shim-$n.bin)" = 8192 ] || die "the loader is not 8192 bytes"
  cat /src/shim-$n.bin /src/zImage-$n > /src/starnet-${n#starnet-}.bin
  say "starnet-${n#starnet-}.bin: $(wc -c < /src/starnet-${n#starnet-}.bin) bytes (loader 8192, kernel and tree $z)"
done
cp $O/.config /src/kernel.config
put /src/starnet-mozart.bin starnet-mozart.bin
put /src/starnet-hd2.bin starnet-hd2.bin
put /src/starnet-hd2m.bin starnet-hd2m.bin
put $B/zImage zImage
put $D/qcom-qsd8250-htc-mozart.dtb qcom-qsd8250-htc-mozart.dtb
put $D/qcom-qsd8250-starnet-hd2.dtb qcom-qsd8250-starnet-hd2.dtb
put $D/qcom-qsd8250-starnet-hd2m.dtb qcom-qsd8250-starnet-hd2m.dtb
put /src/kernel.config kernel.config
put $O/System.map System.map
put /src/build.log build.log
put /src/config.log config.log
say "kernel $(strings $O/vmlinux | grep -m1 'Linux version' | cut -c1-90)"

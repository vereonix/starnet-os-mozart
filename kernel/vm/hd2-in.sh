# Inside the work disk's Alpine: qemu-hd2 (HTC-Leo-Revival-Project, commit bb53b5b) built for arm only, with no
# screen window, VNC or downloads, then two boots of starnet-hd2.bin. Each boot: wait for Starnet OS to say
# READY on the first serial port, take pictures of the screen, press keys, take more. Sends back the logs and
# the pictures (PPM). The emulator is AI written and unreviewed by its own author's words: a pass here is a
# pass on its model of the HD2, not on any phone.
Q=/src/qemu-hd2/src/qemu
# Starnet's patch to the emulator's WiFi chip (3 Dec): when it changes, the old one comes off, the new one goes on,
# and the emulator is built again (only the changed file and the link)
getk patches/qemu-hd2-bcm4329.patch /src/qemu-hd2-bcm4329.patch
if [ -f /src/qemu-hd2/.unpacked ] && ! cmp -s /src/qemu-hd2-bcm4329.patch /src/qemu-hd2/.starnet-bcm4329.patch; then
  if [ -f /src/qemu-hd2/.starnet-bcm4329.patch ]; then patch -p1 -R -s -f -d /src/qemu-hd2 < /src/qemu-hd2/.starnet-bcm4329.patch >/src/patch.log 2>&1 || die "the old emulator patch would not come off: $(tail -3 /src/patch.log)"; fi
  patch -p1 -s -f -d /src/qemu-hd2 < /src/qemu-hd2-bcm4329.patch >/src/patch.log 2>&1 || die "the emulator patch would not go on: $(tail -3 /src/patch.log)"
  cp /src/qemu-hd2-bcm4329.patch /src/qemu-hd2/.starnet-bcm4329.patch
  if [ -x $Q/build/qemu-system-arm ]; then
    say "the emulator's WiFi chip patched: building it again"
    cd $Q/build && ninja -j4 qemu-system-arm >/src/hd2-build.log 2>&1 || { put /src/hd2-build.log hd2-build.log; die "build: $(grep -m3 -E 'error' /src/hd2-build.log | tr '\n' ' ')"; }
  fi
fi
if [ ! -x $Q/build/qemu-system-arm ]; then
  if [ ! -f /src/qemu-hd2/.unpacked ]; then
    say "unpacking qemu-hd2 (bb53b5b)"
    rm -rf /src/qemu-hd2 && mkdir -p /src/qemu-hd2
    wget -q -O- "http://$H/f/qemu-hd2" | tar xz --strip-components=1 -C /src/qemu-hd2 || die "qemu-hd2 would not unpack"
    touch /src/qemu-hd2/.unpacked
    patch -p1 -s -f -d /src/qemu-hd2 < /src/qemu-hd2-bcm4329.patch >/src/patch.log 2>&1 || die "the emulator patch would not go on: $(tail -3 /src/patch.log)"
    cp /src/qemu-hd2-bcm4329.patch /src/qemu-hd2/.starnet-bcm4329.patch
  fi
  if [ ! -f $Q/subprojects/keycodemapdb/README ]; then      # GitHub's archive leaves QEMU's subprojects out
    mkdir -p $Q/subprojects/keycodemapdb
    wget -q -O- "http://$H/f/keycodemapdb" | tar xz --strip-components=1 -C $Q/subprojects/keycodemapdb || die "keycodemapdb would not unpack"
  fi
  # configure insists on installing QEMU's Python tooling (its test scripts, not the emulator), which needs pip
  # from the internet: skipped, so nothing more is downloaded
  sed -i 's|pythondeps.toml tooling \|\| exit 1|pythondeps.toml tooling \|\| echo "tooling skipped"|' $Q/configure
  # and its floating point tests want another subproject (berkeley-softfloat-3): the tests are left out
  grep -q '^subdir_done()' $Q/tests/fp/meson.build || sed -i '1i subdir_done()' $Q/tests/fp/meson.build
  say "configuring qemu-hd2"
  rm -rf $Q/build && mkdir -p $Q/build && cd $Q/build
  ../configure --target-list=arm-softmmu --disable-download --disable-docs --disable-werror --disable-gtk --disable-sdl \
    --disable-vnc --disable-opengl --disable-xen --disable-kvm --disable-tools --disable-guest-agent --disable-rust \
    --disable-plugins --enable-slirp --enable-fdt=system >/src/hd2-configure.log 2>&1 || { put /src/hd2-configure.log hd2-configure.log; die "configure: $(tail -5 /src/hd2-configure.log | tr '\n' ' ')"; }
  say "building qemu-hd2 (4 at a time, to stay inside 2 GB)"
  T0=$(date +%s)
  ninja -j4 qemu-system-arm >/src/hd2-build.log 2>&1 || { put /src/hd2-build.log hd2-build.log; die "build: $(grep -m3 -E 'error' /src/hd2-build.log | tr '\n' ' ')"; }
  say "qemu-hd2 built in $(( $(date +%s) - T0 )) s"
fi
E=$Q/build/qemu-system-arm
R=/src/hd2 && rm -rf $R && mkdir -p $R
getk vm/qmp.py $R/qmp.py
getk vm/mknand.py $R/mknand.py
cp /src/starnet-hd2.bin $R/ 2>/dev/null || die "no starnet-hd2.bin: run the kernel job first"
dd if=/dev/zero of=$R/sd.img bs=1M count=64 2>/dev/null
# WiFi (3 Dec): Starnet OS's remembered network laid in the card's settings block as Starnet OS itself writes it
# (wifi.c: "STARNET1", the name, open, no key, the FNV-1a sum), so it joins the emulator's open access point,
# HD2-QEMU, by itself at the start, as the phone will join the house's once it has been told the password once
cat > $R/seed.py <<'EOF'
import struct, sys
b = bytearray(512); b[0:8] = b"STARNET1"; n = b"HD2-QEMU"; b[8:8 + len(n)] = n; b[41] = 1
h = 2166136261
for x in b[0:76]: h = ((h ^ x) * 16777619) & 0xffffffff
struct.pack_into("<I", b, 76, h)
f = open(sys.argv[1], "r+b"); f.seek(64 * 1048576 - 1048576); f.write(b); f.close()
EOF
python3 -I $R/seed.py $R/sd.img || die "could not lay the remembered network"

# one boot: $1 its name, the rest how the OS image is given
boot() {
  n=$1; shift
  rm -f $R/qmp.sock
  # the WiFi chip's network: QEMU's own, as 10.0.3.x so that 10.0.2.2 is still the PC (kbuild.mjs, the stand-in)
  $E -M htcleo "$@" -drive if=sd,format=raw,file=$R/sd.img -nic user,net=10.0.3.0/24 -display none \
    -serial file:$R/$n-uart1.log -serial file:$R/$n-ramcon.log -qmp unix:$R/qmp.sock,server=on,wait=off \
    -d guest_errors,unimp -D $R/$n-qemu.log >$R/$n-stdout.log 2>&1 &
  P=$!
  i=0
  while [ $i -lt 240 ] && kill -0 $P 2>/dev/null && ! grep -q 'READY' $R/$n-uart1.log $R/$n-ramcon.log 2>/dev/null; do sleep 1; i=$((i+1)); done
  if grep -q READY $R/$n-uart1.log $R/$n-ramcon.log 2>/dev/null; then say "$n: Starnet OS READY after $i s of the emulator"; else say "$n: no READY after $i s"; fi
  sleep 3
  python3 -I $R/qmp.py $R/qmp.sock screendump $R/$n-1-ready.ppm
  # WiFi (3 Dec): Starnet OS on the remembered network (its line "WIFI 5 <address>"), then the stand-in station
  # asked over it; kbuild.mjs counts the asks
  a0=$(wget -q -O- "http://$H/asks" || echo 0); j=0
  while [ $j -lt 150 ] && kill -0 $P 2>/dev/null && ! grep -aq 'WIFI 5 ' $R/$n-uart1.log; do sleep 1; j=$((j+1)); done
  if grep -aq 'WIFI 5 ' $R/$n-uart1.log; then say "$n: WiFi joined after $j more s: $(grep -a 'WIFI 5 ' $R/$n-uart1.log | head -1)"; else say "$n: WiFi not joined after $j s"; fi
  sleep 15
  say "$n: the stand-in station was asked $(( $(wget -q -O- "http://$H/asks" || echo 0) - a0 )) times over the WiFi"
  python3 -I $R/qmp.py $R/qmp.sock screendump $R/$n-1-wifi.ppm
  if [ "$n" = bios ]; then
    python3 -I $R/qmp.py $R/qmp.sock key f1; sleep 4; python3 -I $R/qmp.py $R/qmp.sock screendump $R/$n-2-windows-key.ppm
    python3 -I $R/qmp.py $R/qmp.sock key esc; sleep 3; python3 -I $R/qmp.py $R/qmp.sock key pgup; sleep 1; python3 -I $R/qmp.py $R/qmp.sock screendump $R/$n-3-back-volume.ppm
    python3 -I $R/qmp.py $R/qmp.sock key home; sleep 3; python3 -I $R/qmp.py $R/qmp.sock screendump $R/$n-4-home-key.ppm
    # the battery through the gauge and the light through the MicroP chip: a charger in (amber), then full (green)
    python3 -I $R/qmp.py $R/qmp.sock qom-set /machine cable usb; sleep 12; python3 -I $R/qmp.py $R/qmp.sock screendump $R/$n-5-charging.ppm
    python3 -I $R/qmp.py $R/qmp.sock qom-set /machine battery-capacity 100; sleep 12; python3 -I $R/qmp.py $R/qmp.sock screendump $R/$n-6-full.ppm
    grep -a 'htcleo-microp: cmd 0x51' $R/$n-qemu.log | sort | uniq -c | while read -r l; do say "  the light was told: $l"; done
  fi
  python3 -I $R/qmp.py $R/qmp.sock quit; sleep 1; kill $P 2>/dev/null; wait $P 2>/dev/null
  for f in $R/$n-*; do put $f hd2-$(basename $f); done
  grep -aE 'STARNET|SCREEN|INPUTS|LIGHT|STORE|READY|MOTOR|BATTERY|bootloader.s screen|microp|battery|Run /init|Kernel panic|Unable to|Oops' $R/$n-uart1.log | head -30 | while read -r l; do say "  $l"; done
  grep -aE 'brcmf|mmc1|WIFI|NET [0-9]|sdio|wlan0|firmware' $R/$n-uart1.log | head -40 | while read -r l; do say "  $l"; done
}
boot bios -bios $R/starnet-hd2.bin
python3 -I $R/mknand.py $R/starnet-hd2.bin $R/nand.img | while read -r l; do say "$l"; done
boot nand -drive if=mtd,format=raw,file=$R/nand.img

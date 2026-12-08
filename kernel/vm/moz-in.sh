# Inside the work disk's Alpine (4 Dec 2026): a copy of the built qemu-hd2 with moz/qemu-hd2-mozart.patch on, started
# with -M htcleo,mozart=on: the WiFi chip's power on GPIO 127 and its interrupt on GPIO 37, a TPS65200 charger chip
# on the I2C bus, the battery's readings over HTC's DEX link. starnet-hd2m.bin (the HD2 test tree with those three as
# the Mozart's tree has them) is booted once as the SPL's hand-off; then a cable is put in, the cell filled, made too
# hot, and the cable taken out, each checked in the kernel's and Starnet OS's lines on the first serial port and in
# what the stand-ins logged. /src/qemu-hd2 itself is never touched. A pass is the drivers against stand-ins made from
# the Mozart's ROM and TI's datasheet, not the Mozart.
Q0=/src/qemu-hd2/src/qemu
T=/src/qemu-hd2-moz
Q=$T/src/qemu
[ -x $Q0/build/qemu-system-arm ] || die "qemu-hd2 is not built: run the hd2 job first"
getk moz/qemu-hd2-mozart.patch /src/qemu-hd2-mozart.patch
if [ ! -x $Q/build/qemu-system-arm ] || ! cmp -s /src/qemu-hd2-mozart.patch $T/.starnet-mozart.patch || [ $Q0/build/qemu-system-arm -nt $Q/build/qemu-system-arm ]; then
  say "copying the built emulator and patching in the Mozart's stand-ins"
  rm -rf $T && mkdir -p $T/src && cp -a $Q0 $T/src/ || die "the emulator would not copy"
  patch -p1 -s -f -d $T < /src/qemu-hd2-mozart.patch >/src/moz-patch.log 2>&1 || die "the Mozart patch would not go on: $(tail -3 /src/moz-patch.log)"
  cp /src/qemu-hd2-mozart.patch $T/.starnet-mozart.patch
  T0=$(date +%s)
  cd $Q/build && ninja -j4 qemu-system-arm >/src/moz-build.log 2>&1 || { put /src/moz-build.log moz-build.log; die "build: $(grep -m3 -E 'error' /src/moz-build.log | tr '\n' ' ')"; }
  say "the copy built again in $(( $(date +%s) - T0 )) s"
fi
grep -aq 'htcleo-tps65200' $Q/build/qemu-system-arm || die "the copy was built without the patch"
E=$Q/build/qemu-system-arm
R=/src/moz && rm -rf $R && mkdir -p $R
getk vm/qmp.py $R/qmp.py
cp /src/starnet-hd2m.bin $R/ 2>/dev/null || die "no starnet-hd2m.bin: run the kernel job first"
dd if=/dev/zero of=$R/sd.img bs=1M count=64 2>/dev/null
# Starnet OS's remembered network on the card, as vm/hd2-in.sh lays it, so it joins the emulator's access point by itself
cat > $R/seed.py <<'EOF'
import struct, sys
b = bytearray(512); b[0:8] = b"STARNET1"; n = b"HD2-QEMU"; b[8:8 + len(n)] = n; b[41] = 1
h = 2166136261
for x in b[0:76]: h = ((h ^ x) * 16777619) & 0xffffffff
struct.pack_into("<I", b, 76, h)
f = open(sys.argv[1], "r+b"); f.seek(64 * 1048576 - 1048576); f.write(b); f.close()
EOF
python3 -I $R/seed.py $R/sd.img || die "could not lay the remembered network"

q() { python3 -I $R/qmp.py $R/qmp.sock "$@"; }
n() { grep -ac "$1" $R/uart1.log; }                             # the kernel's lines and Starnet OS's, on the first serial port
m() { grep -ac "$1" $R/qemu.log; }                              # what the stand-ins logged
upto() { k=0; while [ $k -lt $2 ] && [ "$(n "$1")" -le "$3" ]; do sleep 1; k=$((k+1)); done; [ "$(n "$1")" -gt "$3" ]; }
ok=0; bad=0
check() { if [ "$2" = 0 ]; then ok=$((ok+1)); say "ok    $1"; else bad=$((bad+1)); say "FAIL  $1"; fi; }
finish() {
  q quit 2>/dev/null; sleep 1; kill $P 2>/dev/null; wait $P 2>/dev/null
  for f in $R/*.log $R/*.ppm; do [ -f "$f" ] && put "$f" "moz-$(basename "$f")"; done
  grep -aE 'tps65200|charger|battery|DEX|POWER |LIGHT|BATTERY|brcmf|mmc1|WIFI 5|wlan0|READY|Kernel panic|Oops|nobody cared' $R/uart1.log | head -60 | while read -r l; do say "  $l"; done
  grep -a 'htcleo-tps65200' $R/qemu.log | head -40 | while read -r l; do say "  $l"; done
  say "  the radio side was asked for the battery $(m 'htcleo-dex: cmd 0x8a') times, refused $(m 'htcleo-dex: .* refused')"
  grep -a 'htcleo-microp: cmd 0x51' $R/qemu.log | uniq -c | while read -r l; do say "  the light was told: $l"; done
  say "$ok passed, $bad failed"
  [ $bad = 0 ] || die "$bad failed"
}

# started with no cable in (the emulator starts with one). The WiFi chip's network: QEMU's own, as 10.0.3.x so that 10.0.2.2 is still the PC (kbuild.mjs, the stand-in station)
$E -M htcleo,mozart=on,cable=none -bios $R/starnet-hd2m.bin -drive if=sd,format=raw,file=$R/sd.img -nic user,net=10.0.3.0/24 -display none \
  -serial file:$R/uart1.log -serial file:$R/ramcon.log -qmp unix:$R/qmp.sock,server=on,wait=off \
  -d guest_errors,unimp -D $R/qemu.log >$R/stdout.log 2>&1 &
P=$!
i=0
while [ $i -lt 240 ] && kill -0 $P 2>/dev/null && ! grep -q READY $R/uart1.log 2>/dev/null; do sleep 1; i=$((i+1)); done
grep -q READY $R/uart1.log; check "Starnet OS READY ($i s of the emulator)" $?
[ $bad = 0 ] || finish

# the charger chip
n 'charger chip TPS65200, id 0x01' >/dev/null; check "the charger driver found the chip at 0x6A" $?
grep -a 'htcleo-tps65200: reg' $R/qemu.log | head -1 | grep -q 'reg 0x04 = 0x50$'; check "its first write is CONFIG_D, 0x50, as the ROM's driver (the chip takes it only first)" $?
[ "$(m 'REFUSED')" = 0 ]; check "the chip refused no write" $?
m 'reg 0x0f = 0x01' >/dev/null && m 'reg 0x01 = 0x29' >/dev/null && m 'reg 0x0b = 0xbf' >/dev/null && m 'reg 0x0c = 0xff' >/dev/null && m 'reg 0x0d = 0xff' >/dev/null && m 'reg 0x03 = 0x93' >/dev/null
check "set up as the ROM's driver does: 0x0F 0x01, CONFIG_A 0x29, the masks BF FF FF; CONFIG_C 0x83 with our TERM_EN" $?

# the battery over DEX
n 'battery over DEX: [0-9]* mV' >/dev/null; check "the battery driver got a reading from the radio side over DEX" $?
n 'battery over DEX: 38[0-9][0-9] mV, -1[0-9][0-9] mA, 25.0 C, 7[2-6]%' >/dev/null; check "and scaled it right: about 3854 mV, 150 mA out, 25.0 C, 75%" $?
[ "$(m 'htcleo-dex: .* refused')" = 0 ]; check "the radio side refused nothing" $?
n '^LIGHT yes, BATTERY 7[2-6]' >/dev/null; check "Starnet OS reads the battery: 75%" $?
upto '^POWER 7[2-6] BATTERY' 70 0; check "with no cable: on the battery, not charging" $?
n 'charger: no cable' >/dev/null; check "the charger driver says no cable" $?
m 'reg 0x00 = 0x2b' >/dev/null; check "it asked the chip to charge all the same (CONTROL 0x2B), which is how a cable is noticed" $?

# WiFi on the Mozart's pins
j=0; while [ $j -lt 150 ] && kill -0 $P 2>/dev/null && ! grep -aq 'WIFI 5 ' $R/uart1.log; do sleep 1; j=$((j+1)); done
grep -aq 'WIFI 5 10\.0\.3\.' $R/uart1.log; check "WiFi joined with its power on GPIO 127 and its interrupt on GPIO 37 ($j more s): $(grep -a 'WIFI 5 ' $R/uart1.log | head -1)" $?
a0=$(wget -q -O- "http://$H/asks" || echo 0); sleep 15; a1=$(wget -q -O- "http://$H/asks" || echo 0)
[ $((a1 - a0)) -ge 1 ]; check "the stand-in station asked over it ($((a1 - a0)) times in 15 s)" $?
[ "$(grep -a 'nobody cared' $R/uart1.log | grep -vc 'irq 58:')" = 0 ]; check "no interrupt left unanswered (but the USB one, 58, which the emulator never clears: known since 2 Dec)" $?
q screendump $R/1-on-battery.ppm

# a cable in: a USB port
c=$(n 'charger: charging (limit 500 mA, to 4200 mV, battery 25.0 C)'); q qom-set /machine cable usb
upto 'charger: charging (limit 500 mA, to 4200 mV, battery 25.0 C)' 45 $c; check "a cable in: charging within 45 s, 500 mA, to 4.20 V" $?
m 'charging at 500 mA (cable 1)' >/dev/null; check "the chip gives the cell 500 mA" $?
m 'reg 0x02 = 0x63' >/dev/null; check "CONFIG_B 0x63: a 500 mA limit and 4.20 V, the ROM's own value for a USB port" $?
upto '^POWER [0-9]* CHARGING' 70 0; check "Starnet OS says CHARGING" $?
sleep 6; q screendump $R/2-charging.ppm
n 'battery over DEX' >/dev/null; d0=$(m 'htcleo-dex: cmd 0x8a'); sleep 12; d1=$(m 'htcleo-dex: cmd 0x8a')
[ $((d1 - d0)) -le 12 ]; check "the radio side is asked now and then, not flooded ($((d1 - d0)) times in 12 s)" $?
grep -a 'htcleo-dex: cmd 0x8a' $R/qemu.log | tail -1 | grep -q ', [45][0-9][0-9] mA'; check "the cell is taking about 500 mA" $?

# too hot: about 61 C
c=$(n 'charger: cable in, not charging'); q qom-set /machine battery-temp-raw 700
upto 'charger: cable in, not charging' 45 $c; check "the battery at 61 C: the charger is stopped within 45 s" $?
grep -a 'htcleo-tps65200: charging at' $R/qemu.log | tail -1 | grep -q 'at 0 mA'; check "the chip gives the cell nothing" $?
upto '^POWER [0-9]* HELD' 70 0; check "Starnet OS says NOT CHARGING" $?
c=$(n 'charger: charging (limit 500 mA, to 4200 mV'); q qom-set /machine battery-temp-raw 2048
upto 'charger: charging (limit 500 mA, to 4200 mV' 45 $c; check "cool again: charging again" $?

# full
c=$(n 'charger: full'); q qom-set /machine battery-capacity 100
upto 'charger: full' 45 $c; check "the cell full: the chip ends the charge and the driver says full" $?
upto '^POWER \(9[5-9]\|100\) FULL' 70 0; check "Starnet OS says BATTERY FULL" $?
sleep 6; q screendump $R/3-full.ppm

# the cable out
c=$(n 'charger: no cable'); p=$(n '^POWER [0-9]* BATTERY'); q qom-set /machine cable none
upto 'charger: no cable' 45 $c; check "the cable out: noticed within 45 s" $?
upto '^POWER [0-9]* BATTERY' 70 $p; check "Starnet OS is back on the battery" $?

# 8 Dec, last as it ends the emulator: the power key (F12 here) held 11 s. Starnet OS shows its count from 3 s and
# switches off at 10; the kernel asks DEX 0x14 first, as Windows does (dex-battery.c), which this stand-in refuses,
# then proc_comm's POWER_DOWN, which the emulator's modem takes as the power going: it stops by itself. PS_HOLD, the
# step after, is not reached here (the emulator would stop on it too: htcleo.c, pin 25)
n 'switch off by DEX 0x14 and restart by pin 25' >/dev/null; check "the DEX driver took the switch off and restart (starnet,ps-hold-pin 25)" $?
n 'power-key-off: holding .* 12 s' >/dev/null; check "the kernel's own 12 s switch off listens to the power key" $?
q hold f12 11000
upto 'POWER HELD: switching off at 10 s' 8 0; check "held 3 s: Starnet OS shows its count" $?
sleep 1; q screendump $R/4-count.ppm
upto 'starnet: switching off as Windows does: DEX 0x14' 12 0; check "held 10 s: Starnet OS switches off and the kernel asks DEX 0x14" $?
k=0; while [ $k -lt 8 ] && ! grep -aq 'htcleo-dex: cmd 0x14 .*refused' $R/qemu.log; do sleep 1; k=$((k+1)); done
m 'htcleo-dex: cmd 0x14 .*refused' >/dev/null; check "the DEX command went to the radio side as 0x14 (refused by this stand-in)" $?
upto 'still on after DEX 0x14 (it said no); asking proc_comm' 8 0; check "a no taken in time, then proc_comm's POWER_DOWN" $?
k=0; while [ $k -lt 15 ] && kill -0 $P 2>/dev/null; do sleep 1; k=$((k+1)); done
! kill -0 $P 2>/dev/null; check "the emulator stopped: switched off ($k s after)" $?
[ "$(grep -ac 'scheduling while atomic\|BUG:\|Kernel panic' $R/uart1.log)" = 0 ]; check "no BUG, panic or sleep with interrupts off on the way down" $?
finish

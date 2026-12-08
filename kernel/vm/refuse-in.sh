# Inside the work disk's Alpine (5 Dec 2026). The HTC 7 Mozart's radio side, at its first start that evening, marked
# every proc_comm command done and said no to every clock and every pin, so I2C (the charger), both SD controllers
# (WiFi, the hidden card) and USB never came up. The mend: the kernel sets them itself, its clocks in the clock
# controller (drivers/starnet/qsd8250-direct-clk.c) and its pins in the pin setup blocks
# (patches/pinctrl-qsd8250-direct.patch), as the Mozart's own bootloader does. Here starnet-hd2m.bin is started in the
# copy of qemu-hd2 that has moz/qemu-hd2-mozart.patch on, with -M htcleo,mozart=on,pcom=refuses: a radio side that
# says no to the same commands and logs each no, and logs what the kernel then writes to the clock controller and the
# pin setup blocks. Checked: the no's came and were seen; each part came up all the same (the charger on I2C and a
# charge, the card, WiFi joined and the stand-in station asked, USB's controller); the clock words and owner bits
# read back over QMP. /src/qemu-hd2 itself is never touched. A pass is against a stand-in: the emulator runs a device
# whether its clock is on or not, so what this proves is what the kernel writes, not that the Mozart takes it.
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
grep -aq 'noanswer or refuses' $Q/build/qemu-system-arm || die "the copy was built without the refuses mode"
E=$Q/build/qemu-system-arm
R=/src/refuse && rm -rf $R && mkdir -p $R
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
rd() { q hmp "xp /1wx $1" | awk '{print $2}' | tr -d '\r'; }      # a word of the machine's, as the kernel left it
n() { grep -ac "$1" $R/uart1.log; }                             # the kernel's lines and Starnet OS's
m() { grep -ac "$1" $R/qemu.log; }                              # what the stand-ins logged
upto() { k=0; while [ $k -lt $2 ] && [ "$(n "$1")" -le "$3" ]; do sleep 1; k=$((k+1)); done; [ "$(n "$1")" -gt "$3" ]; }
bits() { [ $(( $1 & $2 )) = $(( $2 )) ]; }
ok=0; bad=0
check() { if [ "$2" = 0 ]; then ok=$((ok+1)); say "ok    $1"; else bad=$((bad+1)); say "FAIL  $1"; fi; }
finish() {
  q quit 2>/dev/null; sleep 1; kill $P 2>/dev/null; wait $P 2>/dev/null
  for f in $R/*.log $R/*.ppm; do [ -f "$f" ] && put "$f" "refuse-$(basename "$f")"; done
  grep -aE 'qsd8250-direct-clk|pinctrl|proc_comm|probe.*failed|Failed to|tps65200|charger|mmc[01]|mmcblk|brcmf|STORE|WIFI 5|RADIO|READY|Kernel panic|Oops|nobody cared|msm_hsusb|ci_hdrc|pcom-usb|[Gg]adget|g_serial|UDC' $R/uart1.log | awk '!seen[$0]++' | head -70 | while read -r l; do say "  $l"; done
  say "  the radio side said no $(m 'htcleo-pcom: no to') times: $(grep -a 'htcleo-pcom: no to' $R/qemu.log | sed 's/.*command \([0-9]*\).*/\1/' | sort -n | uniq -c | tr '\n' ' ' | tr -s ' ')"
  grep -a 'htcleo-clkctl' $R/qemu.log | awk '!seen[$0]++' | head -30 | while read -r l; do say "  $l"; done
  grep -a 'htcleo-tlmm' $R/qemu.log | awk '!seen[$0]++' | head -40 | while read -r l; do say "  $l"; done
  say "$ok passed, $bad failed"
  [ $bad = 0 ] || die "$bad failed"
}

$E -M htcleo,mozart=on,cable=none,pcom=refuses -bios $R/starnet-hd2m.bin -drive if=sd,format=raw,file=$R/sd.img -nic user,net=10.0.3.0/24 -display none \
  -serial file:$R/uart1.log -serial file:$R/ramcon.log -qmp unix:$R/qmp.sock,server=on,wait=off \
  -d guest_errors,unimp -D $R/qemu.log >$R/stdout.log 2>&1 &
P=$!
i=0
while [ $i -lt 240 ] && kill -0 $P 2>/dev/null && ! grep -q READY $R/uart1.log 2>/dev/null; do sleep 1; i=$((i+1)); done
grep -q READY $R/uart1.log; check "Starnet OS READY with a radio side that says no ($i s of the emulator)" $?
[ $bad = 0 ] || finish

# the no's, as on the Mozart
[ "$(m 'htcleo-pcom: no to command 20 ')" -gt 0 ]; check "the radio side said no to clocks ($(m 'htcleo-pcom: no to command 20 ') enables)" $?
[ "$(m 'htcleo-pcom: no to command 37 ')" -gt 0 ]; check "and to pins ($(m 'htcleo-pcom: no to command 37 ') TLMM_CONFIG_EX)" $?
n 'proc_comm: the radio side answered all [0-9]* commands: [0-9]* yes, [1-9][0-9]* no' >/dev/null; check "the kernel counts them as no's, not as answers: $(grep -a 'proc_comm: the radio side answered' $R/uart1.log | head -1 | sed 's/.*proc_comm: //')" $?

# the clocks set here
n 'qsd8250-direct-clk.*at start: ena ' >/dev/null; check "the clock driver read the clock controller at start: $(grep -a 'at start: ena ' $R/uart1.log | head -1 | sed 's/.*at start: //')" $?
for c in '9 (i2c)' '19 (sdc1)' '21 (sdc2)'; do
  n "clock $c: the radio side said no, switched on here" >/dev/null; check "clock $c: switched on in the clock controller" $?
done
[ "$(grep -a 'probe' $R/uart1.log | grep -a 'failed with error' | grep -acE 'a9900000|a0300000|a0400000|a0800000')" = 0 ]; check "no probe of I2C, the two SD controllers or USB failed (on the Mozart all four did, -5)" $?
[ "$(n 'Failed to enable clock')" = 0 ]; check "no clock failed to come on" $?

# what each clock was for
n 'charger chip TPS65200, id 0x01' >/dev/null; check "I2C up: the charger chip found at 0x6A" $?
n 'battery over DEX: [0-9]* mV' >/dev/null; check "the battery read over DEX as before" $?
grep -aq 'STORE /dev/mmcblk0' $R/uart1.log; check "the card up on SD 2: $(grep -a 'STORE ' $R/uart1.log | head -1)" $?
j=0; while [ $j -lt 150 ] && kill -0 $P 2>/dev/null && ! grep -aq 'WIFI 5 ' $R/uart1.log; do sleep 1; j=$((j+1)); done
grep -aq 'WIFI 5 10\.0\.3\.' $R/uart1.log; check "WiFi up on SD 1 and joined ($j more s): $(grep -a 'WIFI 5 ' $R/uart1.log | head -1)" $?
a0=$(wget -q -O- "http://$H/asks" || echo 0); sleep 15; a1=$(wget -q -O- "http://$H/asks" || echo 0)
[ $((a1 - a0)) -ge 1 ]; check "the stand-in station asked over it ($((a1 - a0)) times in 15 s)" $?

# the pins set here
n 'every pin set here from now on' >/dev/null; check "the pin driver took the radio side's no and set pins itself" $?
m 'htcleo-tlmm: pin 37 config 0x0c1 ' >/dev/null; check "the WiFi's interrupt pin 37 set as the tree says: an input, pulled down (config 0x0c1)" $?
m 'htcleo-tlmm: pin 127 config 0x0c0 ' >/dev/null; check "the WiFi's power pin 127 set: a plain pin, no pull (config 0x0c0)" $?
o2=$(rd 0xa8f00504); bits "$o2" 0x200000; check "pin 37 owned by this side: bit 21 of 0xA8F00504 ($o2)" $?
o6=$(rd 0xa8e00124); bits "$o6" 0x20; check "pin 127 owned by this side: bit 5 of 0xA8E00124 ($o6)" $?

# the clock words: what the kernel wrote (the stand-in logs each write), then what they hold now. The SD card's and
# I2C's drivers switch their clocks off when idle (seen in the first run, 6 Dec), and a clock found off at the start
# is switched off again here, so the end state is not "all on"
m 'htcleo-clkctl: GLBL_CLK_ENA = 0x00000180' >/dev/null; check "SD 1 and SD 2 switched on together in GLBL_CLK_ENA (bits 7 and 8)" $?
m 'htcleo-clkctl: I2C_NS = 0x00000a00' >/dev/null; check "the I2C clock's NS written 0xa00: root and branch on, from the crystal" $?
s1=$(rd 0xa86000a4); s1m=$(rd 0xa86000a0); bits "$s1" 0xa00; check "SD 1's NS on now, WiFi in use ($s1, MD $s1m)" $?
[ $(( $s1 & 7 )) = 1 ]; check "and on PLL1, a fast rate for WiFi, since PLL1 read as 768 MHz" $?
e=$(rd 0xa8600000); s2=$(rd 0xa86000ac); i2=$(rd 0xa8600064)
[ $(( ($e >> 8) & 1 )) = $(( ($s2 >> 11) & 1 )) ] && [ $(( ($e >> 8) & 1 )) = $(( ($s2 >> 9) & 1 )) ]
check "SD 2 on or off in both its words alike, never half (GLBL_CLK_ENA $e, NS $s2)" $?
say "  now: I2C NS $i2, SD 2 NS $s2 MD $(rd 0xa86000a8), GLBL_CLK_ENA $e"

# USB: the controller's probe now gets past the reset the radio side refuses (patches/reset-qcom-pcom-noradio.patch)
# and asks for its core clock, which is set here
n 'pcom-usb-reset: the radio side would not reset USB' >/dev/null; check "USB's reset: the radio side's no taken as done" $?
n 'clock 36 (usb_hs): the radio side said no, switched on here' >/dev/null; check "USB's core clock switched on here" $?
m 'htcleo-clkctl: USB_HS_NS = 0x00000b41' >/dev/null && m 'htcleo-clkctl: GLBL_CLK_ENA_2 = 0x00000080' >/dev/null
check "with the HD2's own words: NS 0xb41 and bit 7 of GLBL_CLK_ENA_2 (now NS $(rd 0xa86003e8), ENA_2 $(rd 0xa8600220))" $?
# (g_serial first says "couldn't find an available UDC", before the controller is up, then binds once it is)
n 'g_serial ready' >/dev/null; check "the USB serial gadget bound to the controller: $(grep -a 'g_serial ready' $R/uart1.log | head -1 | sed 's/^\[[ 0-9.]*\] //')" $?
# the cable taken as always in (6 Dec, patches/ci-hdrc-msm-vbus-always.patch): on the Mozart the radio side senses
# the cable, so the controller is told it is in and connects at once, as it does here
n 'USB cable taken as always in' >/dev/null; check "the USB controller told a cable is in, as the Mozart's tree now asks" $?

# and a charge, which needs I2C all the way
c=$(n 'charger: charging (limit 500 mA, to 4200 mV'); q qom-set /machine cable usb
upto 'charger: charging (limit 500 mA, to 4200 mV' 45 $c; check "a cable in: charging within 45 s, over the I2C the kernel clocked itself" $?
[ "$(grep -a 'nobody cared' $R/uart1.log | grep -vc 'irq 58:')" = 0 ]; check "no interrupt left unanswered (but the USB one, 58, known since 2 Dec)" $?
sleep 6; q screendump $R/1-lock.ppm
finish

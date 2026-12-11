# Inside the work disk's Alpine (8 Dec 2026): the Mozart's touch driver (drivers/starnet/cy8c-touch.c) against a stand-in
# for its Cypress TrueTouch chip, made from what the Mozart's ROM's touch driver does (touch/qemu-hd2-cypress.patch,
# after moz/qemu-hd2-mozart.patch, on a copy of the emulator in /src/qemu-hd2-touch: /src/qemu-hd2 and the moz job's
# copy are never touched). Its own test tree, qcom-qsd8250-starnet-hd2t.dts (the hd2m tree with the touch chip as the
# Mozart's tree has it), is built here from the last kernel job's build. Two starts: the first with the chip's
# interrupt working (the lock screen swiped open, a sideways swipe, the three touch keys, a finger sliding off the
# screen onto them, one between two keys), the second with its interrupt pin dead from the first, for the driver's
# way round that. Vereonix, 8 Dec: "get the touch sceen working. I currently can't get passed the lock screen."
# A pass is the driver against a stand-in, not the Mozart.
export ARCH=arm CROSS_COMPILE=arm-none-eabi-
Q0=/src/qemu-hd2/src/qemu
T=/src/qemu-hd2-touch
Q=$T/src/qemu
S=/src/linux O=/src/out
[ -x $Q0/build/qemu-system-arm ] || die "qemu-hd2 is not built: run the hd2 job first"
[ -f $O/arch/arm/boot/zImage ] || die "no kernel built: run the kernel job first"
grep -q ' cy_probe$' $O/System.map || die "the last kernel build has no touch driver: run the kernel job first"
getk moz/qemu-hd2-mozart.patch /src/touch-moz.patch
getk touch/qemu-hd2-cypress.patch /src/touch-cypress.patch
cat /src/touch-moz.patch /src/touch-cypress.patch > /src/touch-both.patch
if [ ! -x $Q/build/qemu-system-arm ] || ! cmp -s /src/touch-both.patch $T/.starnet-touch.patch || [ $Q0/build/qemu-system-arm -nt $Q/build/qemu-system-arm ]; then
  say "copying the built emulator and patching in the Mozart's stand-ins and its touch chip"
  rm -rf $T && mkdir -p $T/src && cp -a $Q0 $T/src/ || die "the emulator would not copy"
  patch -p1 -s -f -d $T < /src/touch-moz.patch >/src/touch-patch.log 2>&1 || die "the Mozart patch would not go on: $(tail -3 /src/touch-patch.log)"
  patch -p1 -s -f -d $T < /src/touch-cypress.patch >>/src/touch-patch.log 2>&1 || die "the touch chip patch would not go on: $(tail -3 /src/touch-patch.log)"
  cp /src/touch-both.patch $T/.starnet-touch.patch
  T0=$(date +%s)
  cd $Q/build && ninja -j4 qemu-system-arm >/src/touch-build.log 2>&1 || { put /src/touch-build.log touch-build.log; die "build: $(grep -m3 -E 'error' /src/touch-build.log | tr '\n' ' ')"; }
  say "the copy built again in $(( $(date +%s) - T0 )) s"
fi
E=$Q/build/qemu-system-arm
grep -aq 'htcleo-cyttsp' $E || die "the copy was built without the touch chip"

# the test tree, from the last kernel build
B=$O/arch/arm/boot D=$B/dts/qcom R=/src/touch
rm -rf $R && mkdir -p $R
getk src/arch/arm/boot/dts/qcom/qcom-qsd8250-starnet-hd2t.dts $S/arch/arm/boot/dts/qcom/qcom-qsd8250-starnet-hd2t.dts
grep -q 'starnet-hd2t' $S/arch/arm/boot/dts/qcom/Makefile || printf 'dtb-$(CONFIG_ARCH_QCOM) += qcom-qsd8250-starnet-hd2t.dtb\n' >> $S/arch/arm/boot/dts/qcom/Makefile
cd $S && make O=$O qcom/qcom-qsd8250-starnet-hd2t.dtb >/src/touch-dtb.log 2>&1 || { put /src/touch-dtb.log touch-dtb.log; die "the test tree would not build: $(grep -m3 -iE 'error' /src/touch-dtb.log | tr '\n' ' ')"; }
cat $B/zImage $D/qcom-qsd8250-starnet-hd2t.dtb > $R/zImage-hd2t
z=$(wc -c < $R/zImage-hd2t)
getk shim.S $R/shim.S
arm-none-eabi-gcc -c -march=armv7-a -mfpu=vfpv3 -mfloat-abi=softfp -Wa,--defsym,SIZE=$z -o $R/shim.o $R/shim.S || die "the loader would not assemble"
arm-none-eabi-objcopy -O binary $R/shim.o $R/shim.bin
[ "$(wc -c < $R/shim.bin)" = 8192 ] || die "the loader is not 8192 bytes"
cat $R/shim.bin $R/zImage-hd2t > $R/starnet-hd2t.bin
say "starnet-hd2t.bin: $(wc -c < $R/starnet-hd2t.bin) bytes, the kernel of $(date -r $B/zImage '+%d %b %H:%M' 2>/dev/null || echo '?')"
getk vm/qmp.py $R/qmp.py

q() { python3 -I $R/qmp.py $R/qmp.sock "$@"; }
n() { grep -ac "$1" $R/uart1.log; }                             # the kernel's lines and Starnet OS's, on the first serial port
m() { grep -ac "$1" $R/qemu.log; }                              # what the stand-ins logged
upto() { k=0; while [ $k -lt $2 ] && [ "$(n "$1")" -le "$3" ]; do sleep 1; k=$((k+1)); done; [ "$(n "$1")" -gt "$3" ]; }
ok=0; bad=0
check() { if [ "$2" = 0 ]; then ok=$((ok+1)); say "ok    $1"; else bad=$((bad+1)); say "FAIL  $1"; fi; }
f() { q qom-set /machine cypress-touch "$1"; }                  # a finger, in the chip's own units, or "u" lifted
# the touch driver's own error lines (each says "touch:")
ERRS='touch: the chip at\|touch: the bootloader.s exit\|touch: the chip stays\|touch: the chip would not\|touch: a frame could not\|touch: its interrupt fires\|touch: its interrupt [0-9]* refused\|touch: no interrupt given\|touch: no touch chip\|reads failed in a row'
keep() { for x in uart1 qemu ramcon stdout; do [ -f $R/$x.log ] && mv $R/$x.log $R/$1-$x.log; done; }
stop() { q quit 2>/dev/null; sleep 1; kill $P 2>/dev/null; wait $P 2>/dev/null; }
finish() {
  stop
  for x in $R/*.log $R/*.ppm; do [ -f "$x" ] && put "$x" "touch-$(basename "$x")"; done
  for l in a b; do
    [ -f $R/$l-uart1.log ] || continue
    say "  start $l:"
    grep -aE 'touch:|input: Cypress|INPUTS|PAGE |KEY |HP |READY|VERSION|THIS IS SOS|Kernel panic|Oops|nobody cared' $R/$l-uart1.log | head -45 | while read -r x; do say "    $x"; done
    grep -a 'htcleo-cyttsp' $R/$l-qemu.log | head -24 | while read -r x; do say "    $x"; done
  done
  say "$ok passed, $bad failed"
  [ $bad = 0 ] || die "$bad failed"
}
start() {      # $1 the start's name, $2 "dead": the chip's interrupt pin dead from the first
  rm -f $R/uart1.log $R/ramcon.log $R/qemu.log $R/qmp.sock
  dd if=/dev/zero of=$R/sd.img bs=1M count=64 2>/dev/null
  $E -M htcleo,mozart=on,cypress=on,cable=none -bios $R/starnet-hd2t.bin -drive if=sd,format=raw,file=$R/sd.img -nic user,net=10.0.3.0/24 -display none \
    -serial file:$R/uart1.log -serial file:$R/ramcon.log -qmp unix:$R/qmp.sock,server=on,wait=off \
    -d guest_errors,unimp -D $R/qemu.log >$R/stdout.log 2>&1 &
  P=$!
  [ "$2" = dead ] && { q qom-set /machine cypress-irq dead || say "could not make the pin dead"; }
  i=0
  while [ $i -lt 240 ] && kill -0 $P 2>/dev/null && ! grep -q READY $R/uart1.log 2>/dev/null; do sleep 1; i=$((i+1)); done
  grep -q READY $R/uart1.log; check "$1: Starnet OS READY ($i s of the emulator)" $?
}

# ---- the first start: the interrupt working --------------------------------------------------------------------
start "start a, its interrupt working"
[ $bad = 0 ] || { keep a; finish; }
n 'touch: Cypress TrueTouch at 0x67: reset pin yes, power pin yes, interrupt pin yes' >/dev/null; check "the driver found its three pins in the tree" $?
m 'htcleo-cyttsp: out of reset, in its bootloader' >/dev/null; check "it switched the chip on: power on, then reset let go (the stand-in out of reset)" $?
grep -a 'htcleo-cyttsp: power on' $R/qemu.log | sed 's/.*: //' | head -2 | tr '\n' '|' | grep -q '^power on, reset held|power on, reset let go|$'
check "in Windows' order: power on while reset is held, then reset let go" $?
n 'touch: switched on: .*(in its bootloader, program good, its version 0069)' >/dev/null; check "it read the bootloader: running, its program good, version 0x69 (the bootloader screen's TOUCH C1(v69))" $?
m "htcleo-cyttsp: the bootloader's exit command, its keys right" >/dev/null && [ "$(m 'REFUSED')" = 0 ]; check "the bootloader's exit command with its eight keys, as Windows sends it, nothing refused" $?
n 'touch: after the exit command: .*(out of its bootloader)' >/dev/null; check "the chip out of its bootloader 500 ms later" $?
grep -a 'htcleo-cyttsp: host mode' $R/qemu.log | head -2 | tr '\n' '|' | grep -q 'host mode 0x00|htcleo-cyttsp: host mode 0x04|'
check "set working as Windows does: the host mode's bits 4 to 6 cleared, then 0x04" $?
n 'touch: ready, by its interrupt' >/dev/null; check "its interrupt taken (GPIO 40, a low level)" $?
n 'input: Cypress TrueTouch (Mozart)' >/dev/null; check "an input device made: Cypress TrueTouch (Mozart)" $?
[ "$(n "$ERRS")" = 0 ]; check "no error from the touch driver" $?
q screendump $R/a1-lock.ppm

# the lock screen swiped up: a finger at 512,700 (the screen's 239,620) up to 512,400 (239,352), then lifted
p=$(n '^PAGE 1[^0-9]*$')
f 'd 512 700'; f 'd 512 620'; f 'd 512 540'; f 'd 512 460'; f 'd 512 400'; f u
upto '^PAGE 1[^0-9]*$' 10 $p; check "the lock screen swiped up: Starnet OS goes to its home page" $?
n 'touch: down, raw 512,700, on the screen 239,620 (the first, by its interrupt)' >/dev/null; check "the first finger read by its interrupt, at 239,620 (Windows' sums: (x - 15) * 479 / 994, (y - 6) * 799 / 894)" $?
m 'htcleo-cyttsp: host mode 0x84, the handshake' >/dev/null; check "on the lift the handshake bit turned, as Windows does" $?
# 9 Dec: 90 quick taps in the first minutes, left of BACK (nothing sent), after the first finger. Before, the storm count's clock began at 0,
# which jiffies does not pass for five minutes, so 80 lifts in all switched the interrupt off (likely SOS 3 on the phone)
T0=$(date +%s)
i=0; while [ $i -lt 90 ]; do f 'd 8 950'; f u; i=$((i+1)); done
sleep 1
[ "$(n 'touch: its interrupt fires on and on')" = 0 ]; check "90 taps in $(( $(date +%s) - T0 )) s, in the first five minutes: the interrupt stays on" $?
[ "$(n 'touch: down on the keys, raw 8,950')" -ge 80 ]; check "and they were read ($(n 'touch: down on the keys, raw 8,950') lines)" $?

sleep 2; q screendump $R/a2-home.ppm

# sideways on the home page: 800,500 to 300,500 (the screen's 380 to 144)
h=$(n '^HP 1[^0-9]*$')
f 'd 800 500'; f 'd 650 500'; f 'd 500 500'; f 'd 300 500'; f u
upto '^HP 1[^0-9]*$' 10 $h; check "a sideways swipe turns the home page (x the right way round)" $?

# the three touch keys under the screen: y 950 is the screen's 843, below its 810
kb=$(n '^KEY BACK down'); f 'd 87 950'; sleep 1; f u     # kb: upto() uses k as its own count (found 9 Dec)
upto '^KEY BACK up' 10 0 && [ "$(n '^KEY BACK down')" -gt $kb ]; check "the touch key at x 34: BACK, down and up" $?
n 'touch: down on the keys, raw 87,950, x 34: BACK' >/dev/null; check "the driver says BACK" $?
f 'd 512 950'; sleep 1; f u
upto '^KEY START up' 10 0; check "the touch key at x 239: START" $?
f 'd 900 950'; sleep 1; f u
upto '^KEY SEARCH up' 10 0; check "the touch key at x 426: SEARCH" $?

# a finger that comes down on the screen and slides onto the keys stays on the screen; one between two keys is nothing
kk=$(n '^KEY '); s0=$(n 'touch: down, raw')
f 'd 512 600'; f 'd 512 800'; f 'd 512 950'; f 'd 512 990'; sleep 1; f u; sleep 1
f 'd 5 950'; sleep 1; f u; sleep 1
[ "$(n 'touch: down, raw')" -gt $s0 ] && [ "$(n '^KEY ')" = $kk ]; check "slid from the screen onto the keys: still the screen, no key" $?
n 'touch: down on the keys, raw 5,950, x 0: none' >/dev/null; check "a finger left of the BACK key: nothing sent" $?
# 9 Dec, night, from Vereonix's touch training: his swipes from the face buttons' edge all began on a key, so a finger that
# lands on a key and goes up onto the screen is a swipe in from the bottom edge, not the key; a quick press is still the key
kk=$(n '^KEY ')
f 'd 512 960'; f 'd 512 930'; f 'd 512 880'; f 'd 512 800'; f 'd 512 700'; f 'd 512 600'; f u; sleep 1
n 'touch: from START onto the screen at' >/dev/null && [ "$(n '^KEY ')" = $kk ]; check "from the START key up onto the screen: a swipe in from the edge, no key sent" $?
ks=$(n '^KEY SEARCH up'); f 'd 900 950'; f u
upto '^KEY SEARCH up' 10 $ks; check "a quick press of SEARCH, lifted at once: the key, down and up on the lift" $?
[ "$(m 'the handshake')" -ge 6 ]; check "the handshake turned on each lift ($(m 'the handshake') times)" $?
[ "$(n "$ERRS")" = 0 ]; check "still no error from the touch driver" $?
[ "$(grep -a 'scheduling while atomic\|BUG:\|Kernel panic\|nobody cared' $R/uart1.log | grep -vc 'irq 58:')" = 0 ]
check "no BUG, panic or unanswered interrupt (but the USB one, 58, which the emulator never clears: known since 2 Dec)" $?

# 9 Dec, as on the phone: the chip waits for the handshake after a frame with no finger, and one is lost
q qom-set /machine cypress-hs wait || say "could not make it wait"
s0=$(n 'touch: down, raw 300,300')
f 'd 300 300'; sleep 1; f u; sleep 1
[ "$(n 'touch: down, raw 300,300')" -gt $s0 ]; check "with the chip waiting for each handshake, a tap still comes" $?
q qom-set /machine cypress-hs drop || say "could not make it lose one"
# 10 Dec: the next finger comes 0.3 s after the lift. With a second between them, as before, the driver's own look (once a
# second while nothing touches) could send the handshake before the finger came, so nothing was held back and the check
# below failed by chance (once on 8.0, once on 10.0; the finger came both times)
s1=$(n 'touch: down, raw 700,300')
f 'd 300 320'; sleep 1; f u; sleep 0.3 2>/dev/null || sleep 1
f 'd 700 300'; sleep 4; f u; sleep 1
[ "$(m 'the handshake LOST')" -ge 1 ]; check "the stand-in lost the lift's handshake, as to a bus error" $?
m 'the frame held back, posted after the handshake' >/dev/null; check "the next finger held back by the chip, until the driver sent the handshake again by itself" $?
[ "$(n 'touch: down, raw 700,300')" -gt $s1 ]; check "and that finger came (before 9 Dec it never did)" $?
q qom-set /machine cypress-hs free
stop; keep a

# ---- the second start: its interrupt pin dead from the first ---------------------------------------------------
start "start b, its interrupt pin dead" dead
if [ -f $R/uart1.log ] && grep -q READY $R/uart1.log; then
  m 'htcleo-cyttsp: its interrupt pin dead' >/dev/null; check "the stand-in's interrupt pin is dead" $?
  n 'touch: ready' >/dev/null; check "the driver ready all the same" $?
  q screendump $R/b1-lock.ppm
  p=$(n '^PAGE 1[^0-9]*$')
  f 'd 512 700'; sleep 1; f 'd 512 560'; sleep 1; f 'd 512 400'; sleep 1; f u
  upto '^PAGE 1[^0-9]*$' 10 $p; check "with no interrupt the lock screen still swipes open" $?
  n 'touch: down, raw 512,700, on the screen 239,620 (the first, read by looking)' >/dev/null; check "the finger read by looking every 50 ms" $?
  f 'd 87 950'; sleep 1; f u
  upto '^KEY BACK up' 10 0; check "and the BACK key works" $?
  [ "$(n "$ERRS")" = 0 ]; check "no error from the touch driver" $?
  sleep 2; q screendump $R/b2-home.ppm
fi
stop; keep b
finish

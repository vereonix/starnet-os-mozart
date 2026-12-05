# Inside the work disk's Alpine (3 Dec 2026): a copy of the built qemu-hd2 (its src/qemu, with the build in it) with
# tilt/qemu-hd2-gsensor.patch on, so the test can stand the pretend phone up, turn it over and lay it flat; then
# starnet-hd2.bin booted once as the SPL's hand-off, and each way checked in what Starnet OS says and in the MicroP
# commands the emulator saw. /src/qemu-hd2 itself is never touched. A pass is the driver against qemu-hd2's model of
# the MicroP (AI written, unreviewed by its author's word), not the Mozart.
Q0=/src/qemu-hd2/src/qemu
T=/src/qemu-hd2-tilt
Q=$T/src/qemu
[ -x $Q0/build/qemu-system-arm ] || die "qemu-hd2 is not built: run the hd2 job first"
getk tilt/qemu-hd2-gsensor.patch /src/qemu-hd2-gsensor.patch
if [ ! -x $Q/build/qemu-system-arm ] || ! cmp -s /src/qemu-hd2-gsensor.patch $T/.starnet-gsensor.patch || [ $Q0/build/qemu-system-arm -nt $Q/build/qemu-system-arm ]; then
  say "copying the built emulator and patching its G-sensor"
  rm -rf $T && mkdir -p $T/src && cp -a $Q0 $T/src/ || die "the emulator would not copy"
  patch -p1 -s -f -d $T < /src/qemu-hd2-gsensor.patch >/src/tilt-patch.log 2>&1 || die "the tilt patch would not go on: $(tail -3 /src/tilt-patch.log)"
  cp /src/qemu-hd2-gsensor.patch $T/.starnet-gsensor.patch
  T0=$(date +%s)
  cd $Q/build && ninja -j4 qemu-system-arm >/src/tilt-build.log 2>&1 || { put /src/tilt-build.log tilt-build.log; die "build: $(grep -m3 -E 'error' /src/tilt-build.log | tr '\n' ' ')"; }
  say "the copy built again in $(( $(date +%s) - T0 )) s"
fi
grep -aq 'gsensor-y' $Q/build/qemu-system-arm || die "the copy was built without the patch"
E=$Q/build/qemu-system-arm
R=/src/tilt && rm -rf $R && mkdir -p $R
getk tilt/qmp.py $R/qmp.py
cp /src/starnet-hd2.bin $R/ 2>/dev/null || die "no starnet-hd2.bin: run the kernel job first"
dd if=/dev/zero of=$R/sd.img bs=1M count=64 2>/dev/null       # a card with no settings: AUTO-ROTATE on, UPRIGHT as it came

q() { python3 -I $R/qmp.py $R/qmp.sock "$@"; }
n() { grep -ac "$1" $R/uart1.log; }                             # Starnet OS's lines and the kernel's, on the first serial port
m() { grep -ac "$1" $R/qemu.log; }                              # the MicroP commands the emulator saw
upto() { k=0; while [ $k -lt $2 ] && [ "$(n "$1")" -le "$3" ]; do sleep 1; k=$((k+1)); done; [ "$(n "$1")" -gt "$3" ]; }
ok=0; bad=0
check() { if [ "$2" = 0 ]; then ok=$((ok+1)); say "ok    $1"; else bad=$((bad+1)); say "FAIL  $1"; fi; }
finish() {
  q quit 2>/dev/null; sleep 1; kill $P 2>/dev/null; wait $P 2>/dev/null
  for f in $R/*.log $R/*.ppm; do [ -f "$f" ] && put "$f" "tilt-$(basename "$f")"; done
  grep -aE 'microp|gsensor|TILT|TURN|SCREEN|READY|Kernel panic|Oops' $R/uart1.log | head -40 | while read -r l; do say "  $l"; done
  say "$ok passed, $bad failed"
  [ $bad = 0 ] || die "$bad failed"
}

$E -M htcleo -bios $R/starnet-hd2.bin -drive if=sd,format=raw,file=$R/sd.img -display none \
  -serial file:$R/uart1.log -serial file:$R/ramcon.log -qmp unix:$R/qmp.sock,server=on,wait=off \
  -d guest_errors,unimp -D $R/qemu.log >$R/stdout.log 2>&1 &
P=$!
i=0
while [ $i -lt 240 ] && kill -0 $P 2>/dev/null && ! grep -q READY $R/uart1.log 2>/dev/null; do sleep 1; i=$((i+1)); done
grep -q READY $R/uart1.log; check "Starnet OS READY ($i s of the emulator)" $?
[ $bad = 0 ] || finish
sleep 3

n 'tilt sensor behind the MicroP, chip id 0x02' >/dev/null; check "the driver found the sensor behind the MicroP and read its chip id, 0x02" $?
n '^TILT /dev/input/event' >/dev/null; check "Starnet OS found it as its tilt sensor" $?
[ "$(n '^TURN ')" = 0 ]; check "lying flat as the emulator starts, the screen does not turn" $?

q tilt 0 256 0; sleep 3
[ "$(n '^TURN ')" = 0 ]; check "stood up as it came, it stays as it came" $?
q screendump $R/1-standing.ppm

c=$(n '^TURN UPSIDE DOWN, tilted'); q tilt 0 -256 0
upto '^TURN UPSIDE DOWN, tilted' 8 $c; check "turned over, the screen turns upside down" $?
sleep 2; q screendump $R/2-upside-down.ppm

c=$(n '^TURN '); q tilt 0 0 256; sleep 3
[ "$(n '^TURN ')" = "$c" ]; check "laid flat, it stays upside down" $?
q tilt 256 0 0; sleep 3
[ "$(n '^TURN ')" = "$c" ]; check "on its side, it stays upside down" $?

c=$(n '^TURN AS IT CAME, tilted'); q tilt 0 256 0
upto '^TURN AS IT CAME, tilted' 8 $c; check "stood up again, it turns back" $?

a=$(m 'htcleo-microp: cmd 0x76'); sleep 5; b=$(m 'htcleo-microp: cmd 0x76')
say "  readings asked of the MicroP in 5 s with the screen on: $((b - a))"
[ $((b - a)) -ge 10 ] && [ $((b - a)) -le 40 ]; check "read about five times a second while the screen is on" $?

c=$(n '^SCREEN OFF'); q key end
upto '^SCREEN OFF' 6 $c; check "POWER turns the screen off" $?
sleep 2
grep -a 'htcleo-microp: cmd 0x73 len 2 data 0a' $R/qemu.log | tail -1 | grep -q 'data 0a 01'; check "screen off: the chip is put to sleep (its register 0x0A, sleep bit set)" $?
c=$(n '^TURN '); a=$(m 'htcleo-microp: cmd 0x76'); q tilt 0 -256 0; sleep 4; b=$(m 'htcleo-microp: cmd 0x76')
[ "$(n '^TURN ')" = "$c" ] && [ "$a" = "$b" ]; check "screen off: turned over, nothing is read and nothing turns" $?

c=$(n '^TURN UPSIDE DOWN, tilted'); s=$(n '^SCREEN ON'); q key end
upto '^SCREEN ON' 6 $s; check "POWER wakes it" $?
upto '^TURN UPSIDE DOWN, tilted' 6 $c; check "woken upside down, it is the right way up at once" $?
grep -a 'htcleo-microp: cmd 0x73 len 2 data 0a' $R/qemu.log | tail -1 | grep -q 'data 0a 00'; check "and the chip woken (sleep bit clear)" $?
sleep 2; q screendump $R/3-woken-upside-down.ppm
say "  MicroP commands seen: 0x73 $(m 'cmd 0x73'), 0x74 $(m 'cmd 0x74'), 0x76 $(m 'cmd 0x76')"
finish

# Inside the work disk's Alpine (4 Dec 2026; Vereonix: "if the screen doesn't turn on, how can we know what happening and
# how to fix?", and "we need wifi to auto join and be on there for first test"). Three starts of starnet-hd2m.bin in
# the copy of qemu-hd2 that has moz/qemu-hd2-mozart.patch on (the same copy the moz job uses):
#   silent    a radio side that never says it is ready for proc_comm (pcom=notready). The loader's and the kernel's
#             marks must show on the bootloader's screen, the kernel must say so loudly after one wait of 2 s and
#             carry on to Starnet OS, which says it in red on its lock screen (looked at in the picture)
#   noanswer  one that says ready and answers nothing (pcom=noanswer): three waits, then no more
#   builtin   a radio side that answers, and a card with nothing on it: Starnet OS must look for the network built
#             into the image, and join it when it is the emulator's own (a kernel built with KBUILD_WIFI_BLOCK set
#             to a block for HD2-QEMU); the first start's report strip is on its lock screen
# /src/qemu-hd2 itself is never touched. A pass is against stand-ins, not the Mozart.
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
grep -aq 'pcom must be answers' $Q/build/qemu-system-arm || die "the copy was built without the patch"
E=$Q/build/qemu-system-arm
R=/src/dark && rm -rf $R && mkdir -p $R
getk vm/qmp.py $R/qmp.py
getk moz/shots.py $R/shots.py
getk moz/marks.py $R/marks.py
cp /src/starnet-hd2m.bin $R/ 2>/dev/null || die "no starnet-hd2m.bin: run the kernel job first"

q() { python3 -I $R/qmp.py $R/qmp.sock "$@"; }
ok=0; bad=0
check() { if [ "$2" = 0 ]; then ok=$((ok+1)); say "ok    $1"; else bad=$((bad+1)); say "FAIL  $1"; fi; }

# one start: $1 its name, $2 the machine's switches. Leaves $U (the first serial port's log) and $P (the emulator)
start() {
  N=$1; U=$R/$N-uart1.log
  rm -f $R/qmp.sock; rm -rf $R/shots; mkdir -p $R/shots
  dd if=/dev/zero of=$R/sd.img bs=1M count=64 2>/dev/null          # a card with nothing on it
  $E -S -M htcleo,$2 -bios $R/starnet-hd2m.bin -drive if=sd,format=raw,file=$R/sd.img -nic user,net=10.0.3.0/24 -display none \
    -serial file:$U -serial file:$R/$N-ramcon.log -qmp unix:$R/qmp.sock,server=on,wait=off \
    -d guest_errors,unimp -D $R/$N-qemu.log >$R/$N-stdout.log 2>&1 &
  P=$!
  # let it go and take pictures as fast as they come, for the marks: they are there only until the console has the screen
  python3 -I $R/shots.py $R/qmp.sock $R/shots 160 0.03 | while read -r l; do say "  $N: $l"; done
  python3 -I $R/marks.py $R/shots $R/$N-0-marks.ppm > $R/$N-marks.txt
  while read -r l; do say "  $N: $l"; done < $R/$N-marks.txt
  rm -rf $R/shots
  M=$(grep '^MARKS' $R/$N-marks.txt)
}
n() { grep -ac "$1" $U; }
upto() { k=0; while [ $k -lt $2 ] && [ "$(n "$1")" -le "$3" ]; do sleep 1; k=$((k+1)); done; [ "$(n "$1")" -gt "$3" ]; }
stop() {
  q quit 2>/dev/null; sleep 1; kill $P 2>/dev/null; wait $P 2>/dev/null
  grep -aE 'proc_comm|RADIO|READY|WIFI|REPORT|POWER |Run /init|Kernel panic|Oops|bootloader.s screen' $U | grep -av 'Enabled clock\|Registering clock' | awk '!seen[$0]++' | head -24 | while read -r l; do say "  $l"; done
}

# ---- a radio side that never says it is ready
start silent mozart=on,cable=none,pcom=notready
case "$M" in *"0 1 2"*) r=0;; *) r=1;; esac; check "silent: the loader's two marks and the kernel's first show on the bootloader's screen ($M)" $r
upto 'Run /init' 120 0; check "silent: the kernel did not stop at its first clock: it reached Starnet OS" $?
[ "$(grep -a 'THE RADIO SIDE DID NOT ANSWER' $U | awk '!seen[$0]++' | grep -c 'it never said it was ready')" = 1 ]; check "silent: it said so, loudly, once: the radio side never said it was ready (one wait of 2 s, not one a clock)" $?
n 'NOTHING MORE IS ASKED OF IT' >/dev/null; check "silent: and that nothing more is asked of it" $?
upto 'IT IS SILENT: NO CLOCKS, SO NO WIFI AND NO CHARGING' 60 0; check "silent: and again at the end of the start" $?
sleep 12; q screendump $R/silent-1-lock.ppm
stop

# ---- one that says ready and answers nothing
start noanswer mozart=on,cable=none,pcom=noanswer
case "$M" in *"0 1 2"*) r=0;; *) r=1;; esac; check "noanswer: the marks show ($M)" $r
upto 'Run /init' 120 0; check "noanswer: the kernel reached Starnet OS" $?
[ "$(grep -a 'THE RADIO SIDE DID NOT ANSWER' $U | awk '!seen[$0]++' | grep -c 'it took the command and said nothing')" = 3 ]; check "noanswer: three commands went unanswered, each said, then no more were asked" $?
n 'NOTHING MORE IS ASKED OF IT' >/dev/null; check "noanswer: and it says nothing more is asked" $?
sleep 8; q screendump $R/noanswer-1-lock.ppm
stop

# ---- a radio side that answers, a card with nothing on it
start builtin mozart=on,cable=usb
case "$M" in *"0 1 2"*) r=0;; *) r=1;; esac; check "builtin: the marks show on an ordinary start too ($M)" $r
upto 'READY' 120 0; check "builtin: Starnet OS READY" $?
n 'proc_comm: the radio side answered all' >/dev/null && [ "$(n 'THE RADIO SIDE DID NOT ANSWER')" = 0 ]; check "builtin: a radio side that answers is treated as before (it answered every command)" $?
n '^RADIO ANSWERS' >/dev/null; check "builtin: Starnet OS reads that from the kernel" $?
n '^REPORT on' >/dev/null; check "builtin: the first start's report strip is on" $?
W="$(cat /src/wifi-built-in 2>/dev/null)"
if [ -z "$W" ]; then
  say "  builtin: THIS KERNEL HAS NO NETWORK BUILT IN, so nothing of that is checked (build with KBUILD_WIFI_BLOCK, or after Setup-Handset-WiFi.cmd)"
  [ "$(n 'Looking for the built-in network')" = 0 ]; check "builtin: with none built in, Starnet OS looks for none" $?
else
  upto 'WIFI 2 Looking for the built-in network' 90 0; check "builtin: nothing on the card, so Starnet OS looks for the network built into the image (\"$W\")" $?
  if [ "$W" = HD2-QEMU ]; then
    a0=$(wget -q -O- "http://$H/asks" || echo 0)
    upto 'WIFI 5 10\.0\.3\.' 150 0; check "builtin: and joins it by itself: $(grep -a 'WIFI 5 ' $U | head -1)" $?
    sleep 15; a1=$(wget -q -O- "http://$H/asks" || echo 0)
    [ $((a1 - a0)) -ge 1 ]; check "builtin: the stand-in station asked over it ($((a1 - a0)) times)" $?
  else
    say "  builtin: the network built in is not the emulator's, so no join is expected here"
  fi
fi
sleep 8; q screendump $R/builtin-1-lock.ppm
stop

for f in $R/*.log $R/*.ppm $R/*-marks.txt; do [ -f "$f" ] && put "$f" "dark-$(basename "$f")"; done
say "$ok passed, $bad failed"
[ $bad = 0 ] || die "$bad failed"

# Job (4 Dec 2026): the Mozart's own WiFi pins, its charger driver (drivers/starnet/tps65200-charger.c) and its
# battery driver (drivers/starnet/dex-battery.c), in qemu-hd2 with stand-ins for what the Mozart has and the HD2
# has not (moz/qemu-hd2-mozart.patch, on a copy of the emulator only). Needs the setup, kernel and hd2 jobs first:
# it uses their built emulator and starnet-hd2m.bin.
work || die "the work disk is not ready: run the setup job first"
inside moz-in.sh

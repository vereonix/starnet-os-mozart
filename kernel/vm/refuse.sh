# Job (5 Dec 2026): a radio side that says no to every clock and pin, as the HTC 7 Mozart's did at its first start,
# and the kernel setting them itself (drivers/starnet/qsd8250-direct-clk.c, patches/pinctrl-qsd8250-direct.patch). In
# a copy of qemu-hd2 with moz/qemu-hd2-mozart.patch on, started with pcom=refuses. Needs the setup, kernel and hd2
# jobs first: it uses their built emulator and starnet-hd2m.bin.
work || die "the work disk is not ready: run the setup job first"
inside refuse-in.sh

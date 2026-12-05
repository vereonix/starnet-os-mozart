# Job (4 Dec 2026): what a dark screen would still tell us, and the WiFi network built into the image. The marks
# Starnet's loader and kernel paint on the bootloader's screen, the kernel's time limit on a radio side that does
# not answer proc_comm (patches/msm-proc_comm-timeout.patch), Starnet OS's red line for it, and a start with nothing
# on the card joining the built-in network by itself. In a copy of qemu-hd2 with moz/qemu-hd2-mozart.patch on.
# Needs the setup, kernel and hd2 jobs first: it uses their built emulator and starnet-hd2m.bin.
work || die "the work disk is not ready: run the setup job first"
inside dark-in.sh

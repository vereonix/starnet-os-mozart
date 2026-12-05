# Job (3 Dec 2026): the tilt sensor driver (drivers/starnet/microp-gsensor.c) and Starnet OS's AUTO-ROTATE, in
# qemu-hd2 with its G-sensor made settable (tilt/qemu-hd2-gsensor.patch, on a copy of the emulator only). Needs the
# setup, kernel and hd2 jobs first: it uses their built emulator and starnet-hd2.bin.
work || die "the work disk is not ready: run the setup job first"
inside tilt-in.sh

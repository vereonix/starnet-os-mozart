# Job (8 Dec 2026): the Mozart's touch screen driver (drivers/starnet/cy8c-touch.c) and Starnet OS's lock screen,
# swipes and touch keys, in qemu-hd2 with a stand-in for the Mozart's Cypress touch chip (touch/qemu-hd2-cypress.patch,
# after moz/qemu-hd2-mozart.patch, on a copy of the emulator only). Needs the setup, kernel and hd2 jobs first: it
# uses their built emulator and the last kernel build, and builds its own test tree from it.
work || die "the work disk is not ready: run the setup job first"
inside touch-in.sh

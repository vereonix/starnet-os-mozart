# Job: build qemu-hd2 (once) and boot the HD2 version of the Starnet kernel in it, two ways: as the SPL's raw
# hand-off (-bios), and flashed as the OS in a NAND image the SPL reads. Needs setup and kernel first.
work || die "the work disk is not ready: run the setup job first"
inside hd2-in.sh

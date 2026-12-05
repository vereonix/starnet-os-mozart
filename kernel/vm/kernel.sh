# Job: build the Mozart's kernel (and the same for qemu-hd2's HD2), with Starnet OS inside it. Needs setup once.
work || die "the work disk is not ready: run the setup job first"
inside kernel-in.sh

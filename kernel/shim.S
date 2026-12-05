@ Starnet's loader for the HTC 7 Mozart (2 Dec 2026): what the phone's bootloader starts in place of Windows.
@
@ After HSPL, HTC's bootloader (SPL) loads whatever is flashed as the OS image into RAM and jumps to it, MMU off,
@ when it looks like a Windows CE kernel: "ECEC" at 0x40 pointing at a ROMHDR whose physfirst says where it runs.
@ This is that header (the same as HtcLeoPkg's BootShim, which starts UEFI this way on the HD2 and HD7), then a
@ few lines that copy the Linux kernel behind it (zImage with its device tree on the end) to 0x21000000 and start
@ it as Linux wants: SVC mode, interrupts, MMU and caches off, r0 0, r1 no machine number, r2 0 (the device tree
@ is the one on the end of zImage). Linux then puts itself at 0x20008000, the start of the memory in the tree.
@ The image is this file (0x2000 bytes) and the kernel straight after; vm/kernel-in.sh assembles it once a
@ kernel with SIZE, the kernel's length in bytes. Tested in qemu-hd2's copy of the HD2's SPL hand-off only.
	.syntax	unified
	.arm
	.text
	.globl	_start

	.equ	DEST, 0x21000000		@ where the kernel is copied to and started
	.equ	VBASE, 0x80000000		@ Windows CE's cached view of the image, as the SPL reads it

_start:
	b	go

	.org	0x40
	.word	0x43454345			@ "ECEC"
	.word	VBASE + (romhdr - _start)	@ the ROMHDR once loaded
	.word	romhdr - _start			@ and in this file

	.org	0x900
romhdr:
	.word	0x02000000			@ dllfirst
	.word	0x02000000			@ dlllast
	.word	VBASE				@ physfirst: where the image runs
	.word	VBASE + 0x2000 + SIZE		@ physlast
	.word	0				@ nummods
	.word	VBASE + 0x2000 + SIZE		@ ulRAMStart
	.word	VBASE + 0x2000 + SIZE		@ ulRAMFree
	.word	VBASE + 0x2000 + SIZE + 0x100000 @ ulRAMEnd
	.word	0, 0, 0, 0, 0, 0		@ copy entries and offset, profile length and offset, files, flags
	.word	0x80808080			@ ulFSRamPercent
	.word	0, 0				@ driver globals start and length
	.hword	0x1c2				@ usCPUType: ARM
	.hword	0x2				@ usMiscFlags
	.word	0, 0, 0				@ extensions, tracking start and length

	.org	0x1000
go:
	mrs	r0, cpsr			@ SVC mode, IRQ and FIQ off
	bic	r0, r0, #0x1f
	orr	r0, r0, #0xd3
	msr	cpsr_c, r0

	mrc	p15, 0, r0, c1, c0, 0		@ MMU, data cache, instruction cache and alignment checks off
	bic	r0, r0, #0x1000
	bic	r0, r0, #0x7
	mcr	p15, 0, r0, c1, c0, 0
	isb

	mrc	p15, 0, r0, c1, c0, 1		@ Scorpion's auxiliary control, as BootShim and the HD2's kernels
	bic	r0, r0, #0x40
	bic	r0, r0, #0x200000
	mcr	p15, 0, r0, c1, c0, 1

	mov	r0, #0				@ VFP off: Linux turns it on itself
	vmsr	fpexc, r0
	mcr	p15, 0, r0, c7, c5, 0		@ instruction cache, branch predictor and TLB forgotten
	mcr	p15, 0, r0, c7, c5, 6
	mcr	p15, 0, r0, c8, c7, 0
	dsb
	isb

	mov	r7, #0				@ the first mark on the bootloader's screen: this loader has started
	bl	paint

	adr	r1, go				@ from: right behind this (kernel is go + 0x1000; adr reaches only so far)
	add	r1, r1, #0x1000
	ldr	r0, =DEST			@ to
	ldr	r2, =(SIZE + 3) & ~3		@ bytes
	cmp	r0, r1
	beq	start
	add	r3, r1, r2
	cmp	r0, r1				@ to above from and inside it: copy from the end
	bls	forward
	cmp	r0, r3
	bhs	forward
	add	r0, r0, r2
backward:
	ldr	r4, [r3, #-4]!
	str	r4, [r0, #-4]!
	subs	r2, r2, #4
	bne	backward
	b	start
forward:
	ldr	r4, [r1], #4
	str	r4, [r0], #4
	subs	r2, r2, #4
	bne	forward

start:
	mov	r7, #1				@ the second mark: the kernel is copied, and is started next
	bl	paint
	dsb
	mov	r0, #0
	mvn	r1, #0				@ no machine number: the device tree says what this is
	mov	r2, #0
	ldr	pc, =DEST

@ A mark on the screen the bootloader left lit (4 Dec 2026), so a dark screen still says how far the start got
@ (Vereonix: "if the screen doesn't turn on, how can we know what happening and how to fix?"). Mark r7 is a white strip
@ right across the screen, 12 rows high, the marks 16 rows apart from the top: 0 this loader has started, 1 the
@ kernel is copied and about to start; the kernel paints 2 and 3 (drivers/starnet/qsd8250-bootfb.c). No strip at
@ all: the bootloader never started this file. Where the picture is and how long a row is are read from the display
@ engine (the MDP's DMA_P registers at 0xAA290000, as that driver reads them), with the MMU off, so no clock and
@ nothing of the kernel is needed. Nothing is painted if no picture is there, if a row is not a sane length, or if
@ the strip would fall on this image or on where the kernel is copied to. Bytes of 0xFF are white in any of the
@ three pixel layouts. Uses r4 to r6, r8 and r9.
paint:
	ldr	r4, =0xAA290000
	ldr	r5, [r4, #8]			@ where the picture is
	ldr	r6, [r4, #12]			@ bytes a row
	ldr	r8, [r4, #4]			@ its size: width in the low half, height in the high
	cmp	r5, #0
	bxeq	lr
	cmp	r6, #0				@ no row length said: 16 bit pixels are assumed, width * 2
	lsleq	r6, r8, #16
	lsreq	r6, r6, #15
	cmp	r6, #320
	bxlo	lr
	cmp	r6, #0x4000
	bxhs	lr
	lsr	r8, r8, #16			@ the height
	cmp	r8, #64
	bxlo	lr
	mov	r9, #16
	mul	r9, r7, r9			@ the strip's first row
	mla	r5, r9, r6, r5			@ and where that is
	adr	r4, go				@ not on this image (it starts 0x1000 before go) ...
	sub	r4, r4, #0x1000
	sub	r8, r5, r4
	ldr	r9, =0x2000 + SIZE
	cmp	r8, r9
	bxlo	lr
	sub	r8, r4, r5
	cmp	r8, #0x40000
	bxlo	lr
	ldr	r4, =DEST			@ ... nor on where the kernel goes
	sub	r8, r5, r4
	ldr	r9, =SIZE
	cmp	r8, r9
	bxlo	lr
	sub	r8, r4, r5
	cmp	r8, #0x40000
	bxlo	lr
	mov	r9, #12
	mul	r9, r6, r9			@ twelve rows of bytes
	mvn	r4, #0
1:	str	r4, [r5], #4
	subs	r9, r9, #4
	bgt	1b
	bx	lr
	.ltorg

	.org	0x2000
kernel:

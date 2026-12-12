/*
 * start.S - reset entry for the QEMU "virt" build (hal-qemu.c).
 *
 * QEMU with -bios none jumps straight to the ELF entry in machine mode with
 * no stack and the FPU switched off, which newlib's crt0 does not handle.
 */
	.section .text.start, "ax"
	.globl _pk_start
_pk_start:
	.option push
	.option norelax
	la	gp, __global_pointer$
	.option pop
	la	sp, __stack_top

	li	t0, 0x6000		/* mstatus.FS: switch the FPU on */
	csrs	mstatus, t0
	fscsr	zero

	la	t0, pk_trap		/* report crashes instead of hanging */
	csrw	mtvec, t0

	la	a0, __bss_start
	la	a2, _end
	sub	a2, a2, a0
	li	a1, 0
	call	memset

	la	a0, __libc_fini_array
	call	atexit
	call	__libc_init_array

	call	qemu_entry
	tail	exit

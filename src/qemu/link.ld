/*
 * link.ld - QEMU "virt" machine, run with -m 64M to match the Pocket's
 * 64 MB of SDRAM. Layout (RAM starts at 0x80000000):
 *
 *   0x80000000  program, then the heap growing up
 *   0x83000000  stack top (grows down)
 *   0x83000000  game data archive  (QEMU -device loader, like a data slot)
 *   0x83800000  save image slot    (likewise)
 */
OUTPUT_ARCH(riscv)
ENTRY(_pk_start)

MEMORY
{
	RAM (rwx) : ORIGIN = 0x80000000, LENGTH = 48M
}

SECTIONS
{
	.text : {
		KEEP(*(.text.start))
		*(.text .text.*)
	} > RAM

	.rodata : {
		*(.rodata .rodata.*)
		*(.srodata .srodata.*)
	} > RAM

	.preinit_array : {
		PROVIDE_HIDDEN(__preinit_array_start = .);
		KEEP(*(.preinit_array))
		PROVIDE_HIDDEN(__preinit_array_end = .);
	} > RAM
	.init_array : {
		PROVIDE_HIDDEN(__init_array_start = .);
		KEEP(*(SORT_BY_INIT_PRIORITY(.init_array.*)))
		KEEP(*(.init_array))
		PROVIDE_HIDDEN(__init_array_end = .);
	} > RAM
	.fini_array : {
		PROVIDE_HIDDEN(__fini_array_start = .);
		KEEP(*(SORT_BY_INIT_PRIORITY(.fini_array.*)))
		KEEP(*(.fini_array))
		PROVIDE_HIDDEN(__fini_array_end = .);
	} > RAM

	.data : {
		*(.data .data.*)
	} > RAM

	.sdata : {
		__global_pointer$ = . + 0x800;
		*(.sdata .sdata.*)
	} > RAM

	. = ALIGN(16);
	__bss_start = .;
	.sbss (NOLOAD) : {
		*(.sbss .sbss.*)
		*(.scommon)
	} > RAM
	.bss (NOLOAD) : {
		*(.bss .bss.*)
		*(COMMON)
	} > RAM
	. = ALIGN(16);
	_end = .;

	__stack_top = 0x83000000;
}

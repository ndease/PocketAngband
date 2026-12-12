/*
 * sections.ld - section layout shared by the RISC-V builds; included by
 * qemu.ld and pocket.ld, which define the RAM region and __stack_top.
 * The heap (newlib malloc) runs from _end up to __heap_end.
 */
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

}

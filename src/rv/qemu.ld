/*
 * qemu.ld - QEMU "virt" machine, run with -m 64M to match the Pocket's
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

INCLUDE sections.ld

__stack_top = 0x83000000;
__heap_end = __stack_top - 0x40000;

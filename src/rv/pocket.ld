/*
 * pocket.ld - the Pocket's openfpga-litex SoC (lang/linker/regions.ld
 * upstream). main_ram is 64 MB at 0x40000000, and the loader copies
 * boot.bin (data slot 0) to its start and jumps there. The stock video
 * framebuffer region begins at 0x40C00000: hal-pocket.c points the DMA at
 * its own buffers, but everything here stays below that address anyway, so
 * nothing depends on what the gateware does with it.
 *
 *   0x40000000  program, then the heap growing up (game data, save image
 *               and the game itself; about 6-8 MB in play)
 *   0x40BC0000  bottom of the 256 KB stack
 *   0x40C00000  stack top / stock framebuffer
 */
OUTPUT_ARCH(riscv)
ENTRY(_pk_start)

MEMORY
{
	RAM (rwx) : ORIGIN = 0x40000000, LENGTH = 12M
}

INCLUDE sections.ld

__stack_top = 0x40C00000;
__heap_end = __stack_top - 0x40000;

/*
 * hal-pocket.c - Analogue Pocket HAL on the openfpga-litex RISC-V SoC.
 *
 * STATUS: UNTESTED ON HARDWARE. Built by `make pocket` into boot.bin, and
 * written against the openfpga-litex documentation (README,
 * docs/control.md, lang/linker). Register addresses can change between SoC
 * builds: check them against the generated csr.h / pocket.svd of the
 * gateware you build. See docs/DESIGN.md ("Hardware bring-up").
 *
 * Boot: the core copies boot.bin (data slot 0) to 0x40000000 and jumps
 * there (src/rv/start.S, src/rv/pocket.ld).
 *
 * Gateware assumptions (differences from the stock SoC are marked *):
 *   - VexRiscv SMP rv32imafdc at 57.12 MHz
 *   - framebuffer "400x360@60Hz" RGB565 (* stock is 266x240, so on the
 *     stock core the picture will be garbled until the video timing and
 *     the video.json scaler modes are changed)
 */
#include "hal.h"
#include "vfs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REG32(addr) (*(volatile uint32_t *)(uintptr_t)(addr))

/* APF_INPUT */
#define APF_INPUT_BASE   0xF0001800u
#define CONT1_KEY        REG32(APF_INPUT_BASE + 0x00)

/* APF_VIDEO: bit 0 vblank_status, bit 1 vblank_triggered (clear on read),
 * bits 31:2 frame counter. */
#define APF_VIDEO_BASE   0xF0003000u
#define APF_VIDEO        REG32(APF_VIDEO_BASE + 0x00)
#define VBLANK_TRIGGERED (1u << 1)

/* VIDEO_FRAMEBUFFER DMA */
#define FB_DMA_BASE      0xF0006000u
#define FB_DMA_ADDR      REG32(FB_DMA_BASE + 0x00)
#define FB_DMA_LENGTH    REG32(FB_DMA_BASE + 0x04)
#define FB_DMA_ENABLE    REG32(FB_DMA_BASE + 0x08)
#define FB_DMA_LOOP      REG32(FB_DMA_BASE + 0x10)

/* APF_RTC: the time the Pocket is set to. */
#define APF_RTC_UNIX     REG32(0xF0002800u)

/* APF_BRIDGE file API: reads/writes whole data slots to and from RAM. */
#define BRIDGE_BASE      0xF0000800u
#define BR_REQUEST_READ  REG32(BRIDGE_BASE + 0x00)
#define BR_REQUEST_WRITE REG32(BRIDGE_BASE + 0x04)
#define BR_SLOT_ID       REG32(BRIDGE_BASE + 0x10)
#define BR_DATA_OFFSET   REG32(BRIDGE_BASE + 0x14)
#define BR_LENGTH        REG32(BRIDGE_BASE + 0x18)
#define BR_RAM_ADDRESS   REG32(BRIDGE_BASE + 0x1C)
#define BR_FILE_SIZE     REG32(BRIDGE_BASE + 0x20)
#define BR_STATUS        REG32(BRIDGE_BASE + 0x24)
#define BR_RESULT        REG32(BRIDGE_BASE + 0x2C)

#define CPU_HZ 57120000u

/*
 * Data slots (pkg/data.json). Slot 0 is the program itself; the core's
 * loader copies it to 0x40000000. The others are deferloaded: the program
 * reads and writes them through the bridge.
 *   slot 1  game data (pocketangband.pak), read-only
 *   slot 2  save image (pocketangband.sav), nonvolatile. Parameter bit 5
 *           makes the firmware create it, 1 MB of 0xFF, when it is
 *           missing; the image inside carries its own length, so the file
 *           size never changes. The firmware writes the slot back to SD
 *           when the core quits or the Pocket powers off. Bridge writes
 *           are reported as unreliable in current Pocket firmware: the
 *           main hardware risk (see DESIGN.md).
 */
#define SLOT_GAME_DATA   1
#define SLOT_SAVE        2
#define GAME_DATA_MAX    (8u << 20)
#define SAVE_MAX         (1u << 20)
#define BRIDGE_CHUNK     (256u << 10)
#define BRIDGE_TIMEOUT_MS 10000u

/* Two buffers: draw into one while the DMA scans the other. */
static uint16_t fb[2][POCKET_FB_W * POCKET_FB_H] __attribute__((aligned(64)));
static int draw_index;

static uint64_t cycles(void)
{
	uint32_t hi, lo, hi2;
	do {
		__asm__ volatile ("rdcycleh %0" : "=r"(hi));
		__asm__ volatile ("rdcycle %0" : "=r"(lo));
		__asm__ volatile ("rdcycleh %0" : "=r"(hi2));
	} while (hi != hi2);
	return ((uint64_t)hi << 32) | lo;
}

bool hal_init(void)
{
	memset(fb, 0, sizeof(fb));
	FB_DMA_ENABLE = 0;
	FB_DMA_ADDR = (uint32_t)(uintptr_t)fb[1];
	FB_DMA_LENGTH = sizeof(fb[1]);
	FB_DMA_LOOP = 1;
	FB_DMA_ENABLE = 1;
	draw_index = 0;
	return true;
}

void hal_shutdown(void)
{
}

uint16_t *hal_framebuffer(void)
{
	return fb[draw_index];
}

static void wait_vblank(void)
{
	(void)APF_VIDEO; /* clear a stale trigger */
	while (!(APF_VIDEO & VBLANK_TRIGGERED))
		;
}

void hal_present(void)
{
	/* pocket_present() composes a complete frame every time, so a plain
	 * flip is enough. */
	int shown = draw_index;
	wait_vblank();
	FB_DMA_ADDR = (uint32_t)(uintptr_t)fb[shown];
	draw_index ^= 1;
}

uint32_t hal_buttons(void)
{
	return CONT1_KEY & PB_ALL;
}

uint32_t hal_ticks_ms(void)
{
	return (uint32_t)(cycles() / (CPU_HZ / 1000u));
}

void hal_sleep_ms(uint32_t ms)
{
	uint32_t until = hal_ticks_ms() + ms;
	while ((int32_t)(hal_ticks_ms() - until) < 0)
		;
}

bool hal_quit_requested(void)
{
	return false;
}

uint32_t hal_unix_time(void)
{
	return APF_RTC_UNIX;
}

/* ------------------------------------------------------------------ */
/* Data slots */

/* VexRiscv's data cache does not see the bridge writing to RAM: drop it
 * after a read (LiteX's flush_cpu_dcache() is the same instruction). */
static void flush_dcache(void)
{
	__asm__ volatile (".word 0x500F" ::: "memory");
}

static uint32_t slot_size(uint32_t slot)
{
	BR_SLOT_ID = slot;
	(void)BR_SLOT_ID;   /* the size takes a few cycles to follow the id */
	return BR_FILE_SIZE;
}

/* Wait for a bridge transfer. Upstream's Rust File API treats status == 1
 * as "done" (the register clears when read). */
static bool bridge_wait(void)
{
	uint32_t start = hal_ticks_ms();

	while (BR_STATUS != 1) {
		if (hal_ticks_ms() - start > BRIDGE_TIMEOUT_MS) {
			fprintf(stderr, "bridge: transfer timed out\n");
			return false;
		}
	}
	return true;
}

/* Move 'len' bytes between a slot and RAM, in chunks. */
static bool bridge_transfer(uint32_t slot, void *ram, uint32_t len, bool write)
{
	uint32_t off;

	for (off = 0; off < len; off += BRIDGE_CHUNK) {
		uint32_t n = len - off < BRIDGE_CHUNK ? len - off : BRIDGE_CHUNK;

		BR_SLOT_ID = slot;
		BR_DATA_OFFSET = off;
		BR_LENGTH = n;
		BR_RAM_ADDRESS = (uint32_t)(uintptr_t)ram + off;
		if (write) BR_REQUEST_WRITE = 1;
		else BR_REQUEST_READ = 1;
		if (!bridge_wait()) return false;
	}
	if (!write) flush_dcache();
	return true;
}

/* A whole slot read into a new heap buffer, if it holds a .pak archive. */
static void *read_pak_slot(uint32_t slot, uint32_t max, size_t *len)
{
	uint32_t size = slot_size(slot);
	void *buf;

	*len = 0;
	if (size == 0 || size > max) return NULL;
	buf = malloc(size);
	if (!buf) return NULL;
	if (!bridge_transfer(slot, buf, size, false)
			|| vfs_pak_size(buf, size) == 0) {
		free(buf);
		return NULL;
	}
	*len = vfs_pak_size(buf, size);
	return buf;
}

/* Both buffers stay allocated for the whole run (vfs reads them in place). */
const void *hal_game_data(size_t *len)
{
	return read_pak_slot(SLOT_GAME_DATA, GAME_DATA_MAX, len);
}

const void *hal_save_data(size_t *len)
{
	return read_pak_slot(SLOT_SAVE, SAVE_MAX, len);
}

bool hal_save_commit(const void *data, size_t len)
{
	if (len > SAVE_MAX) return false;
	return bridge_transfer(SLOT_SAVE, (void *)data, (uint32_t)len, true);
}

/* ------------------------------------------------------------------ */
/* Start-up and crashes (src/rv/start.S) */

int main(int argc, char *argv[]);

void pk_entry(void)
{
	static char *argv[] = { "pocketangband", NULL };

	exit(main(1, argv));
}

/* Any exception is a crash: paint the screen red so it is visible without
 * a UART, and report the cause on the UART for whoever has one. */
void __attribute__((interrupt("machine"), aligned(4))) pk_trap(void)
{
	unsigned long cause, epc, tval;
	size_t i;

	__asm__ volatile ("csrr %0, mcause" : "=r"(cause));
	__asm__ volatile ("csrr %0, mepc" : "=r"(epc));
	__asm__ volatile ("csrr %0, mtval" : "=r"(tval));
	for (i = 0; i < POCKET_FB_W * POCKET_FB_H; i++)
		fb[0][i] = fb[1][i] = rgb565(160, 0, 0);
	fprintf(stderr, "\ntrap: mcause=%lu mepc=0x%08lx mtval=0x%08lx\n",
	        cause, epc, tval);
	for (;;)
		;
}

/*
 * hal-pocket.c - Analogue Pocket HAL on the openfpga-litex RISC-V SoC.
 *
 * STATUS: UNTESTED DRAFT. Written against the openfpga-litex documentation
 * (README, docs/control.md, litex/analogue_pocket.py); it has not been run
 * on hardware. Register addresses can change between SoC builds: check them
 * against the generated csr.h / pocket.svd of the gateware you build. See
 * docs/DESIGN.md ("Hardware bring-up") for the remaining work, in
 * particular the data-slot file layer that Angband's lib/ and saves need.
 *
 * Gateware assumptions (differences from the stock SoC are marked *):
 *   - VexRiscv SMP rv32imafdc at 57.12 MHz
 *   - framebuffer "400x360@60Hz" RGB565 (* stock is 266x240)
 *   - framebuffer placed above the heap (* stock base 0x40C00000 leaves only
 *     ~12 MB below it; Angband needs ~9 MB live heap plus the lib archive)
 */
#include "hal.h"

#include <string.h>

#define REG32(addr) (*(volatile uint32_t *)(uintptr_t)(addr))

/* APF_INPUT */
#define APF_INPUT_BASE   0xF0001800u
#define CONT1_KEY        REG32(APF_INPUT_BASE + 0x00)

/* APF_VIDEO: bit 0 vblank_status, bit 1 vblank_triggered (clear on read)
 * -- TODO verify bit positions against the generated csr.h. */
#define APF_VIDEO_BASE   0xF0003000u
#define APF_VIDEO        REG32(APF_VIDEO_BASE + 0x00)
#define VBLANK_TRIGGERED (1u << 1)

/* VIDEO_FRAMEBUFFER DMA */
#define FB_DMA_BASE      0xF0006000u
#define FB_DMA_ADDR      REG32(FB_DMA_BASE + 0x00)
#define FB_DMA_LENGTH    REG32(FB_DMA_BASE + 0x04)
#define FB_DMA_ENABLE    REG32(FB_DMA_BASE + 0x08)
#define FB_DMA_LOOP      REG32(FB_DMA_BASE + 0x10)

#define CPU_HZ 57120000u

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

/* Paths inside the RAM file system built from the lib archive data slot. */
const char *hal_lib_path(void)
{
	return "/lib/";
}

const char *hal_user_path(void)
{
	return "/user/";
}

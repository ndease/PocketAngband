/*
 * hal-qemu.c - the game on an emulated RISC-V CPU (QEMU "virt", rv32).
 *
 * Runs the same rv32imafdc/ilp32d code the Pocket will run, built with the
 * same newlib toolchain, so the RISC-V build of Angband and the frontend
 * can be tested without hardware. It mirrors the Pocket HAL where it can:
 *
 *   - storage: QEMU's -device loader places game.pak and the save image in
 *     RAM at fixed addresses (the Pocket reads its data slots through the
 *     bridge instead). Saves go back to a host file through semihosting.
 *   - input: a POCKET_SCRIPT-style button script, read through semihosting.
 *   - display: nothing on screen; "shot" lines in the script write BMPs.
 *   - time: the CLINT mtime counter (10 MHz on "virt").
 *
 * Arguments come from -semihosting-config ...,arg=...: "-n" (new game, as
 * usual) plus "script=FILE" and "save=FILE". See `make qemu-run`.
 */
#include "hal.h"
#include "script.h"
#include "vfs.h"

#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REG64(addr) (*(volatile uint64_t *)(uintptr_t)(addr))
#define CLINT_MTIMECMP  0x02004000u
#define CLINT_MTIME     0x0200BFF8u
#define MIE_MTIE        (1u << 7)
#define MTIME_HZ        10000000u

/* Keep in step with src/rv/qemu.ld and the Makefile's loader options. */
#define GAME_DATA_ADDR  0x83000000u
#define GAME_DATA_MAX   (8u << 20)
#define SAVE_SLOT_ADDR  0x83800000u
#define SAVE_SLOT_MAX   (1u << 20)

static uint16_t framebuffer[POCKET_FB_W * POCKET_FB_H];
static bool quit_requested;
static const char *save_file = "run/qemu-save.pak";
static uint64_t start_time;

/* ------------------------------------------------------------------ */
/* Semihosting (calls the newlib library does not wrap) */

#define SYS_RENAME      0x0F
#define SYS_GET_CMDLINE 0x15

static long semihost(long op, void *arg)
{
	register long a0 __asm__("a0") = op;
	register void *a1 __asm__("a1") = arg;

	/* The magic sequence must not straddle a page: keep it in 16 bytes. */
	__asm__ volatile (
		".option push\n"
		".option norvc\n"
		".balign 16\n"
		"slli zero, zero, 0x1f\n"
		"ebreak\n"
		"srai zero, zero, 0x7\n"
		".option pop\n"
		: "+r"(a0) : "r"(a1) : "memory");
	return a0;
}

static bool host_rename(const char *from, const char *to)
{
	long block[4] = { (long)from, (long)strlen(from), (long)to, (long)strlen(to) };
	return semihost(SYS_RENAME, block) == 0;
}

/* ------------------------------------------------------------------ */
/* Start-up and crashes */

int main(int argc, char *argv[]);

void pk_entry(void)
{
	static char cmdline[512];
	static char *argv[16];
	long block[2] = { (long)cmdline, (long)sizeof(cmdline) - 1 };
	int argc = 0, i;
	char *p, *save;

	if (semihost(SYS_GET_CMDLINE, block) != 0) cmdline[0] = '\0';
	for (p = strtok_r(cmdline, " ", &save); p && argc < 15;
	     p = strtok_r(NULL, " ", &save))
		argv[argc++] = p;
	if (argc == 0) argv[argc++] = "pocketangband";
	argv[argc] = NULL;

	for (i = 1; i < argc; i++) {
		if (!strncmp(argv[i], "script=", 7)) pk_script_open(argv[i] + 7);
		if (!strncmp(argv[i], "save=", 5)) save_file = argv[i] + 5;
	}
	exit(main(argc, argv));
}

/* mtvec points here (start.S): any exception is a crash. */
void __attribute__((interrupt("machine"), aligned(4))) pk_trap(void)
{
	unsigned long cause, epc, tval;

	__asm__ volatile ("csrr %0, mcause" : "=r"(cause));
	__asm__ volatile ("csrr %0, mepc" : "=r"(epc));
	__asm__ volatile ("csrr %0, mtval" : "=r"(tval));
	fprintf(stderr, "\ntrap: mcause=%lu mepc=0x%08lx mtval=0x%08lx\n",
	        cause, epc, tval);
	exit(70);
}

/* ------------------------------------------------------------------ */
/* HAL */

static uint64_t mtime(void)
{
	return REG64(CLINT_MTIME);
}

bool hal_init(void)
{
	start_time = mtime();
	return true;
}

void hal_shutdown(void)
{
	struct mallinfo mi = mallinfo();

	fprintf(stderr, "heap: arena %u KB, in use %u KB\n",
	        (unsigned)mi.arena / 1024, (unsigned)mi.uordblks / 1024);
}

uint16_t *hal_framebuffer(void)
{
	return framebuffer;
}

void hal_present(void)
{
}

/* 24-bit BMP of the framebuffer, written to the host. */
static void screenshot(const char *name)
{
	static uint8_t row[POCKET_FB_W * 3];
	uint8_t head[54] = { 'B', 'M' };
	uint32_t size = sizeof(head) + sizeof(row) * POCKET_FB_H;
	FILE *f = fopen(name, "wb");
	int x, y;

#define PUT32(o, v) do { head[o] = (v) & 0xFF; head[o + 1] = ((v) >> 8) & 0xFF; \
	head[o + 2] = ((v) >> 16) & 0xFF; head[o + 3] = ((v) >> 24) & 0xFF; } while (0)
	if (!f) {
		fprintf(stderr, "cannot write %s\n", name);
		return;
	}
	PUT32(2, size);
	PUT32(10, sizeof(head));
	PUT32(14, 40);
	PUT32(18, POCKET_FB_W);
	PUT32(22, (uint32_t)-POCKET_FB_H);   /* negative height: top row first */
	head[26] = 1;
	head[28] = 24;
	fwrite(head, 1, sizeof(head), f);
	for (y = 0; y < POCKET_FB_H; y++) {
		for (x = 0; x < POCKET_FB_W; x++) {
			uint16_t c = framebuffer[y * POCKET_FB_W + x];
			row[x * 3 + 0] = (uint8_t)((c & 0x1F) << 3);
			row[x * 3 + 1] = (uint8_t)(((c >> 5) & 0x3F) << 2);
			row[x * 3 + 2] = (uint8_t)(((c >> 11) & 0x1F) << 3);
		}
		fwrite(row, 1, sizeof(row), f);
	}
	fclose(f);
#undef PUT32
}

uint32_t hal_buttons(void)
{
	return pk_script_buttons(hal_ticks_ms(), &quit_requested, screenshot);
}

uint32_t hal_ticks_ms(void)
{
	return (uint32_t)((mtime() - start_time) / (MTIME_HZ / 1000u));
}

void hal_sleep_ms(uint32_t ms)
{
	uint64_t until = mtime() + (uint64_t)ms * (MTIME_HZ / 1000u);

	/* Sleep in wfi until the timer fires, so the host CPU idles too. The
	 * timer interrupt is enabled in mie but not globally (mstatus.MIE), so
	 * it only wakes wfi and never traps. */
	REG64(CLINT_MTIMECMP) = until;
	__asm__ volatile ("csrs mie, %0" :: "r"(MIE_MTIE));
	while (mtime() < until)
		__asm__ volatile ("wfi");
	__asm__ volatile ("csrc mie, %0" :: "r"(MIE_MTIE));
}

bool hal_quit_requested(void)
{
	return quit_requested;
}

/* No clock: newlib-stubs.c counts from a fixed date, which also keeps
 * scripted runs repeatable. */
uint32_t hal_unix_time(void)
{
	return 0;
}

const void *hal_game_data(size_t *len)
{
	const void *pak = (const void *)(uintptr_t)GAME_DATA_ADDR;

	*len = vfs_pak_size(pak, GAME_DATA_MAX);
	return *len ? pak : NULL;
}

/* As on the Pocket: copied out of the slot, which later saves overwrite. */
const void *hal_save_data(size_t *len)
{
	const void *slot = (const void *)(uintptr_t)SAVE_SLOT_ADDR;
	size_t size = vfs_pak_size(slot, SAVE_SLOT_MAX);
	void *copy = size ? malloc(size) : NULL;

	*len = copy ? size : 0;
	if (copy) memcpy(copy, slot, size);
	return copy;
}

bool hal_save_commit(const void *data, size_t len)
{
	char tmp[256];
	FILE *f;
	bool ok;

	if (len > SAVE_SLOT_MAX) return false;
	memcpy((void *)(uintptr_t)SAVE_SLOT_ADDR, data, len);

	snprintf(tmp, sizeof(tmp), "%s.tmp", save_file);
	f = fopen(tmp, "wb");
	if (!f) return false;
	ok = fwrite(data, 1, len, f) == len;
	ok = (fclose(f) == 0) && ok;
	return ok && host_rename(tmp, save_file);
}

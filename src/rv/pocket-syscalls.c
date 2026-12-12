/*
 * pocket-syscalls.c - newlib's system calls for the Pocket build. There is
 * no OS and no file descriptor besides the console: all game files go
 * through the RAM file system in vfs.c, never through these.
 *
 *   _write  stdout/stderr to the SoC UART (dev cart or JTAG adapter), so
 *           plog() messages and crash reports can be read on a host
 *   _sbrk   the heap, bounded by __heap_end from the linker script so that
 *           running out of memory fails malloc instead of eating the stack
 */
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/stat.h>
#include <sys/types.h>

#define REG32(addr) (*(volatile uint32_t *)(uintptr_t)(addr))

/* UART block (openfpga-litex docs/control.md). */
#define UART_BASE   0xF0005800u
#define UART_RXTX   REG32(UART_BASE + 0x00)
#define UART_TXFULL REG32(UART_BASE + 0x04)

extern char _end[], __heap_end[];

static void uart_putc(char c)
{
	/* Bounded wait: with no UART attached the FIFO may never drain. */
	unsigned spins = 100000;

	while (UART_TXFULL && --spins)
		;
	if (spins) UART_RXTX = (uint8_t)c;
}

int _write(int fd, const char *buf, int len)
{
	int i;

	if (fd != 1 && fd != 2) {
		errno = EBADF;
		return -1;
	}
	for (i = 0; i < len; i++) {
		if (buf[i] == '\n') uart_putc('\r');
		uart_putc(buf[i]);
	}
	return len;
}

int _read(int fd, char *buf, int len)
{
	(void)fd;
	(void)buf;
	(void)len;
	return 0;
}

/* stdout/stderr are a terminal (line-buffered); nothing else exists. */
int _isatty(int fd)
{
	if (fd >= 0 && fd <= 2) return 1;
	errno = EBADF;
	return 0;
}

int _fstat(int fd, struct stat *st)
{
	if (fd < 0 || fd > 2) {
		errno = EBADF;
		return -1;
	}
	st->st_mode = S_IFCHR;
	return 0;
}

int _close(int fd)
{
	(void)fd;
	errno = EBADF;
	return -1;
}

off_t _lseek(int fd, off_t off, int whence)
{
	(void)fd;
	(void)off;
	(void)whence;
	errno = ESPIPE;
	return -1;
}

int _getpid(void)
{
	return 1;
}

int _kill(int pid, int sig)
{
	(void)pid;
	(void)sig;
	errno = EINVAL;
	return -1;
}

void *_sbrk(ptrdiff_t incr)
{
	static char *brk = _end;
	char *old = brk;

	if (incr > __heap_end - brk || incr < _end - brk) {
		errno = ENOMEM;
		return (void *)-1;
	}
	brk += incr;
	return old;
}

void _exit(int status)
{
	(void)status;
	for (;;)
		__asm__ volatile ("wfi");
}

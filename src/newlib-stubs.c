/*
 * newlib-stubs.c - the few POSIX calls Angband links against that a
 * bare-metal newlib does not provide. Shared by the QEMU and Pocket builds.
 *
 *   getuid/getpwuid/getpwnam  user names and "~" in paths (z-file.c,
 *                             player naming): there are no users here.
 *   _gettimeofday             time(), which seeds the RNG and stamps
 *                             savefiles: there is no real-time clock, so it
 *                             counts from a fixed date using hal_ticks_ms.
 */
#include <errno.h>
#include <pwd.h>
#include <stddef.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>

#include "hal.h"

#define FIXED_EPOCH 1767225600L   /* 2026-01-01 00:00:00 UTC */

uid_t getuid(void)
{
	return 0;
}

struct passwd *getpwuid(uid_t uid)
{
	(void)uid;
	errno = ENOENT;
	return NULL;
}

struct passwd *getpwnam(const char *name)
{
	(void)name;
	errno = ENOENT;
	return NULL;
}

int _gettimeofday(struct timeval *tv, void *tz)
{
	uint32_t ms = hal_ticks_ms();

	(void)tz;
	if (tv) {
		tv->tv_sec = FIXED_EPOCH + ms / 1000;
		tv->tv_usec = (suseconds_t)(ms % 1000) * 1000;
	}
	return 0;
}

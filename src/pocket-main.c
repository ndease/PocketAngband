/*
 * pocket-main.c - entry point for PocketAngband (simulator and hardware).
 */
#include "angband.h"
#include "init.h"
#include "savefile.h"
#include "ui-display.h"
#include "ui-game.h"
#include "ui-init.h"
#include "ui-input.h"
#include "ui-prefs.h"

#include <locale.h>
#include <stdio.h>
#include <stdlib.h>

#include "hal.h"
#include "pocket.h"
#include "vfs.h"

/* Where the two storage blobs appear in the RAM file system (vfs.h). */
#define LIB_ROOT  "/lib"
#define USER_ROOT "/user"

static void hook_plog(const char *str)
{
	if (str) fprintf(stderr, "%s\n", str);
}

/*
 * Store /user if anything in it changed. Called whenever the game waits for
 * input (so after every save, which Angband makes on level change and on
 * quit) and on exit; vfs_dirty() is false while a file there is still open.
 */
void pocket_persist(void)
{
	uint8_t *image;
	size_t len;

	if (!vfs_dirty()) return;
	len = vfs_pack(USER_ROOT, &image);
	vfs_mark_clean();
	if (!len || !hal_save_commit(image, len))
		plog("Could not store the save data!");
	free(image);
}

static void hook_quit(const char *str)
{
	if (str && *str) fprintf(stderr, "angband: %s\n", str);
	pocket_persist();
	hal_shutdown();
}

/* Mount the game data and the save image into the RAM file system. */
static void init_storage(void)
{
	const void *data;
	size_t len;

	data = hal_game_data(&len);
	if (!data || !vfs_mount(LIB_ROOT, data, len))
		quit("The game data is missing or damaged.");

	vfs_mkdir(USER_ROOT, 0755);
	data = hal_save_data(&len);
	if (data && !vfs_mount(USER_ROOT, data, len))
		plog("The save data is damaged; starting without it.");
	vfs_set_persistent(USER_ROOT);
}

int main(int argc, char *argv[])
{
	bool new_game = false;
	int i;

	for (i = 1; i < argc; i++)
		if (!strcmp(argv[i], "-n")) new_game = true;

	/* Angband converts its text through the C library's multibyte
	 * functions and expects UTF-8. */
	if (!setlocale(LC_CTYPE, "C.UTF-8")) setlocale(LC_CTYPE, "en_US.UTF-8");

	plog_aux = hook_plog;
	quit_aux = hook_quit;

	if (!hal_init()) {
		fprintf(stderr, "Could not initialise the display\n");
		return 1;
	}

	ANGBAND_SYS = "pocket";
	init_storage();
	init_file_paths(LIB_ROOT "/", LIB_ROOT "/", USER_ROOT "/");
	create_needed_dirs();
	savefile_set_name("PLAYER", true, false);

	if (init_pocket_term()) quit("Could not initialise the terminal");

	cmd_get_hook = textui_get_cmd;

	init_display();
	init_angband();
	textui_init();
	pocket_input_install_hooks();

	pause_line(Term);
	play_game(new_game ? GAME_NEW : GAME_LOAD);

	textui_cleanup();
	cleanup_angband();
	quit(NULL);
	return 0;
}

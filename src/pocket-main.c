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

#include "hal.h"
#include "pocket.h"

static void hook_plog(const char *str)
{
	if (str) fprintf(stderr, "%s\n", str);
}

static void hook_quit(const char *str)
{
	if (str && *str) fprintf(stderr, "angband: %s\n", str);
	hal_shutdown();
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
	init_file_paths(hal_lib_path(), hal_lib_path(), hal_user_path());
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

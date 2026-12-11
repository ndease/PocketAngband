/*
 * hal-sdl.c - desktop simulator HAL (SDL2).
 *
 * Shows the 400x360 framebuffer scaled up in a window and maps a keyboard
 * or any SDL game controller onto the Pocket's buttons. Only Pocket buttons
 * reach the game: the point of the simulator is to play exactly as you
 * would on the handheld.
 *
 * Keyboard (SNES-emulator style):
 *   Arrows      D-pad          X  A        Z  B
 *   S           X              A  Y
 *   Q           L              W  R
 *   Enter       Start          Right Shift / Backspace  Select
 *   F12         save a screenshot (pocket-shot.bmp)
 *   Escape      quit the simulator
 */
#include "hal.h"

#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __APPLE__
#include <malloc/malloc.h>
#endif

#ifndef POCKET_SCALE
#define POCKET_SCALE 2
#endif

static SDL_Window *window;
static SDL_Renderer *renderer;
static SDL_Texture *texture;
static SDL_GameController *pad;
static uint16_t framebuffer[POCKET_FB_W * POCKET_FB_H];
static uint32_t key_buttons, pad_buttons;
static bool quit_requested;
static char lib_path[1024];
static char user_path[1024];

/* Scripted input for automated runs: see POCKET_SCRIPT in README. */
static FILE *script;
static uint32_t script_buttons, script_until;

static uint32_t key_to_button(SDL_Keycode k)
{
	switch (k) {
	case SDLK_UP: return PB_UP;
	case SDLK_DOWN: return PB_DOWN;
	case SDLK_LEFT: return PB_LEFT;
	case SDLK_RIGHT: return PB_RIGHT;
	case SDLK_x: return PB_A;
	case SDLK_z: return PB_B;
	case SDLK_s: return PB_X;
	case SDLK_a: return PB_Y;
	case SDLK_q: return PB_L;
	case SDLK_w: return PB_R;
	case SDLK_RETURN: return PB_START;
	case SDLK_RSHIFT:
	case SDLK_BACKSPACE: return PB_SELECT;
	default: return 0;
	}
}

static uint32_t pad_to_button(Uint8 b)
{
	/* SDL uses Xbox naming by position; the Pocket's A is on the right
	 * (Nintendo layout), so map by position, not by label. */
	switch (b) {
	case SDL_CONTROLLER_BUTTON_DPAD_UP: return PB_UP;
	case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return PB_DOWN;
	case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return PB_LEFT;
	case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return PB_RIGHT;
	case SDL_CONTROLLER_BUTTON_B: return PB_A;   /* right face button */
	case SDL_CONTROLLER_BUTTON_A: return PB_B;   /* bottom */
	case SDL_CONTROLLER_BUTTON_Y: return PB_X;   /* top */
	case SDL_CONTROLLER_BUTTON_X: return PB_Y;   /* left */
	case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return PB_L;
	case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return PB_R;
	case SDL_CONTROLLER_BUTTON_BACK: return PB_SELECT;
	case SDL_CONTROLLER_BUTTON_START: return PB_START;
	default: return 0;
	}
}

static void path_with_slash(char *dst, size_t len, const char *src)
{
	snprintf(dst, len, "%s", src);
	if (dst[0] && dst[strlen(dst) - 1] != '/')
		strncat(dst, "/", len - strlen(dst) - 1);
}

bool hal_init(void)
{
	const char *env;
	int flags = 0;

	env = getenv("POCKET_LIB");
	path_with_slash(lib_path, sizeof(lib_path),
	                env ? env : "vendor/angband/lib/");
	env = getenv("POCKET_USER");
	path_with_slash(user_path, sizeof(user_path), env ? env : "run/");

	env = getenv("POCKET_SCRIPT");
	if (env) {
		script = fopen(env, "r");
		if (!script) fprintf(stderr, "cannot open script %s\n", env);
	}
	if (getenv("POCKET_HEADLESS")) {
		SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
		flags = SDL_WINDOW_HIDDEN;
	}

	if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
		fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
		return false;
	}
	window = SDL_CreateWindow("PocketAngband (simulator)",
	                          SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
	                          POCKET_FB_W * POCKET_SCALE,
	                          POCKET_FB_H * POCKET_SCALE,
	                          flags | SDL_WINDOW_RESIZABLE);
	if (!window) {
		fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
		return false;
	}
	renderer = SDL_CreateRenderer(window, -1, 0);
	if (!renderer) renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
	if (!renderer) {
		fprintf(stderr, "SDL_CreateRenderer: %s\n", SDL_GetError());
		return false;
	}
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
	SDL_RenderSetLogicalSize(renderer, POCKET_FB_W, POCKET_FB_H);
	SDL_RenderSetIntegerScale(renderer, SDL_TRUE);
	texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGB565,
	                            SDL_TEXTUREACCESS_STREAMING,
	                            POCKET_FB_W, POCKET_FB_H);
	return texture != NULL;
}

void hal_shutdown(void)
{
#ifdef __APPLE__
	if (getenv("POCKET_MEMSTATS")) {
		/* Peak heap use: what the Pocket's SDRAM must hold. */
		malloc_statistics_t st;
		malloc_zone_statistics(NULL, &st);
		fprintf(stderr, "heap: in use %zu KB, peak %zu KB\n",
		        st.size_in_use / 1024, st.max_size_in_use / 1024);
	}
#endif
	if (pad) SDL_GameControllerClose(pad);
	if (texture) SDL_DestroyTexture(texture);
	if (renderer) SDL_DestroyRenderer(renderer);
	if (window) SDL_DestroyWindow(window);
	SDL_Quit();
}

uint16_t *hal_framebuffer(void)
{
	return framebuffer;
}

static void screenshot(const char *name)
{
	SDL_Surface *s = SDL_CreateRGBSurfaceWithFormatFrom(
		framebuffer, POCKET_FB_W, POCKET_FB_H, 16, POCKET_FB_W * 2,
		SDL_PIXELFORMAT_RGB565);
	if (s) {
		SDL_SaveBMP(s, name);
		SDL_FreeSurface(s);
	}
}

void hal_present(void)
{
	SDL_UpdateTexture(texture, NULL, framebuffer, POCKET_FB_W * 2);
	SDL_RenderClear(renderer);
	SDL_RenderCopy(renderer, texture, NULL, NULL);
	SDL_RenderPresent(renderer);
}

/*
 * Script lines: "<buttons> <ms>" holds the named buttons (comma separated,
 * e.g. "a", "l,up", "none") for that long; "shot <file>" saves a
 * screenshot; "quit" ends the run. Lines starting with '#' are comments.
 */
static uint32_t parse_buttons(const char *s)
{
	static const struct { const char *name; uint32_t bit; } names[] = {
		{"up", PB_UP}, {"down", PB_DOWN}, {"left", PB_LEFT},
		{"right", PB_RIGHT}, {"a", PB_A}, {"b", PB_B}, {"x", PB_X},
		{"y", PB_Y}, {"l", PB_L}, {"r", PB_R}, {"select", PB_SELECT},
		{"start", PB_START}, {"none", 0}
	};
	uint32_t bits = 0;
	char buf[128], *tok, *save;
	snprintf(buf, sizeof(buf), "%s", s);
	for (tok = strtok_r(buf, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
		size_t i;
		for (i = 0; i < sizeof(names) / sizeof(names[0]); i++)
			if (!strcmp(tok, names[i].name)) bits |= names[i].bit;
	}
	return bits;
}

static void script_step(void)
{
	char line[256], a[128], b[128];
	uint32_t now = SDL_GetTicks();

	while (script && (int32_t)(now - script_until) >= 0) {
		if (!fgets(line, sizeof(line), script)) {
			fclose(script);
			script = NULL;
			script_buttons = 0;
			return;
		}
		if (line[0] == '#' || line[0] == '\n') continue;
		a[0] = b[0] = 0;
		if (sscanf(line, "%127s %127s", a, b) < 1) continue;
		if (!strcmp(a, "quit")) {
			quit_requested = true;
			return;
		}
		if (!strcmp(a, "shot")) {
			hal_present();
			screenshot(b[0] ? b : "pocket-shot.bmp");
			continue;
		}
		script_buttons = parse_buttons(a);
		script_until = now + (uint32_t)atoi(b);
	}
}

uint32_t hal_buttons(void)
{
	SDL_Event ev;

	while (SDL_PollEvent(&ev)) {
		switch (ev.type) {
		case SDL_QUIT:
			quit_requested = true;
			break;
		case SDL_KEYDOWN:
			if (ev.key.keysym.sym == SDLK_ESCAPE) quit_requested = true;
			if (ev.key.keysym.sym == SDLK_F12) screenshot("pocket-shot.bmp");
			key_buttons |= key_to_button(ev.key.keysym.sym);
			break;
		case SDL_KEYUP:
			key_buttons &= ~key_to_button(ev.key.keysym.sym);
			break;
		case SDL_CONTROLLERDEVICEADDED:
			if (!pad) pad = SDL_GameControllerOpen(ev.cdevice.which);
			break;
		case SDL_CONTROLLERBUTTONDOWN:
			pad_buttons |= pad_to_button(ev.cbutton.button);
			break;
		case SDL_CONTROLLERBUTTONUP:
			pad_buttons &= ~pad_to_button(ev.cbutton.button);
			break;
		case SDL_WINDOWEVENT:
			if (ev.window.event == SDL_WINDOWEVENT_EXPOSED) hal_present();
			break;
		}
	}
	script_step();
	return key_buttons | pad_buttons | script_buttons;
}

uint32_t hal_ticks_ms(void)
{
	return SDL_GetTicks();
}

void hal_sleep_ms(uint32_t ms)
{
	SDL_Delay(ms);
}

bool hal_quit_requested(void)
{
	return quit_requested;
}

const char *hal_lib_path(void)
{
	return lib_path;
}

const char *hal_user_path(void)
{
	return user_path;
}

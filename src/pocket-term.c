/*
 * pocket-term.c - Angband terminal for the Analogue Pocket.
 *
 * Renders Angband's 80x29 text terminal into an RGB565 buffer, leaving a
 * hint bar at the bottom of the frame: 5x12 cells (the 5x8 X11 font with
 * extra leading) on 400x360, or 4x8 cells (a 3x5 font) on the 320x240
 * prototype. See pocket.h.
 *
 * Map zoom: the 80-column text is small on a 3.5" screen, so the dungeon
 * map can be drawn with Angband's tile multipliers (tile_width/height).
 * Each map grid then covers several text cells; we draw its glyph once,
 * with a larger font, over the whole tile. The map area is only treated
 * this way while no menu has saved the screen (screen_save_depth == 0), so
 * menus and text screens drawn over the map still use the normal font.
 */
#include "angband.h"
#include "game-world.h"
#include "ui-command.h"
#include "ui-output.h"
#include "ui-term.h"

#include "hal.h"
#include "pocket.h"

#define TERM_PX_W (TERM_COLS * CELL_W)
#define TERM_PX_H (TERM_ROWS * CELL_H)

static term pocket_term;
static uint16_t term_fb[TERM_PX_W * TERM_PX_H];
static uint16_t colors[MAX_COLORS];
static bool need_present;
static uint32_t last_present;

/* Longest a refreshed frame waits before it is shown anyway (see FRESH). */
#define PRESENT_MIN_MS 50

/* --- zoom ----------------------------------------------------------------- */

struct zoom_level {
	int tw, th;                     /* tile_width, tile_height */
	const struct pocket_font *font; /* font for map glyphs */
};

static const struct zoom_level zooms[] = {
#ifdef POCKET_SCREEN_320
	{ 1, 1, &font_4x8 },   /* 4x8 tiles */
	{ 2, 1, &font_6x8 },   /* 8x8 tiles */
	{ 3, 2, &font_11x16 }, /* 12x16 tiles */
#else
	{ 1, 1, &font_5x8 },   /* whole level width at a glance, 5x12 tiles */
	{ 3, 1, &font_8x12 },  /* 15x12 tiles */
	{ 4, 2, &font_12x24 }, /* 20x24 tiles */
#endif
};
#define N_ZOOMS ((int)(sizeof(zooms) / sizeof(zooms[0])))
static int zoom = 1;

int pocket_zoom_level(void)
{
	return zoom;
}

static void apply_zoom(void)
{
	tile_width = (uint8_t)zooms[zoom].tw;
	tile_height = (uint8_t)zooms[zoom].th;
}

void pocket_zoom_cycle(void)
{
	zoom = (zoom + 1) % N_ZOOMS;
	apply_zoom();
	do_cmd_redraw();
}

/* --- low level drawing --------------------------------------------------- */

void pk_fill(uint16_t *fb, int x, int y, int w, int h, uint16_t c)
{
	int i, j;
	if (x < 0) { w += x; x = 0; }
	if (y < 0) { h += y; y = 0; }
	if (x + w > POCKET_FB_W) w = POCKET_FB_W - x;
	if (y + h > POCKET_FB_H) h = POCKET_FB_H - y;
	for (j = 0; j < h; j++) {
		uint16_t *row = fb + (y + j) * POCKET_FB_W + x;
		for (i = 0; i < w; i++) row[i] = c;
	}
}

void pk_frame(uint16_t *fb, int x, int y, int w, int h, uint16_t c)
{
	pk_fill(fb, x, y, w, 1, c);
	pk_fill(fb, x, y + h - 1, w, 1, c);
	pk_fill(fb, x, y, 1, h, c);
	pk_fill(fb, x + w - 1, y, 1, h, c);
}

static int glyph_index(wchar_t c)
{
	if (c >= 0 && c < 256) return (int)c;
	switch (c) {
	case 0x2022: case 0x00B7: return 0xB7; /* bullets / middle dot */
	case 0x2014: case 0x2013: return '-';
	case 0x2018: case 0x2019: return '\'';
	case 0x201C: case 0x201D: return '"';
	}
	return '?';
}

/* Draw glyph `c` centred in a w*h box at (x,y) of a buffer `stride` wide. */
static void draw_glyph(uint16_t *buf, int stride, int x, int y, int w, int h,
                       const struct pocket_font *f, wchar_t c, uint16_t fg,
                       uint16_t bg)
{
	const uint16_t *g = f->bits + glyph_index(c) * f->height;
	int ox = x + (w - f->width) / 2;
	int oy = y + (h - f->height) / 2;
	int i, j;

	for (j = 0; j < h; j++) {
		uint16_t *row = buf + (y + j) * stride + x;
		for (i = 0; i < w; i++) row[i] = bg;
	}
	for (j = 0; j < f->height; j++) {
		uint16_t bits = g[j];
		uint16_t *row = buf + (oy + j) * stride + ox;
		if (oy + j < y || oy + j >= y + h) continue;
		for (i = 0; i < f->width; i++)
			if (bits & (0x8000u >> i)) row[i] = fg;
	}
}

int pk_text(uint16_t *fb, int x, int y, const char *s, uint16_t fg,
            const struct pocket_font *f)
{
	for (; *s; s++, x += f->width) {
		const uint16_t *g = f->bits + (uint8_t)*s * f->height;
		int i, j;
		if (x + f->width > POCKET_FB_W) break;
		for (j = 0; j < f->height; j++) {
			if (y + j < 0 || y + j >= POCKET_FB_H) continue;
			for (i = 0; i < f->width; i++)
				if (g[j] & (0x8000u >> i))
					fb[(y + j) * POCKET_FB_W + x + i] = fg;
		}
	}
	return x;
}

static void attr_colors(int a, uint16_t *fg, uint16_t *bg)
{
	*fg = colors[a % MAX_COLORS];
	switch (a / MAX_COLORS) {
	case BG_SAME: *bg = *fg; break;
	case BG_DARK: *bg = colors[COLOUR_SHADE]; break;
	default: *bg = colors[COLOUR_DARK]; break;
	}
}

/* --- zoomed map ------------------------------------------------------------ */

/* If (x,y) is in the zoomed map, return the tile's anchor cell. */
static bool zoomed_map_cell(int x, int y, int *ax, int *ay)
{
	int tx, ty;

	if (zoom == 0 || !character_dungeon || screen_save_depth > 0) return false;
	if (tile_width == 1 && tile_height == 1) return false;
	if (x < COL_MAP || y < ROW_MAP || y >= Term->hgt - ROW_BOTTOM_MAP)
		return false;
	tx = (x - COL_MAP) / tile_width;
	ty = (y - ROW_MAP) / tile_height;
	if (tx >= SCREEN_WID || ty >= SCREEN_HGT) return false;
	*ax = COL_MAP + tx * tile_width;
	*ay = ROW_MAP + ty * tile_height;
	return true;
}

static void draw_tile(int ax, int ay)
{
	int a = Term->scr->a[ay][ax];
	wchar_t c = Term->scr->c[ay][ax];
	uint16_t fg, bg;
	attr_colors(a, &fg, &bg);
	draw_glyph(term_fb, TERM_PX_W, ax * CELL_W, ay * CELL_H,
	           tile_width * CELL_W, tile_height * CELL_H, zooms[zoom].font,
	           c, fg, bg);
}

static void draw_cell(int x, int y, int a, wchar_t c)
{
	int ax, ay;
	uint16_t fg, bg;

	if (x < 0 || y < 0 || x >= TERM_COLS || y >= TERM_ROWS) return;
	if (zoomed_map_cell(x, y, &ax, &ay)) {
		/* Padding cells redraw their whole tile from the anchor, which
		 * also repairs tiles partly covered by a closed menu. */
		draw_tile(ax, ay);
		return;
	}
	attr_colors(a, &fg, &bg);
	draw_glyph(term_fb, TERM_PX_W, x * CELL_W, y * CELL_H, CELL_W, CELL_H,
	           &TERM_FONT, c, fg, bg);
}

/* --- Angband term hooks ------------------------------------------------- */

static void init_colors(void)
{
	int i;
	for (i = 0; i < MAX_COLORS; i++)
		colors[i] = rgb565(angband_color_table[i][1],
		                   angband_color_table[i][2],
		                   angband_color_table[i][3]);
}

static errr term_xtra_pocket(int n, int v)
{
	switch (n) {
	case TERM_XTRA_EVENT:
		pocket_input_poll(v != 0);
		return 0;
	case TERM_XTRA_FLUSH:
		pocket_input_poll(false);
		return 0;
	case TERM_XTRA_CLEAR: {
		int i;
		for (i = 0; i < TERM_PX_W * TERM_PX_H; i++) term_fb[i] = colors[COLOUR_DARK];
		need_present = true;
		return 0;
	}
	case TERM_XTRA_FRESH:
		/* Angband refreshes several times per turn. Show the frame when
		 * the game next waits for input (pocket_input_poll), or now if
		 * the last one is older than PRESENT_MIN_MS, so long work (a
		 * save, a level change) still shows progress. */
		need_present = true;
		if (hal_ticks_ms() - last_present >= PRESENT_MIN_MS)
			pocket_present();
		return 0;
	case TERM_XTRA_DELAY:
		pocket_present();
		if (v > 0) hal_sleep_ms((uint32_t)v);
		return 0;
	case TERM_XTRA_REACT:
		init_colors();
		return 0;
	case TERM_XTRA_SHAPE:
	case TERM_XTRA_NOISE:
	case TERM_XTRA_BORED:
	case TERM_XTRA_ALIVE:
	case TERM_XTRA_LEVEL:
	case TERM_XTRA_FROSH:
		return 0;
	}
	return 1;
}

static errr term_curs_pocket(int x, int y)
{
	int ax, ay, w = CELL_W, h = CELL_H;
	uint16_t c = colors[COLOUR_YELLOW];

	if (zoomed_map_cell(x, y, &ax, &ay)) {
		x = ax;
		y = ay;
		w = tile_width * CELL_W;
		h = tile_height * CELL_H;
	}
	x *= CELL_W;
	y *= CELL_H;
	if (x + w > TERM_PX_W || y + h > TERM_PX_H) return 0;
	{
		int i;
		for (i = 0; i < w; i++) {
			term_fb[y * TERM_PX_W + x + i] = c;
			term_fb[(y + h - 1) * TERM_PX_W + x + i] = c;
		}
		for (i = 0; i < h; i++) {
			term_fb[(y + i) * TERM_PX_W + x] = c;
			term_fb[(y + i) * TERM_PX_W + x + w - 1] = c;
		}
	}
	need_present = true;
	return 0;
}

static errr term_wipe_pocket(int x, int y, int n)
{
	int i;
	for (i = 0; i < n; i++) draw_cell(x + i, y, COLOUR_WHITE, L' ');
	need_present = true;
	return 0;
}

static errr term_text_pocket(int x, int y, int n, int a, const wchar_t *s)
{
	int i;
	for (i = 0; i < n; i++) draw_cell(x + i, y, a, s[i]);
	need_present = true;
	return 0;
}

void pocket_request_present(void)
{
	need_present = true;
}

void pocket_present_if_needed(void)
{
	if (need_present) pocket_present();
}

void pocket_present(void)
{
	uint16_t *fb = hal_framebuffer();
	int y;

	for (y = 0; y < TERM_PX_H; y++)
		memcpy(fb + y * POCKET_FB_W, term_fb + y * TERM_PX_W,
		       TERM_PX_W * sizeof(uint16_t));
	pk_fill(fb, 0, TERM_PX_H, POCKET_FB_W, POCKET_FB_H - TERM_PX_H, 0);
	pocket_input_draw_overlays(fb);
	hal_present();
	need_present = false;
	last_present = hal_ticks_ms();
}

errr init_pocket_term(void)
{
	term *t = &pocket_term;

	init_colors();
	term_init(t, TERM_COLS, TERM_ROWS, 256);
	t->soft_cursor = true;
	t->complex_input = false;
	t->never_bored = true;
	t->xtra_hook = term_xtra_pocket;
	t->curs_hook = term_curs_pocket;
	t->wipe_hook = term_wipe_pocket;
	t->text_hook = term_text_pocket;
	t->data = NULL;
	Term_activate(t);
	angband_term[0] = t;
	apply_zoom();
	return 0;
}

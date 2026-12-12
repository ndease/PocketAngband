/*
 * pocket.h - shared declarations for the PocketAngband frontend.
 */
#ifndef POCKET_H
#define POCKET_H

#include <stdbool.h>
#include <stdint.h>

#include "controls.h"
#include "font.h"

/*
 * Text grid: 80x29 either way. On 400x360, 5x12 cells (the 5x8 font with
 * extra leading) and a 12 pixel hint bar; on 320x240, 4x8 cells (a 3x5
 * font) and an 8 pixel hint bar.
 */
#ifdef POCKET_SCREEN_320
#define CELL_W 4
#define CELL_H 8
#define HINT_H 8
#define TERM_FONT font_4x8   /* the terminal's text */
#define UI_FONT font_4x8     /* small overlay text: hint bar, wheel */
#define BIG_FONT font_11x16  /* large overlay text: wheel, keyboard */
#else
#define CELL_W 5
#define CELL_H 12
#define HINT_H 12
#define TERM_FONT font_5x8
#define UI_FONT font_5x8
#define BIG_FONT font_8x12
#endif
#define TERM_COLS (POCKET_FB_W / CELL_W)              /* 80 */
#define TERM_ROWS ((POCKET_FB_H - HINT_H) / CELL_H)   /* 29 */

/* --- renderer (pocket-term.c) --- */
errr init_pocket_term(void);
void pocket_present(void);         /* compose term + overlays, show it */
void pocket_request_present(void); /* mark the screen as needing a redraw */
void pocket_present_if_needed(void);
void pocket_zoom_cycle(void);
int pocket_zoom_level(void);

/* Drawing helpers for overlays, in framebuffer pixels. */
void pk_fill(uint16_t *fb, int x, int y, int w, int h, uint16_t c);
void pk_frame(uint16_t *fb, int x, int y, int w, int h, uint16_t c);
int pk_text(uint16_t *fb, int x, int y, const char *s, uint16_t fg,
            const struct pocket_font *f);

/* --- input (pocket-input.c) --- */
void pocket_input_install_hooks(void);
/* Poll buttons and feed Angband; if wait, block until a key is queued. */
void pocket_input_poll(bool wait);
/* Draw hint bar, wheel and keyboard over the composed frame. */
void pocket_input_draw_overlays(uint16_t *fb);

/* --- storage (pocket-main.c) --- */
/* Store the save image if /user changed since the last call. */
void pocket_persist(void);

#endif

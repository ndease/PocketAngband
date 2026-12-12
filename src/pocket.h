/*
 * pocket.h - shared declarations for the PocketAngband frontend.
 */
#ifndef POCKET_H
#define POCKET_H

#include <stdbool.h>
#include <stdint.h>

#include "controls.h"
#include "font.h"

/* Text grid: 5x12 pixel cells give an 80 column terminal on 400 pixels. */
#define CELL_W 5
#define CELL_H 12
#define TERM_COLS (400 / CELL_W)          /* 80 */
#define HINT_H 12                          /* hint bar at the bottom */
#define TERM_ROWS ((360 - HINT_H) / CELL_H) /* 29 */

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

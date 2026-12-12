#ifndef POCKET_FONT_H
#define POCKET_FONT_H

#include <stdint.h>

/* Bitmap font: 256 glyphs of `height` rows; bit 15 is the leftmost pixel. */
struct pocket_font {
	int width;
	int height;
	const uint16_t *bits;
};

extern const struct pocket_font font_4x8;
extern const struct pocket_font font_5x8;
extern const struct pocket_font font_8x12;
extern const struct pocket_font font_12x24;

#endif

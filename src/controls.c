/*
 * controls.c - gesture recogniser, context mappings and hint text.
 * See controls.h and docs/CONTROLS.md.
 */
#include "controls.h"
#include "hal.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/*
 * Angband key codes (ui-event.h). Duplicated so this file stays free of
 * Angband headers; pocket-input.c checks they still match at compile time.
 */
#define K_ESCAPE    0xE000
#define K_ENTER     0x9c
#define K_ARROW_DN  0x80
#define K_ARROW_LT  0x81
#define K_ARROW_RT  0x82
#define K_ARROW_UP  0x83
#define K_PGUP      0x95
#define K_PGDN      0x97
#define K_CTRL(c)   ((c) & 0x1F)

/* --- gesture recogniser ---------------------------------------------- */

void pk_rec_init(struct pk_recognizer *r)
{
	memset(r, 0, sizeof(*r));
	r->chord_ms = PK_CHORD_MS;
	r->hold_ms = PK_HOLD_MS;
	r->repeat_delay_ms = PK_REPEAT_DELAY_MS;
	r->repeat_rate_ms = PK_REPEAT_RATE_MS;
}

void pk_rec_configure(struct pk_recognizer *r, uint32_t mod_mask,
                      uint32_t hold_mask)
{
	r->mod_mask = mod_mask & ~PB_DPAD;
	r->hold_mask = hold_mask & ~PB_DPAD;
}

int pk_dpad_to_dir(uint32_t bits)
{
	int dx = 0, dy = 0;
	if (bits & PB_UP) dy--;
	if (bits & PB_DOWN) dy++;
	if (bits & PB_LEFT) dx--;
	if (bits & PB_RIGHT) dx++;
	/* keypad layout: 7 8 9 / 4 5 6 / 1 2 3 */
	return 5 + dx - 3 * dy;
}

static bool dir_is_diagonal(int d)
{
	return d == 1 || d == 3 || d == 7 || d == 9;
}

static int bit_index(uint32_t b)
{
	int i = 0;
	while (b > 1) { b >>= 1; i++; }
	return i;
}

#define EMIT(...) do { \
	if (n < max) { struct pk_gesture g_ = { __VA_ARGS__ }; out[n++] = g_; } \
} while (0)

static int emit_dir(struct pk_recognizer *r, uint32_t now, uint32_t held,
                    int dir, bool repeat, struct pk_gesture *out, int n,
                    int max)
{
	uint32_t mods = held & r->mod_mask;
	EMIT(.type = PK_G_DIR, .dir = dir, .mods = mods, .repeat = repeat);
	/* Using a modifier with the D-pad means it must not also tap. */
	r->consumed |= mods;
	r->dpad_dir = dir;
	r->next_repeat = now + (repeat ? r->repeat_rate_ms : r->repeat_delay_ms);
	return n;
}

int pk_rec_update(struct pk_recognizer *r, uint32_t buttons, uint32_t now,
                  struct pk_gesture *out, int max)
{
	int n = 0;
	uint32_t pressed = buttons & ~r->prev;
	uint32_t released = r->prev & ~buttons;
	uint32_t deferred = r->mod_mask | r->hold_mask;
	uint32_t b;

	for (b = 1; b; b <<= 1)
		if (pressed & b) r->press_time[bit_index(b)] = now;

	/* Ordinary buttons fire immediately on press. */
	for (b = 1; b; b <<= 1) {
		uint32_t mods;
		if (!(pressed & b) || (b & PB_DPAD)) continue;
		if (b & deferred) {
			r->consumed &= ~b;
			continue;
		}
		mods = buttons & r->mod_mask & ~b;
		EMIT(.type = PK_G_TAP, .button = b, .mods = mods);
		r->consumed |= mods;
	}

	/* Deferred buttons tap on release unless used as a modifier/hold. */
	for (b = 1; b; b <<= 1) {
		uint32_t mods;
		if (!(released & b) || !(b & deferred) || (b & PB_DPAD)) continue;
		/* A long, unused press of a modifier is a "peek" at its layer
		 * (the hint bar shows it), not a tap. */
		if (!(r->consumed & b) &&
		    now - r->press_time[bit_index(b)] < r->hold_ms) {
			mods = buttons & r->mod_mask & ~b;
			EMIT(.type = PK_G_TAP, .button = b, .mods = mods);
			r->consumed |= mods;
		}
		r->consumed &= ~b;
	}

	/* Holds. */
	for (b = 1; b; b <<= 1) {
		uint32_t mods;
		if (!(buttons & b & r->hold_mask) || (r->consumed & b)) continue;
		if (now - r->press_time[bit_index(b)] < r->hold_ms) continue;
		mods = buttons & r->mod_mask & ~b;
		EMIT(.type = PK_G_HOLD, .button = b, .mods = mods);
		r->consumed |= b | mods;
	}

	/* D-pad: chords, releases and repeat. */
	{
		uint32_t d = buttons & PB_DPAD;
		uint32_t prev_d = r->prev & PB_DPAD;

		if (d != prev_d) {
			if (!d) {
				/* A quick tap released inside the chord window. */
				if (r->dpad_pending) {
					int dir = pk_dpad_to_dir(r->dpad_pending);
					if (dir != 5)
						n = emit_dir(r, now, r->prev, dir, false, out, n, max);
				}
				r->dpad_pending = 0;
				r->dpad_emitted = 0;
				r->dpad_dir = 0;
			} else if (r->dpad_emitted && !(d & ~r->dpad_emitted)) {
				/* Let go of half a diagonal: keep repeating, no new step. */
				int dir = pk_dpad_to_dir(d);
				r->dpad_pending = 0;
				r->dpad_emitted = d;
				r->dpad_dir = (dir == 5) ? 0 : dir;
				r->next_repeat = now + r->repeat_delay_ms;
			} else {
				int dir = pk_dpad_to_dir(d);
				if (dir_is_diagonal(dir)) {
					n = emit_dir(r, now, buttons, dir, false, out, n, max);
					r->dpad_pending = 0;
					r->dpad_emitted = d;
				} else {
					if (!r->dpad_pending) r->dpad_pending_since = now;
					r->dpad_pending = d;
					r->dpad_dir = 0;
				}
			}
		}

		if (r->dpad_pending && now - r->dpad_pending_since >= r->chord_ms) {
			int dir = pk_dpad_to_dir(r->dpad_pending);
			if (dir != 5)
				n = emit_dir(r, now, buttons, dir, false, out, n, max);
			r->dpad_emitted = r->dpad_pending;
			r->dpad_pending = 0;
		}

		if (d && !r->dpad_pending && r->dpad_dir &&
		    (int32_t)(now - r->next_repeat) >= 0)
			n = emit_dir(r, now, buttons, r->dpad_dir, true, out, n, max);
	}

	r->prev = buttons;
	return n;
}

/* --- context mappings ------------------------------------------------- */

void pk_context_masks(enum pk_context ctx, uint32_t *mod_mask,
                      uint32_t *hold_mask)
{
	switch (ctx) {
	case PK_CTX_COMMAND:
		/* L = shift layer, B = run, X = quick wheel */
		*mod_mask = PB_L | PB_B | PB_X;
		*hold_mask = PB_R | PB_SELECT;
		break;
	case PK_CTX_TARGET:
	case PK_CTX_MENU:
		*mod_mask = 0;
		*hold_mask = 0;
		break;
	default:
		*mod_mask = 0;
		*hold_mask = 0;
		break;
	}
}

static struct pk_intent keys(int n, ...);

static struct pk_intent make(enum pk_intent_kind kind, int dir, int arg)
{
	struct pk_intent in;
	memset(&in, 0, sizeof(in));
	in.kind = kind;
	in.dir = dir;
	in.arg = arg;
	return in;
}

static struct pk_intent keys(int n, ...)
{
	struct pk_intent in = make(PK_I_KEYS, 0, 0);
	va_list ap;
	int i;
	va_start(ap, n);
	for (i = 0; i < n && i < PK_MAX_KEYS; i++)
		in.keys[i] = va_arg(ap, uint32_t);
	va_end(ap);
	in.nkeys = i;
	return in;
}

static struct pk_intent with_kind(struct pk_intent in, enum pk_intent_kind k)
{
	in.kind = k;
	return in;
}

static uint32_t dir_to_arrow(int dir)
{
	switch (dir) {
	case 8: return K_ARROW_UP;
	case 2: return K_ARROW_DN;
	case 4: return K_ARROW_LT;
	case 6: return K_ARROW_RT;
	default: return 0;
	}
}

static struct pk_intent map_command(const struct pk_gesture *g)
{
	bool L = (g->mods & PB_L) != 0;

	if (g->type == PK_G_DIR) {
		if (g->mods & PB_X) return make(PK_I_WHEEL_SLOT, g->dir, L ? 2 : 1);
		if (L) return g->repeat ? make(PK_I_NONE, 0, 0)
		                        : make(PK_I_ALTER, g->dir, 0);
		if (g->mods & PB_B) return g->repeat ? make(PK_I_NONE, 0, 0)
		                                     : make(PK_I_RUN, g->dir, 0);
		return make(PK_I_WALK, g->dir, 0);
	}

	if (g->type == PK_G_HOLD) {
		switch (g->button) {
		case PB_R: return make(PK_I_TARGET_MODE, 0, 0);
		case PB_SELECT: return keys(1, (uint32_t)'M');       /* full map */
		}
		return make(PK_I_NONE, 0, 0);
	}

	if (g->type != PK_G_TAP) return make(PK_I_NONE, 0, 0);

	switch (g->button) {
	case PB_A:
		return L ? make(PK_I_LOOK_MODE, 0, 0) : make(PK_I_SMART, 0, 0);
	case PB_B:
		if (L) return keys(3, (uint32_t)'R', (uint32_t)'&', (uint32_t)K_ENTER);
		return keys(1, (uint32_t)K_ESCAPE);
	case PB_X:
		return make(PK_I_WHEEL_OPEN, 0, L ? 2 : 0);
	case PB_Y:
		return keys(1, (uint32_t)(L ? 'e' : 'i'));
	case PB_R:
		return keys(1, (uint32_t)(L ? 'n' : 'h'));
	case PB_START:
		return L ? keys(1, (uint32_t)'C') : keys(1, (uint32_t)K_ENTER);
	case PB_SELECT:
		return L ? keys(1, (uint32_t)K_CTRL('P')) : make(PK_I_ZOOM, 0, 0);
	case PB_L:
		/* L tapped on its own: show the overhead map's neighbour, the
		 * visible monster list. */
		return keys(1, (uint32_t)'[');
	}
	return make(PK_I_NONE, 0, 0);
}

static struct pk_intent map_direction(const struct pk_gesture *g)
{
	if (g->type == PK_G_DIR) return make(PK_I_DIR, g->dir, 0);
	if (g->type != PK_G_TAP) return make(PK_I_NONE, 0, 0);
	switch (g->button) {
	case PB_A: return make(PK_I_AIM_DEFAULT, 0, 0);
	case PB_R: return make(PK_I_TARGET_MODE, 0, 0);
	case PB_B:
	case PB_SELECT: return keys(1, (uint32_t)K_ESCAPE);
	}
	return make(PK_I_NONE, 0, 0);
}

static struct pk_intent map_target(const struct pk_gesture *g)
{
	if (g->type == PK_G_DIR) {
		struct pk_intent in = keys(1, (uint32_t)('0' + g->dir));
		return in;
	}
	if (g->type != PK_G_TAP) return make(PK_I_NONE, 0, 0);
	switch (g->button) {
	case PB_A: return with_kind(keys(1, (uint32_t)'t'), PK_I_LEAVE_TARGET);
	case PB_B: return with_kind(keys(1, (uint32_t)K_ESCAPE), PK_I_LEAVE_TARGET);
	case PB_R: return keys(1, (uint32_t)' ');   /* next target */
	case PB_L: return keys(1, (uint32_t)'-');   /* previous target */
	case PB_Y: return keys(1, (uint32_t)'r');   /* recall monster */
	case PB_X: return keys(1, (uint32_t)'p');   /* jump to player / free look */
	case PB_START:
		/* travel to the looked-at grid */
		return with_kind(keys(1, (uint32_t)'g'), PK_I_LEAVE_TARGET);
	}
	return make(PK_I_NONE, 0, 0);
}

static struct pk_intent map_menu_common(const struct pk_gesture *g)
{
	if (g->type == PK_G_DIR) {
		uint32_t k = dir_to_arrow(g->dir);
		return k ? keys(1, k) : make(PK_I_NONE, 0, 0);
	}
	if (g->type != PK_G_TAP) return make(PK_I_NONE, 0, 0);
	switch (g->button) {
	case PB_A:
	case PB_START: return keys(1, (uint32_t)K_ENTER);
	case PB_B: return keys(1, (uint32_t)K_ESCAPE);
	case PB_SELECT: return make(PK_I_KEYBOARD, 0, 0);
	}
	return make(PK_I_NONE, 0, 0);
}

static struct pk_intent map_menu(const struct pk_gesture *g)
{
	if (g->type == PK_G_TAP) {
		switch (g->button) {
		case PB_L: return keys(1, (uint32_t)K_PGUP);
		case PB_R: return keys(1, (uint32_t)K_PGDN);
		case PB_X: return keys(1, (uint32_t)' ');
		case PB_Y: return keys(1, (uint32_t)'?');
		}
	}
	return map_menu_common(g);
}

static struct pk_intent map_item(const struct pk_gesture *g)
{
	if (g->type == PK_G_TAP) {
		switch (g->button) {
		case PB_L: return keys(1, (uint32_t)'/');  /* inventory <-> equipment */
		case PB_R: return keys(1, (uint32_t)'|');  /* quiver */
		case PB_Y: return keys(1, (uint32_t)'-');  /* floor */
		}
	}
	return map_menu_common(g);
}

static struct pk_intent map_confirm(const struct pk_gesture *g)
{
	if (g->type == PK_G_TAP) {
		switch (g->button) {
		case PB_A: return keys(1, (uint32_t)'y');
		case PB_B: return keys(1, (uint32_t)'n');
		}
	}
	/* Other answers some prompts accept (e.g. quick start's 'C' or '=')
	 * are reachable through the keyboard on Select. */
	return map_menu_common(g);
}

static struct pk_intent map_text(const struct pk_gesture *g)
{
	/* The on-screen keyboard normally owns input here; this is only
	 * reached if the player closed it. */
	if (g->type == PK_G_TAP) {
		switch (g->button) {
		case PB_A:
		case PB_START: return keys(1, (uint32_t)K_ENTER);
		case PB_B: return keys(1, (uint32_t)K_ESCAPE);
		case PB_X:
		case PB_Y:
		case PB_SELECT: return make(PK_I_KEYBOARD, 0, 0);
		}
	}
	return make(PK_I_NONE, 0, 0);
}

struct pk_intent pk_map(enum pk_context ctx, const struct pk_gesture *g)
{
	switch (ctx) {
	case PK_CTX_COMMAND: return map_command(g);
	case PK_CTX_DIRECTION: return map_direction(g);
	case PK_CTX_TARGET: return map_target(g);
	case PK_CTX_ITEM: return map_item(g);
	case PK_CTX_CONFIRM: return map_confirm(g);
	case PK_CTX_TEXT: return map_text(g);
	case PK_CTX_MENU:
	default: return map_menu(g);
	}
}

/* --- hint bar text ------------------------------------------------------ */

const char *pk_context_name(enum pk_context ctx)
{
	static const char *names[PK_CTX_MAX] = {
		"MENU", "MAP", "AIM", "LOOK", "ITEM", "Y/N", "TEXT"
	};
	return (ctx >= 0 && ctx < PK_CTX_MAX) ? names[ctx] : "?";
}

void pk_hint_text(enum pk_context ctx, uint32_t held, const char *smart_label,
                  char *out, int outlen)
{
	const char *s;
	char buf[160];

	switch (ctx) {
	case PK_CTX_COMMAND:
		if (held & PB_L)
			s = "+:Tunnel/Open A:Look B:Rest X:Wheel2 Y:Equip R:Repeat St:Char Se:Msgs";
		else if (held & PB_B)
			s = "+:Run";
		else if (held & PB_X)
			s = "+:Quick action (see wheel)";
		else {
			snprintf(buf, sizeof(buf),
			         "A:%s B+:Run X:Wheel Y:Inven R:Fire L:More St:Menu Se:Zoom",
			         smart_label ? smart_label : "Act");
			s = buf;
		}
		break;
	case PK_CTX_DIRECTION:
		s = "+:Direction A:At target/nearest R:Pick target B:Cancel";
		break;
	case PK_CTX_TARGET:
		s = "+:Move A:Select R/L:Next/Prev Y:Recall X:Player St:Travel B:Done";
		break;
	case PK_CTX_ITEM:
		s = "+:Choose A:OK B:Cancel L:Inven/Equip R:Quiver Y:Floor Se:Keys";
		break;
	case PK_CTX_CONFIRM:
		s = "A:Yes B:No Se:Keyboard (other answers)";
		break;
	case PK_CTX_TEXT:
		s = "A:OK B:Cancel Y:Keyboard";
		break;
	case PK_CTX_MENU:
	default:
		s = "+:Move A:OK B:Back L/R:Page X:Space Y:? Se:Keyboard";
		break;
	}
	snprintf(out, (size_t)outlen, "%s", s);
}

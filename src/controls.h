/*
 * controls.h - the PocketAngband control system (pure logic, no Angband).
 *
 * Two layers:
 *
 * 1. The gesture recogniser turns the raw button bitmask over time into
 *    gestures: 8-way directions (diagonals from two-button chords on the
 *    D-pad, with auto-repeat), taps and holds. Buttons can be declared
 *    "modifiers" for the current context: they then fire on release (as a
 *    tap) only if nothing else was pressed while they were held, and are
 *    reported in the `mods` of any gesture made while they are down.
 *
 * 2. The mapper turns (context, gesture) into an intent: a keystroke
 *    sequence for Angband, or a frontend action (open the quick wheel,
 *    resolve the smart action, change zoom...).
 *
 * Keeping both layers free of Angband makes them unit-testable on any host.
 */
#ifndef POCKET_CONTROLS_H
#define POCKET_CONTROLS_H

#include <stdbool.h>
#include <stdint.h>

/* Timing defaults (milliseconds). */
#define PK_CHORD_MS        70   /* window to turn two D-pad presses into a diagonal */
#define PK_HOLD_MS        450   /* press length that counts as a hold */
/* Held-direction walking: about 14 steps a second, close to a keyboard's
 * auto-repeat. Repeats are only made while the game waits for input, so a
 * slow turn never queues extra steps to run on after release. */
#define PK_REPEAT_DELAY_MS 250  /* first auto-repeat of a held direction */
#define PK_REPEAT_RATE_MS   70  /* subsequent auto-repeats */

/*
 * Input contexts: what Angband is waiting for. Determined by the frontend
 * from Angband's input hooks (see pocket-input.c).
 */
enum pk_context {
	PK_CTX_MENU = 0,  /* anything else: menus, -more-, stores, birth, help */
	PK_CTX_COMMAND,   /* waiting for a game command on the map */
	PK_CTX_DIRECTION, /* "Direction?" prompt (aim / repeatable direction) */
	PK_CTX_TARGET,    /* interactive look / targeting mode */
	PK_CTX_ITEM,      /* choosing an item from inventory/equipment/quiver */
	PK_CTX_CONFIRM,   /* yes/no question */
	PK_CTX_TEXT,      /* typing a string or a quantity */
	PK_CTX_MAX
};

enum pk_gesture_type { PK_G_NONE = 0, PK_G_DIR, PK_G_TAP, PK_G_HOLD };

struct pk_gesture {
	enum pk_gesture_type type;
	int dir;          /* PK_G_DIR: keypad direction 1-9 (never 5) */
	uint32_t button;  /* PK_G_TAP / PK_G_HOLD: one PB_* bit */
	uint32_t mods;    /* modifier buttons held when the gesture happened */
	bool repeat;      /* PK_G_DIR produced by auto-repeat */
};

struct pk_recognizer {
	/* configuration */
	uint32_t mod_mask;   /* buttons acting as modifiers (fire on release) */
	uint32_t hold_mask;  /* buttons that produce PK_G_HOLD */
	uint32_t chord_ms, hold_ms, repeat_delay_ms, repeat_rate_ms;

	/* state */
	uint32_t prev;            /* buttons held at last update */
	uint32_t press_time[16];  /* when each button went down */
	uint32_t consumed;        /* deferred buttons that must not tap on release */
	uint32_t dpad_pending;    /* set awaiting the chord window, 0 if none */
	uint32_t dpad_pending_since;
	uint32_t dpad_emitted;    /* set last emitted as a direction */
	int dpad_dir;             /* direction for auto-repeat, 0 if none */
	uint32_t next_repeat;
};

void pk_rec_init(struct pk_recognizer *r);

/* Change which buttons are modifiers / holdable (e.g. on context change). */
void pk_rec_configure(struct pk_recognizer *r, uint32_t mod_mask,
                      uint32_t hold_mask);

/*
 * Feed the current button state. Writes up to `max` gestures to `out` and
 * returns how many. Call regularly (every frame / poll) even if nothing
 * changed, so that chord windows, holds and repeats are timed.
 */
int pk_rec_update(struct pk_recognizer *r, uint32_t buttons, uint32_t now,
                  struct pk_gesture *out, int max);

/* Keypad direction (1-9, 5 = none) for a D-pad bit set. */
int pk_dpad_to_dir(uint32_t bits);

/* --- intents --------------------------------------------------------- */

enum pk_intent_kind {
	PK_I_NONE = 0,
	PK_I_KEYS,         /* send keys[0..nkeys) to Angband */
	PK_I_WALK,         /* move one step in dir */
	PK_I_RUN,          /* run in dir */
	PK_I_ALTER,        /* tunnel / open / disarm in dir */
	PK_I_DIR,          /* answer a direction prompt with dir */
	PK_I_SMART,        /* the context-sensitive "do the obvious thing" */
	PK_I_AIM_DEFAULT,  /* aim at current target, else nearest monster */
	PK_I_TARGET_MODE,  /* enter interactive targeting (keys + TARGET ctx) */
	PK_I_LOOK_MODE,    /* enter look mode (keys + TARGET ctx) */
	PK_I_LEAVE_TARGET, /* send keys, then leave TARGET ctx */
	PK_I_WHEEL_OPEN,   /* open the quick-action wheel on page `arg` */
	PK_I_WHEEL_SLOT,   /* run wheel slot `dir` on page `arg` directly */
	PK_I_ZOOM,         /* cycle map zoom */
	PK_I_KEYBOARD,     /* open the on-screen keyboard */
};

#define PK_MAX_KEYS 8

struct pk_intent {
	enum pk_intent_kind kind;
	int dir;
	int arg;
	int nkeys;
	uint32_t keys[PK_MAX_KEYS];
};

/* Modifier and hold masks the recogniser should use in a context. */
void pk_context_masks(enum pk_context ctx, uint32_t *mod_mask,
                      uint32_t *hold_mask);

/* Map a gesture to an intent for the given context. */
struct pk_intent pk_map(enum pk_context ctx, const struct pk_gesture *g);

/*
 * Short help for the hint bar: fills `out` with "button:meaning" pairs for
 * the context given the currently held modifiers. `smart_label` names what
 * the smart button would do right now (may be NULL).
 */
void pk_hint_text(enum pk_context ctx, uint32_t held, const char *smart_label,
                  char *out, int outlen);

const char *pk_context_name(enum pk_context ctx);

#endif

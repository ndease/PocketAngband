/*
 * Unit tests for the gesture recogniser and context mappings.
 * Build and run with `make test`.
 */
#include <stdio.h>
#include <string.h>

#include "controls.h"
#include "hal.h"

static int failures, checks;

#define CHECK(cond) do { \
	checks++; \
	if (!(cond)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while (0)

/* Drive the recogniser: hold `buttons` from time t0 to t1 in 5ms steps,
 * collecting gestures. */
static int run(struct pk_recognizer *r, uint32_t buttons, uint32_t t0,
               uint32_t t1, struct pk_gesture *out, int max)
{
	int n = 0;
	uint32_t t;
	for (t = t0; t < t1; t += 5)
		n += pk_rec_update(r, buttons, t, out + n, max - n);
	return n;
}

static struct pk_recognizer fresh(enum pk_context ctx)
{
	struct pk_recognizer r;
	uint32_t m, h;
	pk_rec_init(&r);
	pk_context_masks(ctx, &m, &h);
	pk_rec_configure(&r, m, h);
	return r;
}

static void test_cardinal_tap(void)
{
	struct pk_recognizer r = fresh(PK_CTX_COMMAND);
	struct pk_gesture g[16];
	int n = run(&r, PB_UP, 0, 30, g, 16);       /* released inside chord window */
	n += run(&r, 0, 30, 100, g + n, 16 - n);
	CHECK(n == 1);
	CHECK(g[0].type == PK_G_DIR && g[0].dir == 8 && !g[0].repeat);
}

static void test_diagonal_chord(void)
{
	struct pk_recognizer r = fresh(PK_CTX_COMMAND);
	struct pk_gesture g[16];
	int n = run(&r, PB_UP, 0, 40, g, 16);        /* first half of the chord */
	CHECK(n == 0);
	n += run(&r, PB_UP | PB_RIGHT, 40, 100, g + n, 16 - n);
	CHECK(n == 1 && g[0].dir == 9);
	/* releasing one half must not produce a cardinal step */
	n += run(&r, PB_RIGHT, 100, 200, g + n, 16 - n);
	n += run(&r, 0, 200, 250, g + n, 16 - n);
	CHECK(n == 1);
}

static void test_simultaneous_diagonal(void)
{
	struct pk_recognizer r = fresh(PK_CTX_COMMAND);
	struct pk_gesture g[16];
	int n = run(&r, PB_DOWN | PB_LEFT, 0, 50, g, 16);
	CHECK(n == 1 && g[0].dir == 1);
}

static void test_slow_second_press_is_cardinal_then_diagonal(void)
{
	struct pk_recognizer r = fresh(PK_CTX_COMMAND);
	struct pk_gesture g[16];
	int n = run(&r, PB_LEFT, 0, 150, g, 16);     /* past chord window */
	CHECK(n == 1 && g[0].dir == 4);
	n += run(&r, PB_LEFT | PB_UP, 150, 200, g + n, 16 - n);
	CHECK(n == 2 && g[1].dir == 7);
}

static void test_repeat(void)
{
	struct pk_recognizer r = fresh(PK_CTX_COMMAND);
	struct pk_gesture g[32];
	int n = run(&r, PB_RIGHT, 0, 1000, g, 32);
	int i, repeats = 0;
	CHECK(n >= 3);
	CHECK(g[0].dir == 6 && !g[0].repeat);
	for (i = 1; i < n; i++) if (g[i].repeat && g[i].dir == 6) repeats++;
	CHECK(repeats == n - 1);
}

static void test_opposites_ignored(void)
{
	struct pk_recognizer r = fresh(PK_CTX_COMMAND);
	struct pk_gesture g[16];
	int n = run(&r, PB_UP | PB_DOWN, 0, 200, g, 16);
	CHECK(n == 0);
}

static void test_modifier_run(void)
{
	/* Hold B, press a direction: run, and B must not tap on release. */
	struct pk_recognizer r = fresh(PK_CTX_COMMAND);
	struct pk_gesture g[16];
	struct pk_intent in;
	int n = run(&r, PB_B, 0, 50, g, 16);
	CHECK(n == 0);
	n += run(&r, PB_B | PB_LEFT, 50, 150, g + n, 16 - n);
	CHECK(n == 1 && g[0].type == PK_G_DIR && (g[0].mods & PB_B));
	in = pk_map(PK_CTX_COMMAND, &g[0]);
	CHECK(in.kind == PK_I_RUN && in.dir == 4);
	n += run(&r, PB_B, 150, 200, g + n, 16 - n);
	n += run(&r, 0, 200, 250, g + n, 16 - n);
	CHECK(n == 1);
}

static void test_modifier_tap_on_release(void)
{
	struct pk_recognizer r = fresh(PK_CTX_COMMAND);
	struct pk_gesture g[16];
	struct pk_intent in;
	int n = run(&r, PB_B, 0, 100, g, 16);
	CHECK(n == 0);                               /* nothing yet: B is deferred */
	n += run(&r, 0, 100, 150, g + n, 16 - n);
	CHECK(n == 1 && g[0].type == PK_G_TAP && g[0].button == PB_B);
	in = pk_map(PK_CTX_COMMAND, &g[0]);
	CHECK(in.kind == PK_I_KEYS && in.keys[0] == 0xE000);
}

static void test_long_modifier_press_is_peek(void)
{
	struct pk_recognizer r = fresh(PK_CTX_COMMAND);
	struct pk_gesture g[16];
	int n = run(&r, PB_L, 0, 800, g, 16);
	n += run(&r, 0, 800, 850, g + n, 16 - n);
	CHECK(n == 0);
}

static void test_shift_layer(void)
{
	/* L + B = rest, L + A = look, L + dir = alter */
	struct pk_recognizer r = fresh(PK_CTX_COMMAND);
	struct pk_gesture g[16];
	struct pk_intent in;
	int n = run(&r, PB_L, 0, 50, g, 16);
	n += run(&r, PB_L | PB_A, 50, 80, g + n, 16 - n);
	CHECK(n == 1 && g[0].button == PB_A && (g[0].mods & PB_L));
	in = pk_map(PK_CTX_COMMAND, &g[0]);
	CHECK(in.kind == PK_I_LOOK_MODE);
	n += run(&r, PB_L, 80, 100, g + n, 16 - n);
	n += run(&r, PB_L | PB_B, 100, 130, g + n, 16 - n);
	n += run(&r, PB_L, 130, 160, g + n, 16 - n);   /* B released: tap with L */
	CHECK(n == 2 && g[1].button == PB_B && (g[1].mods & PB_L));
	in = pk_map(PK_CTX_COMMAND, &g[1]);
	CHECK(in.kind == PK_I_KEYS && in.nkeys == 3 && in.keys[0] == 'R');
	n += run(&r, PB_L | PB_UP, 160, 260, g + n, 16 - n);
	CHECK(n == 3 && g[2].type == PK_G_DIR);
	in = pk_map(PK_CTX_COMMAND, &g[2]);
	CHECK(in.kind == PK_I_ALTER && in.dir == 8);
	n += run(&r, 0, 260, 300, g + n, 16 - n);
	CHECK(n == 3);                                 /* L was used: no tap */
}

static void test_hold_r_targets(void)
{
	struct pk_recognizer r = fresh(PK_CTX_COMMAND);
	struct pk_gesture g[16];
	struct pk_intent in;
	int n = run(&r, PB_R, 0, PK_HOLD_MS + 50, g, 16);
	CHECK(n == 1 && g[0].type == PK_G_HOLD && g[0].button == PB_R);
	in = pk_map(PK_CTX_COMMAND, &g[0]);
	CHECK(in.kind == PK_I_TARGET_MODE);
	n += run(&r, 0, PK_HOLD_MS + 50, PK_HOLD_MS + 100, g + n, 16 - n);
	CHECK(n == 1);                                 /* no tap after a hold */

	r = fresh(PK_CTX_COMMAND);
	n = run(&r, PB_R, 0, 100, g, 16);
	n += run(&r, 0, 100, 150, g + n, 16 - n);
	CHECK(n == 1 && g[0].type == PK_G_TAP);
	in = pk_map(PK_CTX_COMMAND, &g[0]);
	CHECK(in.kind == PK_I_KEYS && in.keys[0] == 'h');
}

static void test_wheel_quick_slot(void)
{
	struct pk_recognizer r = fresh(PK_CTX_COMMAND);
	struct pk_gesture g[16];
	struct pk_intent in;
	int n = run(&r, PB_X, 0, 40, g, 16);
	n += run(&r, PB_X | PB_DOWN, 40, 140, g + n, 16 - n);
	CHECK(n == 1);
	in = pk_map(PK_CTX_COMMAND, &g[0]);
	CHECK(in.kind == PK_I_WHEEL_SLOT && in.dir == 2 && in.arg == 1);
	n += run(&r, 0, 140, 200, g + n, 16 - n);
	CHECK(n == 1);                                 /* X was used: wheel not opened */
}

static void test_menu_context(void)
{
	struct pk_gesture tap = { PK_G_TAP, 0, PB_A, 0, false };
	struct pk_gesture up = { PK_G_DIR, 8, 0, 0, false };
	struct pk_gesture diag = { PK_G_DIR, 9, 0, 0, false };
	struct pk_intent in = pk_map(PK_CTX_MENU, &tap);
	CHECK(in.kind == PK_I_KEYS && in.keys[0] == 0x9c);
	in = pk_map(PK_CTX_MENU, &up);
	CHECK(in.kind == PK_I_KEYS && in.keys[0] == 0x83);
	in = pk_map(PK_CTX_MENU, &diag);
	CHECK(in.kind == PK_I_NONE);
}

static void test_menu_buttons_are_immediate(void)
{
	/* Outside the map no button is deferred, so menus feel instant. */
	struct pk_recognizer r = fresh(PK_CTX_MENU);
	struct pk_gesture g[16];
	int n = run(&r, PB_B, 0, 10, g, 16);
	CHECK(n == 1 && g[0].type == PK_G_TAP && g[0].button == PB_B);
}

static void test_other_contexts(void)
{
	struct pk_gesture a = { PK_G_TAP, 0, PB_A, 0, false };
	struct pk_gesture b = { PK_G_TAP, 0, PB_B, 0, false };
	struct pk_gesture rr = { PK_G_TAP, 0, PB_R, 0, false };
	struct pk_gesture dir = { PK_G_DIR, 3, 0, 0, false };
	struct pk_intent in;

	in = pk_map(PK_CTX_CONFIRM, &a);
	CHECK(in.kind == PK_I_KEYS && in.keys[0] == 'y');
	in = pk_map(PK_CTX_CONFIRM, &b);
	CHECK(in.kind == PK_I_KEYS && in.keys[0] == 'n');
	in = pk_map(PK_CTX_DIRECTION, &dir);
	CHECK(in.kind == PK_I_DIR && in.dir == 3);
	in = pk_map(PK_CTX_DIRECTION, &a);
	CHECK(in.kind == PK_I_AIM_DEFAULT);
	in = pk_map(PK_CTX_DIRECTION, &rr);
	CHECK(in.kind == PK_I_TARGET_MODE);
	in = pk_map(PK_CTX_TARGET, &a);
	CHECK(in.kind == PK_I_LEAVE_TARGET && in.keys[0] == 't');
	in = pk_map(PK_CTX_TARGET, &rr);
	CHECK(in.kind == PK_I_KEYS && in.keys[0] == ' ');
	in = pk_map(PK_CTX_ITEM, &rr);
	CHECK(in.kind == PK_I_KEYS && in.keys[0] == '|');
}

static void test_every_context_has_hints(void)
{
	int c;
	char buf[200];
	for (c = 0; c < PK_CTX_MAX; c++) {
		pk_hint_text((enum pk_context)c, 0, "Act", buf, sizeof(buf));
		CHECK(strlen(buf) > 0 && strlen(buf) <= 74);
	}
	pk_hint_text(PK_CTX_COMMAND, PB_L, NULL, buf, sizeof(buf));
	CHECK(strstr(buf, "Rest") != NULL);
}

int main(void)
{
	test_cardinal_tap();
	test_diagonal_chord();
	test_simultaneous_diagonal();
	test_slow_second_press_is_cardinal_then_diagonal();
	test_repeat();
	test_opposites_ignored();
	test_modifier_run();
	test_modifier_tap_on_release();
	test_long_modifier_press_is_peek();
	test_shift_layer();
	test_hold_r_targets();
	test_wheel_quick_slot();
	test_menu_context();
	test_menu_buttons_are_immediate();
	test_other_contexts();
	test_every_context_has_hints();
	printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}

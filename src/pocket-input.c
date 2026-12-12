/*
 * pocket-input.c - feeds Pocket buttons into Angband.
 *
 *  - Tracks what Angband is waiting for (the input context) by wrapping
 *    Angband's UI input hooks (get_check_hook, get_aim_dir_hook, ...) and by
 *    watching inkey_flag, which Angband sets while it waits for a command.
 *  - Runs the gesture recogniser and context mapper from controls.c and
 *    executes the resulting intents.
 *  - Owns the three overlays: the hint bar, the quick-action wheel (with
 *    its adaptive "Suggested" page) and the on-screen keyboard.
 */
#include "angband.h"
#include "cave.h"
#include "cmd-core.h"
#include "game-input.h"
#include "game-world.h"
#include "init.h"
#include "monster.h"
#include "ui-game.h"
#include "mon-predicate.h"
#include "obj-gear.h"
#include "obj-ignore.h"
#include "obj-knowledge.h"
#include "obj-tval.h"
#include "obj-util.h"
#include "player-calcs.h"
#include "player-timed.h"
#include "player-util.h"
#include "target.h"
#include "ui-event.h"
#include "ui-input.h"
#include "ui-output.h"
#include "ui-term.h"

#include "hal.h"
#include "pocket.h"

/* controls.c duplicates these so it can stay Angband-free. */
#if ESCAPE != 0xE000 || KC_ENTER != 0x9c || ARROW_UP != 0x83 || \
	ARROW_DOWN != 0x80 || ARROW_LEFT != 0x81 || ARROW_RIGHT != 0x82 || \
	KC_PGUP != 0x95 || KC_PGDOWN != 0x97
#error "Angband key codes changed; update controls.c"
#endif

/* --- context tracking ---------------------------------------------------- */

#define CTX_STACK 16
static enum pk_context ctx_stack[CTX_STACK];
static int ctx_depth;
static bool target_mode;

static void ctx_push(enum pk_context c);
static void ctx_pop(void);

/*
 * Some yes/no questions (birth screens, quick start) read raw keys instead
 * of going through get_check_hook. Recognise them from the prompt text on
 * the cursor's row, the top row and the bottom row.
 */
static bool screen_shows_yes_no(void)
{
	int rows[3], r, x;
	rows[0] = Term->scr->cy;
	rows[1] = 0;
	rows[2] = Term->hgt - 1;
	for (r = 0; r < 3; r++) {
		char line[256];
		int y = rows[r], n = 0;
		if (y < 0 || y >= Term->hgt) continue;
		for (x = 0; x < Term->wid && n < (int)sizeof(line) - 1; x++) {
			wchar_t c = Term->scr->c[y][x];
			line[n++] = (c > 0 && c < 128) ? (char)tolower((int)c) : ' ';
		}
		line[n] = '\0';
		if (strstr(line, "[y/n]") || strstr(line, "'y':")) return true;
	}
	return false;
}

static enum pk_context current_context(void)
{
	if (target_mode) return PK_CTX_TARGET;
	if (ctx_depth > 0) return ctx_stack[ctx_depth - 1];
	if (inkey_flag && character_dungeon && screen_save_depth == 0)
		return PK_CTX_COMMAND;
	if (screen_shows_yes_no()) return PK_CTX_CONFIRM;
	return PK_CTX_MENU;
}

/* Hook wrappers: push a context for the duration of the prompt. */
static bool (*orig_get_string)(const char *, char *, size_t);
static int (*orig_get_quantity)(const char *, int);
static bool (*orig_get_check)(const char *);
static bool (*orig_get_rep_dir)(int *, bool);
static bool (*orig_get_aim_dir)(int *);
static bool (*orig_get_item)(struct object **, const char *, const char *,
                             cmd_code, item_tester, int);

static bool wrap_get_string(const char *p, char *buf, size_t len)
{
	bool r;
	ctx_push(PK_CTX_TEXT);
	r = orig_get_string(p, buf, len);
	ctx_pop();
	return r;
}

static int wrap_get_quantity(const char *p, int max)
{
	int r;
	ctx_push(PK_CTX_TEXT);
	r = orig_get_quantity(p, max);
	ctx_pop();
	return r;
}

static bool wrap_get_check(const char *p)
{
	bool r;
	ctx_push(PK_CTX_CONFIRM);
	r = orig_get_check(p);
	ctx_pop();
	return r;
}

static bool wrap_get_rep_dir(int *dp, bool allow_5)
{
	bool r;
	ctx_push(PK_CTX_DIRECTION);
	r = orig_get_rep_dir(dp, allow_5);
	ctx_pop();
	return r;
}

static bool wrap_get_aim_dir(int *dp)
{
	bool r;
	ctx_push(PK_CTX_DIRECTION);
	r = orig_get_aim_dir(dp);
	ctx_pop();
	target_mode = false;
	return r;
}

static bool wrap_get_item(struct object **choice, const char *pmt,
                          const char *str, cmd_code cmd, item_tester tester,
                          int mode)
{
	bool r;
	ctx_push(PK_CTX_ITEM);
	r = orig_get_item(choice, pmt, str, cmd, tester, mode);
	ctx_pop();
	return r;
}

void pocket_input_install_hooks(void)
{
	orig_get_string = get_string_hook;       get_string_hook = wrap_get_string;
	orig_get_quantity = get_quantity_hook;   get_quantity_hook = wrap_get_quantity;
	orig_get_check = get_check_hook;         get_check_hook = wrap_get_check;
	orig_get_rep_dir = get_rep_dir_hook;     get_rep_dir_hook = wrap_get_rep_dir;
	orig_get_aim_dir = get_aim_dir_hook;     get_aim_dir_hook = wrap_get_aim_dir;
	orig_get_item = get_item_hook;           get_item_hook = wrap_get_item;
}

/* --- key output ------------------------------------------------------------ */

static void send_key(uint32_t code)
{
	Term_keypress((keycode_t)code, 0);
}

static void send_keys(const uint32_t *k, int n)
{
	int i;
	for (i = 0; i < n; i++) send_key(k[i]);
}

static bool keys_pending(void)
{
	return Term->key_head != Term->key_tail;
}

/* --- actions: keys or a queued game command with an item --------------- */

struct action {
	char label[24];
	uint32_t keys[PK_MAX_KEYS];
	int nkeys;
	cmd_code cmd;          /* CMD_NULL unless an item command */
	struct object *obj;
};

static void action_keys(struct action *a, const char *label, const char *k)
{
	memset(a, 0, sizeof(*a));
	my_strcpy(a->label, label, sizeof(a->label));
	for (; *k && a->nkeys < PK_MAX_KEYS; k++)
		a->keys[a->nkeys++] = (*k == '\n') ? KC_ENTER : (uint32_t)(uint8_t)*k;
	a->cmd = CMD_NULL;
}

/* Object kind name without Angband's plural/article markup. */
static void short_name(const struct object *obj, char *buf, size_t len)
{
	const char *s = obj->kind->name;
	size_t n = 0;
	if (!strncmp(s, "& ", 2)) s += 2;
	for (; *s && n + 1 < len; s++)
		if (*s != '~' && *s != '&') buf[n++] = *s;
	buf[n] = '\0';
}

static void action_item(struct action *a, const char *verb, cmd_code cmd,
                        struct object *obj)
{
	char name[40];
	memset(a, 0, sizeof(*a));
	short_name(obj, name, sizeof(name));
	strnfmt(a->label, sizeof(a->label), "%s %s", verb, name);
	a->cmd = cmd;
	a->obj = obj;
}

static void run_action(const struct action *a)
{
	if (a->cmd != CMD_NULL && a->obj) {
		/* Queue the command with its item; the Escape makes the waiting
		 * command prompt return so the game loop runs the queue. */
		cmdq_push(a->cmd);
		cmd_set_arg_item(cmdq_peek(), "item", a->obj);
		send_key(ESCAPE);
		return;
	}
	/* Look and target from the wheel enter the LOOK context, as the
	 * buttons do (PK_I_LOOK_MODE, PK_I_TARGET_MODE). */
	if (a->nkeys == 1 && (a->keys[0] == 'l' || a->keys[0] == '*'))
		target_mode = true;
	send_keys(a->keys, a->nkeys);
}

/* --- game-state queries for the adaptive controls --------------------- */

static int monsters_in_view(void)
{
	int i, count = 0;
	for (i = 1; i < cave_monster_max(cave); i++) {
		struct monster *mon = cave_monster(cave, i);
		if (!mon || !mon->race) continue;
		if (monster_is_obvious(mon) && monster_is_in_view(mon)) count++;
	}
	return count;
}

static bool can_fire(void)
{
	struct object *bow = equipped_item_by_slot_name(player, "shooting");
	return bow && player->upkeep->quiver_cnt > 0;
}

/* First aware inventory item passing `test` whose name contains one of
 * `names` (earlier names preferred). */
static struct object *find_item(bool (*test)(const struct object *),
                                const char *const *names)
{
	int n, i;
	for (n = 0; names[n]; n++) {
		for (i = 0; i < z_info->pack_size; i++) {
			struct object *obj = player->upkeep->inven[i];
			if (!obj || !obj->kind) continue;
			if (test && !test(obj)) continue;
			if (!object_flavor_is_aware(obj)) continue;
			if (strstr(obj->kind->name, names[n])) return obj;
		}
	}
	return NULL;
}

static bool is_flask(const struct object *obj)
{
	return tval_is_fuel(obj);
}

/*
 * The smart action: what the A button does on the map. The order encodes
 * "what would the player almost certainly want here".
 */
static bool smart_action(struct action *a)
{
	struct object *obj;

	if (!character_dungeon || !player || !cave) return false;

	if (square_isdownstairs(cave, player->grid)) {
		action_keys(a, "Descend", ">");
		return true;
	}
	if (square_isupstairs(cave, player->grid)) {
		action_keys(a, "Ascend", "<");
		return true;
	}
	for (obj = square_object(cave, player->grid); obj; obj = obj->next) {
		if (!ignore_item_ok(player, obj)) {
			action_keys(a, "Pick up", "g");
			return true;
		}
	}
	if (monsters_in_view() > 0) {
		if (can_fire()) {
			action_keys(a, "Fire", "h");
			return true;
		}
		action_keys(a, "Wait", ",");
		return true;
	}
	if ((player->chp < player->mhp || player->csp < player->msp) &&
	    player_resting_can_regenerate(player)) {
		action_keys(a, "Rest", "R&\n");
		return true;
	}
	action_keys(a, "Wait", ",");
	return true;
}

/* --- quick-action wheel ---------------------------------------------- */

#define WHEEL_PAGES 4
static const char *wheel_page_names[WHEEL_PAGES] = {
	"Suggested", "Use", "Gear", "World"
};
/* Fill order for dynamic pages: up, right, down, left, then diagonals. */
static const int wheel_order[8] = { 8, 6, 2, 4, 9, 3, 1, 7 };

static struct action wheel[10]; /* indexed by keypad direction */
static bool wheel_valid[10];
static bool wheel_open;
static int wheel_page;
static int wheel_sel;

static void wheel_static(int page)
{
	static const struct { int dir; const char *label, *keys; } pages[][8] = {
		{ /* page 1: use items */
			{8, "Cast", "m"}, {9, "Aim wand", "a"}, {6, "Quaff", "q"},
			{3, "Use staff", "u"}, {2, "Read", "r"}, {1, "Zap rod", "z"},
			{4, "Fire", "f"}, {7, "Throw", "v"},
		},
		{ /* page 2: gear */
			{8, "Wear/Wield", "w"}, {9, "Take off", "t"}, {6, "Eat", "E"},
			{3, "Fuel light", "F"}, {2, "Drop", "d"}, {1, "Activate", "A"},
			{4, "Inscribe", "{"}, {7, "Ignore", "k"},
		},
		{ /* page 3: world */
			{8, "Map", "M"}, {9, "Monsters", "["}, {6, "Items seen", "]"},
			{3, "Knowledge", "~"}, {2, "Disarm", "D"}, {1, "Close door", "c"},
			{4, "Open", "o"}, {7, "Study", "G"},
		},
	};
	int i;
	for (i = 0; i < 8; i++) {
		int d = pages[page - 1][i].dir;
		action_keys(&wheel[d], pages[page - 1][i].label, pages[page - 1][i].keys);
		wheel_valid[d] = true;
	}
}

/*
 * The adaptive page: up to eight actions chosen from the player's state and
 * pack. Only items whose flavour is known are offered, so it never reveals
 * anything the player has not learned.
 */
static void wheel_suggest(void)
{
	static const char *const heal[] = { "Life", "*Healing*", "Healing",
		"Cure Critical", "Cure Serious", "Cure Light", NULL };
	static const char *const escape[] = { "Teleportation", "Phase Door",
		"Deep Descent", NULL };
	static const char *const recall[] = { "Word of Recall", NULL };
	struct action cand[16];
	int n = 0, i, seen = monsters_in_view();
	struct object *obj;

	if (player->chp < player->mhp * 2 / 3 &&
	    (obj = find_item(tval_is_potion, heal)))
		action_item(&cand[n++], "Quaff", CMD_QUAFF, obj);
	if (seen && player->chp < player->mhp / 2 &&
	    (obj = find_item(tval_is_scroll, escape)))
		action_item(&cand[n++], "Read", CMD_READ_SCROLL, obj);
	if (seen && can_fire())
		action_keys(&cand[n++], "Fire nearest", "h");
	if (seen) {
		static const char *const oil[] = { "Oil", NULL };
		if ((obj = find_item(is_flask, oil)))
			action_item(&cand[n++], "Throw", CMD_THROW, obj);
	}
	if (player->timed[TMD_FOOD] < PY_FOOD_HUNGRY) {
		static const char *const any[] = { "", NULL };
		if ((obj = find_item(tval_is_edible, any)))
			action_item(&cand[n++], "Eat", CMD_EAT, obj);
	}
	if (player_can_cast(player, false))
		action_keys(&cand[n++], "Cast", "m");
	if ((obj = find_item(tval_is_scroll, recall)))
		action_item(&cand[n++], "Read", CMD_READ_SCROLL, obj);
	if (!seen && player->chp < player->mhp)
		action_keys(&cand[n++], "Rest", "R&\n");
	/* Always-useful fillers. */
	action_keys(&cand[n++], "Look", "l");
	action_keys(&cand[n++], "Map", "M");
	action_keys(&cand[n++], "Repeat", "n");
	action_keys(&cand[n++], "Monsters", "[");

	for (i = 0; i < 8 && i < n; i++) {
		wheel[wheel_order[i]] = cand[i];
		wheel_valid[wheel_order[i]] = true;
	}
}

static void wheel_build(int page)
{
	memset(wheel_valid, 0, sizeof(wheel_valid));
	if (!character_dungeon) return;
	if (page == 0) wheel_suggest();
	else wheel_static(page);
}

static void wheel_show(int page)
{
	wheel_page = page;
	wheel_build(page);
	wheel_open = true;
	wheel_sel = 0;
	pocket_request_present();
}

static void wheel_run(int dir)
{
	if (dir < 1 || dir > 9 || !wheel_valid[dir]) return;
	wheel_open = false;
	run_action(&wheel[dir]);
}

static void wheel_gesture(const struct pk_gesture *g)
{
	if (g->type == PK_G_DIR) {
		if (!g->repeat) wheel_sel = g->dir;
	} else if (g->type == PK_G_TAP) {
		switch (g->button) {
		case PB_A: if (wheel_sel) wheel_run(wheel_sel); break;
		case PB_B:
		case PB_X: wheel_open = false; break;
		case PB_L: wheel_show((wheel_page + WHEEL_PAGES - 1) % WHEEL_PAGES); break;
		case PB_R: wheel_show((wheel_page + 1) % WHEEL_PAGES); break;
		}
	}
	pocket_request_present();
}

/* --- on-screen keyboard ---------------------------------------------- */

#define OSK_ROWS 4
#define OSK_COLS 13
static const char *osk_layout[2][OSK_ROWS] = {
	{ "abcdefghijklm", "nopqrstuvwxyz", "0123456789-.,", "!?'\"*/@#&()+:" },
	{ "ABCDEFGHIJKLM", "NOPQRSTUVWXYZ", "<>[]{}|\\_=~$%", "^;`         " },
};
static bool osk_open, osk_auto, osk_shift;
static int osk_row, osk_col;

static void osk_show(bool automatic)
{
	osk_open = true;
	osk_auto = automatic;
	pocket_request_present();
}

static void osk_gesture(const struct pk_gesture *g)
{
	if (g->type == PK_G_DIR) {
		int dx = (g->dir - 1) % 3 - 1, dy = 1 - (g->dir - 1) / 3;
		osk_col = (osk_col + dx + OSK_COLS) % OSK_COLS;
		osk_row = (osk_row + dy + OSK_ROWS) % OSK_ROWS;
	} else if (g->type == PK_G_TAP) {
		switch (g->button) {
		case PB_A: {
			char c = osk_layout[osk_shift][osk_row][osk_col];
			if (c != ' ') send_key((uint32_t)(uint8_t)c);
			break;
		}
		case PB_B: send_key(KC_BACKSPACE); break;
		case PB_X: send_key(' '); break;
		case PB_Y: osk_shift = !osk_shift; break;
		case PB_L: send_key(ARROW_LEFT); break;
		case PB_R: send_key(ARROW_RIGHT); break;
		case PB_START:
			send_key(KC_ENTER);
			if (!osk_auto) osk_open = false;
			break;
		case PB_SELECT:
			if (osk_auto) send_key(ESCAPE);
			osk_open = false;
			break;
		}
	}
	pocket_request_present();
}

/* --- context stack (needs the overlays above) -------------------------- */

static void ctx_push(enum pk_context c)
{
	if (ctx_depth < CTX_STACK) ctx_stack[ctx_depth] = c;
	ctx_depth++;
	if (c == PK_CTX_TEXT) osk_show(true);
	pocket_request_present();
}

static void ctx_pop(void)
{
	if (ctx_depth > 0) ctx_depth--;
	if (osk_open && osk_auto &&
	    (ctx_depth == 0 || ctx_stack[ctx_depth - 1] != PK_CTX_TEXT))
		osk_open = false;
	pocket_request_present();
}

/* --- intents ------------------------------------------------------------ */

static void run_intent(const struct pk_intent *in)
{
	struct action a;

	switch (in->kind) {
	case PK_I_NONE:
		break;
	case PK_I_KEYS:
		send_keys(in->keys, in->nkeys);
		break;
	case PK_I_WALK:
		send_key(';');
		send_key('0' + (uint32_t)in->dir);
		break;
	case PK_I_RUN:
		send_key('.');
		send_key('0' + (uint32_t)in->dir);
		break;
	case PK_I_ALTER:
		send_key('+');
		send_key('0' + (uint32_t)in->dir);
		break;
	case PK_I_DIR:
		send_key('0' + (uint32_t)in->dir);
		break;
	case PK_I_SMART:
		if (smart_action(&a)) run_action(&a);
		break;
	case PK_I_AIM_DEFAULT:
		send_key(target_okay() ? 't' : '\'');
		break;
	case PK_I_TARGET_MODE:
		target_mode = true;
		send_key('*');
		break;
	case PK_I_LOOK_MODE:
		target_mode = true;
		send_key('l');
		break;
	case PK_I_LEAVE_TARGET:
		target_mode = false;
		send_keys(in->keys, in->nkeys);
		break;
	case PK_I_WHEEL_OPEN:
		wheel_show(in->arg);
		break;
	case PK_I_WHEEL_SLOT:
		wheel_build(in->arg);
		wheel_run(in->dir);
		break;
	case PK_I_ZOOM:
		pocket_zoom_cycle();
		break;
	case PK_I_KEYBOARD:
		osk_show(false);
		break;
	}
}

/* --- polling -------------------------------------------------------------- */

static struct pk_recognizer rec;
static bool rec_ready;
static uint32_t last_held;
static enum pk_context last_ctx = PK_CTX_MAX;

/*
 * Idle autosave. Angband saves on every level change and on quit, but the
 * Pocket can be switched off or put to sleep at any moment, and then only
 * the last save survives. So once the game has waited at the command
 * prompt for a while with turns played since the last save, queue Ctrl-S
 * ("Save and don't quit") as if the player had pressed it. Going through
 * the key keeps it on Angband's normal command path (message line,
 * "-more-" and all) instead of saving from inside this input loop.
 */
/* Short, because quitting from the Pocket's own menu also gives no warning:
 * a short pause before quitting should be enough for the save to be done.
 * A save costs about 5 M instructions (~50 ms) on the Pocket. */
#ifndef POCKET_AUTOSAVE_IDLE_MS
#define POCKET_AUTOSAVE_IDLE_MS 5000
#endif

static uint32_t last_activity;
static int32_t saved_turn;
static bool saved_turn_known;

static void idle_autosave(enum pk_context ctx, uint32_t held, uint32_t now)
{
	if (held) last_activity = now;
	if (ctx != PK_CTX_COMMAND || osk_open || wheel_open || keys_pending()
			|| !character_generated || !player || player->is_dead)
		return;
	/* The first time at the prompt is right after loading or a save. */
	if (!saved_turn_known) {
		saved_turn = turn;
		saved_turn_known = true;
		last_activity = now;
		return;
	}
	if (turn == saved_turn || now - last_activity < POCKET_AUTOSAVE_IDLE_MS)
		return;
	saved_turn = turn;
	send_key(KTRL('S'));
}

static void handle_quit(void)
{
	if (character_generated && inkey_flag && player && !player->is_dead)
		save_game();
	quit(NULL);
}

void pocket_input_poll(bool wait)
{
	if (!rec_ready) {
		pk_rec_init(&rec);
		rec_ready = true;
	}

	for (;;) {
		struct pk_gesture g[8];
		uint32_t held = hal_buttons();
		uint32_t now = hal_ticks_ms();
		uint32_t mods, holds;
		enum pk_context ctx;
		int i, n;

		if (hal_quit_requested()) handle_quit();

		/* Idle at a real input wait: a good moment to store new saves. */
		if (wait) pocket_persist();

		/* Back at the command prompt: any look/target session is over. */
		if (target_mode && inkey_flag && ctx_depth == 0) target_mode = false;

		ctx = current_context();
		if (wheel_open && ctx != PK_CTX_COMMAND) wheel_open = false;
		if (osk_open || wheel_open) mods = holds = 0;
		else pk_context_masks(ctx, &mods, &holds);
		pk_rec_configure(&rec, mods, holds);

		n = pk_rec_update(&rec, held, now, g, 8);
		for (i = 0; i < n; i++) {
			if (osk_open) osk_gesture(&g[i]);
			else if (wheel_open) wheel_gesture(&g[i]);
			else {
				struct pk_intent in = pk_map(ctx, &g[i]);
				run_intent(&in);
			}
			/* Later gestures in this batch see the new context. */
			ctx = current_context();
		}

		if (wait) idle_autosave(ctx, held, now);

		if (held != last_held || ctx != last_ctx) {
			last_held = held;
			last_ctx = ctx;
			pocket_request_present();
		}
		pocket_present_if_needed();

		if (keys_pending() || !wait) return;
		hal_sleep_ms(5);
	}
}

/* --- overlays ------------------------------------------------------------- */

#define RGB(r, g, b) rgb565(r, g, b)

static void draw_hint_bar(uint16_t *fb)
{
	enum pk_context ctx = osk_open ? PK_CTX_TEXT : current_context();
	char text[200];
	struct action smart;
	const char *label = NULL;
	int y = POCKET_FB_H - HINT_H, x;
	uint16_t chip = RGB(40, 90, 160);

	/* Remember what the bar shows: frames drawn while the game is busy
	 * (e.g. Term_fresh during a save) can show a passing context, and the
	 * input loop redraws when the real one differs from this. */
	last_ctx = current_context();

	if (ctx == PK_CTX_COMMAND && !wheel_open && smart_action(&smart))
		label = smart.label;

	if (osk_open)
		my_strcpy(text, osk_auto
			? "+:Key A:Type B:Del X:Spc Y:Shift L/R:Cursor St:OK Se:Cancel"
			: "+:Key A:Type B:Del X:Spc Y:Shift L/R:Cursor St:Enter Se:Close",
			sizeof(text));
	else if (wheel_open)
		my_strcpy(text, "+:Choose A:Do it L/R:Page B:Close", sizeof(text));
	else
		pk_hint_text(ctx, last_held, label, text, sizeof(text));

	switch (ctx) {
	case PK_CTX_COMMAND: chip = RGB(30, 120, 60); break;
	case PK_CTX_DIRECTION:
	case PK_CTX_TARGET: chip = RGB(170, 60, 40); break;
	case PK_CTX_CONFIRM: chip = RGB(170, 130, 20); break;
	default: break;
	}
	pk_fill(fb, 0, y, POCKET_FB_W, HINT_H, RGB(16, 16, 24));
	pk_fill(fb, 0, y, 4 * UI_FONT.width + 4, HINT_H, chip);
	pk_text(fb, 2, y + (HINT_H - UI_FONT.height) / 2, osk_open ? "KEYS" :
	        wheel_open ? "QUIK" : pk_context_name(ctx), RGB(255, 255, 255),
	        &UI_FONT);
	x = 4 * UI_FONT.width + 7;
	pk_text(fb, x, y + (HINT_H - UI_FONT.height) / 2, text,
	        RGB(220, 220, 200), &UI_FONT);
}

static void draw_wheel(uint16_t *fb)
{
	/* Three columns of cells, as wide as the screen allows. */
	const int gap = 4, cw = 98, ch = 24;
	const int w = 3 * cw + 4 * gap, h = 3 * ch + 4 * gap + 14;
	const int x0 = (POCKET_FB_W - w) / 2, y0 = (POCKET_FB_H - HINT_H - h) / 2;
	int d;
	char title[48];

	pk_fill(fb, x0, y0, w, h, RGB(10, 10, 30));
	pk_frame(fb, x0, y0, w, h, RGB(120, 120, 200));
	strnfmt(title, sizeof(title), "< %s %d/%d >", wheel_page_names[wheel_page],
	        wheel_page + 1, WHEEL_PAGES);
	pk_text(fb, x0 + (w - (int)strlen(title) * UI_FONT.width) / 2, y0 + 4,
	        title, RGB(255, 255, 160), &UI_FONT);

	for (d = 1; d <= 9; d++) {
		int col = (d - 1) % 3, row = 2 - (d - 1) / 3;
		int x = x0 + gap + col * (cw + gap), y = y0 + 14 + gap + row * (ch + gap);
		uint16_t bg = (d == wheel_sel) ? RGB(60, 60, 140) : RGB(25, 25, 50);
		if (d == 5) {
			pk_text(fb, x + (cw - 8 * BIG_FONT.width) / 2,
			        y + (ch - BIG_FONT.height) / 2, "+ then A",
			        RGB(140, 140, 160), &BIG_FONT);
			continue;
		}
		pk_fill(fb, x, y, cw, ch, bg);
		pk_frame(fb, x, y, cw, ch, RGB(80, 80, 120));
		if (wheel_valid[d]) {
			/* Big font when it fits, else the small one. */
			const struct pocket_font *f = &BIG_FONT;
			char buf[32];
			int len;
			my_strcpy(buf, wheel[d].label, sizeof(buf));
			len = (int)strlen(buf);
			if (len * f->width > cw - 4) f = &UI_FONT;
			if (len * f->width > cw - 4) {
				len = (cw - 4) / f->width;
				buf[len] = '\0';
			}
			pk_text(fb, x + (cw - len * f->width) / 2,
			        y + (ch - f->height) / 2, buf, RGB(255, 255, 255), f);
		}
	}
}

static void draw_osk(uint16_t *fb)
{
	const int cw = 22, ch = 18;
	const int w = OSK_COLS * cw + 8, h = OSK_ROWS * ch + 8;
	const int x0 = (POCKET_FB_W - w) / 2, y0 = POCKET_FB_H - HINT_H - h - 2;
	int r, c;

	pk_fill(fb, x0, y0, w, h, RGB(10, 20, 10));
	pk_frame(fb, x0, y0, w, h, RGB(100, 180, 100));
	for (r = 0; r < OSK_ROWS; r++) {
		for (c = 0; c < OSK_COLS; c++) {
			int x = x0 + 4 + c * cw, y = y0 + 4 + r * ch;
			char s[2] = { osk_layout[osk_shift][r][c], 0 };
			if (r == osk_row && c == osk_col)
				pk_fill(fb, x, y, cw - 2, ch - 2, RGB(60, 140, 60));
			pk_text(fb, x + (cw - 2 - BIG_FONT.width) / 2,
			        y + (ch - 2 - BIG_FONT.height) / 2, s,
			        RGB(255, 255, 255), &BIG_FONT);
		}
	}
}

void pocket_input_draw_overlays(uint16_t *fb)
{
	if (wheel_open) draw_wheel(fb);
	if (osk_open) draw_osk(fb);
	draw_hint_bar(fb);
}

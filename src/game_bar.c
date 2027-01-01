/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
/* Over the game (see game.h): the quick bar, the hint, the signs of rewind and fast forward. */
#include "game_int.h"

/* ---------------------------------------------------------------- the quick bar
 *
 * Swiping up from the bottom of the touchscreen brings up a bar along its
 * bottom, over whatever it shows, without pausing: the time, the frames a
 * second and the battery, then buttons: Save, Load, Menu (the pause menu) and
 * Close (SNES DS; tapped twice). Swiping down, the pause menu opening or 5
 * seconds untouched put it away. */
bool barOpen;
float barShown;          /* 0 hidden .. 1 all the way up (sliding) */
Uint32 barSince;         /* last touched */
static Uint32 barLitAt;         /* a button's action just done: lit a moment */
static int barLit = -1;
static Uint32 barExitArmed;     /* Close tapped once (a second tap within 3 s closes) */

int barGesture = G_NONE;
static int barBtn = -1;         /* the button under the finger (G_BTN) */
static int barGX, barGY;        /* where the finger went down */
static bool barDownOpen;        /* the bar was up when it went down */
enum { BB_SAVE, BB_LOAD, BB_SETTINGS, BB_EXIT, BB_COUNT };

#define BAR_TOP 46.0f /* the row with the time */
#define BAR_H 124.0f

static float bar_y(int s) { return look_h(s) - BAR_H + (1.0f - barShown) * BAR_H; }

static SDL_Rect bar_rect(int s) { return look_rect(s, 0, bar_y(s), look_w(s), BAR_H); }

static SDL_Rect bar_button(int s, int i) {
	float w = look_w(s) / BB_COUNT;
	return look_rect(s, w * i, bar_y(s) + BAR_TOP, w, BAR_H - BAR_TOP);
}

static SDL_Rect bar_pin(int s) { return look_rect(s, look_w(s) - 96, bar_y(s), 96, BAR_TOP); }

static int bar_button_at(int s, int x, int y) {
	SDL_Point pt = { x, y };
	for (int i = 0; i < BB_COUNT; ++i) {
		SDL_Rect r = bar_button(s, i);
		if (SDL_PointInRect(&pt, &r)) return i;
	}
	return -1;
}

void bar_close(void) {
	barOpen = false;
	barGesture = G_NONE;
	barExitArmed = 0;
}

/* L3, or the quick menu hotkey: up, as with a swipe; again: down */
void bar_toggle(void) {
	if (barOpen) {
		bar_close();
		return;
	}
	barOpen = true;
	barSince = SDL_GetTicks();
}

void clock_text(char* out, size_t n) {
	time_t now = time(NULL);
	struct tm tm;
	out[0] = 0;
	if (localtime_r(&now, &tm)) snprintf(out, n, "%02d:%02d", tm.tm_hour, tm.tm_min);
	if (getenv("SNESDS_CLOCK")) snprintf(out, n, "%.5s", getenv("SNESDS_CLOCK")); /* (tests: the same picture each run) */
}

void draw_bar(void) {
	barShown = barOpen ? SDL_min(1.0f, barShown + 0.25f) : SDL_max(0.0f, barShown - 0.25f);
	if (barShown <= 0) return;
	if (barExitArmed && SDL_GetTicks() - barExitArmed > 3000) barExitArmed = 0;
	int s = ui_touch_screen();
	const LookPal* p = look_pal();
	float w = look_w(s), y = bar_y(s), cy = y + BAR_TOP / 2;
	SDL_Rect sr = screens[s].rect;
	ui_clip(s, &sr); /* (it slides in from under the edge) */
	ui_fill(s, look_rect(s, 0, y, w, BAR_TOP), p->bar);
	ui_fill(s, look_rect(s, 0, y + BAR_TOP, w, BAR_H - BAR_TOP + 2), p->body);
	const char* msg = ui_osd_text(); /* (the bar covers where messages are drawn) */
	if (msg) {
		look_text(s, TF_SEMI, 26, cy, 22, msg, p->barText, -1, w - 26 - 100);
	} else {
		char buf[24];
		clock_text(buf, sizeof(buf));
		look_text_raw(s, TF_SEMI, 26, cy, 22, buf, p->barText, -1, 0);
		if (fps > 0) snprintf(buf, sizeof(buf), "%.1f FPS", fps);
		else snprintf(buf, sizeof(buf), "- FPS"); /* (the first second) */
		look_text_raw(s, TF_SEMI, w * 0.4f, cy, 22, buf, p->barText, 0, 0);
		int pct = platform_battery();
		if (pct >= 0) {
			snprintf(buf, sizeof(buf), "%d%%", pct);
			look_text_raw(s, TF_SEMI, w - 116, cy, 22, buf, p->barText, 1, 0);
		}
	}
	/* the pin: the bar stays up */
	ui_fill_round(s, look_rect(s, w - 90, cy - 14, 76, 28), gameCfg->barPinned ? p->accent : (SDL_Color) { 0x6d, 0x6c, 0x74, 255 }, look_px(s, 14));
	look_text(s, TF_BOLD, w - 52, cy, 17, gameCfg->barPinned ? N_("Pinned") : N_("Pin"), gameCfg->barPinned ? p->text : p->selText, 0, 66);
	static const char* const words[BB_COUNT] = { "Save", "Load", N_("Menu"), N_("Close") };
	bool lit = barLit >= 0 && SDL_GetTicks() - barLitAt < 1500;
	float bw = w / BB_COUNT;
	for (int i = 0; i < BB_COUNT; ++i) {
		SDL_Rect r = bar_button(s, i);
		bool armed = i == BB_EXIT && barExitArmed, on = armed || (barGesture == G_BTN && barBtn == i), done = lit && barLit == i;
		bool en = i != BB_LOAD || file_exists(gp.quick);
		if (on || done) look_box(s, look_colors() ? look_rect(s, bw * i + 6, y + BAR_TOP + 6, bw - 12, BAR_H - BAR_TOP - 12) : r, on ? p->sel : p->accent);
		else if (i && !look_colors()) ui_fill(s, (SDL_Rect) { r.x, r.y, SDL_max(1, look_px(s, 1)), r.h }, p->sep);
		SDL_Color ink = on ? p->selText : p->text;
		if (!en) ink.a = 110;
		look_text(s, TF_BOLD, bw * i + bw / 2, y + BAR_TOP + (BAR_H - BAR_TOP) / 2, 26, armed ? N_("Tap again") : words[i], ink, 0, bw - 20);
	}
	ui_clip(s, NULL);
}

/* The hint at a game's start, "Swipe up for quick menu" beside an arrow
 * pointing up, at the bottom of the touchscreen: it slides down and away 3
 * seconds in, or at the first touch, or as the bar or the menu comes up
 * (not shown with the bar pinned: it's up already; nor with quick_bar_hint
 * = 0). */
int hintState;     /* 0 not yet shown, 1 up, 2 going */
static Uint32 hintSince;  /* its first frame */
static float hintShown;   /* 0 away .. 1 all the way up */

void hint_dismiss(void) {
	if (hintState == 1) hintState = 2;
}

/* not only until it's told to go: until it has gone (the second screen is left as it is after that) */
bool hint_showing(void) { return hintState != 2 || hintShown > 0; }

void draw_hint(void) {
	if (hintState == 0) {
		if (gameCfg->barPinned || !gameCfg->barHint) {
			hintState = 2;
			return;
		}
		hintState = 1, hintSince = SDL_GetTicks(), hintShown = 1;
	}
	if (menuOpen) hintState = 2, hintShown = 0;
	if (hintState == 1 && (barOpen || SDL_GetTicks() - hintSince >= 3000)) hintState = 2;
	if (hintState == 2) hintShown = SDL_max(0.0f, hintShown - 0.12f);
	if (hintShown <= 0) return;
	int s = ui_touch_screen();
	static const char* text = N_("Swipe up for quick menu");
	const LookPal* p = look_pal();
	float tw = SDL_min(look_text_w(s, TF_SEMI, 22, text), look_w(s) - 120), w = tw + 24 + 12 + 36, h = 46;
	float x = (look_w(s) - w) / 2, y = look_h(s) - (h + 14) * hintShown;
	look_box(s, look_rect(s, x, y, w, h), p->bar);
	ui_shape(s, SHAPE_ARROW, look_rect(s, x + 18, y + h / 2 - 10, 20, 20), p->accent, 270);
	look_text(s, TF_SEMI, x + 50, y + h / 2, 22, text, p->barText, -1, tw + 1);
}

/* While rewinding (L2): "Rewinding..." after a rewind sign in a box in the
 * middle of the second screen; "Can't rewind further" at the rewind buffer's
 * start. While fast-forwarding (R2) the same box says "Fast forwarding...".
 * With one screen the box would sit over the game, so only the sign shows,
 * in a top corner: rewind's at the left, fast forward's at the right.
 * ff_rewind_signs turns both off. */
int rewindBox;       /* 0 none, 1 rewinding, 2 at the buffer's start (this frame) */
bool ffBox;          /* fast-forwarding (this frame) */
static float rewindShown;   /* 0 .. 1 */
static bool rewindRight;    /* the sign shown points right (fast-forward) */
static bool rewindEnd;      /* the sign shown is at the rewind buffer's start */
static const char* rewindText = N_("Rewinding...");

/* two arrows side by side, h high */
static void draw_rewind_sign(int s, float x, float cy, float h, bool right, SDL_Color c) {
	for (int t = 0; t < 2; ++t) ui_shape(s, SHAPE_ARROW, look_rect(s, x + t * h * 0.75f, cy - h / 2, h * 0.75f, h), c, right ? 0 : 180);
}

/* up, or still fading */
bool rewind_showing(void) { return rewindShown > 0; }

void draw_rewind(void) {
	if (rewindBox) {
		rewindShown = 1;
		rewindRight = false;
		rewindEnd = rewindBox == 2;
		rewindText = rewindEnd ? N_("Can't rewind further"): N_("Rewinding...");
	} else if (ffBox) {
		rewindShown = 1;
		rewindRight = true;
		rewindEnd = false;
		rewindText = N_("Fast forwarding...");
	} else {
		rewindShown = SDL_max(0.0f, rewindShown - 0.15f);
	}
	if (rewindShown < 0.35f || !gameCfg->ffRewindSigns) return;
	const LookPal* p = look_pal();
	SDL_Color c = rewindEnd ? (SDL_Color) { 0x8d, 0x8c, 0x94, 255 } : p->barText;
	if (nScreens < 2) {
		float x = rewindRight ? look_w(0) - 14 - 57 : 14;
		look_box(0, look_rect(0, x, 14, 57, 42), p->bar);
		draw_rewind_sign(0, x + 12, 35, 22, rewindRight, c);
		return;
	}
	int s = 1 - game_screen();
	float tw = SDL_min(look_text_w(s, TF_BOLD, 34, rewindText), look_w(s) - 150), w = tw + 51 + 16 + 56, x = (look_w(s) - w) / 2, cy = look_h(s) / 2;
	look_box(s, look_rect(s, x, cy - 38, w, 76), p->bar);
	draw_rewind_sign(s, x + 28, cy, 34, rewindRight, c);
	look_text(s, TF_BOLD, x + 28 + 51 + 16, cy, 34, rewindText, p->barText, -1, tw + 1);
}

/* the quick bar's button bb pressed; true: the app closes */
static bool bar_press(int bb) {
	Uint32 t = SDL_GetTicks();
	barSince = t;
	if (bb != BB_EXIT) barExitArmed = 0;
	switch (bb) {
	case BB_SAVE: quick_save(); barLit = bb, barLitAt = t; break;
	case BB_LOAD: if (quick_load()) barLit = bb, barLitAt = t; break;
	case BB_SETTINGS: open_menu(); break;
	case BB_EXIT:
		if (barExitArmed) return true;
		barExitArmed = t;
		ui_osd("Tap again to close SNES DS.");
		break;
	}
	return false;
}

/* A touch while the game runs. The quick bar: up from the bottom edge of the
 * touchscreen brings it up, down puts it away; a tap opens the menu (from the
 * bottom edge, or with the bar up: once the finger lifts without having
 * swiped). true: the app closes. */
bool play_touch(const Pointer* p) {
	int ts = ui_touch_screen();
	float u = look_u(ts) * 2; /* (thresholds: a 240th of the screen) */
	SDL_Point pt = { p->x, p->y };
	if (p->kind == 1) {
		barGesture = G_NONE;
		barDownOpen = barOpen;
		if (p->screen == ts && barOpen) {
			SDL_Rect pin = bar_pin(ts);
			barSince = SDL_GetTicks();
			barBtn = bar_button_at(ts, p->x, p->y);
			barGesture = barBtn >= 0 ? G_BTN : SDL_PointInRect(&pt, &pin) ? G_PIN : G_TRACK;
			barGX = p->x, barGY = p->y;
			return false;
		}
		if (p->screen == ts && p->y >= screens[ts].rect.h - u * 36) {
			barGesture = G_TRACK;
			barGX = p->x, barGY = p->y;
			return false;
		}
		if (gameCfg->menuHomeOnly) return false; /* (the pause menu on the HOME key only) */
		open_menu();
	} else if (p->kind == 3 && (barGesture == G_TRACK || barGesture == G_BTN || barGesture == G_PIN) && p->screen == ts) {
		int dy = p->y - barGY;
		if (!barOpen && dy <= -u * 10) {
			barOpen = true;
			barSince = SDL_GetTicks();
			barGesture = G_DONE;
		} else if (barOpen && dy >= u * 10) {
			bar_close();
			barGesture = G_DONE;
		}
	} else if (p->kind == 2) {
		int g = barGesture;
		barGesture = G_NONE;
		if (g == G_BTN && p->screen == ts && bar_button_at(ts, p->x, p->y) == barBtn) return bar_press(barBtn);
		if (g == G_PIN && p->screen == ts) {
			SDL_Rect pin = bar_pin(ts);
			if (SDL_PointInRect(&pt, &pin)) {
				gameCfg->barPinned = !gameCfg->barPinned;
				barSince = SDL_GetTicks();
				save_prefs();
				ui_osd(gameCfg->barPinned ? "Pinned: the bar stays up." : "Unpinned: the bar hides after 5 seconds.");
			}
		} else if (g == G_TRACK) {
			/* a tap, not a swipe: with the bar up it goes away (pinned, it
			 * stays, and a tap outside it opens the menu); otherwise the menu */
			SDL_Rect b = bar_rect(ts);
			SDL_Point from = { barGX, barGY };
			if (barDownOpen && !gameCfg->barPinned) bar_close();
			else if (!gameCfg->menuHomeOnly && (!barDownOpen || !SDL_PointInRect(&from, &b))) open_menu();
		}
	}
	return false;
}

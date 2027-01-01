/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
/* One play session: the game, its second screen, the quick bar and the pause
 * menu. The quick bar and the loop's shape are GBA DS's game.c. */
#include "game.h"
#include "clocks.h"
#include "emu.h"
#include "hotkeys.h"
#include "i18n.h"
#include "library.h"
#include "logo.h"
#include "look.h"
#include "overlay.h"
#include "paths.h"
#include "profiles.h"
#include "ra.h"
#include "record.h"
#include "report.h"
#include "reportpage.h"
#include "screen2.h"
#include "sound.h"
#include "statepage.h"
#include "statepic.h"
#include "textfont.h"
#include "trace.h"
#include "ui.h"

#include <dirent.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#define FF_MAX_RUNS 20   /* fast-forward at Max: at most this many frames a display frame */
#define REWIND_EVERY 4   /* frames between the rewind buffer's states */
#define REWIND_BYTES (96u << 20) /* its memory at most */

static Config* cfg;
static Emu emu;
static GamePaths gp;
static const Profile* prof; /* the game's, or NULL */
static Screen2* s2;
static bool debug;
static uint64_t frameNo;    /* frames shown this session */
static uint32_t sinceReset; /* frames since power-on (Profile.bootMuteFrames) */

/* ------------------------------------------------- frames
 * With frame_buffer on, the next frame is emulated on a thread of its own while
 * the loop draws and shows the one before: a frame that runs long doesn't miss
 * the screen's refresh, for one frame more input delay. Everything else that
 * touches the core stays on the loop and runs while the thread is idle: the
 * loop waits for it at its top and starts it again just before drawing. */
static struct {
	pthread_t thread;
	pthread_mutex_t lock;
	pthread_cond_t cond;
	bool started, busy, quit;
	uint32_t keys;
} ahead = { .lock = PTHREAD_MUTEX_INITIALIZER, .cond = PTHREAD_COND_INITIALIZER };
static bool aheadInFlight; /* the thread is emulating the next frame */
static bool aheadReady;    /* it has: emulated, not yet used */

static double now_s(void) { return (double) SDL_GetPerformanceCounter() / (double) SDL_GetPerformanceFrequency(); }

/* one frame of the game with these buttons (PAD_*); kept: it's part of the
 * session, not a picture of a rewind */
static void run_frame(uint32_t keys, bool kept) {
	if (kept) record_frame((uint16_t) keys, 0);
	core_set_pad(emu.core, 0, (uint16_t) keys);
	screen2_before_frame(s2, emu.core);
	core_run_frame(emu.core);
	screen2_after_frame(s2, emu.core);
	if (!kept || !record_on()) return;
	static int showing;
	Screen2Frame f;
	screen2_last_frame(s2, &f);
	if (f.handed >= 0) record_event(REC_HANDED, (uint32_t) f.handed);
	if (f.asked) record_event(REC_ASKED, 0);
	if (f.hudGap) record_event(REC_HUD_GAP, (uint32_t) f.hudGap);
	if (f.showing != showing || !frameNo) record_event(REC_SHOWING, (uint32_t) (showing = f.showing));
}

static void* ahead_worker(void* arg) {
	(void) arg;
	trace_thread("snes-ahead");
	pthread_mutex_lock(&ahead.lock);
	for (;;) {
		while (!ahead.busy && !ahead.quit) pthread_cond_wait(&ahead.cond, &ahead.lock);
		if (ahead.quit) break;
		uint32_t keys = ahead.keys;
		pthread_mutex_unlock(&ahead.lock);
		run_frame(keys, true);
		pthread_mutex_lock(&ahead.lock);
		ahead.busy = false;
		pthread_cond_broadcast(&ahead.cond);
	}
	pthread_mutex_unlock(&ahead.lock);
	return NULL;
}
/* false: no thread (emulated on the loop instead) */
static bool ahead_start(uint32_t keys) {
	pthread_mutex_lock(&ahead.lock);
	if (!ahead.started) {
		ahead.quit = false;
		ahead.started = pthread_create(&ahead.thread, NULL, ahead_worker, NULL) == 0;
	}
	bool ok = ahead.started;
	if (ok) {
		ahead.keys = keys;
		ahead.busy = true;
		pthread_cond_broadcast(&ahead.cond);
	}
	pthread_mutex_unlock(&ahead.lock);
	return ok;
}
/* wait for the frame being emulated, if any: then the core is the loop's again */
static void ahead_sync(void) {
	if (!aheadInFlight) return;
	pthread_mutex_lock(&ahead.lock);
	while (ahead.busy) pthread_cond_wait(&ahead.cond, &ahead.lock);
	pthread_mutex_unlock(&ahead.lock);
	aheadInFlight = false;
	aheadReady = true;
}
static void ahead_stop(void) {
	ahead_sync();
	aheadReady = false;
	pthread_mutex_lock(&ahead.lock);
	bool started = ahead.started;
	ahead.quit = true;
	pthread_cond_broadcast(&ahead.cond);
	pthread_mutex_unlock(&ahead.lock);
	if (started) pthread_join(ahead.thread, NULL);
	ahead.started = false;
}

/* What the screens show: the last frame's two pictures, copied from the core
 * (in the textures' byte order) so the next can run meanwhile. */
static struct {
	uint32_t game[SNES_W * SNES_H];   /* rows from y0 on */
	uint32_t second[SNES_W * SNES_H];
	int y0, y1;       /* the lines of the game's picture its screen shows */
	bool empty;       /* the second screen has nothing of its own behind the HUD */
	int freeY0, freeY1; /* the lines the HUD leaves then */
	bool have, secondNew;
	unsigned pictures; /* screen2_pictures of `second` */
	int white, black; /* over the second screen (screen2_fade) */
} shown;
static SDL_Texture *gameTex[2], *secondTex[2]; /* per view */
static int gameTexH;
static SDL_Texture* logoTex[2]; /* the player's own logo for the game, if any */
static int logoW, logoH;
static SDL_Surface* madeLogo;    /* else the one made from the game, in its own pixels (logo.h) */
static SDL_Texture* madeTex[2];  /* and at the size it's drawn, */
static int madeW, madeH;         /* this one */
static uint32_t logoGen;
static bool singleShowsMap;     /* one screen: the second screen's picture is on it */

static uint32_t swap_rb(uint32_t c) {
	return 0xFF000000u | (c & 0xFF) << 16 | (c & 0xFF00) | (c >> 16 & 0xFF);
}
static void take_pictures(void) {
	screen2_game_lines(s2, &shown.y0, &shown.y1);
	const uint32_t* g = core_frame(emu.core) + shown.y0 * SNES_W;
	for (int i = 0; i < (shown.y1 - shown.y0) * SNES_W; ++i) shown.game[i] = swap_rb(g[i]);
	uint32_t diff = 0;
	if (!shown.have || shown.pictures != screen2_pictures(s2)) {
		const uint32_t* p = screen2_picture(s2);
		for (int i = 0; i < SNES_W * SNES_H; ++i) {
			uint32_t c = swap_rb(p[i]);
			diff |= c ^ shown.second[i];
			shown.second[i] = c;
		}
		shown.pictures = screen2_pictures(s2);
	}
	bool empty = screen2_empty(s2);
	int white, black;
	screen2_fade(s2, &white, &black);
	int y0, y1;
	screen2_free_lines(s2, &y0, &y1);
	if (diff || white != shown.white || black != shown.black || empty != shown.empty || !shown.have || y0 != shown.freeY0 || y1 != shown.freeY1) shown.secondNew = true;
	shown.freeY0 = y0, shown.freeY1 = y1;
	shown.empty = empty;
	shown.white = white, shown.black = black;
	shown.have = true;
}

static double fps, speedPct;

/* The pause menu: four tabs of rows. Game holds actions; Display, Controls
 * and Speed the settings (config.c config_page), under a first row that says
 * which games a change is for: this one (states/<game>.cfg) or all of them
 * (states/prefs.cfg). */
enum MenuItem { M_SETTING, M_SCOPE, M_RESUME, M_SAVE, M_LOAD, M_ACH, M_RESTART, M_LIBRARY, M_SHOT, M_REPORT, M_EXIT };
enum { TB_GAME, TB_DISPLAY, TB_CONTROLS, TB_SPEED, TB_COUNT };
static const char* const tabNames[TB_COUNT] = { N_("Game"), N_("Display"), N_("Controls"), N_("Speed") };
#define MENU_ROWS 24
typedef struct {
	int item;        /* M_* */
	const char* key; /* M_SETTING: which */
} MenuRow;
static MenuRow tabRows[TB_COUNT][MENU_ROWS]; /* all there are */
static int tabN[TB_COUNT];
static MenuRow rows[MENU_ROWS]; /* the tab's rows now */
static LookList list;
static int curTab;
static bool scopeAll; /* changes are for all games */

/* Buttons still held when the menu closes (or after a HOME combo) are kept
 * from the game until released, so e.g. the A that picked "Save"
 * doesn't make Samus jump. */
static bool suppress[B_COUNT];
#define HELD(b) (btnNow[b] && !suppress[b])
/* the hotkeys (hotkeys.c): the hotkey button, each action's button or -1 */
static int hkMod = B_HOME;
static int hkBtn[HK_COUNT];
static int hkHold[HOLD_COUNT]; /* the buttons held to rewind / fast-forward, or -1 */
static bool hk_is_action(int b) {
	for (int i = 0; i < HK_COUNT; ++i) {
		if (b >= 0 && hkBtn[i] == b) return true;
	}
	return false;
}

static void suppress_held(void) {
	for (int b = 0; b < B_COUNT; ++b) suppress[b] = btnNow[b];
}
/* Repeating a held direction in a menu: true on the frame the button goes down,
 * then every 4th frame once it has been held for 20 (*frames counts them) */
static bool key_repeat(int* frames, bool down) {
	*frames = down ? *frames + 1 : 0;
	return *frames == 1 || (*frames > 20 && *frames % 4 == 0);
}
/* Restart, Quit game and Close SNES DS ask first: chosen once, the row asks;
 * chosen again, it's done. B, another row or another tab calls it off. */
static int armedItem = -1;
static void rebuild_textures(void);
static void commit_current(const char* key);
static bool confirm_item(int item) {
	return item == M_RESTART || item == M_LIBRARY || item == M_EXIT;
}
static bool menuOpen;
static bool pacedFallback; /* Match display rate fell back to the game's rate (pacing_update) */

/* "Achievements" (RetroAchievements signed in): the list from ra.c */
static bool achOpen;
static int achPressY, achPressScroll;
static bool achPressed;
static const char* romPath; /* (the game's ROM; set by game_run) */

static int battery_percent(void) {
	static int pct = -1;
	static Uint32 last;
	static bool read;
	Uint32 now = SDL_GetTicks();
	if (read && now - last < 5000) return pct;
	read = true;
	last = now;
	pct = -1;
#ifndef __ANDROID__
	DIR* d = opendir("/sys/class/power_supply");
	if (d) {
		struct dirent* de;
		while (pct < 0 && (de = readdir(d))) {
			if (de->d_name[0] == '.') continue;
			char path[512], type[32] = "";
			snprintf(path, sizeof(path), "/sys/class/power_supply/%s/type", de->d_name);
			FILE* f = fopen(path, "r");
			if (!f) continue;
			if (!fgets(type, sizeof(type), f)) type[0] = 0;
			fclose(f);
			if (strncmp(type, "Battery", 7)) continue;
			snprintf(path, sizeof(path), "/sys/class/power_supply/%s/capacity", de->d_name);
			f = fopen(path, "r");
			if (!f) continue;
			int v;
			if (fscanf(f, "%d", &v) == 1 && v >= 0 && v <= 100) pct = v;
			fclose(f);
		}
		closedir(d);
	}
#endif
	if (pct < 0) {
		int p = -1;
		SDL_PowerState st = SDL_GetPowerInfo(NULL, &p);
		if (st != SDL_POWERSTATE_UNKNOWN && st != SDL_POWERSTATE_NO_BATTERY && p >= 0) pct = p;
	}
	return pct;
}

/* ---------------------------------------------------------------- the quick bar
 *
 * Swiping up from the bottom of the touchscreen brings up a bar along its
 * bottom, over whatever it shows, without pausing: the time, the frames a
 * second and the battery, then buttons: Save, Load, Menu (the pause menu) and
 * Close (SNES DS; tapped twice). Swiping down, the pause menu opening or 5
 * seconds untouched put it away. */
static bool barOpen;
static float barShown;          /* 0 hidden .. 1 all the way up (sliding) */
static Uint32 barSince;         /* last touched */
static Uint32 barLitAt;         /* a button's action just done: lit a moment */
static int barLit = -1;
static Uint32 barExitArmed;     /* Close tapped once (a second tap within 3 s closes) */
enum { G_NONE, G_TRACK, G_DONE, G_BTN, G_PIN };
static int barGesture = G_NONE;
static int barBtn = -1;         /* the button under the finger (G_BTN) */
static int barGX, barGY;        /* where the finger went down */
static bool barDownOpen;        /* the bar was up when it went down */
enum { BB_SAVE, BB_LOAD, BB_SETTINGS, BB_EXIT, BB_COUNT };

static int game_screen(void);
static void save_prefs(void);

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

static void bar_close(void) {
	barOpen = false;
	barGesture = G_NONE;
	barExitArmed = 0;
}
/* L3, or the quick menu hotkey: up, as with a swipe; again: down */
static void bar_toggle(void) {
	if (barOpen) {
		bar_close();
		return;
	}
	barOpen = true;
	barSince = SDL_GetTicks();
}

static void clock_text(char* out, size_t n) {
	time_t now = time(NULL);
	struct tm tm;
	out[0] = 0;
	if (localtime_r(&now, &tm)) snprintf(out, n, "%02d:%02d", tm.tm_hour, tm.tm_min);
	if (getenv("SNESDUAL_CLOCK")) snprintf(out, n, "%.5s", getenv("SNESDUAL_CLOCK")); /* (tests: the same picture each run) */
}

static void draw_bar(void) {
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
		int pct = battery_percent();
		if (pct >= 0) {
			snprintf(buf, sizeof(buf), "%d%%", pct);
			look_text_raw(s, TF_SEMI, w - 116, cy, 22, buf, p->barText, 1, 0);
		}
	}
	/* the pin: the bar stays up */
	ui_fill_round(s, look_rect(s, w - 90, cy - 14, 76, 28), cfg->barPinned ? p->accent : (SDL_Color) { 0x6d, 0x6c, 0x74, 255 }, look_px(s, 14));
	look_text(s, TF_BOLD, w - 52, cy, 17, cfg->barPinned ? N_("Pinned") : N_("Pin"), cfg->barPinned ? p->text : p->selText, 0, 66);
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
static int hintState;     /* 0 not yet shown, 1 up, 2 going */
static Uint32 hintSince;  /* its first frame */
static float hintShown;   /* 0 away .. 1 all the way up */

static void hint_dismiss(void) {
	if (hintState == 1) hintState = 2;
}

static void draw_hint(void) {
	if (hintState == 0) {
		if (cfg->barPinned || !cfg->barHint) {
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
static int rewindBox;       /* 0 none, 1 rewinding, 2 at the buffer's start (this frame) */
static bool ffBox;          /* fast-forwarding (this frame) */
static float rewindShown;   /* 0 .. 1 */
static bool rewindRight;    /* the sign shown points right (fast-forward) */
static bool rewindEnd;      /* the sign shown is at the rewind buffer's start */
static const char* rewindText = N_("Rewinding...");

/* two arrows side by side, h high */
static void draw_rewind_sign(int s, float x, float cy, float h, bool right, SDL_Color c) {
	for (int t = 0; t < 2; ++t) ui_shape(s, SHAPE_ARROW, look_rect(s, x + t * h * 0.75f, cy - h / 2, h * 0.75f, h), c, right ? 0 : 180);
}

static void draw_rewind(void) {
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
	if (rewindShown < 0.35f || !cfg->ffRewindSigns) return;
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

/* ---------------------------------------------------------------- the menu's rows */

static Config uniCfg; /* the settings for all games, while a game with its own runs (below) */
static char gameKeys[48][40]; /* the keys states/<game>.cfg holds */
static int nGameKeys;
static bool game_has_key(const char* k) {
	for (int i = 0; i < nGameKeys; ++i)
		if (!strcmp(gameKeys[i], k)) return true;
	return false;
}
static bool game_has(const Setting* st) {
	return st->field == SF_FF ? game_has_key("fast_forward") || game_has_key("ff_speed") : game_has_key(st->key);
}

static void add_row(int tab, int item, const char* key) {
	if (tabN[tab] < MENU_ROWS) tabRows[tab][tabN[tab]++] = (MenuRow) { item, key };
}

/* the rows of the tab in front (a setting that can only be for all games is
 * there while changes are for all games) */
static void rows_list(void) {
	list.n = 0;
	for (int i = 0; i < tabN[curTab]; ++i) {
		MenuRow r = tabRows[curTab][i];
		if (r.item == M_SETTING && !scopeAll && !config_key_per_game(r.key)) continue;
		rows[list.n++] = r;
	}
	list.pinned = curTab == TB_GAME ? 0 : 1;
	list.sel = SDL_clamp(list.sel, 0, list.n - 1);
	look_keep(ui_touch_screen(), &list);
}
static void set_tab(int tab) {
	curTab = tab;
	memset(&list, 0, sizeof(list));
	armedItem = -1;
	look_message("");
	rows_list();
	list.sel = list.pinned; /* (the first row that does something) */
}
static void set_scope(bool all) {
	if (scopeAll == all) return;
	scopeAll = all;
	rows_list();
}

static const char* row_note(const MenuRow* r) {
	if (r->item == M_SCOPE)
		return scopeAll ? N_("Changes are saved for all games, this one too. Other games keep the values you gave them on their own.")
		                : N_("Changes are for this game only. All the others stay as they are.");
	const Setting* st = r->item == M_SETTING ? config_setting(r->key) : NULL;
	return st ? st->note : NULL;
}

static void draw_menu_rows(int scr) {
	char val[80];
	for (int i = 0; i < list.n; ++i) {
		const MenuRow* r = &rows[i];
		const bool armed = r->item == armedItem;
		LookRow o = { 0 };
		const char* lost = cfg->autoSave ? N_("Your place is saved") : N_("Unsaved progress is lost");
		switch (r->item) {
		case M_SCOPE:
			o.label = N_("Applies to"), o.value = scopeAll ? "All games" : "This game", o.arrows = true;
			break;
		case M_SETTING: {
			const Setting* st = config_setting(r->key);
			config_setting_text(scopeAll ? &uniCfg : cfg, st, val, sizeof(val));
			o.label = st->label, o.value = val, o.arrows = true;
			if (game_has(st)) o.tag = scopeAll ? N_("This game differs") : "This game";
			break;
		}
		case M_RESUME: o.label = N_("Resume"), o.action = "Play"; break;
		case M_SAVE:
		case M_LOAD:
			o.label = r->item == M_SAVE ? "Save" : "Load", o.action = N_("Open");
			break;
		case M_ACH: o.label = "Achievements", o.action = N_("Open"); break;
		case M_RESTART: o.label = armed ? N_("Restart?") : N_("Restart"), o.value = armed ? N_("Unsaved progress is lost") : NULL, o.action = armed ? N_("Yes") : N_("Restart"); break;
		case M_LIBRARY: o.label = armed ? N_("Quit?") : N_("Quit game"), o.value = armed ? lost : NULL, o.action = armed ? N_("Yes") : "Quit"; break;
		case M_SHOT: o.label = N_("Take screenshot"), o.action = N_("Take"); break;
		case M_REPORT: o.label = N_("Bug report"), o.action = N_("Open"); break;
		case M_EXIT: o.label = armed ? N_("Close?") : N_("Close SNES DS"), o.value = armed ? lost : NULL, o.action = armed ? N_("Yes") : N_("Close"); break;
		}
		look_row(scr, &list, i, &o);
	}
	look_scrollbar(scr, &list);
}

static const char* profile_title_or(const char* base);
/* one screen's picture of the game (or its second screen) */
static void draw_picture(int s, bool second);

/* What the other screen shows while paused: the game's picture, darker, with
 * "Paused" and the game's name. On the Display tab the picture as it is, so a
 * change can be seen, and what the row is about (the map for the map's rows). */
static void draw_pause_top(int o) {
	const LookPal* p = look_pal();
	const MenuRow* r = &rows[list.sel];
	const char* key = !achOpen && r->item == M_SETTING ? r->key : "";
	bool display = !achOpen && curTab == TB_DISPLAY;
	bool second = display && (!strncmp(key, "map", 3) || !strcmp(key, "logo_background") || !strcmp(key, "backdrop") || (!strcmp(key, "swap") && o != game_screen()));
	if (statepage_now() != SP_CLOSED) {
		statepage_draw_top(o);
		return;
	}
	if (reportpage_now()) {
		reportpage_draw_top(o);
		return;
	}
	draw_picture(o, second);
	float w = look_w(o), h = look_h(o), y = h;
	if (!display) {
		ui_dim(o, 115);
		y = h - 56;
		SDL_Rect b = look_rect(o, 0, y, w, 56);
		b.h = screens[o].rect.h - b.y;
		ui_fill(o, b, p->bar);
		char buf[16];
		SDL_Color soft = p->barText;
		soft.a = 170;
		look_text(o, TF_SEMI, 26, y + 28, 24, "Paused", p->barText, -1, 160);
		float x = 26 + SDL_min(160, look_text_w(o, TF_SEMI, 24, "Paused")) + 24;
		clock_text(buf, sizeof(buf));
		look_text_raw(o, TF_BODY, x, y + 28, 22, buf, soft, -1, 0);
		x += look_text_w(o, TF_BODY, 22, "00:00") + 16;
		int pct = battery_percent();
		if (pct >= 0) {
			snprintf(buf, sizeof(buf), "%d%%", pct);
			look_text_raw(o, TF_BODY, x, y + 28, 22, buf, soft, -1, 0);
			x += look_text_w(o, TF_BODY, 22, "100%") + 16;
		}
		look_text_raw(o, TF_SEMI, w - 26, y + 28, 24, prof ? prof->title : profile_title_or(gp.base), p->barText, 1, w - 26 - x);
		y = library_rom_path_band(cfg, o, romPath, y);
	}
	/* what the selected row does, where there's no picture to see it in */
	const char* note = achOpen || curTab == TB_GAME || (display && r->item != M_SCOPE) ? NULL : row_note(r);
	/* (an overlay with nowhere to be: said, or the row would seem to do nothing) */
	if (display && !strncmp(key, "overlay", 7) && strcmp(cfg->overlay, "off") && !overlay_room(o, SNES_W, second ? SNES_H : gameTexH, second ? cfg->mapScale : cfg->scale)
	    && !overlay_own_file(o, second ? cfg->mapScale : cfg->scale))
		note = N_("The picture fills this screen, so there is no room for an overlay. Choose Square pixels or Whole number as the Picture size.");
	if (note) {
		float nh = look_wrap(o, TF_BODY, 0, 0, w - 52, 22, note, p->text, false) + 28;
		ui_fill(o, look_rect(o, 0, y - nh, w, nh), p->body);
		look_wrap(o, TF_BODY, 26, y - nh + 14, w - 52, 22, note, p->text, true);
	}
}

static SDL_Rect ach_area(int scr) {
	return look_rect(scr, 0, LOOK_HEAD, look_w(scr), look_h(scr) - LOOK_HEAD - LOOK_BAR);
}

static void draw_menu(void) {
	int scr = ui_touch_screen();
	if (nScreens > 1) draw_pause_top(ui_other_screen());
	if (statepage_now() != SP_CLOSED) {
		statepage_draw(scr);
		return;
	}
	if (reportpage_now()) {
		reportpage_draw(scr);
		return;
	}
	look_body(scr);
	if (achOpen) {
		look_header(scr, "Achievements", NULL);
		ra_list_draw(scr, ach_area(scr));
		static const LookHint h[] = { { LG_PAD, N_("Scroll") }, { LG_LR, N_("Page") }, { LG_B, "Back" } };
		look_bar(scr, h, 3, look_message_now());
		return;
	}
	/* (moved off the row that asked: called off) */
	if (armedItem >= 0 && rows[list.sel].item != armedItem) armedItem = -1;
	look_tabs(scr, tabNames, TB_COUNT, curTab);
	draw_menu_rows(scr);
	const MenuRow* r = &rows[list.sel];
	if (curTab == TB_GAME) {
		LookHint h[] = { { LG_PAD, N_("Move") }, { LG_A, N_("Choose") }, { LG_B, armedItem >= 0 ? "Cancel" : N_("Back to game") }, { LG_LR, N_("Tabs") } };
		look_bar(scr, h, 4, look_message_now());
	} else if (!scopeAll && r->item == M_SETTING && game_has(config_setting(r->key))) {
		static const LookHint h[] = { { LG_PAD, N_("Change") }, { LG_X, N_("Same as all games") }, { LG_B, N_("Back to game") }, { LG_LR, N_("Tabs") } };
		look_bar(scr, h, 4, look_message_now());
	} else {
		static const LookHint h[] = { { LG_PAD, N_("Move and change") }, { LG_B, N_("Back to game") }, { LG_LR, N_("Tabs") } };
		look_bar(scr, h, 3, look_message_now());
	}
}

/* ---------------------------------------------------------------- states */

static void save_thumb(void) {
	if (!shown.have) return;
	SDL_Surface* s = SDL_CreateRGBSurfaceWithFormatFrom(shown.game, SNES_W, shown.y1 - shown.y0, 32, SNES_W * 4, SDL_PIXELFORMAT_ABGR8888);
	if (!s) return;
	SDL_SaveBMP(s, gp.thumb);
	SDL_FreeSurface(s);
}
/* a state from before there were pictures gets one when it's loaded: the game's
 * first picture then, and the second screen's once it's there */
static struct {
	char state[1024];
	int age, y0, y1; /* age: frames, -1: none wanted */
	uint32_t game[SNES_W * SNES_H];
} picDue = { .age = -1 };
static void pic_due_tick(void) {
	if (picDue.age < 0) return;
	if (!picDue.age++) {
		picDue.y0 = shown.y0, picDue.y1 = shown.y1;
		memcpy(picDue.game, shown.game, sizeof(picDue.game));
	}
	if (shown.empty && picDue.age < 180) return;
	statepic_write(picDue.state, picDue.game, picDue.y0, picDue.y1, shown.second, true);
	picDue.age = -1;
}
/* with the RetroAchievements progress beside it (<state>.ra), and its picture */
static bool state_save(const char* path) {
	statepic_finish();
	picDue.age = -1;
	bool ok = emu_state_save(&emu, path);
	if (ok) record_text("# state saved");
	if (ok) ra_state_saved(path);
	if (ok && shown.have) statepic_write(path, shown.game, shown.y0, shown.y1, shown.second, false);
	else fprintf(stderr, "save state: couldn't write %s\n", path);
	return ok;
}
static int stateResult; /* the last load's STATE_* */
static bool state_load(const char* path) {
	record_last();
	picDue.age = -1;
	stateResult = emu_state_load(&emu, path);
	static const char* const words[] = { "loaded", "no file", "another game's", "from an older version", "can't be read" };
	fprintf(stderr, "load state: %s: %s\n", path, words[stateResult]);
	if (stateResult != STATE_OK) return false;
	ra_state_loaded(path);
	record_jump(REC_LOADED);
	screen2_reset(s2);
	emu_rewind_clear();
	aheadReady = false; /* (a frame emulated before the load) */
	sinceReset = 1u << 30;
	snprintf(picDue.state, sizeof(picDue.state), "%s", path);
	picDue.age = 0;
	return true;
}
/* why it failed */
static const char* load_failed(void) {
	return stateResult == STATE_NONE        ? N_("Nothing saved yet.")
	       : stateResult == STATE_OTHER_GAME ? N_("That state is another version of the game's.")
	       : stateResult == STATE_OLD        ? N_("That state is from an older SNES DS.")
	                                         : N_("That state can't be read.");
}
static void quick_save(void) {
	ui_osd(state_save(gp.quick) ? "State saved." : "Save failed.");
}
static bool quick_load(void) {
	bool ok = state_load(gp.quick);
	ui_osd("%s", tr(ok ? N_("State loaded.") : load_failed()));
	return ok;
}
/* the game began anew (or from a newer battery save) with an auto save there */
static bool startedOver;
static void auto_save(void) {
	if (!cfg->autoSave) return;
	if (startedOver && file_exists(gp.autoState)) {
		/* the place from before is kept, with what's beside it: on the Load page */
		static const char* const with[] = { "", ".png", ".ra" };
		statepic_finish();
		for (int i = 0; i < 3; ++i) {
			char from[1040], to[1040];
			snprintf(from, sizeof(from), "%s%s", gp.autoState, with[i]);
			snprintf(to, sizeof(to), "%s%s", gp.before, with[i]);
			if (rename(from, to) && i) remove(to); /* (not the one before's) */
		}
		fprintf(stderr, "the game was started over: the place from before is kept in %s\n", gp.before);
	}
	startedOver = false;
	bool ok = state_save(gp.autoState);
	if (ok) save_thumb();
	statepic_finish(); /* (the app may end any moment now) */
	fprintf(stderr, ok ? "resume point saved: %s\n" : "resume point not saved: %s\n", gp.autoState);
}
static void restart_game(void) {
	fprintf(stderr, "game restarted\n");
	if (sinceReset > 20 * 60) auto_save(); /* where it was: kept from the next auto save on */
	startedOver = true;
	picDue.age = -1;
	record_jump(REC_RESTARTED);
	record_last();
	emu_reset(&emu);
	screen2_reset(s2);
	screen2_forget_map(s2);
	emu_rewind_clear();
	aheadReady = false;
	sinceReset = 0;
	ra_reset();
}

static int game_screen(void) {
	if (nScreens < 2) return 0;
	return cfg->swap ? 1 : 0;
}

/* ---------------------------------------------------------------- buttons
 * What each button gives the game, by position: Settings > Controls
 * (button_right ...), else the same button as on a SNES pad. */
static uint16_t padMap[10];
static uint16_t padTurbo[10];
static void buttons_setup(void) {
	static const struct { const char* name; uint16_t bit; bool turbo; } words[] = {
		{ "a", PAD_A }, { "b", PAD_B }, { "x", PAD_X }, { "y", PAD_Y }, { "l", PAD_L }, { "r", PAD_R }, { "up", PAD_UP }, { "down", PAD_DOWN },
		{ "left", PAD_LEFT }, { "right", PAD_RIGHT }, { "start", PAD_START }, { "select", PAD_SELECT }, { "none", 0 },
		{ "turbo_a", PAD_A, true }, { "turbo_b", PAD_B, true }, { "turbo_x", PAD_X, true }, { "turbo_y", PAD_Y, true },
	};
	static const uint16_t same[10] = { PAD_A, PAD_B, PAD_X, PAD_Y, PAD_L, PAD_R, PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT };
	for (int i = 0; i < 10; ++i) {
		padMap[i] = same[i], padTurbo[i] = 0;
		for (size_t k = 0; k < sizeof(words) / sizeof(*words); ++k) {
			if (strcmp(cfg->faceBtn[i], words[k].name)) continue;
			padMap[i] = words[k].turbo ? 0 : words[k].bit;
			padTurbo[i] = words[k].turbo ? words[k].bit : 0;
		}
	}
}
static uint32_t build_keys(int modBtn, bool modIsGame, bool ffMod, int comboHold) {
	static const int phys[10] = { B_A, B_B, B_X, B_Y, B_L, B_R, B_UP, B_DOWN, B_LEFT, B_RIGHT };
	uint32_t keys = 0;
	if (btnNow[modBtn] && !modIsGame && !ffMod) return 0;
	/* (turbo: down and up turbo_rate times a second) */
	int period = SDL_clamp(60 / SDL_max(1, cfg->turboRate), 2, 12);
	bool turboOn = (int) (frameNo % (uint64_t) period) < period / 2;
	for (int i = 0; i < 10; ++i)
		if (HELD(phys[i])) keys |= padMap[i] | (turboOn ? padTurbo[i] : 0);
	if (HELD(B_START) && modBtn != B_START && comboHold != B_START) keys |= PAD_START;
	if (HELD(B_SELECT) && modBtn != B_SELECT && comboHold != B_SELECT) keys |= PAD_SELECT;
	/* a pad can't be pressed both ways at once, and some games misbehave */
	if ((keys & (PAD_UP | PAD_DOWN)) == (PAD_UP | PAD_DOWN)) keys &= ~(uint32_t) (PAD_UP | PAD_DOWN);
	if ((keys & (PAD_LEFT | PAD_RIGHT)) == (PAD_LEFT | PAD_RIGHT)) keys &= ~(uint32_t) (PAD_LEFT | PAD_RIGHT);
	return keys;
}

/* ---------------------------------------------------------------- pacing
 * A SNES runs at 60.0988 frames a second and the screens at 60.00: left alone,
 * a frame is dropped every 10 s, a small regular jerk. "Match display rate"
 * runs the game at the display's rate when it's within 1.5% (0.16% slower
 * here) and shows its picture in step with it, so each frame gets exactly one
 * refresh; the sound follows (sound.c). A game that keeps missing refreshes
 * (three seconds in a row with 3 or more) goes back to its own rate until the
 * setting is turned on again or another game starts. */
static double gameFps = SNES_FPS, frameSec = 1.0 / SNES_FPS;
static double pacedHz;     /* the display's rate when matched, else 0 */
static double soundSpeed;  /* how fast the core's 48000 samples a second come */
static int pacedMisses, pacedMissSecs;

static void pacing_update(void) {
	double hz = nScreens > 0 ? ui_display_hz(screens[game_screen()].view) : 0;
	gameFps = emu.pal ? 50.007 : SNES_FPS;
	pacedHz = 0;
	pacedMisses = pacedMissSecs = 0;
	if (cfg->matchDisplay && !pacedFallback && hz > 0 && fabs(hz / gameFps - 1) <= 0.015) pacedHz = hz;
	double rate = pacedHz > 0 ? pacedHz : gameFps;
	frameSec = 1.0 / rate;
	soundSpeed = rate / (emu.pal ? 50.0 : 60.0);
	fprintf(stderr, "frame pacing: display %.3f Hz, game %.3f frames a second (%s)\n", hz, rate,
	        pacedHz > 0 ? "matched to the display" : cfg->matchDisplay && pacedFallback ? "its own rate: frames kept missing the display's refresh"
	                                             : cfg->matchDisplay ? "its own rate: the display's is too far off" : "its own rate");
}

/* Rewind (hold L2): a state every REWIND_EVERY frames, rewind_seconds of them */
static int rewindTick;
static bool wasRewinding;
static void rewind_setup(void) {
	emu_rewind_free();
	rewindTick = 0;
	if (!cfg->rewind || !emu.core) return;
	int secs = SDL_clamp(cfg->rewindSeconds, 5, 300);
	if (!emu_rewind_init(&emu, (int) (secs * gameFps / REWIND_EVERY), REWIND_BYTES)) fprintf(stderr, "rewind: no memory for it\n");
}

/* ---------------------------------------------------------------- choices kept */
static void save_prefs(void) {
	prefs_save(cfg);
}
void prefs_save(Config* c) {
	/* what the settings table doesn't hold: the quick bar's pin, the shader the
	 * hotkey turns back on. Every other line stays (config_kv_update). */
	char prefs[1100];
	snprintf(prefs, sizeof(prefs), "%s/prefs.cfg", c->stateDir);
	const char* kv[2][2] = {
		{ "quick_bar_pinned", c->barPinned ? "1" : "0" },
		{ "shader_last", shaderNames[c->shaderLast > SH_SHARP && c->shaderLast < SH_COUNT ? c->shaderLast : SH_GRID] },
	};
	config_kv_update(prefs, "# written by snes-dual's menus; overrides snes-dual.cfg", 2, kv);
}

/* ---------------------------------------------------------------- pictures */
static bool texAll = true; /* everything to every view next time */
static bool redrawSecond;  /* the second screen is drawn again next frame even if its picture is the same */

static SDL_Texture* picture_tex(int view, int h) {
	SDL_Texture* t = SDL_CreateTexture(views[view].ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, SNES_W, h);
	if (t) SDL_SetTextureBlendMode(t, SDL_BLENDMODE_NONE);
	return t;
}
static void free_textures(void) {
	for (int i = 0; i < 2; ++i) {
		if (gameTex[i]) SDL_DestroyTexture(gameTex[i]);
		if (secondTex[i]) SDL_DestroyTexture(secondTex[i]);
		gameTex[i] = secondTex[i] = NULL;
	}
	gameTexH = 0;
	texAll = true;
}
/* the pictures to the views that show them */
static void upload(void) {
	int h = shown.y1 - shown.y0;
	if (h != gameTexH) {
		for (int i = 0; i < nViews; ++i) {
			if (gameTex[i]) SDL_DestroyTexture(gameTex[i]);
			gameTex[i] = picture_tex(i, h);
		}
		gameTexH = h;
		texAll = true;
	}
	int gameView = screens[game_screen()].view;
	for (int i = 0; i < nViews; ++i) {
		if (!secondTex[i]) secondTex[i] = picture_tex(i, SNES_H);
		const bool one = nViews == 1;
		if (texAll || one || i == gameView) ui_update_texture(gameTex[i], shown.game, SNES_W * 4);
		if (texAll || ((one || i != gameView) && shown.secondNew)) ui_update_texture(secondTex[i], shown.second, SNES_W * 4);
	}
	if (texAll) redrawSecond = true;
	texAll = false;
}
static void logo_drop(void) {
	ui_free_image(logoTex);
	ui_free_image(madeTex);
	SDL_FreeSurface(madeLogo);
	madeLogo = NULL;
	madeW = madeH = 0;
}

static void logo_load(void) {
	logo_drop();
	logoGen = logo_generation();
	madeLogo = ui_made_logo(cfg, romPath, emu.code);
	if (!madeLogo) ui_load_logo(cfg, romPath, emu.code, logoTex, &logoW, &logoH);
	redrawSecond = true;
}

static void rebuild_textures(void) {
	free_textures();
	overlay_forget();
	logo_load();
	statepage_forget();
	ui_textures_reset();
	if (shown.have) upload();
}

static void swap_screens(void) {
	if (nScreens < 2) {
		singleShowsMap = !singleShowsMap;
		return;
	}
	cfg->swap = !cfg->swap;
	commit_current("swap"); /* (the layer in force: this game's own, or all games') */
	texAll = true;
	pacing_update();
}

/* Display > Shader, or the shader hotkey */
static void set_shader(int sh) {
	cfg->shader = sh;
	if (sh != SH_SHARP) cfg->shaderLast = sh;
	commit_current("shader");
	save_prefs();
	redrawSecond = true;
}

static void hotkeys_setup(void) {
	hotkeys_resolve(cfg, &hkMod, hkBtn, true);
	hotkeys_resolve_holds(cfg, hkMod, hkHold, true);
}

static bool shotPending; /* Take Screenshot: capture the next frame drawn */
static bool reportPending; /* the bug report: made with the next frame's picture */
static ReportWants reportWants;

/* Messages ("State saved."...): bottom left of the touchscreen */
static void draw_osd(void) {
	const char* osd = ui_osd_text();
	if (!osd || menuOpen || shotPending || reportPending || barShown > 0) return; /* (the quick bar shows it) */
	int s = ui_touch_screen();
	look_sign(s, 16, look_h(s) - 16, osd, false, TF_SEMI, 22);
}

/* a ROM file's name without what's in brackets: "Cybernator (USA)" */
static const char* profile_title_or(const char* base) {
	static char name[200];
	snprintf(name, sizeof(name), "%s", base);
	char* cut = strpbrk(name, "([");
	if (cut && cut > name) *cut = 0;
	for (size_t n = strlen(name); n && name[n - 1] == ' ';) name[--n] = 0;
	return name;
}

/* the second screen with nothing of the game's own on it: its logo or name */
static void draw_idle(int s) {
	const SDL_Rect pic = ui_image_rect(s, SNES_W, SNES_H, cfg->mapScale);
	/* in the middle, or as near to it as the HUD leaves room */
	int top = pic.h * shown.freeY0 / SNES_H, end = pic.h * shown.freeY1 / SNES_H, gap = pic.h / 24;
	int h = SDL_max(0, SDL_min(pic.h / 2, end - top - gap * 2));
	int y = SDL_clamp((pic.h - h) / 2, top + gap, SDL_max(top + gap, end - gap - h));
	if (madeLogo && h > 0) {
		/* the game's own pixels, as wide and high as in its picture: a whole
		 * number of lines each, unless that leaves it much smaller */
		double wide = (double) pic.w / SNES_W / ((double) pic.h / SNES_H) * madeLogo->w; /* at a line a pixel */
		double fit = SDL_min(pic.w * 0.875 / wide, (double) SDL_min(pic.h * 0.6, end - top - gap * 2) / madeLogo->h);
		double k = (int) fit >= fit * 0.7 ? (int) fit : fit;
		int w = SDL_max(1, (int) (wide * k + 0.5)), lh = SDL_max(1, (int) (madeLogo->h * k + 0.5));
		if (w != madeW || lh != madeH) {
			ui_free_image(madeTex);
			int tw, th;
			SDL_Surface* copy = SDL_ConvertSurface(madeLogo, madeLogo->format, 0);
			ui_load_surface(ui_logo_sized(copy, w, lh), madeTex, &tw, &th, false);
			madeW = w, madeH = lh;
		}
		if (madeTex[0] || madeTex[1]) {
			SDL_Rect to = { pic.x + (pic.w - w) / 2, pic.y + SDL_clamp((pic.h - lh) / 2, top + gap, SDL_max(top + gap, end - gap - lh)), w, lh };
			ui_image(s, madeTex, w, lh, "stretch", &to);
			return;
		}
	}
	int in = pic.w / 8;
	SDL_Rect a = { pic.x + in, pic.y + y, pic.w - in * 2, h };
	if (logoTex[0] || logoTex[1]) {
		ui_image(s, logoTex, logoW, logoH, "fit", &a);
		return;
	}
	ui_title_block(s, a, prof ? prof->title : profile_title_or(gp.base), (int) (ui_px(s) * 11), (SDL_Color) { 196, 198, 212, 255 });
}

static void draw_picture(int s, bool second) {
	if (second) {
		ui_image_pixels(s, secondTex, SNES_W, SNES_H, cfg->mapScale);
		if (shown.empty || !cfg->map) draw_idle(s);
		const SDL_Rect pic = ui_image_rect(s, SNES_W, SNES_H, cfg->mapScale);
		if (shown.white) ui_fill(s, pic, (SDL_Color) { 255, 255, 255, (Uint8) shown.white });
		if (shown.black) ui_fill(s, pic, (SDL_Color) { 0, 0, 0, (Uint8) shown.black });
		overlay_draw(s, SNES_W, SNES_H, cfg->mapScale);
	} else {
		ui_image_pixels(s, gameTex, SNES_W, gameTexH, cfg->scale);
		overlay_draw(s, SNES_W, gameTexH, cfg->scale);
	}
}

static double secondDrawn; /* ms, the last time */
static void draw_game(void) {
	secondDrawn = 0;
	for (int s = 0; s < nScreens; ++s) {
		if (ui_view_held(screens[s].view)) continue;
		bool showGame = nScreens == 1 ? !singleShowsMap : s == game_screen();
		const double d0 = now_s();
		draw_picture(s, !showGame);
		if (!showGame) secondDrawn = (now_s() - d0) * 1000;
		if (showGame && cfg->showFps) {
			char buf[48];
			snprintf(buf, sizeof(buf), "%.1f FPS  %d%%", fps, (int) (speedPct + 0.5));
			look_sign(s, 10, 10 + 36, buf, false, TF_SEMI, 18);
		}
	}
	draw_osd();
}

static void close_ach(void) {
	if (achOpen) ra_list_close();
	achOpen = false;
}
/* with both screens on one display the pause menu takes the whole of it; the
 * two come back when it closes (ui.c ui_face says how for each) */
static void menu_layout_sync(void) {
	int was = nScreens;
	ui_face(menuOpen ? UI_FACE_MENU : UI_FACE_GAME);
	if (nScreens != was) texAll = true;
}

static void open_menu(void) {
	bar_close();
	barShown = 0;
	close_ach();
	scopeAll = false;
	set_tab(TB_GAME);
	texAll = true; /* (the menu shows either picture on the screen above it) */
	menuOpen = true;
}

/* ---- settings in layers: states/prefs.cfg for all games,
 * states/<game>.cfg over it for this one. uniCfg holds the settings for all
 * games while the game runs (cfg has this game's put over them). */
static const char* const gameHeader = "# this game's own settings: they win over the ones for all games";
static const char* const prefsHeader = "# written by snes-dual's menus; overrides snes-dual.cfg";

static void game_keys_reload(void) {
	nGameKeys = config_kv_keys(gp.settings, 48, gameKeys);
}

static void write_setting(const char* path, const char* header, const Config* c, const Setting* st) {
	char lines[2][2][SETTING_TEXT];
	const char* kv[2][2];
	int n = config_setting_lines(c, st, lines);
	for (int i = 0; i < n; ++i) kv[i][0] = lines[i][0], kv[i][1] = lines[i][1];
	config_kv_update(path, header, n, kv);
}
static void prefs_file(char* out, size_t n) {
	snprintf(out, n, "%s/prefs.cfg", cfg->stateDir);
}

/* a choice made some other way (the hotkeys, the overlay page): kept in the layer
 * in force, this game's own file if it has a value there, else all games' */
static void record_setting(const Setting* st);
static void commit_current(const char* key) {
	const Setting* st = config_setting(key);
	if (!st) return;
	record_setting(st);
	if (game_has(st)) {
		write_setting(gp.settings, gameHeader, cfg, st);
	} else {
		char path[1100];
		prefs_file(path, sizeof(path));
		config_setting_copy(&uniCfg, cfg, st);
		write_setting(path, prefsHeader, &uniCfg, st);
	}
}

/* the settings a replay needs, and those that help to see what the player saw;
 * none that could name a folder or an account */
static const char* const recorded[] = { "map", "map_interval", "logo_background", "backdrop", "frame_buffer", "rewind", "fast_forward", "match_display", "scale", "map_scale", "shader", "swap" };
static void record_setting(const Setting* st) {
	for (size_t i = 0; record_on() && i < sizeof(recorded) / sizeof(*recorded); ++i) {
		if (strcmp(recorded[i], st->key)) continue;
		char lines[2][2][SETTING_TEXT];
		int n = config_setting_lines(cfg, st, lines);
		for (int k = 0; k < n; ++k) record_text("%s = %s", lines[k][0], lines[k][1]);
	}
}
static void recording_start(void) {
	const char* env = getenv("SNESDUAL_RECORD");
	if (env && env[0] ? env[0] != '1' : !cfg->recordPlay) return;
	char dir[600], info[500], day[32];
	time_t now = time(NULL);
	struct tm tm;
	strftime(day, sizeof(day), "%Y-%m-%d %H:%M", localtime_r(&now, &tm));
	snprintf(dir, sizeof(dir), "%s/recordings", cfg->assetDir);
	snprintf(info, sizeof(info), "version: %s\ngame: %s\nrom crc32: %s\nhz: %d\nscreens: %d\nstarted: %s\n", SNESDUAL_VERSION, core_title(emu.core), emu.code, emu.pal ? 50 : 60, nScreens, day);
	if (!record_start(emu.core, dir, gp.base, info)) return;
	for (size_t i = 0; i < sizeof(recorded) / sizeof(*recorded); ++i) {
		const Setting* st = config_setting(recorded[i]);
		if (st) record_setting(st);
	}
}

/* put a changed setting to use in the game now */
static void setting_applied(const Setting* st) {
	const char* k = st->key;
	redrawSecond = true;
	record_setting(st);
	if (!strcmp(k, "shader")) {
		if (cfg->shader != SH_SHARP) cfg->shaderLast = cfg->shader;
	} else if (!strcmp(k, "swap")) {
		if (ui_one_display()) ui_layout(); /* (which end the game is at) */
		texAll = true;
		pacing_update();
	} else if (!strcmp(k, "single_layout") || !strcmp(k, "single_size")) {
		ui_layout(); /* (the screens are cut again from the window) */
		texAll = true;
	} else if (!strcmp(k, "screen_match") || !strcmp(k, "screen_placement")) {
		ui_layout_pictures();
	} else if (!strcmp(k, "brightness_top") || !strcmp(k, "brightness_bottom")) {
		ui_brightness(cfg->brightTop, cfg->brightBottom);
	} else if (!strcmp(k, "match_display")) {
		pacedFallback = false;
		pacing_update();
	} else if (!strcmp(k, "rewind") || !strcmp(k, "rewind_seconds")) {
		rewind_setup();
	} else if (!strcmp(k, "overlay")) {
		overlay_forget(); /* (files put there meanwhile are found) */
	} else if (!strcmp(k, "look")) {
		look_set(cfg->look);
	} else if (!strcmp(k, "map")) {
		screen2_set_map(s2, cfg->map, emu.rom, emu.romSize);
	} else if (!strcmp(k, "map_interval")) {
		screen2_set_refresh(s2, cfg->mapInterval);
	} else if (!strcmp(k, "backdrop")) {
		screen2_set_back(s2, cfg->backdrop);
	} else if (!strcmp(k, "logo_background")) {
		screen2_set_backdrop(s2, cfg->logoBlack ? 0 : 0x101418);
	} else if (!strcmp(k, "audio_latency")) {
		sound_latency(cfg->audioLatency);
	} else if (!strcmp(k, "performance")) {
		clocks_set(cfg->perfMax);
	} else if (!strncmp(k, "button_", 7)) {
		buttons_setup();
	}
}

/* A change to setting `key`, a step in direction dir.
 * All games: kept for every game and used at once; a value of this game's own
 * for it goes. This game: kept for this one; the same as all games' again, it
 * needs no value of its own. */
static void own_value_drop(const Setting* st) {
	char lines[2][2][SETTING_TEXT];
	const char* keys[2];
	int n = config_setting_lines(cfg, st, lines);
	for (int i = 0; i < n; ++i) keys[i] = lines[i][0];
	config_kv_remove(gp.settings, n, keys);
	game_keys_reload();
}
static bool same_value(const Setting* st) {
	char a[2][2][SETTING_TEXT], b[2][2][SETTING_TEXT];
	int n = config_setting_lines(cfg, st, a);
	config_setting_lines(&uniCfg, st, b);
	for (int i = 0; i < n; ++i)
		if (strcmp(a[i][1], b[i][1])) return false;
	return true;
}
static void row_change(const char* key, int dir) {
	const Setting* st = config_setting(key);
	if (!st) return;
	look_message("");
	if (scopeAll) {
		if (!config_setting_step(&uniCfg, st, dir)) return;
		char path[1100];
		prefs_file(path, sizeof(path));
		write_setting(path, prefsHeader, &uniCfg, st);
		if (game_has(st)) own_value_drop(st);
		config_setting_copy(cfg, &uniCfg, st);
	} else {
		if (!config_setting_step(cfg, st, dir)) return;
		if (!same_value(st)) {
			write_setting(gp.settings, gameHeader, cfg, st);
			game_keys_reload();
		} else if (game_has(st)) {
			own_value_drop(st);
		}
	}
	setting_applied(st);
	char val[80];
	config_setting_text(cfg, st, val, sizeof(val));
	fprintf(stderr, "setting: %s = %s (%s)\n", key, val, scopeAll ? "all games" : "this game");
}

/* X: this game goes back to the value for all games */
static void row_reset(const char* key) {
	const Setting* st = config_setting(key);
	if (!st || scopeAll || !game_has(st)) return;
	own_value_drop(st);
	config_setting_copy(cfg, &uniCfg, st);
	setting_applied(st);
	fprintf(stderr, "setting: %s the same as all games again\n", key);
}

/* Returns true if the session should end (*exitTo set). */
static bool activate(int item, enum GameExit* exitTo) {
	if (confirm_item(item) && armedItem != item) {
		armedItem = item;
		return false;
	}
	armedItem = -1;
	switch (item) {
	case M_RESUME:
		menuOpen = false;
		break;
	case M_SHOT:
		menuOpen = false; /* taken from the next frame, without the menu */
		shotPending = true;
		break;
	case M_ACH:
		ra_list_open();
		achOpen = true;
		achPressed = false;
		break;
	case M_SAVE:
		statepage_open(SP_SAVE, &gp);
		break;
	case M_LOAD:
		statepage_open(SP_LOAD, &gp);
		break;
	case M_RESTART:
		restart_game();
		menuOpen = false;
		ui_osd("Game restarted");
		break;
	case M_REPORT:
		reportpage_open(record_on());
		break;
	case M_LIBRARY:
		*exitTo = GAME_TO_LIBRARY;
		return true;
	case M_EXIT:
		*exitTo = GAME_QUIT_APP;
		return true;
	}
	return false;
}

/* a state chosen on the Save or Load page */
static void state_chosen(const char* path, const char* label) {
	if (!path) return;
	char name[80];
	snprintf(name, sizeof(name), "%s", label);
	if (statepage_now() == SP_SAVE) {
		if (!state_save(path)) {
			look_message(tr("Save failed"));
			return;
		}
		ui_osd("Saved: %s", name);
	} else {
		statepic_finish();
		if (!state_load(path)) {
			look_message(tr(load_failed()));
			return;
		}
		ui_osd("Loaded: %s", name);
	}
	menuOpen = false;
}

/* row i chosen (A, a tap) or stepped (dir: left or right) */
static bool row_press(int i, int dir, enum GameExit* exitTo) {
	const MenuRow r = rows[i];
	if (r.item == M_SCOPE) set_scope(!scopeAll);
	else if (r.item == M_SETTING) row_change(r.key, dir ? dir : 1);
	else if (!dir) return activate(r.item, exitTo);
	return false;
}

static void make_report(void) {
	char shot[1100], state[1100], recording[1700], out[400], about[300];
	ahead_sync(); /* (the core is read) */
	snprintf(shot, sizeof(shot), "%s/reports", cfg->assetDir);
	mkdirs(shot);
	snprintf(shot, sizeof(shot), "%s/reports/screens.tmp.png", cfg->assetDir);
	snprintf(state, sizeof(state), "%s/reports/place.tmp.state", cfg->assetDir);
	ReportFile f[6];
	int n = 0;
	if (ui_screenshot_stacked(shot)) f[n++] = (ReportFile) { "screens.png", shot, false };
	f[n++] = (ReportFile) { "settings/this-game.cfg", gp.settings, true };
	const char* rec = reportWants.recording ? record_file() : NULL;
	if (rec) snprintf(recording, sizeof(recording), "%s", rec), f[n++] = (ReportFile) { "recording.snrec", recording, false };
	if (reportWants.saves) {
		emu_save_flush(&emu);
		f[n++] = (ReportFile) { "save/battery.srm", gp.sav, false };
		if (emu_state_save(&emu, state)) f[n++] = (ReportFile) { "save/place.state", state, false };
	}
	snprintf(about, sizeof(about), "rom crc32: %s\nsecond screen: %s\nframes played: %llu\nscreens: %d\nrecording: %s\nsaved game: %s\n", emu.code, prof ? prof->id : "none for this game",
	         (unsigned long long) frameNo, nScreens, rec ? "yes" : "no", reportWants.saves ? "yes" : "no");
	const bool ok = report_make(cfg, gp.base, about, f, n, out, sizeof(out));
	remove(shot);
	remove(state);
	if (ok) ui_osd_long("Report made: %s", out);
	else ui_osd("The report couldn't be written.");
}
static void take_screenshot(void) {
	char dir[600], path[1400];
	snprintf(dir, sizeof(dir), "%s", cfg->screenshotDir);
	mkdirs(dir);
	struct stat st;
	if (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode)) {
		snprintf(dir, sizeof(dir), "%s/screenshots", cfg->stateDir);
		mkdirs(dir);
	}
	time_t now = time(NULL);
	struct tm tmv;
	localtime_r(&now, &tmv);
	char stamp[32];
	strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &tmv);
	snprintf(path, sizeof(path), "%s/%s-%s.png", dir, gp.base, stamp);
	for (int n = 2; file_exists(path) && n < 100; ++n) snprintf(path, sizeof(path), "%s/%s-%s-%d.png", dir, gp.base, stamp, n);
	ui_osd(ui_screenshot_stacked(path) ? "Screenshot saved" : "Screenshot failed");
}

static void on_background(void) { ahead_sync(); record_flush(); auto_save(); }
static void on_foreground(void) { if (!menuOpen) open_menu(); }

/* ---------------------------------------------------------------- the log
 * Every 10 s, one line on how it runs: the speed, frames that came late, real
 * gaps in the sound, and where a frame's time goes. */
static struct {
	/* second: making the second screen's picture (part of emulating); ask: copying the game's state for a map
	 * capture (part of that); copy: both pictures; secondDraw: drawing it (part of drawing); rec: recording */
	double t0, emu, emuMax, second, secondMax, ask, askMax, copy, copyMax, secondDraw, secondDrawMax, rec, recMax, draw, drawMax, present, presentMax;
	int frames, shown, late, ff, asks, secondDraws;
	bool every;
} hl;

/* What drawing the pause menu costs, a log line per pause; s < 0: it closed. */
static void menu_cost(double s) {
	static double sum, worst;
	static int n, made0, making;
	if (s < 0) {
		if (n) fprintf(stderr, "menu: %d frames, %.2f ms each (worst %.1f), %d texts made, %d of the frames made some\n", n, sum * 1000 / n, worst * 1000, ui_texts_made() - made0, making);
		sum = worst = 0, n = 0, making = 0;
		return;
	}
	static int last;
	if (!n) made0 = last;
	if (ui_texts_made() != last) ++making;
	last = ui_texts_made();
	sum += s;
	if (s > worst) worst = s;
	++n;
}
static void health_start(void) {
	memset(&hl, 0, sizeof(hl));
	hl.t0 = now_s();
	SoundStats s;
	sound_stats(&s);
}
static void health_report(bool last) {
	double t = now_s(), secs = t - hl.t0;
	if ((secs < 10 && !last) || !hl.shown || secs <= 0) return;
	SoundStats s;
	sound_stats(&s);
	int caps = 0;
	double avg = 0, max = 0;
	bool map = screen2_map_stats(s2, &caps, &avg, &max);
	fprintf(stderr, "frame %llu: %.0f s at %.1f fps, %d late frame(s); sound: %d gap(s)", (unsigned long long) frameNo, secs, hl.frames / secs, hl.late, s.gaps);
	if (s.gaps) fprintf(stderr, " of %.0f ms together", s.gapMs);
	if (s.dropped) fprintf(stderr, ", %d samples dropped", s.dropped);
	fprintf(stderr, ", %.0f-%.0f ms waiting; a frame: emulating %.1f ms (at most %.1f), drawing %.1f (%.1f), showing %.1f (%.1f)", s.loMs, s.hiMs,
	        hl.emu / hl.shown, hl.emuMax, hl.draw / hl.shown, hl.drawMax, hl.present / hl.shown, hl.presentMax);
	fprintf(stderr, "; second screen: making it %.2f ms (at most %.1f), copying both %.2f (%.1f), drawing it %.2f (%.1f), in %.0f%% of the frames", hl.second / SDL_max(hl.frames, 1), hl.secondMax,
	        hl.copy / hl.shown, hl.copyMax, hl.secondDraw / hl.shown, hl.secondDrawMax, 100.0 * hl.secondDraws / hl.shown);
	if (hl.asks) fprintf(stderr, ", %d state(s) copied for the map %.2f (%.1f)", hl.asks, hl.ask / hl.asks, hl.askMax);
	if (record_on()) fprintf(stderr, "; recording %.3f (%.2f)", hl.rec / SDL_max(hl.frames, 1), hl.recMax);
	if (map) fprintf(stderr, "; map: %d capture(s), %.0f ms each (%.0f)", caps, avg, max);
	Screen2Counts c;
	screen2_counts(s2, &c);
	if (map) {
		for (int i = 0; i < MAPCAP_RESULTS; i++) {
			if (c.captures[i]) fprintf(stderr, ", %d %s", c.captures[i], mapcap_result_name(i));
		}
	}
	if (c.changes || c.hudGaps) fprintf(stderr, "; it changed %d time(s), %d to the title, HUD left on the game %d time(s)", c.changes, c.toTitle, c.hudGaps);
	char shader[60];
	config_setting_text(cfg, config_setting("shader"), shader, sizeof(shader));
	fprintf(stderr, "; shader: %s", shader);
	if (hl.ff) fprintf(stderr, "; %d frame(s) fast-forwarded", hl.ff);
	fputc('\n', stderr);
	memset(&hl, 0, sizeof(hl));
	hl.t0 = t;
}

/* ---------------------------------------------------------------- session */

static enum GameExit game_run_inner(const char* rom, bool fromLibrary);

/* A game's own settings (states/<game>.cfg) are put over the settings for the
 * length of the game: what the file changed goes back to what it was when the
 * game ends, unless it was changed again meanwhile (a menu choice for all
 * games, which is saved already). */
enum GameExit game_run(Config* c, const char* rom, bool fromLibrary) {
	GamePaths p;
	game_paths(c, rom, &p);
	Config before = *c;
	int n = config_load_game_file(c, p.settings);
	Config after = *c;
	uniCfg = before;
	ui_face(UI_FACE_GAME); /* (before anything asks how many screens there are) */
	if (n) {
		fprintf(stderr, "game settings: %d from %s\n", n, p.settings);
		ui_layout_pictures();
	}
	cfg = c;
	enum GameExit x = game_run_inner(rom, fromLibrary);
	ui_stick_dpad(true);
	const unsigned char *b = (const unsigned char*) &before, *a = (const unsigned char*) &after;
	unsigned char* cur = (unsigned char*) c;
	for (size_t i = 0; i < sizeof(Config); ++i)
		if (a[i] != b[i] && cur[i] == a[i]) cur[i] = b[i];
	for (int i = 0; i < config_setting_count(); ++i) {
		const Setting* st = config_setting_at(i);
		if (config_key_per_game(st->key)) config_setting_copy(c, &uniCfg, st);
	}
	ui_layout_pictures();
	ui_brightness(c->brightTop, c->brightBottom);
	return x;
}

/* does this device have what the setting is about? */
static bool setting_fits(const char* k) {
	if (!strcmp(k, "swap") || !strcmp(k, "screen_placement") || !strcmp(k, "brightness_bottom") || !strcmp(k, "overlay_screens")) return nScreens >= 2;
	if (!strcmp(k, "single_layout") || !strcmp(k, "single_size")) return ui_one_display();
	if (!strcmp(k, "screen_match")) return ui_screens_differ();
	if (!strcmp(k, "performance")) return clocks_available();
	return true;
}
static void menu_rows(bool fromLibrary) {
	memset(tabN, 0, sizeof(tabN));
	add_row(TB_GAME, M_RESUME, NULL);
	add_row(TB_GAME, M_SAVE, NULL);
	add_row(TB_GAME, M_LOAD, NULL);
	if (ra_enabled()) add_row(TB_GAME, M_ACH, NULL);
	add_row(TB_GAME, M_RESTART, NULL);
	add_row(TB_GAME, fromLibrary ? M_LIBRARY : M_EXIT, NULL);
	add_row(TB_GAME, M_SHOT, NULL);
	add_row(TB_GAME, M_REPORT, NULL);
	if (fromLibrary) add_row(TB_GAME, M_EXIT, NULL);
	static const int page[TB_COUNT] = { -1, CP_DISPLAY, CP_CONTROLS, CP_SPEED };
	for (int t = TB_DISPLAY; t < TB_COUNT; ++t) {
		add_row(t, M_SCOPE, NULL);
		for (const char* const* k = config_page(page[t]); *k; ++k)
			if (setting_fits(*k)) add_row(t, M_SETTING, *k);
	}
	scopeAll = false;
	set_tab(TB_GAME);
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
static bool play_touch(const Pointer* p) {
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
		if (cfg->menuHomeOnly) return false; /* (the pause menu on the HOME key only) */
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
				cfg->barPinned = !cfg->barPinned;
				barSince = SDL_GetTicks();
				save_prefs();
				ui_osd(cfg->barPinned ? "Pinned: the bar stays up." : "Unpinned: the bar hides after 5 seconds.");
			}
		} else if (g == G_TRACK) {
			/* a tap, not a swipe: with the bar up it goes away (pinned, it
			 * stays, and a tap outside it opens the menu); otherwise the menu */
			SDL_Rect b = bar_rect(ts);
			SDL_Point from = { barGX, barGY };
			if (barDownOpen && !cfg->barPinned) bar_close();
			else if (!cfg->menuHomeOnly && (!barDownOpen || !SDL_PointInRect(&from, &b))) open_menu();
		}
	}
	return false;
}

/* A touch in the pause menu. true: the session ends (*exitTo set). */
static bool menu_touch(const Pointer* p, enum GameExit* exitTo) {
	if (p->screen != ui_touch_screen() || look_bar_touch(p)) return false;
	if (statepage_now() != SP_CLOSED) {
		const char *label, *path = statepage_touch(p, &label);
		state_chosen(path, label);
		return false;
	}
	if (reportpage_now()) {
		if (reportpage_touch(p, &reportWants)) reportPending = true, menuOpen = false;
		return false;
	}
	if (achOpen) {
		if (p->kind == 1) {
			achPressed = true;
			achPressY = p->y;
			achPressScroll = ra_list_scroll_pos();
		} else if (p->kind == 3 && achPressed) {
			ra_list_set_scroll(p->screen, achPressScroll - (p->y - achPressY));
		} else if (p->kind == 2) {
			achPressed = false;
		}
		return false;
	}
	if (p->kind == 1) {
		int t = look_tab_at(p->screen, TB_COUNT, p->x, p->y);
		if (t >= 0) {
			if (t != curTab) set_tab(t);
			return false;
		}
	}
	int side, i = look_list_touch(&list, p, &side);
	if (i < 0) return false;
	/* what a tap changes or writes over is selected first */
	const enum MenuItem it = rows[i].item;
	if (!list.onSelected && it == M_SETTING) return false;
	return row_press(i, side, exitTo);
}

/* The controller in the pause menu. justOpened: START may have opened it. */
static bool menu_buttons(bool justOpened, enum GameExit* exitTo) {
	static int held[4];
	int scr = ui_touch_screen();
	if (reportpage_now()) {
		if (reportpage_buttons(&reportWants)) reportPending = true, menuOpen = false;
		if (btn_pressed(B_START)) menuOpen = false;
		return false;
	}
	if (statepage_now() != SP_CLOSED) {
		if (btn_pressed(B_START)) {
			menuOpen = false;
			return false;
		}
		const char *label, *path = statepage_buttons(&label);
		state_chosen(path, label);
		return false;
	}
	if (achOpen) {
		for (int k = 0; k < 2; ++k)
			if (key_repeat(&held[k], btnNow[k ? B_DOWN : B_UP])) ra_list_scroll(scr, (k ? 1 : -1) * ra_list_step(scr));
		int page = ach_area(scr).h * 3 / 4;
		if (btn_pressed(B_L)) ra_list_scroll(scr, -page);
		if (btn_pressed(B_R)) ra_list_scroll(scr, page);
		if (btn_pressed(B_B)) close_ach();
		if (btn_pressed(B_START)) close_ach(), menuOpen = false;
		return false;
	}
	if (justOpened) return false;
	if (btn_pressed(B_L)) set_tab((curTab + TB_COUNT - 1) % TB_COUNT);
	if (btn_pressed(B_R)) set_tab((curTab + 1) % TB_COUNT);
	if (key_repeat(&held[0], btnNow[B_UP])) look_move(scr, &list, -1);
	if (key_repeat(&held[1], btnNow[B_DOWN])) look_move(scr, &list, 1);
	for (int k = 2; k < 4; ++k)
		if (key_repeat(&held[k], btnNow[k == 2 ? B_LEFT : B_RIGHT])) row_press(list.sel, k == 2 ? -1 : 1, exitTo);
	if (btn_pressed(B_X) && rows[list.sel].item == M_SETTING) row_reset(rows[list.sel].key);
	if (btn_pressed(B_START)) menuOpen = false;
	else if (btn_pressed(B_B) && armedItem >= 0) armedItem = -1;
	else if (btn_pressed(B_B)) menuOpen = false;
	else if (btn_pressed(B_A)) return row_press(list.sel, 0, exitTo);
	return false;
}

static enum GameExit game_run_inner(const char* rom, bool fromLibrary) {
	double t0 = now_s();
	debug = getenv("SNESDUAL_DEBUG") != NULL;
	romPath = rom;
	game_paths(cfg, rom, &gp);
	ui_brightness(cfg->brightTop, cfg->brightBottom);
	game_keys_reload();
	if (!emu_open(&emu, rom, gp.sav, gp.savBackup)) {
		ui_osd_long("Couldn't load the game");
		return fromLibrary ? GAME_TO_LIBRARY : GAME_QUIT_APP;
	}
	emu.pal = core_pal(emu.core);
	core_set_threaded(emu.core, true);
	prof = profile_find_crc(emu.crc);
	s2 = screen2_new(prof, emu.rom, emu.romSize, cfg->map && nScreens > 0);
	if (!s2) {
		emu_close(&emu);
		ui_osd_long("Couldn't load the game");
		return fromLibrary ? GAME_TO_LIBRARY : GAME_QUIT_APP;
	}
	screen2_set_backdrop(s2, cfg->logoBlack ? 0 : 0x101418);
	screen2_set_see_through(s2, false);
	screen2_set_refresh(s2, cfg->mapInterval);
	screen2_set_back(s2, cfg->backdrop);
	screen2_log(s2, false);
	fprintf(stderr, "game %s (%s), %s; second screen: %s; save %s\n", gp.base, emu.code, emu.pal ? "50 Hz" : "60 Hz", prof ? prof->id : "none for this game", gp.sav);

	ra_start_mode(false, true); /* (casual only) */
	ra_game_start(&emu, rom);
	if (ra_loading()) {
		/* (a big set is parsed on this thread: behind a screen, not a second into play) */
		ui_notice("Loading achievements...", tr("A few seconds"));
		Uint32 w0 = SDL_GetTicks();
		while (ra_loading() && SDL_GetTicks() - w0 < 12000) {
			ui_events();
			ra_idle();
			SDL_Delay(20);
		}
	}
	ui_on_background(on_background);
	ui_on_foreground(on_foreground);

	frameNo = 0, sinceReset = 0;
	menuOpen = achOpen = false;
	barOpen = false, barShown = 0;
	singleShowsMap = false;
	memset(&shown, 0, sizeof(shown));
	aheadReady = aheadInFlight = false;
	texAll = redrawSecond = true;
	rewindBox = 0, wasRewinding = false;
	pacedFallback = false;
	logo_playing(emu.crc);
	logo_load();
	overlay_setup(cfg, gp.base);
	menu_rows(fromLibrary);
	pacing_update();
	rewind_setup();
	buttons_setup();
	hotkeys_setup();
	if (cfg->loadState[0]) {
		if (!state_load(cfg->loadState)) fprintf(stderr, "could not load %s\n", cfg->loadState);
		cfg->loadState[0] = 0;
	} else if (cfg->autoLoad && file_exists(gp.autoState)) {
		if (state_load(gp.autoState)) {
			if (emu_save_differs(&emu)) {
				fprintf(stderr, "the battery save is newer than the resume point: started from the save\n");
				emu_save_keep(&emu);
				sinceReset = 0;
				picDue.age = -1;
				screen2_reset(s2);
				ra_reset();
				ui_osd("Newer save found: started from it.");
			} else {
				ui_osd("Resumed. Tap or HOME for the menu");
			}
		}
	} else {
		ui_osd("Tap the screen or press HOME for the menu");
	}
	startedOver = sinceReset < 1u << 30 && file_exists(gp.autoState);
	recording_start();
	if (cfg->barPinned) barOpen = true, barSince = SDL_GetTicks();
	bool sound = sound_open(cfg->audioLatency);

	const int modBtn = hkMod;
	/* SELECT or START as the hotkey: held back from the game while it's down,
	 * handed over if it comes up with nothing pressed */
	const bool modIsGame = modBtn == B_SELECT || modBtn == B_START;
	bool comboUsed = false, ffModUsed = false;
	int rewound = 0; /* steps */
	bool rewindOn = false, ffOn = false; /* by their on/off hotkeys, until pressed again */
	int comboHold = -1, comboFrames = 0; /* menu combo: the button held back, frames since */
	int comboPulse[2] = { 0, 0 }, modPulse = 0; /* SELECT, START handed to the game late */
	const bool noPace = getenv("SNESDUAL_NOPACE") != NULL;
	enum GameExit exitTo = GAME_QUIT_APP;
	bool done = false, wasMenu = false;
	double next = now_s(), fpsT0 = next, lastTop = 0;
	int fpsFrames = 0;
	/* fast forward: how many times the game's own speed it really goes (a slow
	 * device doesn't reach the one chosen), which the sound is sped up by */
	double ffRate = 1.5, ffAt = 0;
	int ffRan = 0;
	Uint32 lastLoop = 0;
	int loops = 0; /* the first few */
	fprintf(stderr, "game loaded in %.0f ms\n", (next - t0) * 1000);
	health_start();

	while (!done) {
		double top = now_s();
		if (logoGen != logo_generation()) logo_load(); /* (its logo has just been made) */
		ahead_sync(); /* the core is the loop's again */
		double synced = now_s();
		{
			/* back from sleep, or the renderer reset: the GPU's pictures may be gone */
			Uint32 t = SDL_GetTicks();
			bool reset = ui_render_reset();
			if (reset || (lastLoop && t - lastLoop > 2000)) {
				fprintf(stderr, "frame %llu: %s, pictures rebuilt\n", (unsigned long long) frameNo, reset ? "renderer reset" : "back after a pause");
				rebuild_textures();
				next = now_s();
			}
			lastLoop = SDL_GetTicks();
		}
		ui_stick_dpad(cfg->leftStickDpad || menuOpen || barShown > 0);
		menu_layout_sync();
		if (!ui_events()) break;
		ui_tick();
		ui_read_buttons();
		/* the press that started the game isn't one in it, until it's let go */
		if (loops < 10 && ++loops) suppress_held();
		const char* ld = ui_script_load();
		if (ld && !state_load(ld)) fprintf(stderr, "could not load %s\n", ld);

		Pointer p;
		while (!done && ui_next_pointer(&p)) {
			if (p.kind == 1) hint_dismiss();
			if (!menuOpen) done = play_touch(&p);
			else done = menu_touch(&p, &exitTo);
		}
		if (done) break;

		/* ---- the menu combo (menu_combo = select+start): the first of the two is
		 * held back from the game for a few frames; if the other doesn't follow,
		 * it goes to the game after all */
		bool comboOpened = false;
		if (!menuOpen && !strcmp(cfg->menuCombo, "select+start")) {
			if (comboHold < 0) {
				if (btn_pressed(B_SELECT) && !btnNow[B_START]) comboHold = B_SELECT, comboFrames = 0;
				else if (btn_pressed(B_START)) comboHold = B_START, comboFrames = 0;
			}
			if (comboHold >= 0) {
				int other = comboHold == B_SELECT ? B_START : B_SELECT;
				if (btnNow[comboHold] && btnNow[other]) {
					open_menu();
					comboOpened = comboUsed = true;
					comboHold = -1;
				} else if (!btnNow[comboHold]) {
					comboPulse[comboHold == B_START] = 4; /* a quick tap: to the game now */
					comboHold = -1;
				} else if (++comboFrames > 5) {
					comboHold = -1;
				}
			}
		} else {
			comboHold = -1;
		}

		/* ---- HOME (or the hotkey button) alone toggles the menu; with a button it's a hotkey */
		bool mod = btnNow[modBtn];
		const bool canRewind = cfg->rewind, canFF = cfg->fastForward;
		if (!canFF) ffOn = false;
		if (!canRewind) rewindOn = false;
		bool rewindHeld = canRewind && hkHold[HOLD_REWIND] >= 0 && btnNow[hkHold[HOLD_REWIND]] && !(mod && hk_is_action(hkHold[HOLD_REWIND]));
		bool ffHeld = canFF && hkHold[HOLD_FF] >= 0 && btnNow[hkHold[HOLD_FF]] && !(mod && hk_is_action(hkHold[HOLD_FF]));
		bool ffMod = mod && !menuOpen && (rewindHeld || ffHeld);
		if (ffMod) comboUsed = ffModUsed = true;
		if (mod && !menuOpen && !ffMod) {
			for (int i = 0; i < HK_COUNT; ++i) {
				if (hkBtn[i] < 0 || !btn_pressed(hkBtn[i])) continue;
				if (i == HK_TOGGLE) continue; /* (nothing for it here) */
				comboUsed = true;
				switch (i) {
				case HK_QUIT: exitTo = GAME_QUIT_APP, done = true; break;
				case HK_GAME: exitTo = fromLibrary ? GAME_TO_LIBRARY : GAME_QUIT_APP, done = true; break;
				case HK_SAVE: quick_save(); break;
				case HK_LOAD: quick_load(); break;
				case HK_BAR: bar_toggle(); break;
				case HK_SWAP: swap_screens(); break;
				case HK_REWIND_TOGGLE:
					if (!canRewind) ui_osd("Rewind is off in the settings.");
					else rewindOn = !rewindOn, ffOn = false;
					break;
				case HK_FF_TOGGLE:
					if (!canFF) ui_osd("Fast forward is off in the settings.");
					else ffOn = !ffOn, rewindOn = false;
					break;
				case HK_SHADER:
					health_report(true);
					set_shader(cfg->shader != SH_SHARP ? SH_SHARP : cfg->shaderLast > SH_SHARP && cfg->shaderLast < SH_COUNT ? cfg->shaderLast : SH_GRID);
					{
						char name[60];
						config_setting_text(cfg, config_setting("shader"), name, sizeof(name));
						ui_osd("%s: %s", tr("Shader"), tr(name));
					}
					break;
				}
			}
		}
		if (btn_released(B_HOME) && !(modBtn == B_HOME && comboUsed)) {
			if (menuOpen) menuOpen = false;
			else open_menu();
		}
		if (btn_released(modBtn)) {
			if (comboUsed && !ffModUsed) suppress_held();
			else if (!menuOpen && modIsGame) modPulse = 4; /* tapped alone: the game gets it */
			else if (!menuOpen && modBtn == B_L3) bar_toggle();
			comboUsed = ffModUsed = false;
		}
		if (done) break;

		if (menuOpen && menu_buttons(comboOpened, &exitTo)) break;
		if (menuOpen && !wasMenu) {
			record_text("# paused");
			record_flush();
			health_report(true); /* (what's changed in the menu, a shader say, gets lines of its own) */
			sound_pause(true);
			if (!cfg->languageAsked) {
				library_language_ask(cfg); /* (started straight into a game on a first install) */
				suppress_held();
			}
		}
		if (wasMenu && !menuOpen) {
			menu_cost(-1);
			close_ach();
			statepage_close();
			reportpage_close();
			suppress_held();
			if (cfg->barPinned) barOpen = true, barSince = SDL_GetTicks();
			sound_pause(false);
			next = fpsT0 = now_s();
			fpsFrames = 0;
			pacedMisses = pacedMissSecs = 0;
			redrawSecond = true;
			lastTop = 0;
			health_start();
		}
		wasMenu = menuOpen;
		menu_layout_sync();
		if (menuOpen) {
			ra_idle();
			if (texAll && shown.have) upload();
			const double d0 = now_s();
			ui_clear();
			draw_menu();
			menu_cost(now_s() - d0);
			ui_present();
			SDL_Delay(16);
			next = now_s();
			continue;
		}
		if (btn_pressed(B_L3) && modBtn != B_L3 && hkHold[HOLD_REWIND] != B_L3 && hkHold[HOLD_FF] != B_L3) bar_toggle();

		/* ---- emulate */
		for (int b = 0; b < B_COUNT; ++b)
			if (!btnNow[b]) suppress[b] = false; /* released: counts again */
		for (int i = 0; i < HOLD_COUNT; ++i)
			if (hkHold[i] >= 0 && btnNow[hkHold[i]] && !(btnNow[modBtn] && hk_is_action(hkHold[i]))) suppress[hkHold[i]] = true;
		if (modIsGame && btnNow[modBtn]) {
			for (int i = 0; i < HK_COUNT; ++i)
				if (hkBtn[i] >= 0 && btnNow[hkBtn[i]]) suppress[hkBtn[i]] = true;
		}
		uint32_t keys = build_keys(modBtn, modIsGame, ffMod, comboHold);
		if (modPulse > 0) keys |= modBtn == B_START ? PAD_START : PAD_SELECT, --modPulse;
		if (comboPulse[0] > 0) keys |= PAD_SELECT, --comboPulse[0];
		if (comboPulse[1] > 0) keys |= PAD_START, --comboPulse[1];

		bool rewinding = rewindHeld || rewindOn;
		bool ff = (ffHeld || ffOn) && !rewinding;
		ffBox = ff;
		/* Max (ff_speed 0): as many frames as fit in about 70% of a display
		 * frame. The sound keeps its pace, sped up as much as the game. */
		const bool ffMax = ff && cfg->ffSpeed <= 0;
		int runs = ffMax ? FF_MAX_RUNS : ff ? cfg->ffSpeed : 1, ran = 0;
		double emu0 = now_s();
		static int16_t samples[1000 * 2];
		if (rewinding) {
			/* back one state of the buffer and one frame run to draw it; silent.
			 * At the buffer's start the picture stays. */
			aheadReady = false;
			if (!wasRewinding) record_last();
			if (emu_rewind_step(&emu)) {
				run_frame(0, false);
				++rewound;
				rewindBox = 1;
			} else {
				rewindBox = 2;
			}
			if (!wasRewinding) sound_pause(true);
			rewindTick = 0;
			wasRewinding = true;
		} else {
			if (wasRewinding) {
				wasRewinding = false;
				rewindBox = 0;
				if (rewound) record_jump(REC_REWOUND);
				rewound = 0;
				screen2_reset(s2); /* the map, as of where the rewind stopped */
				sound_pause(false);
			}
			if (ff) {
				double t = now_s();
				if (ffAt > 0 && t > ffAt) ffRate += (SDL_clamp(ffRan * frameSec / (t - ffAt), 0.5, FF_MAX_RUNS) - ffRate) / 8;
				ffAt = t;
			} else {
				ffAt = 0;
			}
			/* (and by up to a quarter more or less, to keep the sound's queue at its length) */
			double over = sound && ff ? SDL_clamp(sound_queue_ms() / cfg->audioLatency - 1.25, -1.0, 1.0) : 0;
			double speedUp = ff ? ffRate * (1 + over / 4) : 1;
			for (int i = 0; i < runs; ++i) {
				if (ffMax && i > 0 && now_s() - emu0 > frameSec * 0.7) break;
				if (i == 0 && aheadReady) aheadReady = false; /* emulated while the last frame was shown */
				else run_frame(keys, true);
				++ran;
				ra_frame();
				int n = core_audio(emu.core, samples, 1000);
				bool mute = (ff && cfg->ffMute) || (prof && sinceReset < (uint32_t) prof->bootMuteFrames);
				if (sound) sound_push(samples, n, soundSpeed * speedUp, mute ? 0 : ui_volume());
				if (sinceReset < 1u << 30) ++sinceReset;
			}
			ffRan = ran;
			if (cfg->rewind && (rewindTick += ran) >= REWIND_EVERY) {
				emu_rewind_append(&emu);
				rewindTick = 0;
			}
		}
		emu_save_tick(&emu);
		static unsigned saves;
		if (emu.saves != saves && (saves = emu.saves) && record_on()) record_event(REC_SAVED, rom_crc32(emu.sram, emu.sramSize));
		{
			Screen2Cost c;
			screen2_cost(s2, &c);
			hl.second += c.ms, hl.ask += c.askMs, hl.asks += c.asks;
			hl.secondMax = SDL_max(hl.secondMax, c.worst), hl.askMax = SDL_max(hl.askMax, c.askWorst);
			double ms, worst;
			record_cost(&ms, &worst);
			hl.rec += ms, hl.recMax = SDL_max(hl.recMax, worst);
		}
		++frameNo;
		double emu1 = now_s();
		take_pictures();
		pic_due_tick();
		const double copied = (now_s() - emu1) * 1000;
		hl.copy += copied, hl.copyMax = SDL_max(hl.copyMax, copied);
		/* frame buffer: the next frame starts now; this one is drawn from its copy */
		if (cfg->frameBuffer && !ff && !rewinding && ahead_start(keys)) aheadInFlight = true;

		/* ---- draw */
		double draw0 = now_s(), draw1 = draw0, shown1 = draw0;
		if (!ui_script_quiet()) {
			upload();
			int gs = game_screen(), other = nScreens > 1 && nViews > 1 ? 1 - gs : -1;
			ui_sync_view(cfg->vsync || pacedHz > 0 ? screens[gs].view : -1);
			/* the second screen is left as it is while nothing on it changes */
			const char* osd = ui_osd_text();
			static bool overlayWas;
			bool overlay = osd || barOpen || barShown > 0 || rewindBox || ffBox || ra_showing() || hintState != 2 || shotPending || reportPending;
			bool hold = other >= 0 && !shown.secondNew && !redrawSecond && !overlay && !overlayWas;
			/* (two frames drawn after a change: both of the window's buffers) */
			static int settle;
			if (hold && settle > 0) --settle, hold = false;
			else if (!hold) settle = 2;
			overlayWas = overlay;
			ui_hold_view(hold ? screens[other].view : -1);
			ui_clear();
			draw_game();
			hl.secondDraws += secondDrawn > 0, hl.secondDraw += secondDrawn, hl.secondDrawMax = SDL_max(hl.secondDrawMax, secondDrawn);
			if (shotPending) {
				shotPending = false;
				take_screenshot();
			}
			if (reportPending) {
				reportPending = false;
				make_report();
			}
			if (!hold || other < 0) {
				ra_draw(nScreens > 1 ? 1 - gs : 0); /* after the screenshot: not in it */
				if (barOpen && !cfg->barPinned && barGesture == G_NONE && SDL_GetTicks() - barSince > 5000) bar_close();
				draw_rewind();
				draw_hint();
				draw_bar();
				shown.secondNew = redrawSecond = false;
			}
			draw1 = now_s();
			ui_present();
			shown1 = now_s();
		}

		/* ---- how it runs */
		hl.frames += SDL_max(ran, 1);
		++hl.shown;
		if (ff) hl.ff += ran;
		double em = (emu1 - emu0 + synced - top) * 1000, dr = (draw1 - draw0) * 1000, pr = (shown1 - draw1) * 1000;
		hl.emu += em, hl.draw += dr, hl.present += pr;
		hl.emuMax = SDL_max(hl.emuMax, em), hl.drawMax = SDL_max(hl.drawMax, dr), hl.presentMax = SDL_max(hl.presentMax, pr);
		bool late = lastTop > 0 && !ff && !rewinding && top - lastTop > frameSec * 1.5;
		if (late) ++hl.late, ++pacedMisses;
		lastTop = top;
		health_report(false);

		/* ---- pacing */
		double t = now_s();
		fpsFrames += SDL_max(ran, 1);
		if (t - fpsT0 >= 1.0) {
			fps = fpsFrames / (t - fpsT0);
			speedPct = fps / gameFps * 100.0;
			fpsFrames = 0;
			fpsT0 = t;
			if (pacedHz > 0) {
				pacedMissSecs = pacedMisses >= 3 ? pacedMissSecs + 1 : 0;
				if (pacedMissSecs >= 3) {
					pacedFallback = true;
					pacing_update();
					next = t;
				}
			}
			pacedMisses = 0;
		}
		/* Matched to the display, showing in step with it sets the pace; the
		 * clock runs a little faster, as a limit for when the display doesn't
		 * make us wait. */
		next += pacedHz > 0 ? frameSec / 1.005 : frameSec;
		if (next < t - 4 * frameSec || noPace) next = t;
		double wait = next - t;
		if (wait > 0) {
			struct timespec ts = { 0, (long) (wait * 1e9) };
			nanosleep(&ts, NULL);
		}
	}

	ahead_stop(); /* before anything else touches the core */
	health_report(true);
	fprintf(stderr, "leaving the game after %llu frames\n", (unsigned long long) frameNo);
	ui_on_background(NULL);
	ui_on_foreground(NULL);
	ui_hold_view(-1);
	ui_sync_view(-1);
	close_ach();
	menuOpen = false;
	sound_close();
	auto_save();
	ra_game_end();
	screen2_free(s2);
	s2 = NULL;
	emu_rewind_free();
	record_last();
	emu_close(&emu); /* writes the battery save */
	record_stop(); /* (after it: a slow card is waited for) */
	free_textures();
	overlay_setup(cfg, NULL);
	logo_drop();
	logo_playing(0);
	return exitTo;
}

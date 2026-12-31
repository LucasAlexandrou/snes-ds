/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
#include "hotkeys.h"
#include "i18n.h"

#include "look.h"
#include "ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

const char* const hotkeyBtnNames[B_COUNT] = { "a", "b", "x", "y", "start", "select", "home", "l", "r", "l2", "r2", "l3",
	                                          "up", "down", "left", "right", "r3" };
/* as players know them (the device's names, as in the wiki's Buttons table;
 * Android keeps HOME for itself, and BACK stands in for it) */
#define HOME_TITLE "Home"
static const char* const btnTitles[B_COUNT] = { "A", "B", "X", "Y", "Start", "Select", HOME_TITLE, "L1", "R1", "L2", "R2", "L3",
	                                            N_("Up"), N_("Down"), N_("Left"), N_("Right"), "R3"};
static const char* const actionTitles[HK_COUNT] = { N_("Close emulator"), N_("Close game"), N_("Quick save state"), N_("Quick load state"), N_("Open quick menu"), N_("Swap screens"),
                                                    N_("Toggle selected shader"), N_("Turn second screen"), N_("Rewind on/off"), N_("Fast forward on/off")};
static const char* const holdTitles[HOLD_COUNT] = { N_("Rewind (hold)"), N_("Fast forward (hold)")};

static int btn_by_name(const char* s) {
	for (int b = 0; b < B_COUNT; ++b) {
		if (!strcasecmp(s, hotkeyBtnNames[b])) return b;
	}
	return -1;
}

static int mod_of(const char* h) {
	return !strcasecmp(h, "back") || !strcasecmp(h, "select") ? B_SELECT :
	       !strcasecmp(h, "start")                             ? B_START :
	       !strcasecmp(h, "l3")                                ? B_L3 :
	       !strcasecmp(h, "r3")                                ? B_R3 : B_HOME;
}

void hotkeys_resolve(const Config* cfg, int* mod, int btn[HK_COUNT], bool log) {
	const char* h = cfg->hotkey;
	*mod = mod_of(h);
	if (log && *mod == B_HOME && strcasecmp(h, "home") && strcasecmp(h, "guide")) fprintf(stderr, "hotkey: '%s' isn't a hotkey button, HOME is\n", h);
	for (int i = 0; i < HK_COUNT; ++i) {
		bool none = !strcasecmp(cfg->hotkeyBtn[i], "none");
		int b = none ? -1 : btn_by_name(cfg->hotkeyBtn[i]);
		if (log && b < 0 && !none) fprintf(stderr, "hotkey: hotkey_%s = %s isn't a button\n", hotkeyNames[i], cfg->hotkeyBtn[i]);
		/* (Quit on the hotkey itself: START as the hotkey, Quit's default
		 * START: then it's SELECT, as on most handhelds) */
		if (b == *mod && i == HK_QUIT && *mod == B_START) b = B_SELECT;
		if (b == *mod || b == B_HOME) b = -1; /* (HOME is the menu's) */
		for (int j = 0; j < i && b >= 0; ++j) {
			if (btn[j] == b) {
				if (log) fprintf(stderr, "hotkey: %s is already %s's button\n", hotkeyBtnNames[b], hotkeyNames[j]);
				b = -1;
			}
		}
		btn[i] = b;
	}
}

void hotkeys_resolve_holds(const Config* cfg, int mod, int hold[HOLD_COUNT], bool log) {
	for (int i = 0; i < HOLD_COUNT; ++i) {
		bool none = !strcasecmp(cfg->holdBtn[i], "none");
		int b = none ? -1 : btn_by_name(cfg->holdBtn[i]);
		if (log && b < 0 && !none) fprintf(stderr, "hotkey: %s = %s isn't a button\n", holdNames[i], cfg->holdBtn[i]);
		if (b == mod || b == B_HOME) {
			if (log) fprintf(stderr, "hotkey: %s = %s is the hotkey button or HOME: none\n", holdNames[i], cfg->holdBtn[i]);
			b = -1;
		}
		for (int j = 0; j < i && b >= 0; ++j) {
			if (hold[j] == b) {
				if (log) fprintf(stderr, "hotkey: %s is already %s\n", hotkeyBtnNames[b], holdNames[j]);
				b = -1;
			}
		}
		hold[i] = b;
	}
}

/* ---------------------------------------------------------------- the screen */

/* The list's entries, in the order shown: the hotkey button (E_MOD), each
 * action (E_ACT + HK_*) and each held button (E_HOLD + HOLD_*), rewind and
 * fast forward's held button before their on/off hotkey; Reset is the last
 * row. listen is a position in it. */
enum { E_MOD = 0, E_ACT = 1, E_HOLD = 1 + HK_COUNT, N_LIST = 1 + HK_COUNT + HOLD_COUNT };
static const int listOrder[N_LIST] = { E_MOD, E_ACT + HK_QUIT, E_ACT + HK_GAME, E_ACT + HK_SAVE, E_ACT + HK_LOAD, E_ACT + HK_BAR,
	                                   E_ACT + HK_SWAP, E_ACT + HK_SHADER, E_ACT + HK_TOGGLE, E_HOLD + HOLD_REWIND,
	                                   E_ACT + HK_REWIND_TOGGLE, E_HOLD + HOLD_FF, E_ACT + HK_FF_TOGGLE };
enum { P_RESET = N_LIST, N_POS };

typedef struct {
	int mod, btn[HK_COUNT], hold[HOLD_COUNT];
	LookList list;
	int listen;          /* the position waiting for a button, or -1 */
	int secondsLeft;     /* no touchscreen: the wait's countdown, or -1 */
	bool touch;
	char note[160];
} View_;

static const char* entry_title(int e) {
	return e == E_MOD ? N_("Hotkey button") : e >= E_HOLD ? holdTitles[e - E_HOLD] : actionTitles[e - E_ACT];
}

/* the button of the entry at a position, "Home + B" or "L2" */
static const char* entry_value(const View_* v, int pos, char* buf, size_t n) {
	int e = listOrder[pos];
	int bt = e == E_MOD ? v->mod : e >= E_HOLD ? v->hold[e - E_HOLD] : v->btn[e - E_ACT];
	if (v->listen == pos) return N_("Press a button");
	if (bt < 0) return N_("None");
	if (e == E_MOD || e >= E_HOLD) return btnTitles[bt]; /* (a held button: on its own) */
	snprintf(buf, n, "%s + %s", tr(btnTitles[v->mod]), tr(btnTitles[bt]));
	return buf;
}

/* what there is to say about the selected row */
static const char* row_note(const View_* v) {
	static char line[240];
	if (v->list.sel == P_RESET) {
		snprintf(line, sizeof(line), tr("%s as the hotkey button, with Start, B, R1, L1, X, Up, Down and A; L2 and R2 held"), HOME_TITLE);
		return line;
	}
	int e = listOrder[v->list.sel];
	return e == E_MOD ? N_("Select or Start still reach the game when tapped on their own, L3 still opens the quick menu")
	       : e >= E_HOLD ? N_("Held on its own or with the hotkey button. The game doesn't get this button")
	       : e == E_ACT + HK_REWIND_TOGGLE || e == E_ACT + HK_FF_TOGGLE ? N_("Press once to start, again to stop")
	       : N_("In a game, hold the hotkey button and press another");
}

static void draw(int scr, const View_* v) {
	look_body(scr);
	look_header(scr, "Hotkeys", N_("For all games"));
	for (int i = 0; i < N_POS; ++i) {
		char buf[64];
		if (i == P_RESET) look_row(scr, &v->list, i, &(LookRow) { .label = N_("Reset hotkeys"), .action = "Reset" });
		else look_row(scr, &v->list, i, &(LookRow) { .label = entry_title(listOrder[i]), .value = entry_value(v, i, buf, sizeof(buf)),
			                                         .action = v->listen == i ? NULL : N_("Set") });
	}
	look_scrollbar(scr, &v->list);
	char line[200];
	const char* msg = v->note[0] ? v->note : NULL;
	if (v->listen >= 0 && !msg) {
		if (v->secondsLeft >= 0) snprintf(line, sizeof(line), tr("Kept as it was in %d s if nothing is pressed"), v->secondsLeft);
		else if (listOrder[v->listen] == E_MOD) snprintf(line, sizeof(line), tr("%s, Select, Start, L3 or R3. Tap to keep it as it is"), HOME_TITLE);
		else snprintf(line, sizeof(line), "%s", tr("Tap to set none"));
		msg = line;
	}
	static const LookHint h[] = { { LG_PAD, N_("Move") }, { LG_A, N_("Set") }, { LG_B, N_("Done") } };
	look_bar(scr, h, 3, msg);
	int top = ui_other_screen();
	if (top == scr) return;
	/* the other screen: the row in full */
	const LookPal* p = look_pal();
	float w = look_w(top), hh = look_h(top);
	look_body(top);
	look_header(top, "SNES DS", "Settings");
	if (!look_colors()) ui_fill(top, look_rect(top, 0, hh - 26, w, 27), p->sel);
	look_text(top, TF_BOLD, 26, 116, 34, v->list.sel == P_RESET ? N_("Reset hotkeys") : entry_title(listOrder[v->list.sel]), p->text, -1, w - 52);
	look_wrap(top, TF_BODY, 26, 150, w - 52, 26, row_note(v), p->text, true);
}

static bool all_released(void) {
	for (int b = 0; b < B_COUNT; ++b) {
		if (btnNow[b]) return false;
	}
	return true;
}

/* gives button b to the entry at position pos (the hotkey button, an action
 * or a held button); false (and a note) if it can't have it */
static bool assign(View_* v, int pos, int b) {
	int e = listOrder[pos];
	if (e == E_MOD) {
		if (b != B_HOME && b != B_SELECT && b != B_START && b != B_L3 && b != B_R3) {
			snprintf(v->note, sizeof(v->note), tr("The hotkey button can be %s, Select, Start, L3 or R3"), HOME_TITLE);
			return false;
		}
		v->mod = b;
		for (int i = 0; i < HK_COUNT; ++i) {
			if (v->btn[i] != b) continue;
			/* (an action on the new hotkey button: Quit on Start goes to
			 * Select, if that's free; the others have none) */
			int to = -1;
			if (i == HK_QUIT && b == B_START) {
				to = B_SELECT;
				for (int j = 0; j < HK_COUNT; ++j) {
					if (v->btn[j] == B_SELECT) to = -1;
				}
			}
			v->btn[i] = to;
			if (to >= 0) snprintf(v->note, sizeof(v->note), tr("%s is now Start + Select"), tr(actionTitles[i]));
			else snprintf(v->note, sizeof(v->note), tr("%s has no button now"), tr(actionTitles[i]));
		}
		for (int i = 0; i < HOLD_COUNT; ++i) {
			if (v->hold[i] != b) continue;
			v->hold[i] = -1;
			snprintf(v->note, sizeof(v->note), tr("%s has no button now"), tr(holdTitles[i]));
		}
		return true;
	}
	if (b == B_HOME) {
		snprintf(v->note, sizeof(v->note), tr("%s opens the menu: press another button"), HOME_TITLE);
		return false;
	}
	if (b == v->mod) {
		snprintf(v->note, sizeof(v->note), tr("That's the hotkey button: press another"));
		return false;
	}
	/* (actions and held buttons are kept apart: a button can be one action's
	 * and one held button's, the hotkey button choosing between them) */
	if (e >= E_HOLD) {
		int h = e - E_HOLD;
		for (int i = 0; i < HOLD_COUNT; ++i) {
			if (i != h && v->hold[i] == b) {
				v->hold[i] = -1;
				snprintf(v->note, sizeof(v->note), tr("%s was %s's: that has no button now"), btnTitles[b], tr(holdTitles[i]));
			}
		}
		v->hold[h] = b;
		return true;
	}
	int a = e - E_ACT;
	for (int i = 0; i < HK_COUNT; ++i) {
		if (i != a && v->btn[i] == b) {
			v->btn[i] = -1;
			snprintf(v->note, sizeof(v->note), tr("%s was %s's: that has no button now"), btnTitles[b], tr(actionTitles[i]));
		}
	}
	v->btn[a] = b;
	return true;
}

static void save(Config* cfg, const View_* v) {
	snprintf(cfg->hotkey, sizeof(cfg->hotkey), "%s", hotkeyBtnNames[v->mod]);
	for (int i = 0; i < HK_COUNT; ++i)
		snprintf(cfg->hotkeyBtn[i], sizeof(cfg->hotkeyBtn[i]), "%s", v->btn[i] >= 0 ? hotkeyBtnNames[v->btn[i]] : "none");
	for (int i = 0; i < HOLD_COUNT; ++i)
		snprintf(cfg->holdBtn[i], sizeof(cfg->holdBtn[i]), "%s", v->hold[i] >= 0 ? hotkeyBtnNames[v->hold[i]] : "none");
	char path[1100];
	snprintf(path, sizeof(path), "%s/hotkeys.cfg", cfg->stateDir);
	FILE* f = fopen(path, "w");
	if (!f) {
		fprintf(stderr, "hotkeys: can't write %s\n", path);
		return;
	}
	fprintf(f, "# written by Settings > Hotkeys; overrides snes-dual.cfg (delete this file to use snes-dual.cfg's again)\n");
	fprintf(f, "hotkey = %s\n", cfg->hotkey);
	for (int i = 0; i < HK_COUNT; ++i) fprintf(f, "hotkey_%s = %s\n", hotkeyNames[i], cfg->hotkeyBtn[i]);
	for (int i = 0; i < HOLD_COUNT; ++i) fprintf(f, "%s = %s\n", holdNames[i], cfg->holdBtn[i]);
	fclose(f);
	fprintf(stderr, "hotkeys: %s +", cfg->hotkey);
	for (int i = 0; i < HK_COUNT; ++i) fprintf(stderr, " %s %s,", hotkeyNames[i], cfg->hotkeyBtn[i]);
	for (int i = 0; i < HOLD_COUNT; ++i) fprintf(stderr, " %s %s%s", holdNames[i], cfg->holdBtn[i], i + 1 < HOLD_COUNT ? "," : "\n");
}

static void resolve_all(const Config* cfg, View_* v) {
	hotkeys_resolve(cfg, &v->mod, v->btn, false);
	hotkeys_resolve_holds(cfg, v->mod, v->hold, false);
}

void hotkeys_run(Config* cfg) {
	View_ v = { 0 };
	resolve_all(cfg, &v);
	View_ start = v;
	v.listen = -1;
	v.secondsLeft = -1;
	v.touch = SDL_GetNumTouchDevices() > 0 || cfg->touchDevice[0];
	bool waitRelease = true; /* the press that opened it, then each one taken */
	Uint32 releasedAt = 0, listenAt = 0;
	int held[2] = { 0, 0 };
	bool finished = false;
	v.list.n = N_POS;
	Uint32 noteAt = 0;
	char noteWas[sizeof(v.note)] = "";

	while (!finished) {
		if (!ui_events()) break;
		ui_tick();
		ui_read_buttons();
		Uint32 now = SDL_GetTicks();
		int tapped = -1;
		bool touchedWhileListening = false;
		int scr = ui_touch_screen();
		Pointer p;
		while (ui_next_pointer(&p)) {
			if (p.screen != scr) continue;
			v.touch = true;
			if (v.listen >= 0) {
				if (p.kind == 1) touchedWhileListening = true;
				continue;
			}
			int side;
			if (look_bar_touch(&p)) continue;
			int i = look_list_touch(&v.list, &p, &side);
			if (i >= 0) tapped = i;
		}
		if (waitRelease) {
			if (!all_released()) releasedAt = 0;
			else if (!releasedAt) releasedAt = now;
			if (releasedAt && now - releasedAt > 150) waitRelease = false, listenAt = now;
		}

		if (v.listen >= 0) {
			bool stop = false;
			int e = listOrder[v.listen];
			if (touchedWhileListening) {
				/* a tap: an action or held button has no button; the hotkey button stays */
				if (e >= E_HOLD) v.hold[e - E_HOLD] = -1;
				else if (e != E_MOD) v.btn[e - E_ACT] = -1;
				v.note[0] = 0;
				stop = true;
			} else if (!waitRelease) {
				for (int b = 0; b < B_COUNT; ++b) {
					if (!btn_pressed(b)) continue;
					v.note[0] = 0;
					stop = assign(&v, v.listen, b);
					if (!stop) waitRelease = true, releasedAt = 0; /* (and ask again) */
					break;
				}
				if (!stop && !v.touch) {
					v.secondsLeft = 10 - (int) ((now - listenAt) / 1000);
					if (v.secondsLeft <= 0) stop = true;
				}
			}
			if (stop) {
				v.listen = -1, v.secondsLeft = -1;
				waitRelease = true, releasedAt = 0;
			}
		} else {
			int act = -1;
			if (tapped >= 0) act = tapped;
			if (!waitRelease) {
				for (int k = 0; k < 2; ++k) {
					held[k] = btnNow[k ? B_DOWN : B_UP] ? held[k] + 1 : 0;
					if (held[k] == 1 || (held[k] > 20 && held[k] % 4 == 0)) {
						look_move(scr, &v.list, k ? 1 : -1);
						v.note[0] = 0;
					}
				}
				if (btn_pressed(B_A)) act = v.list.sel;
				if (btn_pressed(B_B) || btn_pressed(B_START)) finished = true;
			}
			if (act == P_RESET) {
				Config d;
				config_defaults(&d);
				resolve_all(&d, &v);
				snprintf(v.note, sizeof(v.note), tr("Back to %s and the buttons it started with"), HOME_TITLE);
			} else if (act >= 0) {
				v.listen = act;
				v.note[0] = 0;
				waitRelease = true, releasedAt = 0;
			}
		}

		/* (a note gives the hints their place back after a while) */
		if (strcmp(noteWas, v.note)) snprintf(noteWas, sizeof(noteWas), "%s", v.note), noteAt = now;
		if (v.note[0] && now - noteAt > 4000) v.note[0] = noteWas[0] = 0;
		ui_clear();
		draw(scr, &v);
		ui_present();
		SDL_Delay(15);
	}
	if (v.mod != start.mod || memcmp(v.btn, start.btn, sizeof(v.btn)) || memcmp(v.hold, start.hold, sizeof(v.hold))) save(cfg, &v);
	/* the press that closed it shouldn't do anything in the game list */
	ui_read_buttons();
	ui_read_buttons();
}

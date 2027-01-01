/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
/* The pause menu (see game.h): its rows, what they do, touches and buttons in it. */
#include "game_int.h"

static const char* const tabNames[TB_COUNT] = { N_("Game"), N_("Display"), N_("Controls"), N_("Speed") };

static MenuRow tabRows[TB_COUNT][MENU_ROWS]; /* all there are */
static int tabN[TB_COUNT];
static MenuRow rows[MENU_ROWS]; /* the tab's rows now */
static LookList list;
static int curTab;
static bool scopeAll; /* changes are for all games */

/* Repeating a held direction in a menu: true on the frame the button goes down,
 * then every 4th frame once it has been held for 20 (*frames counts them) */
static bool key_repeat(int* frames, bool down) {
	*frames = down ? *frames + 1 : 0;
	return *frames == 1 || (*frames > 20 && *frames % 4 == 0);
}

/* Restart, Quit game and Close SNES DS ask first: chosen once, the row asks;
 * chosen again, it's done. B, another row or another tab calls it off. */
static int armedItem = -1;

static void commit_current(const char* key);

static bool confirm_item(int item) {
	return item == M_RESTART || item == M_LIBRARY || item == M_EXIT;
}

/* "Achievements" (RetroAchievements signed in): the list from ra.c */
bool achOpen;
static int achPressY, achPressScroll;
static bool achPressed;

/* ---------------------------------------------------------------- the menu's rows */

Config uniCfg; /* the settings for all games, while a game with its own runs (below) */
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
		const char* lost = gameCfg->autoSave ? N_("Your place is saved") : N_("Unsaved progress is lost");
		switch (r->item) {
		case M_SCOPE:
			o.label = N_("Applies to"), o.value = scopeAll ? "All games" : "This game", o.arrows = true;
			break;
		case M_SETTING: {
			const Setting* st = config_setting(r->key);
			config_setting_text(scopeAll ? &uniCfg : gameCfg, st, val, sizeof(val));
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
		int pct = platform_battery();
		if (pct >= 0) {
			snprintf(buf, sizeof(buf), "%d%%", pct);
			look_text_raw(o, TF_BODY, x, y + 28, 22, buf, soft, -1, 0);
			x += look_text_w(o, TF_BODY, 22, "100%") + 16;
		}
		look_text_raw(o, TF_SEMI, w - 26, y + 28, 24, prof ? prof->title : profile_title_or(gp.base), p->barText, 1, w - 26 - x);
		y = library_rom_path_band(gameCfg, o, romPath, y);
	}
	/* what the selected row does, where there's no picture to see it in */
	const char* note = achOpen || curTab == TB_GAME || (display && r->item != M_SCOPE) ? NULL : row_note(r);
	/* (an overlay with nowhere to be: said, or the row would seem to do nothing) */
	if (display && !strncmp(key, "overlay", 7) && strcmp(gameCfg->overlay, "off") && !overlay_room(o, SNES_W, second ? SNES_H : gameTexH, second ? gameCfg->mapScale : gameCfg->scale)
	    && !overlay_own_file(o, second ? gameCfg->mapScale : gameCfg->scale))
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

void draw_menu(void) {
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

/* ---------------------------------------------------------------- choices kept */
void save_prefs(void) {
	prefs_save(gameCfg);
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

void swap_screens(void) {
	if (nScreens < 2) {
		singleShowsMap = !singleShowsMap;
		return;
	}
	gameCfg->swap = !gameCfg->swap;
	commit_current("swap"); /* (the layer in force: this game's own, or all games') */
	texAll = true;
	pacing_update();
}

/* Display > Shader, or the shader hotkey */
void set_shader(int sh) {
	gameCfg->shader = sh;
	if (sh != SH_SHARP) gameCfg->shaderLast = sh;
	commit_current("shader");
	save_prefs();
	redrawSecond = true;
}

void close_ach(void) {
	if (achOpen) ra_list_close();
	achOpen = false;
}

/* with both screens on one display the pause menu takes the whole of it; the
 * two come back when it closes (ui.c ui_face says how for each) */
void menu_layout_sync(void) {
	int was = nScreens;
	ui_face(menuOpen ? UI_FACE_MENU : UI_FACE_GAME);
	if (nScreens != was) texAll = true;
}

void open_menu(void) {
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

void game_keys_reload(void) {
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
	snprintf(out, n, "%s/prefs.cfg", gameCfg->stateDir);
}

static void commit_current(const char* key) {
	const Setting* st = config_setting(key);
	if (!st) return;
	record_setting(st);
	if (game_has(st)) {
		write_setting(gp.settings, gameHeader, gameCfg, st);
	} else {
		char path[1100];
		prefs_file(path, sizeof(path));
		config_setting_copy(&uniCfg, gameCfg, st);
		write_setting(path, prefsHeader, &uniCfg, st);
	}
}

/* put a changed setting to use in the game now */
static void setting_applied(const Setting* st) {
	const char* k = st->key;
	redrawSecond = true;
	record_setting(st);
	if (!strcmp(k, "shader")) {
		if (gameCfg->shader != SH_SHARP) gameCfg->shaderLast = gameCfg->shader;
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
		ui_brightness(gameCfg->brightTop, gameCfg->brightBottom);
	} else if (!strcmp(k, "match_display")) {
		pacedFallback = false;
		pacing_update();
	} else if (!strcmp(k, "rewind") || !strcmp(k, "rewind_seconds")) {
		rewind_setup();
	} else if (!strcmp(k, "overlay")) {
		overlay_forget(); /* (files put there meanwhile are found) */
	} else if (!strcmp(k, "look")) {
		look_set(gameCfg->look);
	} else if (!strcmp(k, "map")) {
		screen2_set_map(s2, gameCfg->map, emu.rom, emu.romSize);
	} else if (!strcmp(k, "map_interval")) {
		screen2_set_refresh(s2, gameCfg->mapInterval);
	} else if (!strcmp(k, "backdrop")) {
		screen2_set_back(s2, gameCfg->backdrop);
	} else if (!strcmp(k, "logo_background")) {
		screen2_set_backdrop(s2, gameCfg->logoBlack ? 0 : 0x101418);
	} else if (!strcmp(k, "audio_latency")) {
		sound_latency(gameCfg->audioLatency);
	} else if (!strcmp(k, "performance")) {
		clocks_set(gameCfg->perfMax);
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
	int n = config_setting_lines(gameCfg, st, lines);
	for (int i = 0; i < n; ++i) keys[i] = lines[i][0];
	config_kv_remove(gp.settings, n, keys);
	game_keys_reload();
}

static bool same_value(const Setting* st) {
	char a[2][2][SETTING_TEXT], b[2][2][SETTING_TEXT];
	int n = config_setting_lines(gameCfg, st, a);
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
		config_setting_copy(gameCfg, &uniCfg, st);
	} else {
		if (!config_setting_step(gameCfg, st, dir)) return;
		if (!same_value(st)) {
			write_setting(gp.settings, gameHeader, gameCfg, st);
			game_keys_reload();
		} else if (game_has(st)) {
			own_value_drop(st);
		}
	}
	setting_applied(st);
	char val[80];
	config_setting_text(gameCfg, st, val, sizeof(val));
	fprintf(stderr, "setting: %s = %s (%s)\n", key, val, scopeAll ? "all games" : "this game");
}

/* X: this game goes back to the value for all games */
static void row_reset(const char* key) {
	const Setting* st = config_setting(key);
	if (!st || scopeAll || !game_has(st)) return;
	own_value_drop(st);
	config_setting_copy(gameCfg, &uniCfg, st);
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

/* does this device have what the setting is about? */
static bool setting_fits(const char* k) {
	if (!strcmp(k, "swap") || !strcmp(k, "screen_placement") || !strcmp(k, "brightness_bottom") || !strcmp(k, "overlay_screens")) return nScreens >= 2;
	if (!strcmp(k, "single_layout") || !strcmp(k, "single_size")) return ui_one_display();
	if (!strcmp(k, "screen_match")) return ui_screens_differ();
	if (!strcmp(k, "performance")) return clocks_available();
	return true;
}

void menu_rows(bool fromLibrary) {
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

/* A touch in the pause menu. true: the session ends (*exitTo set). */
bool menu_touch(const Pointer* p, enum GameExit* exitTo) {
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
bool menu_buttons(bool justOpened, enum GameExit* exitTo) {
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

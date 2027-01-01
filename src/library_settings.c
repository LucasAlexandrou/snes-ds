/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
/* The Settings pages (see library.h). */
#include "library_int.h"

static const struct {
	const char* name;
	const char* note;
} setPages[SP_COUNT] = {
	{ N_("Games"), N_("Which games are listed and how, and what happens when one starts and ends.") },
	{ N_("Display"), N_("The menus' look, the size of the pictures, shaders, the two screens and the map.") },
	{ N_("Controls"), N_("What each button does, the hotkeys and the left stick.") },
	{ N_("Speed and sound"), N_("Fast forward, rewind, and what keeps the picture and the sound smooth.") },
	{ N_("System"), N_("The language, BananaOS's game list, and starting over.") },
	{ N_("About SNES DS"), N_("The version, and whose work it is made from.") },
};
static const struct {
	const char *id, *label, *note;
} ownRows[] = {
	{ "@rompath", N_("Show ROM path"), N_("The game's folder and file name at the bottom of the top screen, on the game list and in the pause menu, in four sizes.") },
	{ "@map", N_("Map buttons"), N_("Sets which of this device's buttons does what.") },
	{ "@hotkeys", N_("Hotkeys"), N_("Sets the shortcuts: the hotkey button held with another.") },
	{ "@banana", N_("Start from BananaOS's list"), N_("Games with a second screen start in SNES DS when picked in BananaOS's own Super Nintendo list. "
	                                                   "All others keep starting in its usual emulator. Restart BananaOS after switching this.") },
	{ "@report", N_("Bug report"), N_("Makes one file with the last logs, the settings, the version and the device, on the SD card in snes-dual/reports. Nothing is sent. To add pictures of a game, make it from that game's pause menu.") },
	{ "@reset", N_("Reset settings"), N_("Puts every setting back to how it started. The games' own settings, saves and states stay.") },
	{ "@delete", N_("Delete games' own settings"), N_("What was changed for one game only is forgotten, for every game. Saves and states stay.") },
	{ "@version", N_("Version"), N_("A SNES emulator for handhelds with two screens. Free software under the GNU GPL, version 3: the source code is free to use, study, share and change.") },
	{ "@gbads", N_("Made from"), N_("SNES DS is made from GBA DS by kyannon and contributors: its settings, achievements, BananaOS support and much more. Licence: GPL-3.0.") },
	{ "@snesds", N_("Second screens"), N_("The way a game's map and HUD get to the second screen, and most games' support, come from SNES-DS by lunasvalle02-design, a project of its own. Licence: GPL-3.0 or later.") },
	{ "@core", N_("SNES core"), N_("The SNES itself is emulated by LakeSnes, by angelo_wf and contributors. Licence: MIT.") },
	{ "@ra", N_("Achievements"), N_("By rcheevos, from the RetroAchievements team. Licence: MIT.") },
	{ "@shader", N_("Scaling"), N_("Sharp-Shimmerless by Woohyun Kang. Licence: CC0.") },
	{ "@font", N_("Lettering"), N_("Barlow by Jeremy Tribby, Jost by indestructible type and Noto by Google. Licence: SIL Open Font License.") },
};
#define OWN_ROWS ((int) (sizeof(ownRows) / sizeof(*ownRows)))

static int own_row(const char* id) {
	for (int i = 0; i < OWN_ROWS; ++i)
		if (!strcmp(ownRows[i].id, id)) return i;
	return 0;
}

#define SET_ROWS 24
static int setPage = SP_HOME;
LookList setList, setHomeList;
static const char* setIds[SET_ROWS];
static int setArmed = -1;  /* the row that asked "are you sure?" */
bool setRescan;     /* the games shown changed: list them again */

static void page_add(const char* id) {
	const char* k = id;
	if (!strcmp(k, "performance") && !clocks_available()) return;
	if ((!strcmp(k, "single_layout") || !strcmp(k, "single_size")) && !ui_one_display()) return;
	if (!strcmp(k, "screen_match") && !ui_screens_differ()) return;
	if (setPage == SP_SPEED && (!strcmp(k, "save_on_quit") || !strcmp(k, "auto_load"))) return; /* (under Games) */
	if (setList.n < SET_ROWS) setIds[setList.n++] = id;
}

void page_open(int page) {
	static const char* const gamesPage[] = { "show_all", "library_view", "name_tags", "save_on_quit", "auto_load", "quick_bar_hint", "@rompath", NULL };
	static const char* const aboutPage[] = { "@version", "@gbads", "@snesds", "@core", "@ra", "@shader", "@font", NULL };
	setPage = page;
	setArmed = -1;
	look_message("");
	memset(&setList, 0, sizeof(setList));
	if (page == SP_HOME) {
		setHomeList.n = SP_COUNT;
		return;
	}
	if (page == SP_CONTROLS) page_add("@map"), page_add("@hotkeys");
	if (page == SP_SYSTEM) {
		page_add("language");
		if (platform_list_present()) page_add("@banana");
#ifdef SNESDUAL_RECORDER
		page_add("record_play");
#endif
		page_add("@report"), page_add("@reset"), page_add("@delete");
		return;
	}
	const char* const* keys = page == SP_GAMES ? gamesPage : page == SP_ABOUT ? aboutPage
	                          : config_page(page == SP_DISPLAY ? CP_DISPLAY : page == SP_CONTROLS ? CP_CONTROLS : CP_SPEED);
	for (; *keys; ++keys) page_add(*keys);
	if (page == SP_DISPLAY) page_add("one_screen");
}

static bool row_acts(const char* id) { return !strcmp(id, "@map") || !strcmp(id, "@hotkeys") || !strcmp(id, "@report") || !strcmp(id, "@reset") || !strcmp(id, "@delete"); }

void draw_settings(const Config* cfg, int scr) {
	look_body(scr);
	const char* msg = look_message_now();
	if (setPage == SP_HOME) {
		look_header(scr, "Settings", NULL);
		for (int i = 0; i < SP_COUNT; ++i) look_row(scr, &setHomeList, i, &(LookRow) { .label = setPages[i].name, .action = N_("Open") });
		look_scrollbar(scr, &setHomeList);
		static const LookHint h[] = { { LG_PAD, N_("Move") }, { LG_A, N_("Open") }, { LG_B, "Back" } };
		look_bar(scr, h, 3, msg);
		return;
	}
	look_header(scr, setPages[setPage].name, NULL);
	if (setList.sel != setArmed) setArmed = -1; /* (moved off the row: no longer asked) */
	for (int i = 0; i < setList.n; ++i) {
		const char* id = setIds[i];
		char val[80] = "";
		LookRow r = { .value = val };
		bool armed = setArmed == i;
		if (id[0] != '@') {
			const Setting* st = config_setting(id);
			config_setting_text(cfg, st, val, sizeof(val));
			r.label = st->label, r.arrows = true;
		} else {
			r.label = ownRows[own_row(id)].label;
			if (!strcmp(id, "@rompath")) {
				r.arrows = true;
				if (cfg->romPath) snprintf(val, sizeof(val), tr("Size %d"), cfg->romPath);
				else r.value = "Off";
			} else if (!strcmp(id, "@banana")) {
				r.value = platform_list_on() ? "On" : "Off", r.arrows = true;
			} else if (!strcmp(id, "@reset") || !strcmp(id, "@delete")) {
				r.action = armed ? N_("Yes") : !strcmp(id, "@reset") ? "Reset" : N_("Delete");
				if (armed) r.value = N_("Are you sure?");
			} else if (row_acts(id)) {
				r.action = !strcmp(id, "@report") ? N_("Make") : N_("Open");
			} else {
				r.value = !strcmp(id, "@version") ? SNESDUAL_VERSION : !strcmp(id, "@gbads") ? "GBA DS" : !strcmp(id, "@snesds") ? "SNES-DS" : !strcmp(id, "@core") ? "LakeSnes"
				          : !strcmp(id, "@ra") ? "rcheevos" : !strcmp(id, "@shader") ? "Sharp-Shimmerless" : "Barlow";
			}
		}
		look_row(scr, &setList, i, &r);
	}
	look_scrollbar(scr, &setList);
	if (setPage == SP_ABOUT) {
		static const LookHint h[] = { { LG_PAD, N_("Move") }, { LG_B, "Back" } };
		look_bar(scr, h, 2, msg);
	} else if (row_acts(setIds[setList.sel])) {
		LookHint h[] = { { LG_PAD, N_("Move") }, { LG_A, N_("Choose") }, { LG_B, setArmed >= 0 ? "Cancel" : "Back" } };
		look_bar(scr, h, 3, msg);
	} else {
		static const LookHint h[] = { { LG_PAD, N_("Move and change") }, { LG_B, "Back" } };
		look_bar(scr, h, 2, msg);
	}
}

/* the top screen meanwhile: the row in full, and what it does */
void draw_settings_top(const Config* cfg, int scr) {
	const LookPal* p = look_pal();
	float w = look_w(scr), h = look_h(scr);
	const char *title, *note;
	if (setPage == SP_HOME) {
		title = setPages[setHomeList.sel].name, note = setPages[setHomeList.sel].note;
	} else if (setIds[setList.sel][0] == '@') {
		title = ownRows[own_row(setIds[setList.sel])].label, note = ownRows[own_row(setIds[setList.sel])].note;
	} else {
		const Setting* st = config_setting(setIds[setList.sel]);
		title = st->label, note = st->note;
		if (!strcmp(st->key, "lcd_strength")) note = N_("How dark the grid, scanlines, LCD and CRT patterns are. The other shaders have no pattern.");
	}
	if (setPage == SP_DISPLAY && !strncmp(setIds[setList.sel], "overlay", 7)) {
		/* as a game would have it, the words where its picture goes */
		SDL_Rect a = ui_image_rect(scr, SNES_W, SNES_H, cfg->scale);
		if (strcmp(cfg->overlay, "off") && !overlay_room(scr, SNES_W, SNES_H, cfg->scale) && !overlay_own_file(scr, cfg->scale))
			note = N_("The picture fills this screen, so there is no room for an overlay. Choose Square pixels or Whole number as the Picture size.");
		ui_fill(scr, (SDL_Rect) { 0, 0, screens[scr].rect.w, screens[scr].rect.h }, (SDL_Color) { 0, 0, 0, 255 });
		ui_fill(scr, a, p->bar);
		overlay_draw(scr, SNES_W, SNES_H, cfg->scale);
		float u = look_u(scr), x = a.x / u + 26, tw = a.w / u - 52;
		look_text(scr, TF_BOLD, x, 116, 34, title, p->barText, -1, tw);
		look_wrap(scr, TF_BODY, x, 150, tw, 26, note, p->barText, true);
		return;
	}
	look_body(scr);
	look_header(scr, "SNES DS", "Settings");
	if (!look_colors()) ui_fill(scr, look_rect(scr, 0, h - 26, w, 27), p->sel);
	look_text(scr, TF_BOLD, 26, 116, 34, title, p->text, -1, w - 52);
	if (note) look_wrap(scr, TF_BODY, 26, 150, w - 52, 26, note, p->text, true);
}

/* a setting changed in the menu: kept in prefs.cfg (for all games) and put to use */
static void setting_changed(Config* cfg, const Setting* st) {
	char lines[2][2][SETTING_TEXT];
	const char* kv[2][2];
	int n = config_setting_lines(cfg, st, lines);
	for (int i = 0; i < n; ++i) kv[i][0] = lines[i][0], kv[i][1] = lines[i][1];
	fprintf(stderr, "setting: %s = %s (all games)\n", lines[0][0], lines[0][1]);
	if (!strcmp(st->key, "library_view")) { /* (library.cfg's) */
		set_view(cfg);
		save_library_cfg(cfg);
		return;
	}
	char path[1100];
	mkdirs(cfg->stateDir);
	snprintf(path, sizeof(path), "%s/prefs.cfg", cfg->stateDir);
	config_kv_update(path, "# written by snes-dual's menus; overrides snes-dual.cfg", n, kv);
	if (!strcmp(st->key, "performance")) clocks_set(cfg->perfMax);
	if (!strcmp(st->key, "language")) i18n_set(cfg->language), ui_language_changed();
	if (!strcmp(st->key, "look")) look_set(cfg->look);
	if (!strcmp(st->key, "overlay")) overlay_forget();
	if (!strncmp(st->key, "brightness_", 11)) ui_brightness(cfg->brightTop, cfg->brightBottom);
	if (!strcmp(st->key, "show_all") || !strcmp(st->key, "name_tags")) setRescan = true;
	if (!strcmp(st->key, "screen_match") || !strcmp(st->key, "screen_placement")) ui_layout_pictures();
	if (!strcmp(st->key, "single_layout") || !strcmp(st->key, "single_size")) ui_layout();
}

static int reset_settings(Config* cfg) {
	Config def;
	config_defaults(&def);
	const char* keys[200];
	char names[200][40];
	int n = 0;
	for (int i = 0; i < config_setting_count() && n < 200; ++i) {
		const Setting* st = config_setting_at(i);
		config_setting_copy(cfg, &def, st);
		snprintf(names[n], sizeof(names[n]), "%s", st->key);
		keys[n] = names[n];
		++n;
	}
	char path[1100];
	snprintf(path, sizeof(path), "%s/prefs.cfg", cfg->stateDir);
	config_kv_remove(path, n, keys);
	look_set(cfg->look);
	set_view(cfg);
	save_library_cfg(cfg);
	i18n_set(cfg->language);
	ui_language_changed();
	ui_brightness(cfg->brightTop, cfg->brightBottom);
	clocks_set(cfg->perfMax);
	ui_layout_pictures();
	setRescan = true;
	return n;
}

static int delete_game_settings(const Config* cfg) {
	static const char* const keep[] = { "prefs.cfg", "library.cfg", "hotkeys.cfg" };
	DIR* d = opendir(cfg->stateDir);
	if (!d) return 0;
	int n = 0;
	struct dirent* e;
	while ((e = readdir(d))) {
		size_t len = strlen(e->d_name);
		if (len < 5 || strcmp(e->d_name + len - 4, ".cfg")) continue;
		bool kept = false;
		for (size_t i = 0; i < sizeof(keep) / sizeof(*keep); ++i) kept |= !strcmp(e->d_name, keep[i]);
		if (kept) continue;
		char path[1400];
		snprintf(path, sizeof(path), "%s/%s", cfg->stateDir, e->d_name);
		if (remove(path) == 0) ++n;
	}
	closedir(d);
	return n;
}

/* row i of the page chosen (dir 0: A or a tap) or stepped left or right */
static void settings_press(Config* cfg, int i, int dir) {
	if (setPage == SP_HOME) {
		if (!dir) page_open(i);
		return;
	}
	const char* id = setIds[i];
	if (id[0] != '@') {
		const Setting* st = config_setting(id);
		if (config_setting_step(cfg, st, dir ? dir : 1)) setting_changed(cfg, st);
		return;
	}
	look_message("");
	if (!strcmp(id, "@rompath")) {
		cfg->romPath = (SDL_clamp(cfg->romPath, 0, 4) + (dir < 0 ? 4 : 1)) % 5;
		save_library_cfg(cfg);
		fprintf(stderr, "library: ROM path %d\n", cfg->romPath);
	} else if (!strcmp(id, "@banana")) {
		char msg[240] = "";
		platform_list_set(!platform_list_on(), msg, sizeof(msg));
		if (msg[0]) look_message(msg);
	} else if (dir) {
		return; /* (the others are chosen with A) */
	} else if (!strcmp(id, "@map")) {
		mapper_run(cfg);
	} else if (!strcmp(id, "@hotkeys")) {
		hotkeys_run(cfg);
	} else if (!strcmp(id, "@report")) {
		char out[200], msg[300];
		if (report_make(cfg, NULL, NULL, NULL, 0, out, sizeof(out))) snprintf(msg, sizeof(msg), tr("Report made: %s"), out);
		else snprintf(msg, sizeof(msg), "%s", tr("The report couldn't be written."));
		look_message(msg);
	} else if (!strcmp(id, "@reset") || !strcmp(id, "@delete")) {
		if (setArmed != i) {
			setArmed = i;
			return;
		}
		setArmed = -1;
		if (!strcmp(id, "@reset")) {
			int n = reset_settings(cfg);
			look_message(tr("Settings are back to their defaults."));
			fprintf(stderr, "settings: reset to defaults (%d settings)\n", n);
		} else {
			int n = delete_game_settings(cfg);
			char msg[200];
			snprintf(msg, sizeof(msg), n == 0 ? tr("No game has settings of its own."): n == 1 ? tr("Deleted the settings of 1 game."): tr("Deleted the settings of %d games."), n);
			look_message(msg);
			fprintf(stderr, "settings: deleted %d per-game settings files\n", n);
		}
	}
}

/* HOME held as the list opened (the close-game hotkey, HOME + B): letting go of it isn't a press
 * here, or it would quit SNES DS (or back out of a screen) the moment a game closed. */
bool homeCarried;

bool home_released(void) {
	return btn_released(B_HOME) && !homeCarried;
}

/* a held direction repeats: true on the frame it goes down, then every 4th once held for 20 */
bool key_repeat(int b) {
	static int frames[B_COUNT];
	frames[b] = btnNow[b] ? frames[b] + 1 : 0;
	return frames[b] == 1 || (frames[b] > 20 && frames[b] % 4 == 0);
}

/* one frame of input for Settings; false when it should close */
bool settings_input(Config* cfg, int scr) {
	LookList* l = setPage == SP_HOME ? &setHomeList : &setList;
	if (key_repeat(B_DOWN)) look_move(scr, l, 1);
	if (key_repeat(B_UP)) look_move(scr, l, -1);
	bool left = key_repeat(B_LEFT), right = key_repeat(B_RIGHT);
	if (left || right) settings_press(cfg, l->sel, left ? -1 : 1);
	else if (btn_pressed(B_A)) settings_press(cfg, l->sel, 0);
	else if (btn_pressed(B_START) || btn_pressed(B_SELECT)) return false;
	else if (btn_pressed(B_B) || home_released()) {
		if (setPage == SP_HOME) return false;
		if (setArmed >= 0) setArmed = -1;
		else page_open(SP_HOME);
	}
	Pointer pt;
	while (ui_next_pointer(&pt)) {
		if (pt.screen != scr || look_bar_touch(&pt)) continue;
		int side, i = look_list_touch(setPage == SP_HOME ? &setHomeList : &setList, &pt, &side);
		if (i < 0) continue;
		/* what a tap changes is selected first */
		if (setPage != SP_HOME && !setList.onSelected && strcmp(setIds[i], "@map") && strcmp(setIds[i], "@hotkeys")) continue;
		settings_press(cfg, i, side);
	}
	return true;
}

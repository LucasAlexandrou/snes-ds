/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
#include "library_int.h"
#include "oldfolder.h"

/* -------------------------------------------------------------- the top screen */

static SDL_Texture* thumbTex[2]; /* the picture kept when it was last played, per view */
static int thumbW = SNES_W, thumbH = SNES_H;
static int thumbFor = -2;
static SDL_Texture* logoTex[2];
static int logoW, logoH;
static bool factState, factSave; /* the game has a resume point; a battery save */

static void free_thumbs(void) {
	ui_free_image(logoTex);
	ui_free_image(thumbTex);
}

static void load_thumbs(Config* cfg, int idx) {
	if (idx == thumbFor) return;
	thumbFor = idx;
	free_thumbs();
	if (idx < 0 || idx >= nGames) return;
	GamePaths gp;
	game_paths(cfg, libGames[idx].path, &gp);
	factState = file_exists(gp.autoState), factSave = file_exists(gp.sav);
	SDL_Surface* s = SDL_LoadBMP(gp.thumb);
	if (s) {
		thumbW = s->w, thumbH = s->h;
		for (int v = 0; v < nViews; ++v) {
			thumbTex[v] = SDL_CreateTextureFromSurface(views[v].ren, s);
			if (thumbTex[v]) SDL_SetTextureScaleMode(thumbTex[v], SDL_ScaleModeLinear);
		}
		SDL_FreeSurface(s);
	} else {
		ui_load_logo(cfg, libGames[idx].path, libGames[idx].code, logoTex, &logoW, &logoH);
	}
}

/* Settings > Games > Show ROM path: a game's full path and file name on a dark
 * band at the bottom of the top screen (the game list's, the pause menu's), up
 * to three lines, broken after a '/' where one is close enough. */
#define PATH_LINES 3

static float path_size(const Config* cfg) {
	static const float size[5] = { 0, 15, 18, 22, 26 };
	return size[SDL_clamp(cfg->romPath, 0, 4)];
}

/* the lines of path at this size on this screen (worked out when one of them changes) */
static int path_lines(int scr, const char* path, float size, char out[PATH_LINES][400]) {
	static char kept[1024], lines[PATH_LINES][400];
	static float keptSize, keptW;
	static int n;
	float w = look_w(scr) - 52;
	if (strcmp(kept, path) || keptSize != size || keptW != w) {
		snprintf(kept, sizeof(kept), "%s", path);
		keptSize = size, keptW = w, n = 0;
		const char* s = path;
		while (*s && n < PATH_LINES) {
			char buf[400];
			size_t len = SDL_min(strlen(s), sizeof(buf) - 8), k = 0, slash = 0;
			bool all = false;
			for (size_t e = 1; e <= len; ++e) {
				if (e < len && ((unsigned char) s[e] & 0xC0) == 0x80) continue; /* (inside a character) */
				snprintf(buf, sizeof(buf), "%.*s", (int) e, s);
				if (k && look_text_w(scr, TF_BODY, size, buf) > w) break;
				k = e;
				if (s[e - 1] == '/' || s[e - 1] == ' ') slash = e;
				all = !s[e];
			}
			if (!all && slash > k / 2 && n < PATH_LINES - 1) k = slash;
			snprintf(lines[n], sizeof(lines[n]), "%.*s", (int) k, s);
			s += k, ++n;
		}
		if (*s && n) /* (more than fits: the last line's end goes) */
			for (size_t l = strlen(lines[n - 1]);;) {
				while (l > 0 && ((unsigned char) lines[n - 1][l] & 0xC0) == 0x80) --l;
				snprintf(lines[n - 1] + l, sizeof(lines[0]) - l, "...");
				if (!l || look_text_w(scr, TF_BODY, size, lines[n - 1]) <= w) break;
				--l;
			}
	}
	memcpy(out, lines, sizeof(lines));
	return n;
}

float library_rom_path_band(const Config* cfg, int scr, const char* path, float y) {
	float size = path_size(cfg);
	if (size <= 0 || !path || !path[0]) return y;
	char line[PATH_LINES][400];
	int n = path_lines(scr, path, size, line);
	float lead = size * 1.25f, top = y - n * lead - 14;
	ui_fill(scr, look_rect(scr, 0, top, look_w(scr), y - top), look_pal()->bar);
	for (int i = 0; i < n; ++i) look_text_raw(scr, TF_BODY, 26, top + 7 + lead * (i + 0.5f), size, line[i], look_pal()->barText, -1, 0);
	return top;
}

/* what the selected game's second screen has, in a few words */
static const char* brief_of(const Profile* p) {
	return !p ? N_("Not for this game") : p->brief ? p->brief : N_("Yes");
}

static const char* about_of(const Profile* p) {
	return p ? p->about[!strcmp(i18n_code(), "es") ? LANG_ES : LANG_EN] : N_("This game plays on one screen, as on a SNES.");
}

static const char* save_of(const Config* cfg) {
	return factState && cfg->autoLoad ? N_("Continues your game") : factSave ? N_("The game's own save") : N_("None yet");
}

static void draw_preview(Config* cfg, int scr, int sel) {
	const LookPal* p = look_pal();
	float w = look_w(scr), h = look_h(scr);
	const GameEntry* g = sel >= 0 && sel < nGames ? &libGames[sel] : NULL;
	const Profile* prof = g ? game_profile(g->code) : NULL;
	const char* title = !g ? "SNES DS" : prof ? prof->title : g->name;
	if (g) load_thumbs(cfg, sel);
	if (ui_list_strip()) { /* (one display: a strip over the list) */
		look_body(scr);
		look_text_raw(scr, TF_BOLD, 60, h * 0.32f, 150, title, p->text, -1, w - 120);
		if (g) look_text(scr, TF_BODY, 60, h * 0.72f, 100, about_of(prof), p->dim, -1, w - 120);
		return;
	}
	float base = h - (look_colors() ? 24 : 26); /* where the picture's part ends */
	if (look_colors()) {
		ui_fill(scr, (SDL_Rect) { 0, 0, screens[scr].rect.w, screens[scr].rect.h }, p->header);
		ui_fill_round(scr, look_rect(scr, 12, 12, w - 24, h - 24), p->body, look_px(scr, 14));
		look_text_raw(scr, TF_BOLD, 36, 54, 34, title, p->text, -1, w - 72);
	} else {
		look_body(scr);
		ui_fill(scr, look_rect(scr, 0, base, w, 27), p->sel);
		look_header(scr, NULL, NULL);
		look_text_raw(scr, TF_BOLD, 26, LOOK_HEAD / 2, 24, title, p->headerText, -1, w - 52);
	}
	if (!g) {
		look_text(scr, TF_BOLD, w / 2, h / 2 - 18, 30, "No games found", p->text, 0, w - 80);
		look_text_raw(scr, TF_BODY, w / 2, h / 2 + 24, 22, cfg->romDir, p->dim, 0, w - 80);
		return;
	}
	float bottom = library_rom_path_band(cfg, scr, g->path, look_colors() ? h : base);
	bool pic = thumbTex[0] || thumbTex[1], logo = logoTex[0] || logoTex[1];
	const char* facts[3][2] = {
		{ N_("Second screen"), brief_of(prof) }, { N_("Save"), save_of(cfg) }, { N_("Achievements"), ra_enabled() ? N_("On") : N_("Off") }
	};
	if (pic || logo) {
		float x = look_colors() ? 30 : 20, fx = w - 160, fw = SDL_min(436, fx - x - 24), k = SDL_min(fw / 436, (SDL_min(bottom, h - 26) - 92 - 10) / 330);
		fw = 436 * k;
		float fh = 330 * k, y = 92;
		ui_fill_round(scr, look_rect(scr, x, y, fw, fh), p->bar, look_colors() ? look_px(scr, 8) : 0);
		SDL_Rect a = look_rect(scr, x + 6, y + 6, fw - 12, fh - 12);
		if (pic) {
			ui_image(scr, thumbTex, thumbW, thumbH, "stretch", &a);
		} else {
			int lw = a.w * 8 / 10, lh = logoH * lw / SDL_max(1, logoW);
			if (lh > a.h * 8 / 10) lh = a.h * 8 / 10, lw = logoW * lh / SDL_max(1, logoH);
			SDL_Rect b = { a.x + (a.w - lw) / 2, a.y + (a.h - lh) / 2, lw, lh };
			ui_image(scr, logoTex, logoW, logoH, "stretch", &b);
		}
		float room = w - fx - (look_colors() ? 24 : 14), fy = 96, step = SDL_min(116, (bottom - 96) / 3);
		for (int i = 0; i < 3; ++i, fy += step) {
			look_text(scr, TF_SEMI, fx, fy + 11, 19, facts[i][0], p->dim, -1, room);
			/* (as large as its three lines and longest word allow) */
			float size = 23;
			while (size > 15 && look_wrap(scr, TF_BOLD, 0, 0, room, size, facts[i][1], p->text, false) > SDL_min(94, step - 24)) size -= 1;
			look_wrap(scr, TF_BOLD, fx, fy + 21, room, size, facts[i][1], p->text, true);
		}
		return;
	}
	/* never played: what there is to know, in words */
	float x = look_colors() ? 36 : 26, y = 92;
	y = look_wrap(scr, TF_BODY, x, y, w - x * 2, 24, about_of(prof), p->text, true) + 24;
	for (int i = 0; i < 3 && y < bottom - 40; ++i, y += 46) {
		look_text(scr, TF_SEMI, x, y + 16, 22, facts[i][0], p->dim, -1, 190);
		look_text(scr, TF_BOLD, x + 206, y + 16, 24, facts[i][1], p->text, -1, w - x * 2 - 206);
	}
	if (y < bottom - 40) look_text(scr, TF_BODY, x, y + 16, 22, N_("Not played yet: its picture comes here after the first time."), p->dim, -1, w - x * 2);
}

/* -------------------------------------------------------------- the list
 * Names, or a grid of logos two or three columns wide (Settings > Games >
 * Game list: library_view in <state_dir>/library.cfg). */
static int viewCols = 1; /* 1: the names; 2 or 3: that many columns of logos */
static LookList gameList;
static int gridTop;      /* the grid's first row on screen */

static int grid_rows(void) { return viewCols == 3 ? 4 : 3; }

static bool tile_rect(int scr, int i, SDL_Rect* r) {
	int row = i / viewCols - gridTop, col = i % viewCols, rows = grid_rows();
	if (row < 0 || row >= rows) return false;
	float w = (look_w(scr) - 24 - 10 * (viewCols - 1)) / viewCols, h = (look_h(scr) - LOOK_HEAD - LOOK_BAR - 10 * (rows + 1)) / rows;
	*r = look_rect(scr, 12 + col * (w + 10), LOOK_HEAD + 10 + row * (h + 10), w, h);
	return true;
}

static int grid_most(void) { return SDL_max(0, (nGames + viewCols - 1) / viewCols - grid_rows()); }

static void list_keep(int scr) {
	if (gameList.sel < 0) return;
	look_keep(scr, &gameList);
	int row = gameList.sel / viewCols;
	gridTop = SDL_clamp(gridTop, row - grid_rows() + 1, row);
	gridTop = SDL_clamp(gridTop, 0, grid_most());
}

static void list_reset(int scr, int sel) {
	memset(&gameList, 0, sizeof(gameList));
	gameList.n = nGames, gameList.sel = sel;
	gridTop = 0;
	list_keep(scr);
}

/* The grids' logos, loaded on first sight and reloaded when a new one is extracted: a slot per game,
 * game i in slot i % TILE_SLOTS, so a big library (show_all) keeps no more than that many loaded. A
 * screen shows a dozen tiles at most, so the games on it never share a slot. */
#define TILE_SLOTS 256
static SDL_Texture* tileLogo[TILE_SLOTS][2];
static int tileLogoW[TILE_SLOTS], tileLogoH[TILE_SLOTS];
static bool tileTried[TILE_SLOTS];
static int tileGame[TILE_SLOTS];        /* the game whose logo the slot holds (when tileTried) */

static void free_tiles(void) {
	for (int i = 0; i < TILE_SLOTS; ++i) {
		ui_free_image(tileLogo[i]);
		tileTried[i] = false;
	}
}

/* game i's slot, emptied first if it held another game's logo */
static int tile_slot(int i) {
	int s = i % TILE_SLOTS;
	if (tileTried[s] && tileGame[s] != i) {
		ui_free_image(tileLogo[s]);
		tileTried[s] = false;
	}
	return s;
}

void set_view(const Config* cfg) {
	viewCols = !strcmp(cfg->libraryView, "grid3") ? 3 : !strcmp(cfg->libraryView, "grid") ? 2 : 1;
}

/* library.cfg: the game list's own settings. */
void save_library_cfg(const Config* cfg) {
	char file[1100];
	snprintf(file, sizeof(file), "%s/library.cfg", cfg->stateDir);
	FILE* f = atomic_open(file);
	if (!f) return;
	fprintf(f, "# written by the game list\nlibrary_view = %s\nlibrary_sort = %s\n", cfg->libraryView, sortMode == 1 ? "recent" : "alpha");
	fprintf(f, "show_rom_path = %d\n", SDL_clamp(cfg->romPath, 0, 4));
	atomic_close(f, file, true);
}

/* The list made again in its new order, the selection staying on its game. */
static int resort(const Config* cfg, int sel) {
	char keep[1024] = "";
	if (sel >= 0 && sel < nGames) snprintf(keep, sizeof(keep), "%s", libGames[sel].path);
	sort_games(cfg);
	free_tiles();
	thumbFor = -2;
	for (int i = 0; i < nGames; ++i)
		if (!strcmp(libGames[i].path, keep)) return i;
	return nGames ? 0 : -1;
}

static int set_sort(Config* cfg, int mode, int sel) {
	sortMode = mode;
	snprintf(cfg->librarySort, sizeof(cfg->librarySort), "%s", mode == 1 ? "recent" : "alpha");
	save_library_cfg(cfg);
	return resort(cfg, sel);
}

static int toggle_fav(const Config* cfg, int sel) {
	Mark* m = mark_find(libGames[sel].path, true);
	m->fav = !m->fav;
	marks_save(cfg);
	return resort(cfg, sel);
}

/* Can SNES DS write where it keeps its files (states, screenshots)?
 * Checked once a run; when it can't, the game list's header says so
 * instead of everything failing quietly. */
static char storageMsg[256];

static void storage_check(const Config* cfg) {
	static bool checked;
	if (checked) return;
	checked = true;
	char path[1100];
	mkdirs(cfg->stateDir);
	snprintf(path, sizeof(path), "%s/.write-test", cfg->stateDir);
	FILE* f = fopen(path, "w");
	bool ok = f && fputs("ok\n", f) >= 0;
	if (f && fclose(f) != 0) ok = false;
	remove(path);
	/* the data folder couldn't be reached or moved to (paths.c) */
	if (ok && data_dir_note()[0]) snprintf(storageMsg, sizeof(storageMsg), "%s", data_dir_note());
	if (ok) return;
	fprintf(stderr, "storage: can't write in %s\n", cfg->stateDir);
	snprintf(storageMsg, sizeof(storageMsg), tr("Can't save files here: no states or screenshots"));
}

static void draw_tile(Config* cfg, int scr, int i, SDL_Rect t) {
	const LookPal* p = look_pal();
	bool on = i == gameList.sel;
	look_box(scr, t, on ? p->sel : p->header);
	SDL_Color ink = on ? p->selText : p->headerText;
	int s = tile_slot(i), pad = look_px(scr, 12);
	if (!tileTried[s]) {
		tileTried[s] = true;
		tileGame[s] = i;
		ui_load_logo(cfg, libGames[i].path, libGames[i].code, tileLogo[s], &tileLogoW[s], &tileLogoH[s]);
	}
	SDL_Rect in = { t.x + pad, t.y + pad, t.w - pad * 2, t.h - pad * 2 };
	if (tileLogo[s][0] || tileLogo[s][1]) {
		/* the logo, as large as fits, keeping its shape */
		int w = in.w, h = tileLogoH[s] * in.w / SDL_max(1, tileLogoW[s]);
		if (h > in.h) h = in.h, w = tileLogoW[s] * in.h / SDL_max(1, tileLogoH[s]);
		SDL_Rect a = { in.x + (in.w - w) / 2, in.y + (in.h - h) / 2, w, h };
		ui_image(scr, tileLogo[s], tileLogoW[s], tileLogoH[s], "stretch", &a);
	} else {
		ui_title_block(scr, in, libGames[i].name, look_px(scr, 17), ink);
	}
	if (libGames[i].fav) {
		int d = look_px(scr, 20), m = look_px(scr, 6);
		ui_shape(scr, SHAPE_STAR, (SDL_Rect) { t.x + t.w - d - m, t.y + m, d, d }, ink, 0);
	}
}

static void draw_list(Config* cfg, int scr) {
	const LookPal* p = look_pal();
	look_body(scr);
	/* (a message from the game just left, such as "Couldn't load the game", or the start looked ignored) */
	const char* msg = look_message_now() ? look_message_now() : ui_osd_text();
	static const char* const sorts[2] = { N_("A to Z"), N_("Recently played") };
	look_header(scr, storageMsg[0] ? storageMsg : "SNES DS", nGames ? sorts[sortMode] : NULL);
	if (!nGames) {
		float w = look_w(scr), y = LOOK_HEAD + (look_h(scr) - LOOK_HEAD - LOOK_BAR) / 2;
		look_text(scr, TF_BOLD, w / 2, y - 60, 28, cfg->showAll ? "No SNES games in" : "No supported games in", p->text, 0, w - 52);
		look_text_raw(scr, TF_BODY, w / 2, y - 16, 24, cfg->romDir, p->text, 0, w - 52);
		if (!cfg->showAll) {
			look_text(scr, TF_BODY, w / 2, y + 40, 22, "Only games with a second screen are listed.", p->dim, 0, w - 52);
			look_text(scr, TF_BODY, w / 2, y + 72, 22, N_("Settings > Games > Games shown lists them all."), p->dim, 0, w - 52);
		}
		static const LookHint h[] = { { LG_START, "Settings" }, { LG_B, N_("Exit") } };
		look_bar(scr, h, 2, msg);
		return;
	}
	if (viewCols == 1) {
		for (int i = gameList.top; i < nGames && i < gameList.top + look_vis(scr); ++i)
			look_row(scr, &gameList, i, &(LookRow) { .label = libGames[i].name, .raw = true, .action = "Play", .star = libGames[i].fav });
		look_scrollbar(scr, &gameList);
		static const LookHint h[] = { { LG_X, N_("Favorite") }, { LG_Y, N_("Sort") }, { LG_B, N_("Exit") }, { LG_START, "Settings" } };
		look_bar(scr, h, 4, msg);
	} else {
		SDL_Rect t;
		for (int i = gridTop * viewCols; i < nGames && tile_rect(scr, i, &t); ++i) draw_tile(cfg, scr, i, t);
		if (grid_most()) {
			float h = look_h(scr) - LOOK_HEAD - LOOK_BAR - 8, rows = (nGames + viewCols - 1) / viewCols, bh = SDL_max(28, h * grid_rows() / rows);
			ui_fill(scr, look_rect(scr, look_w(scr) - 9, LOOK_HEAD + 4 + (h - bh) * gridTop / grid_most(), 6, bh), p->dim);
		}
		static const LookHint h[] = { { LG_A, "Play" }, { LG_X, N_("Favorite") }, { LG_Y, N_("Sort") }, { LG_B, N_("Exit") }, { LG_START, "Settings" } };
		look_bar(scr, h, 5, msg);
	}
}

/* ---- the first-run language question ----
 * A first install asks which language the menus are in before the game list
 * (or, launched straight into a game, before the first pause menu): a
 * system can report a language its player doesn't read (the RG DS Plus's
 * stock OS says Chinese), and then the Language row is in that language too.
 * The top screen says "Language" in every language; the touch screen lists
 * Automatic (with the system's language), English and every catalogue by its
 * own name. language_asked = 1 in prefs.cfg once one is chosen.
 * SNESDS_LANG_ASK=0 / 1 in the environment decides it for a test. */
bool library_language_ask_built(void) {
	const char* env = getenv("SNESDS_LANG_ASK");
	return !(env && env[0] == '0');
}

#define LA_MAX 24
typedef struct {
	const char* code[LA_MAX]; /* Automatic, English, then the catalogues */
	int lang[LA_MAX];         /* index into i18nLangs (-1: Automatic, English) */
	LookList list;
} LangAsk;

/* "Language" in every language, a line at a time across the screen */
static void la_draw_top(int scr) {
	const LookPal* p = look_pal();
	float w = look_w(scr), h = look_h(scr);
	const char* words[LA_MAX];
	int nw = 0;
	words[nw++] = "Language";
	for (int i = 0; i < i18nLangCount && nw < LA_MAX; ++i) {
		if (i18nLangs[i].status == I18N_TEST) continue;
		const char* t = i18n_tr_in(i18nLangs[i].code, "Language");
		bool dup = false;
		for (int k = 0; k < nw; ++k) dup |= !strcmp(words[k], t);
		if (!dup) words[nw++] = t;
	}
	look_body(scr);
	look_header(scr, "SNES DS", NULL);
	if (!look_colors()) ui_fill(scr, look_rect(scr, 0, h - 26, w, 27), p->sel);
	const char* here = tr("Language");
	float y = 116, size = 34, gap = 30, cap = size * 0.7f;
	(void) cap;
	for (int k = 0; k < nw;) {
		int end = k;
		float lw = 0;
		while (end < nw) {
			float ww = look_text_w(scr, TF_BOLD, size, words[end]) + (end > k ? gap : 0);
			if (end > k && lw + ww > w - 52) break;
			lw += ww, ++end;
		}
		float x = 26;
		for (; k < end; ++k) {
			bool on = !strcmp(words[k], here);
			look_text_raw(scr, TF_BOLD, x, y, size, words[k], on ? p->text : p->dim, -1, 0);
			x += look_text_w(scr, TF_BOLD, size, words[k]) + gap;
		}
		y += size * 1.5f;
	}
	y += 14;
	y = look_wrap(scr, TF_BODY, 26, y, w - 52, 26, N_("Choose the language for SNES DS's menus."), p->text, true);
	look_wrap(scr, TF_BODY, 26, y, w - 52, 22, N_("You can change it later in Settings > System."), p->dim, true);
}

static void la_draw_list(int scr, const LangAsk* a) {
	look_body(scr);
	look_header(scr, "Language", NULL);
	for (int i = 0; i < a->list.n; ++i) {
		char sys[120];
		const I18nLang* L = a->lang[i] >= 0 ? &i18nLangs[a->lang[i]] : NULL;
		LookRow r = { .label = L ? L->autonym : i ? "English" : tr("Automatic"), .raw = true, .action = N_("Choose") };
		if (i == 0) {
			int s = i18n_system_index();
			snprintf(sys, sizeof(sys), tr("System: %s"), s >= 0 ? i18nLangs[s].autonym : "English");
			r.value = sys;
		}
		look_row(scr, &a->list, i, &r);
	}
	look_scrollbar(scr, &a->list);
	static const LookHint h[] = { { LG_PAD, N_("Move") }, { LG_A, N_("Choose") } };
	look_bar(scr, h, 2, NULL);
}

/* Asks, until the player chooses (prefs.cfg: language, language_asked = 1). */
void library_language_ask(Config* cfg) {
	LangAsk a;
	memset(&a, 0, sizeof(a));
	int n = 0;
	a.code[n] = "auto", a.lang[n++] = -1;
	a.code[n] = "en", a.lang[n++] = -1;
	for (int i = 0; i < i18nLangCount && n < LA_MAX - 1; ++i) {
		if (i18nLangs[i].status == I18N_TEST) continue;
		a.code[n] = i18nLangs[i].code, a.lang[n++] = i;
	}
	a.list.n = n;
	for (int i = 0; i < n; ++i)
		if (!strcmp(a.code[i], cfg->language)) a.list.sel = i;
	fprintf(stderr, "language: asking (first run), now %s (%s)\n", cfg->language, i18n_code());

	int chosen = -1;
	bool waitRelease = true;
	Uint32 releasedAt = 0;
	enum UiFace faceWas = ui_face_now();
	ui_face(UI_FACE_MENU); /* (a menu, over the whole of one display) */
	look_keep(ui_touch_screen(), &a.list);
	while (chosen < 0) {
		if (!ui_events()) break;
		ui_tick();
		ui_read_buttons();
		Uint32 now = SDL_GetTicks();
		int scr = ui_touch_screen(), top = ui_other_screen();
		Pointer pt;
		while (ui_next_pointer(&pt)) {
			if (pt.screen != scr || look_bar_touch(&pt)) continue;
			int side, i = look_list_touch(&a.list, &pt, &side);
			if (i >= 0) chosen = i;
		}
		if (waitRelease) {
			bool any = false;
			for (int b = 0; b < B_COUNT; ++b) any |= btnNow[b];
			if (any) releasedAt = 0;
			else if (!releasedAt) releasedAt = now;
			if (releasedAt && now - releasedAt > 150) waitRelease = false;
		} else {
			if (key_repeat(B_UP)) look_move(scr, &a.list, -1);
			if (key_repeat(B_DOWN)) look_move(scr, &a.list, 1);
			if (btn_pressed(B_A) || btn_pressed(B_START)) chosen = a.list.sel;
		}
		ui_clear();
		if (top != scr) la_draw_top(top);
		la_draw_list(scr, &a);
		ui_present();
		SDL_Delay(15);
	}
	ui_face(faceWas);
	if (chosen < 0) return; /* (the app closed: asked again next time) */
	snprintf(cfg->language, sizeof(cfg->language), "%s", a.code[chosen]);
	cfg->languageAsked = true;
	i18n_set(cfg->language);
	ui_language_changed();
	char path[1100];
	mkdirs(cfg->stateDir);
	snprintf(path, sizeof(path), "%s/prefs.cfg", cfg->stateDir);
	const char* kv[2][2] = { { "language", cfg->language }, { "language_asked", "1" } };
	config_kv_update(path, "# written by snes-ds's menus; overrides snes-ds.cfg", 2, kv);
	fprintf(stderr, "language: kept %s (%s)\n", cfg->language, i18n_code());
	/* the press that kept it shouldn't do anything after */
	ui_read_buttons();
	ui_read_buttons();
}

/* Once, after an update from the folder snes-dual; at every start while its files can't be brought over (oldfolder.h). */
static void moved_draw(int scr, int news, int mb) {
	const LookPal* p = look_pal();
	const float w = look_w(scr) - 52;
	const bool bad = news == OLD_TELL_NO_ROOM || news == OLD_TELL_FAILED;
	char room[300];
	look_body(scr);
	look_header(scr, bad ? N_("Your files are still in the old folder") : news == OLD_TELL_OTHER ? N_("Another program's files") : N_("SNES DS has a new folder"), NULL);
	float y = LOOK_HEAD + 26;
	if (news == OLD_TELL_MOVED || news == OLD_TELL_BOTH) {
		y = look_wrap(scr, TF_BODY, 26, y, w, 24, N_("Your save states, settings and pictures are now in snes-ds. They were copied and checked."), p->text, true) + 14;
		y = look_wrap(scr, TF_BODY, 26, y, w, 24, N_("The old folder, snes-dual in roms/ports, isn't used any more. You can delete it, or keep it as a backup."), p->text, true) + 14;
	}
	if (news == OLD_TELL_OTHER || news == OLD_TELL_BOTH)
		y = look_wrap(scr, TF_BODY, 26, y, w, 24, N_("The folder had files of another program called SNES-DS. They're kept in snes-ds/other-snes-ds."), p->text, true) + 14;
	if (bad) {
		if (news == OLD_TELL_NO_ROOM) snprintf(room, sizeof(room), tr("The SD card is too full to copy them. Free %d MB, then start SNES DS again."), mb);
		else snprintf(room, sizeof(room), "%s", tr("They couldn't be copied. SNES DS tries again the next time it starts."));
		y = look_wrap(scr, TF_BODY, 26, y, w, 24, room, p->text, true) + 14;
		look_wrap(scr, TF_BODY, 26, y, w, 24, N_("Nothing is lost: until then SNES DS uses the old folder. Don't delete snes-dual."), p->text, true);
	}
	static const LookHint h[] = { { LG_A, N_("Continue") } };
	look_bar(scr, h, 1, NULL);
}
static void moved_page(Config* cfg) {
	static bool shown;
	int mb, news = shown ? OLD_TELL_NOTHING : old_folder_news(cfg->appDir, &mb);
	shown = true;
	if (news == OLD_TELL_NOTHING) return;
	enum UiFace faceWas = ui_face_now();
	ui_face(UI_FACE_MENU);
	bool on = true, released = false;
	while (on) {
		if (!ui_events()) break;
		ui_tick();
		ui_read_buttons();
		const int scr = ui_touch_screen();
		Pointer pt;
		while (ui_next_pointer(&pt))
			if (pt.screen == scr && pt.kind == 1 && released) on = false;
		bool any = false;
		for (int b = 0; b < B_COUNT; ++b) any |= btnNow[b];
		if (released && (btn_pressed(B_A) || btn_pressed(B_START))) on = false;
		released |= !any;
		ui_clear();
		if (ui_other_screen() != scr) look_body(ui_other_screen()), look_header(ui_other_screen(), "SNES DS", NULL);
		moved_draw(scr, news, mb);
		ui_present();
		SDL_Delay(15);
	}
	ui_face(faceWas);
	if (!on) old_folder_told(cfg->appDir);
	ui_read_buttons();
	ui_read_buttons();
}

/* the games listed again (another folder, or which ones are shown) */
static void list_again(Config* cfg) {
	setRescan = false;
	free_thumbs();
	free_tiles();
	scan(cfg);
	thumbFor = -2;
}

bool library_run(Config* cfg, char* outPath, size_t outSize) {
	overlay_setup(cfg, NULL);
	double tLib = trace_ms();
	trace("library: opening the game list");
	if (!cfg->languageAsked) library_language_ask(cfg); /* (a first install) */
	moved_page(cfg);
	storage_check(cfg);
	sortMode = !strcmp(cfg->librarySort, "recent") ? 1 : 0;

	/* the last game played (reselected) */
	char lastFile[1100], last[1024] = "";
	snprintf(lastFile, sizeof(lastFile), "%s/last_game.txt", cfg->stateDir);
	FILE* f = fopen(lastFile, "r");
	if (f) {
		if (fgets(last, sizeof(last), f)) last[strcspn(last, "\n")] = 0;
		fclose(f);
	}

	/* The library is read at start, and again when a ROM folder has changed */
	if (library_changed(cfg)) {
		trace("library: scanning the ROM folders");
		scan(cfg);
		trace_since("library: scan done", tLib);
	} else {
		fprintf(stderr, "library: %d game(s), folders unchanged\n", nGames);
		sort_games(cfg); /* (a game just played comes first in Recently played) */
		free_tiles();
		trace_since("library: list kept (folders unchanged)", tLib);
	}
	thumbFor = -2;
	/* the logos not made yet, one after the other while the list is up */
	uint32_t logoGen = logo_generation();
	for (int i = 0; i < nGames; ++i) {
		if (libGames[i].supported) SDL_FreeSurface(ui_made_logo(cfg, libGames[i].path, libGames[i].code));
	}

	int sel = nGames ? 0 : -1;
	for (int i = 0; i < nGames; ++i) {
		if (!strcmp(libGames[i].path, last)) sel = i;
	}
	set_view(cfg);
	ui_face(UI_FACE_LIST); /* (back from a game, as when the app started) */
	int ls = ui_touch_screen();
	list_reset(ls, sel);
	int chosen = -1;
	bool quit = false, settingsOpen = false, firstListFrame = true;
	/* the grid under a finger: the tile pressed, where, and the row then */
	int press = -1, pressY = 0, pressTop = 0;
	bool pressedSel = false, dragged = false;
	look_message("");
	homeCarried = btnNow[B_HOME];
	while (!quit && chosen < 0) {
		if (!ui_events()) {
			quit = true;
			break;
		}
		ui_tick();
		ui_read_buttons();
		if (btn_pressed(B_HOME)) homeCarried = false;
		ra_idle(); /* sign-in answers (at start-up, or from Settings) */
		if (logoGen != logo_generation()) {
			logoGen = logo_generation();
			free_tiles();
			thumbFor = -2;
		}
		{
			/* on one display, Settings and its screens take the whole of
			 * it; the list and the preview come back when they close */
			int was = nScreens;
			SDL_Rect wasR = screens[ui_touch_screen()].rect;
			ui_face(settingsOpen ? UI_FACE_MENU : UI_FACE_LIST);
			SDL_Rect nowR = screens[ui_touch_screen()].rect;
			if (nScreens != was || !SDL_RectEquals(&wasR, &nowR)) {
				thumbFor = -2; /* (the preview's size) */
				list_keep(ui_touch_screen());
			}
		}
		ls = ui_touch_screen();

		if (settingsOpen) {
			if (!settings_input(cfg, ls)) {
				settingsOpen = false;
				look_message("");
				if (setRescan) {
					list_again(cfg);
					list_reset(ls, nGames ? 0 : -1);
				}
				list_keep(ls);
				continue;
			}
			ui_clear();
			draw_settings(cfg, ls);
			if (nScreens > 1) draw_settings_top(cfg, ui_other_screen());
			ui_present();
			SDL_Delay(15);
			continue;
		}
		if (btn_pressed(B_START) || btn_pressed(B_SELECT)) {
			settingsOpen = true;
			memset(&setHomeList, 0, sizeof(setHomeList));
			page_open(SP_HOME);
			continue;
		}
		if (nGames) {
			int n = gameList.sel, page = viewCols == 1 ? look_vis(ls) : grid_rows() * viewCols;
			if (btn_pressed(B_X)) n = toggle_fav(cfg, n), gameList.sel = n;
			if (btn_pressed(B_Y)) n = set_sort(cfg, !sortMode, n), gameList.sel = n;
			int dir = key_repeat(B_DOWN) ? viewCols : 0;
			if (key_repeat(B_UP)) dir = -viewCols;
			if (viewCols > 1 && key_repeat(B_RIGHT)) dir = 1;
			if (viewCols > 1 && key_repeat(B_LEFT)) dir = -1;
			if (viewCols == 1 && dir) {
				n = (n + dir + nGames) % nGames; /* (round at the ends) */
			} else {
				if (key_repeat(B_R)) dir = page;
				if (key_repeat(B_L)) dir = -page;
				n = SDL_clamp(n + dir, 0, nGames - 1);
			}
			if (n != gameList.sel || btn_pressed(B_X) || btn_pressed(B_Y)) gameList.sel = n, list_keep(ls);
			if (btn_pressed(B_A)) chosen = gameList.sel;
		}
		if (btn_pressed(B_B) || home_released()) quit = true;

		Pointer p;
		while (ui_next_pointer(&p)) {
			if (p.screen != ls || look_bar_touch(&p) || !nGames) continue;
			if (viewCols == 1) {
				/* a tap selects a game; on the selected one, it plays */
				int side, i = look_list_touch(&gameList, &p, &side);
				if (i >= 0 && gameList.onSelected) chosen = i;
				continue;
			}
			int hit = -1;
			SDL_Point pt = { p.x, p.y };
			SDL_Rect t;
			for (int i = gridTop * viewCols; i < nGames && tile_rect(ls, i, &t); ++i)
				if (SDL_PointInRect(&pt, &t)) hit = i;
			if (p.kind == 1) {
				press = hit, pressY = p.y, pressTop = gridTop, dragged = false;
				pressedSel = hit >= 0 && hit == gameList.sel;
				if (hit >= 0) gameList.sel = hit;
			} else if (p.kind == 3 && press >= 0 && tile_rect(ls, gridTop * viewCols, &t)) {
				if (abs(pressY - p.y) > t.h / 3) dragged = true;
				if (dragged) gridTop = SDL_clamp(pressTop + (int) lroundf((float) (pressY - p.y) / t.h), 0, grid_most());
			} else if (p.kind == 2) {
				if (press >= 0 && !dragged && hit == press && pressedSel) chosen = hit;
				press = -1;
			}
		}

		ui_clear();
		draw_list(cfg, ls);
		if (nScreens > 1) draw_preview(cfg, ui_other_screen(), gameList.sel);
		ui_present();
		if (firstListFrame) {
			firstListFrame = false;
			trace_since("library: first list frame shown", tLib);
		}
		SDL_Delay(15);
	}
	trace("library: leaving the list (%s)", chosen >= 0 ? libGames[chosen].path : "quit");
	free_thumbs();
	free_tiles();
	if (chosen < 0) return false;
	snprintf(outPath, outSize, "%s", libGames[chosen].path);
	/* (Recently played) */
	mark_find(outPath, true)->played = (long long) time(NULL);
	marks_save(cfg);
	f = atomic_open(lastFile);
	if (f) {
		fprintf(f, "%s\n", outPath);
		atomic_close(f, lastFile, true);
	}
	return true;
}

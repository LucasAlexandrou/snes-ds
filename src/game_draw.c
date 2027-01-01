/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
/* The two pictures on the screens (see game.h): textures, the logo, the overlay, fades. */
#include "game_int.h"

/* What the screens show: the last frame's two pictures, copied from the core
 * (in the textures' byte order) so the next can run meanwhile. */
ShownState shown;
static SDL_Texture *gameTex[2], *secondTex[2]; /* per view */
int gameTexH;
static SDL_Texture* logoTex[2]; /* the player's own logo for the game, if any */
static int logoW, logoH;
static SDL_Surface* madeLogo;    /* else the one made from the game, in its own pixels (logo.h) */
static SDL_Texture* madeTex[2];  /* and at the size it's drawn, */
static int madeW, madeH;         /* this one */
uint32_t logoGen;
bool singleShowsMap;     /* one screen: the second screen's picture is on it */

static uint32_t swap_rb(uint32_t c) {
	return 0xFF000000u | (c & 0xFF) << 16 | (c & 0xFF00) | (c >> 16 & 0xFF);
}

void take_pictures(void) {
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

void save_thumb(void) {
	if (!shown.have) return;
	SDL_Surface* s = SDL_CreateRGBSurfaceWithFormatFrom(shown.game, SNES_W, shown.y1 - shown.y0, 32, SNES_W * 4, SDL_PIXELFORMAT_ABGR8888);
	if (!s) return;
	SDL_SaveBMP(s, gp.thumb);
	SDL_FreeSurface(s);
}

int game_screen(void) {
	if (nScreens < 2) return 0;
	return gameCfg->swap ? 1 : 0;
}

/* ---------------------------------------------------------------- pictures */
bool texAll = true; /* everything to every view next time */
bool redrawSecond;  /* the second screen is drawn again next frame even if its picture is the same */

static SDL_Texture* picture_tex(int view, int h) {
	SDL_Texture* t = SDL_CreateTexture(views[view].ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, SNES_W, h);
	if (t) SDL_SetTextureBlendMode(t, SDL_BLENDMODE_NONE);
	return t;
}

void free_textures(void) {
	for (int i = 0; i < 2; ++i) {
		if (gameTex[i]) SDL_DestroyTexture(gameTex[i]);
		if (secondTex[i]) SDL_DestroyTexture(secondTex[i]);
		gameTex[i] = secondTex[i] = NULL;
	}
	gameTexH = 0;
	texAll = true;
}

/* the pictures to the views that show them */
void upload(void) {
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

void logo_drop(void) {
	ui_free_image(logoTex);
	ui_free_image(madeTex);
	SDL_FreeSurface(madeLogo);
	madeLogo = NULL;
	madeW = madeH = 0;
}

void logo_load(void) {
	logo_drop();
	logoGen = logo_generation();
	madeLogo = ui_made_logo(gameCfg, romPath, emu.code);
	if (!madeLogo) ui_load_logo(gameCfg, romPath, emu.code, logoTex, &logoW, &logoH);
	redrawSecond = true;
}

void rebuild_textures(void) {
	free_textures();
	overlay_forget();
	logo_load();
	statepage_forget();
	ui_textures_reset();
	if (shown.have) upload();
}

/* Messages ("State saved."...): bottom left of the touchscreen */
static void draw_osd(void) {
	const char* osd = ui_osd_text();
	if (!osd || menuOpen || shotPending || reportPending || barShown > 0) return; /* (the quick bar shows it) */
	int s = ui_touch_screen();
	look_sign(s, 16, look_h(s) - 16, osd, false, TF_SEMI, 22);
}

/* a ROM file's name without what's in brackets: "Cybernator (USA)" */
const char* profile_title_or(const char* base) {
	static char name[200];
	snprintf(name, sizeof(name), "%s", base);
	char* cut = strpbrk(name, "([");
	if (cut && cut > name) *cut = 0;
	for (size_t n = strlen(name); n && name[n - 1] == ' ';) name[--n] = 0;
	return name;
}

/* the second screen with nothing of the game's own on it: its logo or name */
static void draw_idle(int s) {
	const SDL_Rect pic = ui_image_rect(s, SNES_W, SNES_H, gameCfg->mapScale);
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

void draw_picture(int s, bool second) {
	if (second) {
		ui_image_pixels(s, secondTex, SNES_W, SNES_H, gameCfg->mapScale);
		if (shown.empty || !gameCfg->map) draw_idle(s);
		const SDL_Rect pic = ui_image_rect(s, SNES_W, SNES_H, gameCfg->mapScale);
		if (shown.white) ui_fill(s, pic, (SDL_Color) { 255, 255, 255, (Uint8) shown.white });
		if (shown.black) ui_fill(s, pic, (SDL_Color) { 0, 0, 0, (Uint8) shown.black });
		overlay_draw(s, SNES_W, SNES_H, gameCfg->mapScale);
	} else {
		ui_image_pixels(s, gameTex, SNES_W, gameTexH, gameCfg->scale);
		overlay_draw(s, SNES_W, gameTexH, gameCfg->scale);
	}
}

double secondDrawn; /* ms, the last time */

void draw_game(void) {
	secondDrawn = 0;
	for (int s = 0; s < nScreens; ++s) {
		if (ui_view_held(screens[s].view)) continue;
		bool showGame = nScreens == 1 ? !singleShowsMap : s == game_screen();
		const double d0 = now_s();
		draw_picture(s, !showGame);
		if (!showGame) secondDrawn = (now_s() - d0) * 1000;
		if (showGame && gameCfg->showFps) {
			char buf[48];
			snprintf(buf, sizeof(buf), "%.1f FPS  %d%%", fps, (int) (speedPct + 0.5));
			look_sign(s, 10, 10 + 36, buf, false, TF_SEMI, 18);
		}
	}
	draw_osd();
}

void take_screenshot(void) {
	char dir[600], path[1400];
	snprintf(dir, sizeof(dir), "%s", gameCfg->screenshotDir);
	mkdirs(dir);
	struct stat st;
	if (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode)) {
		snprintf(dir, sizeof(dir), "%s/screenshots", gameCfg->stateDir);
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

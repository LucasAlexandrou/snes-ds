/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
/* Drawing (see ui.h): pictures, logos, screenshots, notices. */
#include "ui_int.h"

static void touch_ren(SDL_Renderer* ren);

/* ------------------------------------------------------------- drawing */

void ui_update_texture(SDL_Texture* t, const void* px, int pitch) {
	if (t) SDL_UpdateTexture(t, NULL, px, pitch);
}

void ui_clip(int screen, const SDL_Rect* clip) {
	SDL_RenderSetClipRect(views[screens[screen].view].ren, clip);
}

static bool dimmed[2]; /* this frame's brightness layer is on (a present without a redraw must not add it again) */
static int heldView = -1;

void ui_hold_view(int view) {
	heldView = nViews > 1 && !pendingShot[0] ? view : -1;
}

bool ui_view_held(int view) {
	return view == heldView;
}

void ui_clear(void) {
	dimmed[0] = dimmed[1] = false;
	for (int i = 0; i < nViews; ++i) {
		if (i == heldView) continue;
		SDL_SetRenderDrawColor(views[i].ren, 0, 0, 0, 255);
		SDL_RenderClear(views[i].ren);
	}
}

static int lastRedraws;
static double lastPresentMs[2];

int ui_last_redraws(void) {
	return lastRedraws;
}

double ui_last_present_ms(int view) {
	return view >= 0 && view < 2 ? lastPresentMs[view] : 0;
}

void ui_present_budget(int first, Uint64 frameStart, double ms) {
	(void) first, (void) frameStart, (void) ms;
}

void ui_sync_view(int view) {
	/* Present that view in step with its display (vsync), the others not.
	 * Applied when it changes: a call costs a renderer round trip. */
	static int applied = -2;
	if (view == applied) return;
	for (int i = 0; i < nViews; ++i) {
		if (views[i].ren) SDL_RenderSetVSync(views[i].ren, view == i ? 1 : 0);
	}
	if (applied != -2 || view >= 0) {
		fprintf(stderr, "presenting %s in step with its display\n",
		        view < 0 ? "no screen" : view == screens[0].view ? "the top screen" : "the bottom screen");
	}
	applied = view;
}

/* The refresh rate (Hz) of the display a view is on; 0 if unknown. Under
 * sway, its exact rate (outputs' current modes, in mHz; when the window
 * spans several, the slowest); otherwise SDL's, a whole number. */
double ui_display_hz(int view) {
	static double cached = -1;
	if (view < 0 || view >= nViews || !views[view].win) return 0;
	if (getenv("SNESDS_DISPLAY_HZ")) return atof(getenv("SNESDS_DISPLAY_HZ")); /* testing */
	double hz = 0;
	if (cached >= 0) return cached;
	if (getenv("SWAYSOCK")) {
		FILE* f = popen("swaymsg -r -t get_outputs 2>/dev/null", "r");
		if (f) {
			static char buf[65536];
			size_t n = fread(buf, 1, sizeof(buf) - 1, f);
			buf[n] = 0;
			pclose(f);
			/* each output's "current_mode": { ..., "refresh": 60000, ... } */
			for (char* p = strstr(buf, "\"current_mode\""); p; p = strstr(p + 1, "\"current_mode\"")) {
				char* r = strstr(p, "\"refresh\"");
				char* end = strchr(p, '}');
				if (!r || (end && r > end)) continue;
				r = strchr(r, ':');
				int mhz = r ? atoi(r + 1) : 0;
				fprintf(stderr, "display output: %.3f Hz\n", mhz / 1000.0);
				if (mhz > 0 && (hz == 0 || mhz / 1000.0 < hz)) hz = mhz / 1000.0;
			}
		}
	}
	if (hz <= 0) {
		SDL_DisplayMode m;
		int d = SDL_GetWindowDisplayIndex(views[view].win);
		if (d >= 0 && SDL_GetCurrentDisplayMode(d, &m) == 0 && m.refresh_rate > 0) hz = m.refresh_rate;
	}
	cached = hz;
	return hz;
}

/* This app's brightness for each screen, 20..100: a black layer over
 * everything at the end of the frame (not in screenshots), never the system's
 * own brightness. */
static int brightPct[2] = { 100, 100 };

void ui_brightness(int top, int bottom) {
	brightPct[0] = SDL_clamp(top, 20, 100);
	brightPct[1] = SDL_clamp(bottom, 20, 100);
}

/* tests: told each scripted screenshot's name as it's taken (SNESDS_MODULE_TRACE) */
static void (*shotHook)(const char* name);

void ui_on_shot(void (*fn)(const char* name)) { shotHook = fn; }

void ui_present(void) {
	{
		/* testing: SNESDS_TEST_PRESENT_STALL=MS,EVERY holds every
		 * EVERY-th present up for MS ms, as one player's system did */
		static int stallMs = -1, stallEvery, presents;
		if (stallMs < 0) {
			const char* e = getenv("SNESDS_TEST_PRESENT_STALL");
			stallMs = 0;
			if (e && sscanf(e, "%d,%d", &stallMs, &stallEvery) != 2) stallMs = 0;
		}
		if (stallMs > 0 && stallEvery > 0 && ++presents % stallEvery == 0) SDL_Delay((Uint32) stallMs);
	}
	if (pendingShot[0]) {
		if (shotHook) shotHook(pendingShot);
		if (nViews == 2) ui_screenshot_stacked(pendingShot);
		else ui_screenshot(pendingShot);
		pendingShot[0] = 0;
	}
	for (int s = 0; s < nScreens && s < 2; ++s) {
		if (brightPct[s] < 100 && !dimmed[s]) dimmed[s] = true, ui_dim(s, (Uint8) (255 * (100 - brightPct[s]) / 100));
	}
	lastRedraws = 0;
	for (int i = 0; i < nViews; ++i) {
		Uint64 vt0 = SDL_GetPerformanceCounter();
		if (i != heldView) {
			touch_ren(views[i].ren);
			/* testing: SNESDS_TEST_PRESENTED=PREFIX keeps what each window was last given, held or not, in PREFIX0/1.bmp */
			const char* keep = getenv("SNESDS_TEST_PRESENTED");
			if (keep) {
				char path[300];
				snprintf(path, sizeof(path), "%s%d.bmp", keep, i);
				int w, h;
				SDL_GetRendererOutputSize(views[i].ren, &w, &h);
				SDL_Surface* sf = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
				if (sf && SDL_RenderReadPixels(views[i].ren, NULL, sf->format->format, sf->pixels, sf->pitch) == 0) SDL_SaveBMP(sf, path);
				SDL_FreeSurface(sf);
			}
			SDL_RenderPresent(views[i].ren);
			lastRedraws |= 1 << i;
		}
		lastPresentMs[i] = (double) (SDL_GetPerformanceCounter() - vt0) * 1000.0 / (double) SDL_GetPerformanceFrequency();
	}
	heldView = -1;
}

SDL_Renderer* ui_ren(int screen) {
	return views[screens[screen].view].ren;
}

/* Where a w x h picture goes in area, by mode (config.h scale):
 * fill: 4:3, as a television shows it (one with lines left out too); square: square
 * pixels (8:7), also called fit; integer: those at a whole multiple; stretch:
 * all of the area. align: where one shorter than the area goes (Screen.align). */
static void fit_rect_at(const SDL_Rect* area, int w, int h, const char* mode, int align, SDL_Rect* out) {
	if (!strcmp(mode, "stretch")) {
		*out = *area;
		return;
	}
	double aw = !strcmp(mode, "fill") ? h * 4.0 / 3.0 : w;
	double s = SDL_min(area->w / aw, (double) area->h / h);
	if (!strcmp(mode, "integer") && s >= 1.0) s = (int) s;
	out->w = SDL_max(1, SDL_min(area->w, (int) lround(aw * s)));
	out->h = SDL_max(1, SDL_min(area->h, (int) lround(h * s)));
	out->x = area->x + (area->w - out->w) / 2;
	out->y = area->y + (align > 0 ? area->h - out->h : align < 0 ? 0 : (area->h - out->h) / 2);
}

static void fit_rect(const SDL_Rect* area, int w, int h, const char* mode, SDL_Rect* out) {
	fit_rect_at(area, w, h, mode, 0, out);
}

void ui_image(int screen, SDL_Texture* const* texPerView, int w, int h, const char* mode, const SDL_Rect* areaLocal) {
	Screen* s = &screens[screen];
	SDL_Rect area = areaLocal ? *areaLocal : (SDL_Rect) { 0, 0, s->rect.w, s->rect.h };
	area.x += s->rect.x;
	area.y += s->rect.y;
	SDL_Rect dst;
	fit_rect(&area, w, h, mode, &dst);
	SDL_RenderCopy(views[s->view].ren, texPerView[s->view], NULL, &dst);
}

void ui_image_part(int screen, SDL_Texture* const* texPerView, SDL_Rect r) {
	Screen* s = &screens[screen];
	SDL_Rect to = { s->rect.x + r.x, s->rect.y + r.y, r.w, r.h };
	if (texPerView[s->view]) SDL_RenderCopy(views[s->view].ren, texPerView[s->view], &r, &to);
}

static PipeEntry* pipe_lookup(PipeEntry* cache, int w, int h, int k, int strength, bool* hit) {
	PipeEntry* victim = &cache[0];
	for (int i = 0; i < PIPE_CACHE; ++i) {
		PipeEntry* e = &cache[i];
		if (e->tex && e->w == w && e->h == h && e->k == k && e->strength == strength) {
			e->used = ++pipeClock;
			*hit = true;
			return e;
		}
		if (!e->tex || e->used < victim->used) victim = e;
	}
	if (victim->tex) SDL_DestroyTexture(victim->tex);
	memset(victim, 0, sizeof(*victim));
	victim->w = w, victim->h = h, victim->k = k, victim->strength = strength;
	victim->used = ++pipeClock;
	*hit = false;
	return victim;
}

static SDL_Texture* pipe_target(int v, int w, int h) {
	bool hit;
	PipeEntry* e = pipe_lookup(pipeTargets[v], w, h, 0, 0, &hit);
	if (!hit) {
		e->tex = SDL_CreateTexture(views[v].ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, w, h);
		if (e->tex) SDL_SetTextureBlendMode(e->tex, SDL_BLENDMODE_NONE);
	}
	return e->tex;
}

/* A game's picture (the game's own, the map, a menu) on its screen, enlarged
 * as Display > Shader says (shade.h). */
static void draw_pixels(SDL_Renderer* ren, int v, int slot, SDL_Texture* src, int w, int h, const SDL_Rect* dst) {
	if (!src) return;
	int sh = uiCfg->shader;
	bool exact = dst->w % w == 0 && dst->h % h == 0;
	if (sh == SH_SOFT || sh == SH_NEAREST || (sh == SH_SHARP && exact)) {
		SDL_SetTextureScaleMode(src, sh == SH_SOFT ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
		SDL_RenderCopy(ren, src, NULL, dst);
		return;
	}
	SDL_Texture* big = shade_run(ren, src, w, h, dst->w, dst->h, sh, uiCfg->lcdStrength, slot);
	if (big) {
		SDL_SetTextureScaleMode(big, SDL_ScaleModeNearest);
		SDL_RenderCopy(ren, big, NULL, dst);
		return;
	}
	/* no OpenGL ES 2 (or a picture made smaller): at the whole multiple over
	 * its size, then linear down to it, which blends a screen pixel at most */
	int kx = SDL_clamp((dst->w + w - 1) / w, 1, 8), ky = SDL_clamp((dst->h + h - 1) / h, 1, 8);
	SDL_Texture* target = SDL_RenderTargetSupported(ren) ? pipe_target(v, w * kx, h * ky) : NULL;
	SDL_SetTextureScaleMode(src, SDL_ScaleModeNearest);
	if (!target) {
		SDL_RenderCopy(ren, src, NULL, dst);
		return;
	}
	SDL_Rect clip;
	SDL_RenderGetClipRect(ren, &clip);
	bool clipped = SDL_RenderIsClipEnabled(ren);
	SDL_RenderSetClipRect(ren, NULL); /* (the clip is the screen's, not the target's) */
	SDL_SetRenderTarget(ren, target);
	SDL_RenderCopy(ren, src, NULL, NULL);
	SDL_SetRenderTarget(ren, NULL);
	if (clipped) SDL_RenderSetClipRect(ren, &clip);
	SDL_SetTextureScaleMode(target, SDL_ScaleModeLinear);
	SDL_RenderCopy(ren, target, NULL, dst);
}

void ui_image_pixels(int screen, SDL_Texture* const* texPerView, int w, int h, const char* mode) {
	Screen* s = &screens[screen];
	SDL_Rect dst, pic = { s->rect.x + s->pic.x, s->rect.y + s->pic.y, s->pic.w, s->pic.h };
	fit_rect_at(&pic, w, h, mode, s->align, &dst);
	draw_pixels(views[s->view].ren, s->view, screen > 0 ? 1 : 0, texPerView[s->view], w, h, &dst);
}

SDL_Rect ui_image_rect(int screen, int w, int h, const char* mode) {
	SDL_Rect area = screens[screen].pic, dst;
	fit_rect_at(&area, w, h, mode, screens[screen].align, &dst);
	return dst;
}

void ui_fill(int screen, SDL_Rect r, SDL_Color c) {
	Screen* s = &screens[screen];
	r.x += s->rect.x;
	r.y += s->rect.y;
	SDL_Renderer* ren = views[s->view].ren;
	SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a);
	SDL_RenderFillRect(ren, &r);
}

void ui_dim(int screen, Uint8 alpha) {
	ui_fill(screen, (SDL_Rect) { 0, 0, screens[screen].rect.w, screens[screen].rect.h }, (SDL_Color) { 0, 0, 0, alpha });
}

float ui_px(int screen) {
	if (stripMode && screen == 0) return stripPx;
	/* the game list on one display: on a part much taller than wide its sizes follow the
	 * width, so the header's buttons fit */
	if (oneDisplay && face == UI_FACE_LIST && screen == ui_touch_screen())
		return SDL_max(2.0f, SDL_min(screens[screen].rect.h / 192.0f, screens[screen].rect.w / 160.0f));
	return SDL_max(2.0f, screens[screen].rect.h / 192.0f);
}

int ui_text_width(const char* s, int px) {
	int n = (int) strlen(s);
	return n ? n * 6 * px - px : 0;
}

void ui_text(int screen, int x, int y, int px, const char* str, SDL_Color c) {
	Screen* s = &screens[screen];
	x += s->rect.x;
	y += s->rect.y;
	SDL_Renderer* ren = views[s->view].ren;
	SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a);
	SDL_Rect rects[256];
	int n = 0;
	for (; *str; ++str, x += 6 * px) {
		const uint8_t* g = font_glyph(*str);
		for (int row = 0; row < 7; ++row) {
			for (int col = 0; col < 5; ++col) {
				if ((g[row] >> (4 - col)) & 1) {
					rects[n++] = (SDL_Rect) { x + col * px, y + row * px, px, px };
					if (n == 256) {
						SDL_RenderFillRects(ren, rects, n);
						n = 0;
					}
				}
			}
		}
	}
	if (n) SDL_RenderFillRects(ren, rects, n);
}

SDL_Surface* image_load(const char* path); /* image.c */
const char* image_why(const char* path); /* image.c */

SDL_Surface* image_load_mem(const unsigned char* data, size_t size); /* image.c */

static bool textures_from(SDL_Surface* s, SDL_Texture* out[2], int* w, int* h, bool smooth) {
	out[0] = out[1] = NULL;
	if (!s) return false;
	*w = s->w;
	*h = s->h;
	for (int v = 0; v < nViews; ++v) {
		out[v] = SDL_CreateTextureFromSurface(views[v].ren, s);
		if (out[v]) SDL_SetTextureBlendMode(out[v], SDL_BLENDMODE_BLEND);
		if (out[v] && smooth) SDL_SetTextureScaleMode(out[v], SDL_ScaleModeLinear);
	}
	SDL_FreeSurface(s);
	return true;
}

bool ui_load_image(const char* path, SDL_Texture* out[2], int* w, int* h, bool smooth) {
	return textures_from(image_load(path), out, w, h, smooth);
}

bool ui_load_surface(SDL_Surface* s, SDL_Texture* out[2], int* w, int* h, bool smooth) {
	return textures_from(s, out, w, h, smooth);
}

void ui_free_image(SDL_Texture* tex[2]) {
	for (int v = 0; v < 2; ++v) {
		if (tex[v]) SDL_DestroyTexture(tex[v]);
		tex[v] = NULL;
	}
}

static bool file_there(const char* p) {
	FILE* f = fopen(p, "rb");
	if (f) fclose(f);
	return f != NULL;
}

/* The player's own logo for the game: <asset_dir>/logos/<CODE>.png|.bmp|.jpg|.webp. */
static bool own_logo(const Config* c, const char* code, char* path, size_t n) {
	const char* exts[] = { "png", "bmp", "jpg", "jpeg", "webp" };
	for (int i = 0; i < 5; ++i) {
		snprintf(path, n, "%s/logos/%.8s.%s", c->assetDir, code, exts[i]);
		if (file_there(path)) return true;
	}
	return false;
}

/* A name's title: lower case, cut at its first "(" or "[" (the type info:
 * region, revision, dump flags), spaces at its end dropped. */
static void title_key(const char* name, size_t len, char* out, size_t n) {
	size_t o = 0;
	for (size_t i = 0; i < len && name[i] && name[i] != '(' && name[i] != '[' && o + 1 < n; ++i)
		out[o++] = (char) SDL_tolower((unsigned char) name[i]);
	while (o > 0 && (out[o - 1] == ' ' || out[o - 1] == '_')) --o;
	out[o] = 0;
}

/* logo_folder's image files, listed once (and again when it changes). */
static struct {
	char dir[512];
	time_t mtime;
	char** names;
	int n;
} logoDir;

static void logo_dir_list(const char* dir) {
	struct stat st;
	if (stat(dir, &st) != 0) st.st_mtime = 0;
	if (logoDir.names && !strcmp(logoDir.dir, dir) && logoDir.mtime == st.st_mtime) return;
	for (int i = 0; i < logoDir.n; ++i) free(logoDir.names[i]);
	free(logoDir.names);
	logoDir.names = NULL, logoDir.n = 0;
	snprintf(logoDir.dir, sizeof(logoDir.dir), "%s", dir);
	logoDir.mtime = st.st_mtime;
	DIR* d = opendir(dir);
	if (!d) return;
	int cap = 0;
	struct dirent* e;
	while ((e = readdir(d))) {
		const char* dot = strrchr(e->d_name, '.');
		if (!dot || (strcasecmp(dot, ".png") && strcasecmp(dot, ".jpg") && strcasecmp(dot, ".jpeg") && strcasecmp(dot, ".webp"))) continue;
		if (logoDir.n == cap) {
			cap = cap ? cap * 2 : 256;
			char** nn = realloc(logoDir.names, sizeof(char*) * cap);
			if (!nn) break;
			logoDir.names = nn;
		}
		char* name = strdup(e->d_name);
		if (name) logoDir.names[logoDir.n++] = name;
	}
	closedir(d);
}

/* A scraped logo: in logo_folder, the image whose name is the ROM
 * file's, whatever type info either has: "Game Name (USA).png",
 * "Game Name.jpg" and "Game Name-marquee.png" all go with
 * "Game Name (USA) (Rev 1).gba". Best first: the ROM's whole name, then
 * the same title, then the title with -marquee / -wheel / -logo, then with
 * any other -suffix; PNG or WebP before JPG (they can be transparent); then by name. */
static bool scraped_logo(const Config* c, const char* rom, char* path, size_t n) {
	if (!c->logoFolder[0] || !rom || !rom[0]) return false;
	const char* base = strrchr(rom, '/');
	base = base ? base + 1 : rom;
	const char* rdot = strrchr(base, '.');
	size_t rlen = rdot && rdot != base ? (size_t) (rdot - base) : strlen(base);
	char rkey[512];
	title_key(base, rlen, rkey, sizeof(rkey));
	size_t klen = strlen(rkey);
	if (!klen) return false;
	logo_dir_list(c->logoFolder);
	int best = -1, bestScore = 1 << 30;
	for (int i = 0; i < logoDir.n; ++i) {
		const char* f = logoDir.names[i];
		const char* fdot = strrchr(f, '.');
		size_t flen = (size_t) (fdot - f);
		char fkey[512];
		title_key(f, flen, fkey, sizeof(fkey));
		int rank;
		if (flen == rlen && !strncasecmp(f, base, rlen)) rank = 0;
		else if (!strcmp(fkey, rkey)) rank = 1;
		else if (!strncmp(fkey, rkey, klen) && (fkey[klen] == '-' || fkey[klen] == '_' || fkey[klen] == '.')) {
			const char* tail = fkey + klen + 1;
			rank = !strcmp(tail, "marquee") || !strcmp(tail, "wheel") || !strcmp(tail, "logo") ? 2 : 3;
		} else continue;
		int score = rank * 2 + (strcasecmp(fdot, ".png") && strcasecmp(fdot, ".webp") ? 1 : 0); /* PNG and WebP can be transparent */
		if (score < bestScore || (score == bestScore && strcmp(f, logoDir.names[best]) < 0)) best = i, bestScore = score;
	}
	if (best < 0) return false;
	snprintf(path, n, "%s/%s", c->logoFolder, logoDir.names[best]);
	return true;
}

/* A pixel unlike the background: any alpha, or, in a JPEG (no alpha to cut
 * by), a colour away from its top-left corner's (JPEG noise allowed for). */
static bool drawn_px(const uint8_t* p, const uint8_t* bg) {
	if (!bg) return p[3] != 0;
	return abs(p[0] - bg[0]) > 24 || abs(p[1] - bg[1]) > 24 || abs(p[2] - bg[2]) > 24;
}

/* What's drawn, the rest cut away: a PNG's transparent padding, or a
 * JPEG's plain border (its background inside the logo's box stays). A PNG
 * with no transparency is kept whole: its background is the logo's. */
static SDL_Surface* trim_alpha(SDL_Surface* s, bool jpeg) {
	uint8_t corner[4];
	memcpy(corner, s->pixels, 4);
	const uint8_t* bg = jpeg ? corner : NULL;
	int x0 = s->w, y0 = s->h, x1 = -1, y1 = -1;
	for (int y = 0; y < s->h; ++y) {
		const uint8_t* row = (const uint8_t*) s->pixels + (size_t) y * s->pitch;
		for (int x = 0; x < s->w; ++x) {
			if (!drawn_px(row + x * 4, bg)) continue;
			if (x < x0) x0 = x;
			if (x > x1) x1 = x;
			if (y < y0) y0 = y;
			y1 = y;
		}
	}
	if (x1 < 0 || (x0 == 0 && y0 == 0 && x1 == s->w - 1 && y1 == s->h - 1)) return s;
	SDL_Surface* t = SDL_CreateRGBSurfaceWithFormat(0, x1 - x0 + 1, y1 - y0 + 1, 32, SDL_PIXELFORMAT_RGBA32);
	if (!t) return s;
	for (int y = 0; y < t->h; ++y)
		memcpy((uint8_t*) t->pixels + (size_t) y * t->pitch, (const uint8_t*) s->pixels + (size_t) (y0 + y) * s->pitch + (size_t) x0 * 4, (size_t) t->w * 4);
	SDL_FreeSurface(s);
	return t;
}

/* s resampled to w x h: each output pixel the average of the source pixels
 * it covers (weighted by alpha, so transparent edges don't darken), or the
 * nearest one when it's enlarged. RGBA32 in and out. */
SDL_Surface* ui_resample(const SDL_Surface* s, int w, int h) {
	SDL_Surface* o = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_RGBA32);
	if (!o) return NULL;
	rgba_resample(s->pixels, s->w, s->h, s->pitch, o->pixels, w, h, o->pitch); /* (rgba.c) */
	return o;
}

/* A screen of two lines on every screen (a start-up that would otherwise look
 * like a hang); not in the regression tests (SNESDS_SYNC). */
void ui_notice(const char* title, const char* line) {
	if (getenv("SNESDS_SYNC") && atoi(getenv("SNESDS_SYNC"))) return;
	ui_events(); /* (keeps the system from thinking the app has hung) */
	ui_clear();
	for (int scr = 0; scr < nScreens; ++scr) {
		look_notice(scr, title, line);
	}
	ui_present();
	ui_events();
}

/* s (freed) at w x h: sharp (logo_scale) */
SDL_Surface* ui_logo_sized(SDL_Surface* s, int w, int h) {
	uint8_t* px = s && s->pitch == s->w * 4 ? logo_scale(s->pixels, s->w, s->h, w, h) : NULL;
	SDL_FreeSurface(s);
	SDL_Surface* o = px ? SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_RGBA32) : NULL;
	for (int y = 0; o && y < h; ++y) memcpy((uint8_t*) o->pixels + (size_t) y * o->pitch, px + (size_t) y * w * 4, (size_t) w * 4);
	free(px);
	return o;
}

/* states/logos/<CODE>-<rev>.png, made from the game (logo.c) */
SDL_Surface* ui_made_logo(const Config* c, const char* rom, const char* code) {
	uint32_t crc = (uint32_t) strtoul(code, NULL, 16);
	const Profile* p = crc ? profile_find_crc(crc) : NULL;
	char path[1200];
	if (!p || !p->logo.layers || own_logo(c, code, path, sizeof(path)) || scraped_logo(c, rom, path, sizeof(path))) return NULL;
	snprintf(path, sizeof(path), "%s/logos", c->stateDir);
	mkdirs(path);
	snprintf(path, sizeof(path), "%s/logos/%.8s-%d.png", c->stateDir, code, p->logo.rev);
	if (!file_there(path)) {
		logo_request(rom, crc, path);
		return NULL;
	}
	SDL_Surface* s = image_load(path);
	if (!s) {
		fprintf(stderr, "logo: %s can't be read, made again\n", path);
		remove(path);
		logo_request(rom, crc, path);
	}
	return s;
}

/* The game's logo in tex: the player's own file, else a scraped one, else the
 * one made from the game, made no larger than it's ever drawn. */
#define LOGO_MAX_W 640
#define LOGO_MAX_H 256

bool ui_load_logo(const Config* c, const char* rom, const char* code, SDL_Texture* tex[2], int* w, int* h) {
	char path[1200];
	if (!own_logo(c, code, path, sizeof(path)) && !scraped_logo(c, rom, path, sizeof(path))) {
		/* (large and sharp: the lists draw it smaller. A TV's pixels are 7/6 as wide as high) */
		SDL_Surface* s = ui_made_logo(c, rom, code);
		if (!s) return false;
		int k = SDL_max(1, SDL_min(LOGO_MAX_W * 6 / 7 / s->w, LOGO_MAX_H / s->h));
		return textures_from(ui_logo_sized(s, s->w * k * 7 / 6, s->h * k), tex, w, h, true);
	}
	SDL_Surface* img = image_load(path);
	if (!img) {
		fprintf(stderr, "logo: %s can't be read: %s\n", path, image_why(path));
		return false;
	}
	const char* ext = strrchr(path, '.');
	img = trim_alpha(img, ext && (!strcasecmp(ext, ".jpg") || !strcasecmp(ext, ".jpeg")));
	float sc = SDL_min((float) LOGO_MAX_W / img->w, (float) LOGO_MAX_H / img->h);
	if (sc < 1) {
		SDL_Surface* o = ui_resample(img, SDL_max(1, (int) (img->w * sc)), SDL_max(1, (int) (img->h * sc)));
		if (o) SDL_FreeSurface(img), img = o;
	}
	return textures_from(img, tex, w, h, true);
}

void ui_screenshot(const char* path) {
	View* v = &views[0];
	int w, h;
	SDL_GetRendererOutputSize(v->ren, &w, &h);
	SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
	if (!s) {
		fprintf(stderr, "screenshot failed: %s\n", SDL_GetError());
		return;
	}
	if (SDL_RenderReadPixels(v->ren, NULL, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch) == 0) {
		SDL_SaveBMP(s, path);
		fprintf(stderr, "screenshot %dx%d -> %s\n", w, h, path);
	} else {
		fprintf(stderr, "screenshot failed: %s\n", SDL_GetError());
	}
	SDL_FreeSurface(s);
}

/* stb_image_write is compiled in logo.c */
int stbi_write_png(char const* filename, int w, int h, int comp, const void* data, int stride_in_bytes);

/* With a window each, SDL's OpenGL ES renderer reads from, and shows, whichever window it drew in last unless
 * something is waiting to be drawn in this one: a point that can't be seen. */
static void touch_ren(SDL_Renderer* ren) {
	if (nViews < 2) return;
	SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
	SDL_SetRenderDrawColor(ren, 0, 0, 0, 0);
	SDL_RenderDrawPoint(ren, 0, 0);
}

bool ui_screenshot_stacked(const char* pngPath) {
	int W = 0, H = 0;
	for (int i = 0; i < nScreens; ++i) {
		W = SDL_max(W, screens[i].rect.w);
		H += screens[i].rect.h;
	}
	if (!W || !H) return false;
	unsigned char* img = calloc((size_t) W * H, 4);
	if (!img) return false;
	bool ok = true;
	int y = 0;
	for (int i = 0; i < nScreens && ok; ++i) {
		SDL_Rect r = screens[i].rect;
		/* ABGR8888 is R, G, B, A in memory: what the PNG writer wants */
		unsigned char* dst = img + (size_t) y * W * 4 + (size_t) (W - r.w) / 2 * 4;
		touch_ren(views[screens[i].view].ren);
		ok = SDL_RenderReadPixels(views[screens[i].view].ren, &r, SDL_PIXELFORMAT_ABGR8888, dst, W * 4) == 0;
		y += r.h;
	}
	for (size_t p = 0; ok && p < (size_t) W * H; ++p) img[p * 4 + 3] = 255;
	if (ok) ok = stbi_write_png(pngPath, W, H, 4, img, W * 4) != 0;
	fprintf(stderr, "screenshot %dx%d -> %s: %s\n", W, H, pngPath, ok ? "ok" : SDL_GetError());
	free(img);
	return ok;
}

void ui_osd(const char* fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(osdText, sizeof(osdText), tr(fmt), ap);
	va_end(ap);
	osdUntil = ticks + 120;
}

void ui_osd_long(const char* fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(osdText, sizeof(osdText), tr(fmt), ap);
	va_end(ap);
	osdUntil = ticks + 300;
}

const char* ui_osd_text(void) {
	return ticks < osdUntil ? osdText : NULL;
}

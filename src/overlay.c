/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* Overlays (overlay.h). The names of the player's files and the way they are
 * chosen follow GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors).
 *
 * A picture is made once, at the screen's own size, and kept as a texture: a
 * frame only copies it, pixel for pixel. What covers nothing of the game's
 * picture is drawn as up to four strips round it, so the middle costs nothing. */
#include "overlay.h"
#include "emu.h"
#include "look.h"
#include "paths.h"
#include "textfont.h"
#include "ui.h"

#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

SDL_Surface* image_load(const char* path);        /* image.c */
const char* image_why(const char* path);
bool image_size(const char* path, int* w, int* h);

#define LARGEST 4096 /* a file's sides, at most */
#define KEPT 6
#define RGB(h) (SDL_Color) { (h) >> 16 & 255, (h) >> 8 & 255, (h) & 255, 255 }

typedef struct {
	char key[200];
	SDL_Texture* tex[2]; /* none: nothing to draw */
	SDL_Rect hole;       /* the game's picture, left alone (w 0: drawn over it too) */
	int w, h;
	unsigned used;
} Kept;
static Kept kept[KEPT];
static unsigned clock_;
static const Config* cfg;
static char base[256];
static char said[2][1400]; /* the last log line about each screen */

static bool is_png(const char* name) {
	size_t n = strlen(name);
	return n > 4 && name[0] != '.' && !strcmp(name + n - 4, ".png");
}
static bool has_png(const char* dir) {
	DIR* d = opendir(dir);
	if (!d) return false;
	bool any = false;
	struct dirent* e;
	while (!any && (e = readdir(d))) any = is_png(e->d_name);
	closedir(d);
	return any;
}
static int by_name(const void* a, const void* b) { return strcasecmp(a, b); }
/* the player's overlays, for the menu: loose files, and folders with PNGs in them */
static void list_own(void) {
	static char names[32][64];
	int n = 0;
	char dir[600], sub[900];
	if (!cfg) return;
	snprintf(dir, sizeof(dir), "%s/overlays", cfg->assetDir);
	DIR* d = opendir(dir);
	struct dirent* e;
	while (d && n < 32 && (e = readdir(d))) {
		if (e->d_name[0] == '.' || !strcmp(e->d_name, "templates")) continue;
		snprintf(sub, sizeof(sub), "%s/%s", dir, e->d_name);
		if (!has_png(sub)) continue; /* (a file, or nothing in it) */
		if (strlen(e->d_name) >= sizeof(names[0])) fprintf(stderr, "overlay: %s left out: a folder's name has at most 63 letters\n", sub);
		else snprintf(names[n++], sizeof(names[0]), "%s", e->d_name);
	}
	if (d) closedir(d);
	qsort(names, (size_t) n, sizeof(names[0]), by_name);
	config_overlay_list(has_png(dir), n, (const char(*)[64]) names);
}

void overlay_forget(void) {
	for (int i = 0; i < KEPT; ++i) ui_free_image(kept[i].tex);
	memset(kept, 0, sizeof(kept));
	list_own();
}
void overlay_setup(const Config* c, const char* name) {
	cfg = c;
	overlay_forget();
	snprintf(base, sizeof(base), "%s", name ? name : "");
	said[0][0] = said[1][0] = 0;
}

static void say(int s, const char* line) {
	if (!strcmp(said[s & 1], line)) return;
	snprintf(said[s & 1], sizeof(said[0]), "%s", line);
	fprintf(stderr, "overlay: %s\n", line);
}

/* "both", or the one screen it's on; the only screen has it whatever that says */
static bool on_screen(int s) {
	if (!cfg || !strcmp(cfg->overlay, "off")) return false;
	if (nScreens < 2) return true;
	return !strcmp(cfg->overlayOn, "both") || !strcmp(cfg->overlayOn, s ? "bottom" : "top");
}

static bool is_own(void) { return !strncmp(cfg->overlay, "own", 3) && (!cfg->overlay[3] || cfg->overlay[3] == '/'); }

/* ---------------------------------------------------------------- SNES DS's own */

/* four: after the two consoles, light and dark. Any goes with either of the menus' looks. */
typedef struct {
	SDL_Color body, line, frame, text, bars;
	bool four; /* the four colors, instead of the bars */
} Style;
static Style style(void) {
	const char* o = cfg->overlay;
	bool named = !strncmp(o, "purple-", 7) || !strncmp(o, "colors-", 7);
	bool four = named ? o[0] == 'c' : look_colors(), dark = named && !strcmp(o + 7, "dark");
	if (dark && four) return (Style) { RGB(0x34373b), RGB(0x5c6066), RGB(0x141517), RGB(0xd6d4cf), RGB(0), true };
	if (dark) return (Style) { RGB(0x36353b), RGB(0x5f5d68), RGB(0x151417), RGB(0xd2cfd7), RGB(0xada4db), false };
	if (four) return (Style) { RGB(0xd6d4cf), RGB(0x818284), RGB(0x3d4145), RGB(0x54565a), RGB(0), true };
	return (Style) { RGB(0xd2cfd7), RGB(0xaba8b2), RGB(0x3f3e45), RGB(0x57555f), RGB(0x5b3a9b), false };
}

typedef struct {
	Uint8* px;
	int pitch, w, h;
} Canvas;

static void blend(Canvas* c, int x, int y, SDL_Color k, int a) {
	if (x < 0 || y < 0 || x >= c->w || y >= c->h || a <= 0) return;
	Uint8* p = c->px + y * c->pitch + x * 4;
	p[0] = (Uint8) ((p[0] * (255 - a) + k.r * a + 127) / 255);
	p[1] = (Uint8) ((p[1] * (255 - a) + k.g * a + 127) / 255);
	p[2] = (Uint8) ((p[2] * (255 - a) + k.b * a + 127) / 255);
}
static void fill(Canvas* c, SDL_Rect r, SDL_Color k) {
	for (int y = SDL_max(0, r.y); y < SDL_min(c->h, r.y + r.h); ++y)
		for (int x = SDL_max(0, r.x); x < SDL_min(c->w, r.x + r.w); ++x) {
			Uint8* p = c->px + y * c->pitch + x * 4;
			p[0] = k.r, p[1] = k.g, p[2] = k.b, p[3] = 255;
		}
}
/* w x h with round ends, smooth edged, centred on cx, cy; a square one is a dot */
static void capsule(Canvas* c, float cx, float cy, float w, float h, SDL_Color k) {
	float r = SDL_min(w, h) / 2, ex = w / 2 - r, ey = h / 2 - r;
	for (int y = (int) (cy - h / 2) - 1; y <= (int) (cy + h / 2) + 1; ++y)
		for (int x = (int) (cx - w / 2) - 1; x <= (int) (cx + w / 2) + 1; ++x) {
			float dx = SDL_max(0.0f, fabsf(x + 0.5f - cx) - ex), dy = SDL_max(0.0f, fabsf(y + 0.5f - cy) - ey);
			float in = r + 0.5f - sqrtf(dx * dx + dy * dy);
			blend(c, x, y, k, (int) (255 * SDL_clamp(in, 0.0f, 1.0f)));
		}
}
/* the text's ink centred on cx, cy; up: turned, read from the bottom up */
static void words(Canvas* c, int cx, int cy, int cap, const char* text, SDL_Color k, bool up) {
	TfBitmap b;
	if (!tf_render(TF_BOLD, cap, text, &b)) return;
	int x0 = b.w, x1 = 0, y0 = b.h, y1 = 0;
	for (int y = 0; y < b.h; ++y)
		for (int x = 0; x < b.w; ++x)
			if (b.alpha[y * b.w + x]) x0 = SDL_min(x0, x), x1 = SDL_max(x1, x + 1), y0 = SDL_min(y0, y), y1 = SDL_max(y1, y + 1);
	int w = x1 - x0, h = y1 - y0;
	for (int y = 0; y < h; ++y)
		for (int x = 0; x < w; ++x) {
			int a = b.alpha[(y0 + y) * b.w + x0 + x];
			if (up) blend(c, cx - h / 2 + y, cy + (w - 1) / 2 - x, k, a);
			else blend(c, cx - w / 2 + x, cy - h / 2 + y, k, a);
		}
	tf_free(&b);
}

/* two bars like the console's switches, or its four colors in a row; along x or down y */
static void accent(Canvas* c, const Style* z, float cx, float cy, float d, bool down) {
	const SDL_Color four[4] = { RGB(0xc93733), RGB(0xf0b92e), RGB(0x1f7f55), RGB(0x3e5bb5) };
	if (z->four) {
		for (int i = 0; i < 4; ++i) {
			float o = (i - 1.5f) * d * 1.75f;
			capsule(c, down ? cx : cx + o, down ? cy + o : cy, d, d, four[i]);
		}
	} else {
		for (int i = 0; i < 2; ++i) {
			float o = (i - 0.5f) * d * 4, l = d * 2.9f;
			capsule(c, down ? cx : cx + o, down ? cy + o : cy, down ? d : l, down ? l : d, z->bars);
		}
	}
}

static SDL_Surface* make_own(int s, SDL_Rect pic) {
	SDL_Rect r = screens[s].rect;
	SDL_Surface* f = SDL_CreateRGBSurfaceWithFormat(0, r.w, r.h, 32, SDL_PIXELFORMAT_RGBA32);
	if (!f) return NULL;
	Canvas c = { f->pixels, f->pitch, r.w, r.h };
	const Style z = style();
	fill(&c, (SDL_Rect) { 0, 0, r.w, r.h }, z.body);
	/* a dark frame against the picture, a softer line outside it */
	int t = SDL_max(2, look_px(s, 4)), t2 = t + SDL_max(1, look_px(s, 2));
	fill(&c, (SDL_Rect) { pic.x - t2, pic.y - t2, pic.w + t2 * 2, pic.h + t2 * 2 }, z.line);
	fill(&c, (SDL_Rect) { pic.x - t, pic.y - t, pic.w + t * 2, pic.h + t * 2 }, z.frame);
	/* the name in the strip with the most room, as small as that asks for */
	int left = pic.x - t2, right = r.w - pic.x - pic.w - t2, top = pic.y - t2, bottom = r.h - pic.y - pic.h - t2;
	int side = SDL_min(left, right), least = SDL_max(12, look_px(s, 14));
	if (side >= least) {
		int cap = SDL_min(look_px(s, 15), side * 38 / 100);
		words(&c, left / 2, r.h / 2, cap, "SNES DS", z.text, true);
		accent(&c, &z, r.w - right / 2.0f, r.h / 2.0f, SDL_min(look_px(s, 11), side * 0.28f), true);
	} else if (SDL_max(top, bottom) >= least) {
		int room = SDL_max(top, bottom), y = bottom >= top ? r.h - room / 2 : room / 2, cap = SDL_min(look_px(s, 15), room * 38 / 100);
		int w = tf_width(TF_BOLD, cap, "SNES DS");
		float d = SDL_min(look_px(s, 11), room * 0.28f), aw = d * 7, x = (r.w - (w + d * 2 + aw)) / 2;
		words(&c, (int) (x + w / 2.0f), y, cap, "SNES DS", z.text, false);
		accent(&c, &z, x + w + d * 2 + aw / 2, (float) y, d, false);
	}
	return f;
}

/* ---------------------------------------------------------------- the player's */

static const char* size_name(const char* mode) { return !strcmp(mode, "integer") ? "whole" : mode; }

/* the n-th name to look for, most specific first; false: no more */
static bool own_name(int n, int s, const char* mode, char* out, size_t size) {
	const char *scr = s ? "bottom" : "top", *z = size_name(mode), *in = cfg->overlay + 3; /* ("" or "/folder") */
	if (!is_own()) return false;
	if (!base[0]) n += 2;
	switch (n) {
	case 0: snprintf(out, size, "%s/overlays%s/%s-%s-%s.png", cfg->assetDir, in, base, scr, z); return true;
	case 1: snprintf(out, size, "%s/overlays%s/%s-%s.png", cfg->assetDir, in, base, scr); return true;
	case 2: snprintf(out, size, "%s/overlays%s/%s-%s.png", cfg->assetDir, in, scr, z); return true;
	case 3: snprintf(out, size, "%s/overlays%s/%s.png", cfg->assetDir, in, scr); return true;
	}
	return false;
}
bool overlay_own_file(int s, const char* mode) {
	char path[1100];
	for (int n = 0; cfg && own_name(n, s, mode, path, sizeof(path)); ++n)
		if (file_exists(path)) return true;
	return false;
}

/* one axis of the scaling: which of the n source pixels make each of the `to`
 * new ones, and how much of each (a triangle as wide as the step, at least 1) */
typedef struct {
	int from, n;
	float* w;
} Tap;
static Tap* taps(int n, int to) {
	float step = (float) n / to, reach = SDL_max(1.0f, step);
	int most = (int) ceilf(reach) * 2 + 2;
	Tap* t = calloc(1, (size_t) to * (sizeof(Tap) + most * sizeof(float)));
	if (!t) return NULL;
	float* w = (float*) (t + to);
	for (int i = 0; i < to; ++i, w += most) {
		float c = (i + 0.5f) * step - 0.5f, sum = 0;
		int a = SDL_clamp((int) ceilf(c - reach), 0, n - 1), b = SDL_clamp((int) floorf(c + reach), a, n - 1);
		t[i] = (Tap) { a, b - a + 1, w };
		for (int k = 0; k < t[i].n; ++k) sum += w[k] = SDL_max(0.0f, 1 - fabsf(a + k - c) / reach);
		if (sum <= 0) w[0] = sum = 1;
		for (int k = 0; k < t[i].n; ++k) w[k] /= sum;
	}
	return t;
}
/* stretched to w x h; the see-through pixels' own color stays out of it */
static SDL_Surface* fitted(SDL_Surface* in, int w, int h) {
	if (in->w == w && in->h == h) return in;
	SDL_Surface* out = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_RGBA32);
	Tap *tx = taps(in->w, w), *ty = taps(in->h, h);
	float* mid = malloc((size_t) w * in->h * 4 * sizeof(float));
	if (out && tx && ty && mid) {
		for (int y = 0; y < in->h; ++y)
			for (int x = 0; x < w; ++x) {
				const Uint8* p = (const Uint8*) in->pixels + y * in->pitch + tx[x].from * 4;
				float v[4] = { 0 };
				for (int k = 0; k < tx[x].n; ++k, p += 4) {
					float a = tx[x].w[k] * p[3];
					v[0] += a * p[0], v[1] += a * p[1], v[2] += a * p[2], v[3] += a;
				}
				memcpy(mid + ((size_t) y * w + x) * 4, v, sizeof(v));
			}
		for (int y = 0; y < h; ++y)
			for (int x = 0; x < w; ++x) {
				float v[4] = { 0 };
				for (int k = 0; k < ty[y].n; ++k) {
					const float* m = mid + ((size_t) (ty[y].from + k) * w + x) * 4;
					for (int j = 0; j < 4; ++j) v[j] += ty[y].w[k] * m[j];
				}
				Uint8* p = (Uint8*) out->pixels + y * out->pitch + x * 4;
				for (int j = 0; j < 3; ++j) p[j] = v[3] > 0 ? (Uint8) SDL_clamp(v[j] / v[3] + 0.5f, 0.0f, 255.0f) : 0;
				p[3] = (Uint8) SDL_clamp(v[3] + 0.5f, 0.0f, 255.0f);
			}
		SDL_FreeSurface(in);
	} else {
		SDL_FreeSurface(in);
		SDL_FreeSurface(out);
		out = NULL;
	}
	free(tx), free(ty), free(mid);
	return out;
}

/* *forGame: the file is this game's own */
static SDL_Surface* load_own(int s, const char* mode, bool* forGame) {
	char path[1100], line[1400];
	const char* where = s ? "bottom" : "top";
	for (int n = 0; own_name(n, s, mode, path, sizeof(path)); ++n) {
		if (!file_exists(path)) continue;
		int w = 0, h = 0;
		if (image_size(path, &w, &h) && (w > LARGEST || h > LARGEST)) {
			fprintf(stderr, "overlay: %s left out: %dx%d, larger than %d\n", path, w, h, LARGEST);
			continue;
		}
		SDL_Surface* f = image_load(path);
		if (!f) {
			fprintf(stderr, "overlay: %s can't be used: %s\n", path, image_why(path));
			continue;
		}
		f = fitted(f, screens[s].rect.w, screens[s].rect.h);
		if (!f) continue;
		snprintf(line, sizeof(line), "%s screen, %s: %s (%dx%d)", where, size_name(mode), path, w, h);
		say(s, line);
		*forGame = base[0] && n < 2;
		return f;
	}
	snprintf(line, sizeof(line), "%s screen, %s: no file of your own that works in %s/overlays%s, SNES DS's own is drawn", where, size_name(mode), cfg->assetDir, cfg->overlay + 3);
	say(s, line);
	return NULL;
}

/* ---------------------------------------------------------------- drawing */

/* the up to four strips of a w x h screen round the hole; how many */
static int strips(int w, int h, SDL_Rect p, SDL_Rect out[4]) {
	const SDL_Rect all[4] = { { 0, 0, w, p.y }, { 0, p.y + p.h, w, h - p.y - p.h }, { 0, p.y, p.x, p.h }, { p.x + p.w, p.y, w - p.x - p.w, p.h } };
	int n = 0;
	for (int i = 0; i < 4; ++i)
		if (all[i].w > 0 && all[i].h > 0) out[n++] = all[i];
	return n;
}
/* the least and most solid pixel in r */
static void solid(const SDL_Surface* f, SDL_Rect r, int* least, int* most) {
	for (int y = r.y; y < r.y + r.h; ++y) {
		const Uint8* p = (const Uint8*) f->pixels + y * f->pitch + r.x * 4 + 3;
		for (int x = 0; x < r.w; ++x, p += 4) *least = SDL_min(*least, *p), *most = SDL_max(*most, *p);
	}
}

static void make(Kept* k, int s, SDL_Rect pic, int h, const char* mode) {
	SDL_Rect r[4];
	int n = strips(screens[s].rect.w, screens[s].rect.h, pic, r);
	bool own = is_own(), forGame = false;
	SDL_Surface* f = own ? load_own(s, mode, &forGame) : NULL;
	k->hole = pic;
	if (f) {
		/* (over the picture too, if the file has something there. Not one for every game
		 * while this game shows fewer lines: its picture is larger than the file's hole) */
		int least = 255, most = 0;
		solid(f, pic, &least, &most);
		if (most && (forGame || h == SNES_H)) k->hole.w = 0;
	} else if (n) {
		f = make_own(s, pic);
	}
	if (!f) return;
	int least = 255, most = 0;
	if (k->hole.w)
		for (int i = 0; i < n; ++i) solid(f, r[i], &least, &most);
	else solid(f, (SDL_Rect) { 0, 0, f->w, f->h }, &least, &most);
	if (!most) { /* (nothing to see) */
		SDL_FreeSurface(f);
		return;
	}
	ui_load_surface(f, k->tex, &k->w, &k->h, false);
	for (int v = 0; v < 2; ++v)
		if (k->tex[v] && least == 255) SDL_SetTextureBlendMode(k->tex[v], SDL_BLENDMODE_NONE);
}

bool overlay_room(int s, int w, int h, const char* mode) {
	SDL_Rect p = ui_image_rect(s, w, h, mode), r = screens[s].rect;
	return SDL_max(r.w - p.w, r.h - p.h) >= 8;
}

void overlay_draw(int s, int w, int h, const char* mode) {
	if (h <= 0 || !on_screen(s)) return;
	SDL_Rect pic = ui_image_rect(s, w, h, mode), scr = screens[s].rect;
	char key[200];
	snprintf(key, sizeof(key), "%s %d %dx%d %s %d,%d %dx%d %d %d", cfg->overlay, s, scr.w, scr.h, mode, pic.x, pic.y, pic.w, pic.h, h, look_colors());
	Kept *k = NULL, *old = &kept[0];
	for (int i = 0; i < KEPT && !k; ++i) {
		if (!strcmp(kept[i].key, key)) k = &kept[i];
		else if (kept[i].used < old->used) old = &kept[i];
	}
	if (!k) {
		k = old;
		ui_free_image(k->tex);
		memset(k, 0, sizeof(*k));
		snprintf(k->key, sizeof(k->key), "%s", key);
		Uint64 t = SDL_GetPerformanceCounter();
		make(k, s, pic, h, mode);
		fprintf(stderr, "overlay: %s made in %.1f ms\n", key, (double) (SDL_GetPerformanceCounter() - t) * 1000 / (double) SDL_GetPerformanceFrequency());
	}
	k->used = ++clock_;
	if (!k->tex[0] && !k->tex[1]) return;
	SDL_Rect r[4] = { { 0, 0, k->w, k->h } };
	int n = k->hole.w ? strips(k->w, k->h, k->hole, r) : 1;
	for (int i = 0; i < n; ++i) ui_image_part(s, k->tex, r[i]);
}

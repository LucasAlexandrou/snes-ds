/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
/* Drawing (see ui.h): rounded boxes, shapes and text. */
#include "ui_int.h"

static void font_text_raw(int screen, int font, int x, int cy, int capPx, const char* text, SDL_Color c, int align);

/* ------------------------------------------------------------ rounded boxes, shapes */

/* Every circle, corner, arrow and star is a white picture made at the very size
 * it is drawn at, and drawn pixel for pixel: a stretched one is blurry. */
typedef struct {
	SDL_Texture* tex;
	int view, shape, w, h, degrees; /* shape SHAPE_COUNT: a disc */
	uint64_t used;
} ShapeEntry;
#define SHAPE_CACHE 64
static ShapeEntry shapeCache[SHAPE_CACHE];
static uint64_t shapeUse;

void disc_drop(void) {
	for (int i = 0; i < SHAPE_CACHE; ++i) {
		if (shapeCache[i].tex) SDL_DestroyTexture(shapeCache[i].tex);
		memset(&shapeCache[i], 0, sizeof(shapeCache[i]));
	}
}

/* For text and shapes: a picture's part to a place of the same size. Anything
 * else is a mistake, and said in the log (tools/test_sharp.py looks for it). */
static void copy_exact(int view, SDL_Texture* t, const SDL_Rect* src, const SDL_Rect* dst) {
	SDL_Rect all = { 0, 0, 0, 0 };
	if (!src) SDL_QueryTexture(t, NULL, NULL, &all.w, &all.h), src = &all;
	static int said;
	if ((src->w != dst->w || src->h != dst->h) && said++ < 20)
		fprintf(stderr, "stretched: a %dx%d picture drawn at %dx%d\n", src->w, src->h, dst->w, dst->h);
	SDL_RenderCopy(views[view].ren, t, src, dst);
}

/* is (x, y), each 0..1, inside the shape? */
static bool shape_has(int shape, float x, float y) {
	if (shape == SHAPE_ARROW) return fabsf(y - 0.5f) <= (1 - x) / 2;
	if (shape == SHAPE_STAR) {
		/* five points: the radius of the edge at this angle */
		float dx = x - 0.5f, dy = y - 0.53f, r = sqrtf(dx * dx + dy * dy);
		float a = fmodf(atan2f(dx, -dy) + 6.2831853f, 1.2566371f), in = 0.21f, out = 0.53f;
		if (a > 0.62831853f) a = 1.2566371f - a;
		/* the line from the tip (out, angle 0) to the notch (in, 36 degrees) */
		float nx = in * sinf(0.62831853f), ny = in * cosf(0.62831853f), px = r * sinf(a), py = r * cosf(a);
		return nx * (py - out) - (ny - out) * px <= 0;
	}
	float dx = x - 0.5f, dy = y - 0.5f;
	return dx * dx + dy * dy <= 0.25f;
}

/* a white picture of a shape turned by degrees, its edges smoothed once */
static SDL_Texture* shape_picture(int view, int shape, int w, int h, int degrees) {
	SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_RGBA32);
	if (!s) return NULL;
	const float a = (float) degrees * 0.017453293f, co = cosf(a), si = sinf(a);
	for (int y = 0; y < h; ++y) {
		for (int x = 0; x < w; ++x) {
			int in = 0; /* of 8 x 8 samples */
			for (int k = 0; k < 64; ++k) {
				float u = (x + (k % 8 + 0.5f) / 8) / w - 0.5f, v = (y + (k / 8 + 0.5f) / 8) / h - 0.5f;
				in += shape_has(shape, u * co + v * si + 0.5f, v * co - u * si + 0.5f);
			}
			((Uint32*) s->pixels)[y * (s->pitch / 4) + x] = SDL_MapRGBA(s->format, 255, 255, 255, (Uint8) (in * 255 / 64));
		}
	}
	SDL_Texture* t = SDL_CreateTextureFromSurface(views[view].ren, s);
	SDL_FreeSurface(s);
	if (t) SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND), SDL_SetTextureScaleMode(t, SDL_ScaleModeNearest);
	return t;
}

static SDL_Texture* shape_texture(int view, int shape, int w, int h, int degrees, SDL_Color c) {
	ShapeEntry* e = &shapeCache[0];
	for (int i = 0; i < SHAPE_CACHE; ++i) {
		ShapeEntry* o = &shapeCache[i];
		if (o->tex && o->view == view && o->shape == shape && o->w == w && o->h == h && o->degrees == degrees) {
			e = o;
			goto found;
		}
		if (o->used < e->used) e = o; /* (the longest unused, or an empty one) */
	}
	if (e->tex) SDL_DestroyTexture(e->tex);
	*e = (ShapeEntry) { shape_picture(view, shape, w, h, degrees), view, shape, w, h, degrees, 0 };
	if (!e->tex) return NULL;
found:
	e->used = ++shapeUse;
	SDL_SetTextureColorMod(e->tex, c.r, c.g, c.b);
	SDL_SetTextureAlphaMod(e->tex, c.a);
	return e->tex;
}

void ui_shape(int screen, int shape, SDL_Rect r, SDL_Color c, int degrees) {
	Screen* s = &screens[screen];
	if (r.w < 1 || r.h < 1) return;
	SDL_Texture* t = shape_texture(s->view, shape, r.w, r.h, degrees, c);
	if (!t) return;
	r.x += s->rect.x, r.y += s->rect.y;
	copy_exact(s->view, t, NULL, &r);
}

void ui_fill_round(int screen, SDL_Rect r, SDL_Color c, int radius) {
	radius = SDL_min(radius, SDL_min(r.w, r.h) / 2);
	if (radius <= 0) {
		ui_fill(screen, r, c);
		return;
	}
	/* the middle as three non-overlapping rects (so translucent fills stay even) */
	ui_fill(screen, (SDL_Rect) { r.x + radius, r.y, r.w - 2 * radius, r.h }, c);
	ui_fill(screen, (SDL_Rect) { r.x, r.y + radius, radius, r.h - 2 * radius }, c);
	ui_fill(screen, (SDL_Rect) { r.x + r.w - radius, r.y + radius, radius, r.h - 2 * radius }, c);
	Screen* s = &screens[screen];
	const int h = radius;
	SDL_Texture* t = shape_texture(s->view, SHAPE_COUNT, h * 2, h * 2, 0, c);
	if (!t) return;
	SDL_Rect src[4] = { { 0, 0, h, h }, { h, 0, h, h }, { 0, h, h, h }, { h, h, h, h } };
	int ox = s->rect.x + r.x, oy = s->rect.y + r.y;
	SDL_Rect dst[4] = { { ox, oy, radius, radius }, { ox + r.w - radius, oy, radius, radius },
		                { ox, oy + r.h - radius, radius, radius }, { ox + r.w - radius, oy + r.h - radius, radius, radius } };
	for (int i = 0; i < 4; ++i) copy_exact(s->view, t, &src[i], &dst[i]);
}

/* ---------------------------------------------------------- text
 * Rasterized by textfont.c, kept as white textures (tinted when drawn), per
 * view; the least recently drawn are dropped when the cache is full. */
typedef struct {
	char* text;
	int view, font, cap;
	SDL_Texture* tex; /* NULL: nothing to draw (empty, or rendering failed) */
	int w, h, baseline, left;
	uint64_t used;
} TextEntry;
#define TEXT_CACHE 256
static TextEntry textCache[TEXT_CACHE];

void text_cache_drop(void) {
	for (int i = 0; i < TEXT_CACHE; ++i) {
		if (textCache[i].tex) SDL_DestroyTexture(textCache[i].tex);
		free(textCache[i].text);
		memset(&textCache[i], 0, sizeof(textCache[i]));
	}
}

static uint64_t textUse;
static int textsMade;

int ui_texts_made(void) { return textsMade; }

static TextEntry* text_entry(int view, int font, int cap, const char* text) {
	TextEntry* slot = NULL;
	for (int i = 0; i < TEXT_CACHE; ++i) {
		TextEntry* e = &textCache[i];
		if (e->text && e->view == view && e->font == font && e->cap == cap && !strcmp(e->text, text)) {
			e->used = ++textUse;
			return e;
		}
		if (!slot || !e->text || (slot->text && e->used < slot->used)) slot = e;
	}
	if (slot->text) {
		if (slot->tex) SDL_DestroyTexture(slot->tex);
		free(slot->text);
	}
	memset(slot, 0, sizeof(*slot));
	slot->text = strdup(text);
	slot->view = view, slot->font = font, slot->cap = cap;
	slot->used = ++textUse;
	TfBitmap b;
	++textsMade;
	if (slot->text && tf_render(font, cap, text, &b)) {
		SDL_Surface* surf = SDL_CreateRGBSurfaceWithFormat(0, b.w, b.h, 32, SDL_PIXELFORMAT_ARGB8888);
		if (surf) {
			for (int y = 0; y < b.h; ++y) {
				Uint32* row = (Uint32*) ((Uint8*) surf->pixels + y * surf->pitch);
				for (int x = 0; x < b.w; ++x) row[x] = ((Uint32) b.alpha[y * b.w + x] << 24) | 0xFFFFFFu;
			}
			slot->tex = SDL_CreateTextureFromSurface(views[view].ren, surf);
			SDL_FreeSurface(surf);
			if (slot->tex) SDL_SetTextureBlendMode(slot->tex, SDL_BLENDMODE_BLEND);
			slot->w = b.w, slot->h = b.h, slot->baseline = b.baseline, slot->left = b.left;
		}
		tf_free(&b);
	}
	return slot;
}

/* Text widths, remembered: measuring Jost text (kerning for every pair of
 * letters) costs real time on the handhelds' small cores, and the same
 * strings are measured every frame (centred labels, wrapped text, the
 * achievement popups fitting their lines). Direct-mapped by hash. */
#define WIDTH_CACHE 1024
static struct {
	uint64_t hash;
	char* text;
	int font, cap, w;
} widthCache[WIDTH_CACHE];

static int text_width(int font, int capPx, const char* text) {
	uint64_t h = 1469598103934665603ull ^ (uint64_t) (font * 131 + capPx);
	for (const unsigned char* p = (const unsigned char*) text; *p; ++p) h = (h ^ *p) * 1099511628211ull;
	unsigned slot = (unsigned) (h ^ (h >> 32)) % WIDTH_CACHE;
	if (widthCache[slot].text && widthCache[slot].hash == h && widthCache[slot].font == font &&
	    widthCache[slot].cap == capPx && !strcmp(widthCache[slot].text, text)) {
		return widthCache[slot].w;
	}
	int w = tf_width(font, capPx, text);
	char* copy = strdup(text);
	if (copy) {
		free(widthCache[slot].text);
		widthCache[slot].hash = h, widthCache[slot].text = copy;
		widthCache[slot].font = font, widthCache[slot].cap = capPx, widthCache[slot].w = w;
	}
	return w;
}

int ui_font_width(int font, int capPx, const char* text) {
	return text_width(font, capPx, tr(text));
}

/* Text as it is: ui_font_text (what the interface says: translated) and
 * ui_title_block (a game's title: the player's own) both end here. */
static void font_text_raw(int screen, int font, int x, int cy, int capPx, const char* text, SDL_Color c, int align) {
	if (!text || !text[0] || capPx <= 0) return;
	Screen* s = &screens[screen];
	TextEntry* e = text_entry(s->view, font, capPx, text);
	if (!e->tex) return;
	int w = align < 0 ? 0 : text_width(font, capPx, text);
	int left = align < 0 ? x : align > 0 ? x - w : x - w / 2;
	/* capitals centred on cy */
	SDL_Rect dst = { s->rect.x + left - e->left, s->rect.y + cy + capPx / 2 - e->baseline, e->w, e->h };
	SDL_SetTextureColorMod(e->tex, c.r, c.g, c.b);
	SDL_SetTextureAlphaMod(e->tex, c.a);
	copy_exact(s->view, e->tex, NULL, &dst);
}

void ui_font_text(int screen, int font, int x, int cy, int capPx, const char* text, SDL_Color c, int align) {
	font_text_raw(screen, font, x, cy, capPx, tr(text), c, align);
}

/* the same for text not to be translated (a language's own name, a line kept in English) */
void ui_font_text_as_is(int screen, int font, int x, int cy, int capPx, const char* text, SDL_Color c, int align) {
	font_text_raw(screen, font, x, cy, capPx, text, c, align);
}

int ui_font_width_as_is(int font, int capPx, const char* text) {
	return text_width(font, capPx, text);
}

/* The language changed (i18n_set): the pictures and widths of the old text are
 * dropped, and the fonts the new language's script needs are the fallbacks. */
void ui_language_changed(void) {
	text_cache_drop();
	for (int i = 0; i < WIDTH_CACHE; ++i) {
		free(widthCache[i].text);
		memset(&widthCache[i], 0, sizeof(widthCache[i]));
	}
	tf_fallback_for_script(i18n_script());
}

void ui_title_block(int screen, SDL_Rect area, const char* text, int capMax, SDL_Color c) {
	if (!text || !text[0] || area.w <= 0 || area.h <= 0) return;
	/* one line if it fits at a good size, else the break that leaves the
	 * longer line shortest ("Tactics Ogre: / The Knight of Lodis") */
	char one[256], two[2][256];
	snprintf(one, sizeof(one), "%s", text);
	int best = -1, bestW = 0;
	for (int i = 1; one[i]; ++i) {
		if (one[i] != ' ') continue;
		snprintf(two[0], sizeof(two[0]), "%.*s", i, one);
		int w = SDL_max(text_width(TF_BOLD, 100, two[0]), text_width(TF_BOLD, 100, one + i + 1));
		if (best < 0 || w < bestW) best = i, bestW = w;
	}
	/* a subtitle after a colon goes on its own line */
	const char* colon = strstr(one, ": ");
	if (colon) {
		best = (int) (colon - one) + 1;
		snprintf(two[0], sizeof(two[0]), "%.*s", best, one);
		bestW = SDL_max(text_width(TF_BOLD, 100, two[0]), text_width(TF_BOLD, 100, one + best + 1));
	}
	int oneW = text_width(TF_BOLD, 100, one);
	/* capitals at most capMax, a line's width at most the area's; two lines
	 * need 3.2 capitals of height */
	int capOne = SDL_min(capMax, SDL_min(area.w * 100 / SDL_max(1, oneW), area.h * 10 / 18));
	int capTwo = best < 0 ? 0 : SDL_min(capMax, SDL_min(area.w * 100 / SDL_max(1, bestW), area.h * 10 / 32));
	int cx = area.x + area.w / 2, cy = area.y + area.h / 2;
	if (capOne >= capTwo * 9 / 10 || best < 0) {
		font_text_raw(screen, TF_BOLD, cx, cy, capOne, one, c, 0);
		return;
	}
	snprintf(two[0], sizeof(two[0]), "%.*s", best, one);
	snprintf(two[1], sizeof(two[1]), "%s", one + best + 1);
	int gap = capTwo * 8 / 10;
	font_text_raw(screen, TF_BOLD, cx, cy - (capTwo + gap) / 2, capTwo, two[0], c, 0);
	font_text_raw(screen, TF_BOLD, cx, cy + (capTwo + gap) / 2, capTwo, two[1], c, 0);
}

/* Line breaking: a Latin word is one piece, a Chinese character (with the closing punctuation that
 * may not start a line after it, and an opening mark with the character it opens) is one piece. */
static int utf8_cp(const char* p, int* len) {
	unsigned char c = (unsigned char) p[0];
	int n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4, cp = n == 1 ? c : c & (0xFF >> (n + 1));
	for (int i = 1; i < n; ++i) {
		if (!p[i]) { n = i; break; }
		cp = cp << 6 | (p[i] & 0x3F);
	}
	*len = n;
	return cp;
}

static bool cp_cjk(int cp) { return (cp >= 0x2E80 && cp <= 0xA4CF) || (cp >= 0xF900 && cp <= 0xFAFF) || (cp >= 0xFE30 && cp <= 0xFE4F) || (cp >= 0xFF00 && cp <= 0xFFEF); }

static bool cp_no_start(int cp) { /* closing and sentence punctuation, which stays with the character before */
	switch (cp) {
		case 0x3001: case 0x3002: case 0xFF0C: case 0xFF0E: case 0xFF1A: case 0xFF1B: case 0xFF1F: case 0xFF01: case 0xFF09:
		case 0x3009: case 0x300B: case 0x300D: case 0x300F: case 0x3011: case 0x2026: case 0x2014: case 0xFF05: case 0x30FC:
		case 0x201D: case 0x2019: case 0x00B7: case 0x203A:
		/* Japanese: the long-vowel mark, the middle dot and the small kana stay with the kana before them */
		case 0x30FB: case 0x3041: case 0x3043: case 0x3045: case 0x3047: case 0x3049: case 0x3063: case 0x3083: case 0x3085:
		case 0x3087: case 0x308E: case 0x30A1: case 0x30A3: case 0x30A5: case 0x30A7: case 0x30A9: case 0x30C3: case 0x30E3:
		case 0x30E5: case 0x30E7: case 0x30EE: case 0x301C:
			return true;
	}
	return false;
}

static bool cp_no_end(int cp) { /* opening marks, which stay with the character after */
	return cp == 0xFF08 || cp == 0x3008 || cp == 0x300A || cp == 0x300C || cp == 0x300E || cp == 0x3010 || cp == 0x201C || cp == 0x2018;
}

static int piece_end(const char* p, int n) {
	int len, cp = utf8_cp(p + n, &len);
	int e = n;
	if (cp_cjk(cp) || cp_no_end(cp)) {
		e = n + len;
		while (p[e]) { /* closing marks join; an opening mark needs the next character too */
			int l2, c2 = utf8_cp(p + e, &l2);
			if (cp_no_start(c2)) e += l2;
			else if (cp_no_end(cp) && cp_cjk(c2) && e == n + len) { e += l2; cp = 0; }
			else break;
		}
		return e;
	}
	while (p[e] && p[e] != ' ') {
		int l2, c2 = utf8_cp(p + e, &l2);
		if (e > n && cp_cjk(c2) && !cp_no_start(c2)) break; /* a Latin word ends where Chinese starts */
		e += l2;
	}
	return e;
}

static int wrap_impl(int screen, int font, int x, int y, int width, int capPx, int lineH, const char* text, SDL_Color c, bool draw) {
	char line[512];
	const char* p = tr(text); /* (the lines below are drawn as they are) */
	while (*p) {
		/* as many words as fit */
		int n = 0, fit = 0;
		while (p[n]) {
			int e = piece_end(p, n);
			if (e >= (int) sizeof(line)) break;
			memcpy(line, p, e);
			line[e] = 0;
			if (fit && text_width(font, capPx, line) > width) break;
			fit = e;
			n = e;
			while (p[n] == ' ') ++n;
		}
		if (!fit) fit = n ? n : (int) strlen(p);
		snprintf(line, sizeof(line), "%.*s", fit, p);
		if (draw) font_text_raw(screen, font, x, y + lineH / 2, capPx, line, c, -1);
		y += lineH;
		p += fit;
		while (*p == ' ') ++p;
	}
	return y;
}

int ui_font_wrap(int screen, int font, int x, int y, int width, int capPx, const char* text, SDL_Color c) {
	return wrap_impl(screen, font, x, y, width, capPx, capPx * 2, text, c, true);
}

int ui_font_wrap_lines(int screen, int font, int x, int y, int width, int capPx, int lineH, const char* text, SDL_Color c, bool draw) {
	return wrap_impl(screen, font, x, y, width, capPx, lineH, text, c, draw);
}

/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
#include "look.h"
#include "i18n.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RGB(h) { (h) >> 16 & 255, (h) >> 8 & 255, (h) & 255, 255 }
static const LookPal pals[2] = {
	{ .body = RGB(0xd2cfd7), .header = RGB(0xaba8b2), .headerText = RGB(0x2b2a30), .sep = RGB(0xb5b2bd), .bar = RGB(0x3f3e45),
	  .barText = RGB(0xf1f0f3), .text = RGB(0x2b2a30), .dim = RGB(0x57555f), .sel = RGB(0x5b3a9b), .selText = RGB(0xffffff), .accent = RGB(0xada4db) },
	{ .body = RGB(0xd6d4cf), .header = RGB(0x818284), .headerText = RGB(0xffffff), .sep = RGB(0xbdbbb6), .bar = RGB(0x3d4145),
	  .barText = RGB(0xf1f0f3), .text = RGB(0x26292c), .dim = RGB(0x54565a), .sel = RGB(0x3d4145), .selText = RGB(0xffffff), .accent = RGB(0x818284) },
};
static const SDL_Color WHITE = RGB(0xffffff), INK = RGB(0x26292c);
static const SDL_Color C_RED = RGB(0xc93733), C_YELLOW = RGB(0xf0b92e), C_GREEN = RGB(0x1f7f55), C_BLUE = RGB(0x3e5bb5);
static int look;

void look_set(const char* id) { look = id && !strcmp(id, "colors"); }
bool look_colors(void) { return look == 1; }
const LookPal* look_pal(void) { return &pals[look]; }

float look_u(int scr) {
	SDL_Rect r = screens[scr].rect;
	return SDL_max(0.25f, SDL_min(r.w / 640.0f, r.h / 480.0f));
}
int look_px(int scr, float v) { return (int) lroundf(v * look_u(scr)); }
float look_w(int scr) { return screens[scr].rect.w / look_u(scr); }
float look_h(int scr) { return screens[scr].rect.h / look_u(scr); }
SDL_Rect look_rect(int scr, float x, float y, float w, float h) {
	int x0 = look_px(scr, x), y0 = look_px(scr, y);
	return (SDL_Rect) { x0, y0, look_px(scr, x + w) - x0, look_px(scr, y + h) - y0 };
}
static bool in(SDL_Rect r, int x, int y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }

/* ---------------------------------------------------------------- text */

static int cap_of(int scr, float size) { return SDL_max(4, (int) lroundf(size * 0.7f * look_u(scr))); }

float look_text_w(int scr, int font, float size, const char* text) { return ui_font_width(font, cap_of(scr, size), text) / look_u(scr); }

void look_text_raw(int scr, int font, float x, float cy, float size, const char* text, SDL_Color c, int align, float maxW) {
	if (!text || !*text) return;
	int cap = cap_of(scr, size), room = look_px(scr, maxW);
	char cut[400];
	if (maxW > 0) {
		int w = ui_font_width_as_is(font, cap, text);
		if (w > room) {
			int least = SDL_max(4, cap * 72 / 100);
			cap = SDL_max(least, cap * room / w);
			while (cap > least && ui_font_width_as_is(font, cap, text) > room) --cap;
			w = ui_font_width_as_is(font, cap, text);
			if (w > room) {
				/* still too long: cut at a whole character, from about where it should end */
				size_t n = SDL_min(strlen(text), sizeof(cut) - 4), len = n;
				n = SDL_min(n, len * (size_t) room / (size_t) w + 3);
				for (;;) {
					while (n > 0 && ((unsigned char) text[n] & 0xC0) == 0x80) --n;
					size_t k = n;
					while (k > 0 && text[k - 1] == ' ') --k;
					snprintf(cut, sizeof(cut), "%.*s...", (int) k, text);
					if (n == 0 || ui_font_width_as_is(font, cap, cut) <= room) break;
					--n;
				}
				text = cut;
			}
		}
	}
	ui_font_text_as_is(scr, font, look_px(scr, x), look_px(scr, cy), cap, text, c, align);
}
void look_text(int scr, int font, float x, float cy, float size, const char* text, SDL_Color c, int align, float maxW) {
	if (text) look_text_raw(scr, font, x, cy, size, tr(text), c, align, maxW);
}

float look_wrap(int scr, int font, float x, float y, float w, float size, const char* text, SDL_Color c, bool draw) {
	if (!text || !*text) return y;
	int cap = cap_of(scr, size), lead = look_px(scr, size * 1.35f), y0 = look_px(scr, y);
	return ui_font_wrap_lines(scr, font, look_px(scr, x), y0, look_px(scr, w), cap, lead, text, c, draw) / look_u(scr);
}

/* ---------------------------------------------------------------- the parts */

void look_body(int scr) {
	SDL_Rect r = screens[scr].rect;
	ui_fill(scr, (SDL_Rect) { 0, 0, r.w, r.h }, look_pal()->body);
}

void look_box(int scr, SDL_Rect r, SDL_Color c) {
	if (look) ui_fill_round(scr, r, c, look_px(scr, 8));
	else ui_fill(scr, r, c);
}

void look_header(int scr, const char* left, const char* right) {
	const LookPal* p = look_pal();
	float w = look_w(scr);
	ui_fill(scr, look_rect(scr, 0, 0, w, LOOK_HEAD), p->header);
	float rw = right ? SDL_min(look_text_w(scr, TF_SEMI, 22, right), w * 0.5f) : 0;
	look_text(scr, TF_BOLD, 26, LOOK_HEAD / 2, 24, left, p->headerText, -1, w - 52 - (right ? rw + 20 : 0));
	if (right) look_text(scr, TF_SEMI, w - 26, LOOK_HEAD / 2, 22, right, p->headerText, 1, rw + 1);
}

static SDL_Rect tab_rect(int scr, int n, int t) {
	float w = look_w(scr) / n;
	return look_rect(scr, w * t, 0, w, LOOK_HEAD);
}
void look_tabs(int scr, const char* const* names, int n, int cur) {
	const SDL_Color own[4] = { C_RED, C_YELLOW, C_GREEN, C_BLUE };
	const LookPal* p = look_pal();
	float w = look_w(scr) / n;
	for (int t = 0; t < n; ++t) {
		SDL_Rect r = tab_rect(scr, n, t);
		bool on = t == cur;
		SDL_Color bg = p->header, ink = p->headerText;
		if (on) bg = look ? own[t & 3] : p->sel, ink = look && (t & 3) == 1 ? INK : WHITE;
		ui_fill(scr, r, bg);
		if (!on && look) ui_fill(scr, look_rect(scr, w * t, LOOK_HEAD - 7, w, 7), own[t & 3]);
		if (!on && !look && t < n - 1) ui_fill(scr, (SDL_Rect) { r.x + r.w - SDL_max(1, look_px(scr, 1)), r.y, SDL_max(1, look_px(scr, 1)), r.h }, p->sep);
		look_text(scr, on ? TF_BOLD : TF_SEMI, w * t + w / 2, LOOK_HEAD / 2 - (!on && look ? 2 : 0), 24, names[t], ink, 0, w - 16);
	}
}
int look_tab_at(int scr, int n, int x, int y) {
	for (int t = 0; t < n; ++t)
		if (in(tab_rect(scr, n, t), x, y)) return t;
	return -1;
}

void look_button(int scr, float cx, float cy, float d, int glyph, bool onSel) {
	static const char* const letters[4] = { "A", "B", "X", "Y" };
	if (glyph > LG_Y) return;
	const LookPal* p = look_pal();
	SDL_Color bg, ink = WHITE;
	if (look) {
		const SDL_Color c[4] = { C_RED, C_YELLOW, C_BLUE, C_GREEN };
		bg = c[glyph];
		if (glyph == LG_B) ink = INK;
	} else if (onSel) {
		bg = WHITE, ink = p->sel;
	} else {
		bg = glyph <= LG_B ? p->sel : p->accent;
		if (glyph > LG_B) ink = p->text;
	}
	int r = SDL_max(3, look_px(scr, d / 2)), x = look_px(scr, cx), y = look_px(scr, cy), ring = SDL_max(1, look_px(scr, 2));
	if (!onSel) ui_fill_round(scr, (SDL_Rect) { x - r - ring, y - r - ring, (r + ring) * 2, (r + ring) * 2 }, (SDL_Color) { 255, 255, 255, 71 }, r + ring);
	ui_fill_round(scr, (SDL_Rect) { x - r, y - r, r * 2, r * 2 }, bg, r);
	/* (an even height sits in the middle of the circle to the pixel) */
	ui_font_text_as_is(scr, TF_BOLD, x, y, (cap_of(scr, d * 20 / 30) + 1) / 2 * 2, letters[glyph], ink, 0);
}

/* ---------------------------------------------------------------- rows */

int look_vis(int scr) { return SDL_max(2, (int) ((look_h(scr) - LOOK_HEAD - LOOK_BAR) / LOOK_ROW)); }

void look_keep(int scr, LookList* l) {
	int vis = look_vis(scr) - l->pinned, n = l->n - l->pinned, s = l->sel - l->pinned;
	if (s >= 0) {
		if (s < l->top) l->top = s;
		if (s >= l->top + vis) l->top = s - vis + 1;
	}
	l->top = SDL_clamp(l->top, 0, SDL_max(0, n - vis));
}
void look_move(int scr, LookList* l, int dir) {
	if (l->n < 1) return;
	l->sel = (l->sel + dir + l->n) % l->n;
	if (l->sel < l->pinned) l->top = 0;
	look_keep(scr, l);
}

static int slot_of(int scr, const LookList* l, int i) {
	if (i < l->pinned) return i;
	int s = i - l->top;
	return s < l->pinned || s >= look_vis(scr) ? -1 : s;
}
bool look_row_rect(int scr, const LookList* l, int i, SDL_Rect* r) {
	int s = slot_of(scr, l, i);
	if (s < 0 || i >= l->n) return false;
	*r = look_rect(scr, 0, LOOK_HEAD + s * LOOK_ROW, look_w(scr), LOOK_ROW);
	return true;
}

/* where the last drawing put the selected row's arrows (for touch) */
static SDL_Rect arrowL, arrowR;

void look_row(int scr, const LookList* l, int i, const LookRow* row) {
	int s = slot_of(scr, l, i);
	if (s < 0) return;
	const LookPal* p = look_pal();
	bool sel = i == l->sel;
	float w = look_w(scr), y = LOOK_HEAD + s * LOOK_ROW, cy = y + LOOK_ROW / 2;
	if (sel && look) {
		ui_fill_round(scr, look_rect(scr, 12, y + 2, w - 24, LOOK_ROW - 4), p->sel, look_px(scr, 8));
	} else if (sel) {
		ui_fill(scr, look_rect(scr, 0, y, w, LOOK_ROW), p->sel);
		ui_fill(scr, look_rect(scr, 0, y, 12, LOOK_ROW), p->accent);
	} else if (!look || i == l->pinned - 1) {
		SDL_Rect r = look_rect(scr, 0, y, w, LOOK_ROW);
		int h = SDL_max(1, look_px(scr, i == l->pinned - 1 ? 2 : 1));
		ui_fill(scr, (SDL_Rect) { 0, r.y + r.h - h, r.w, h }, i == l->pinned - 1 ? p->header : p->sep);
	}
	SDL_Color ink = sel ? p->selText : p->text, soft = sel ? p->selText : p->dim;
	float left = 28 + row->indent, right = w - (look ? 26 : 24);
	if (sel) arrowL = arrowR = (SDL_Rect) { 0, 0, 0, 0 };
	if (sel && row->action) {
		float aw = SDL_min(look_text_w(scr, TF_SEMI, 24, row->action), 190);
		look_text(scr, TF_SEMI, right, cy, 24, row->action, p->selText, 1, aw + 1);
		look_button(scr, right - aw - 8 - 15, cy, 30, LG_A, true);
		right -= aw + 8 + 30 + 14;
	}
	const char* label = row->raw ? row->label : tr(row->label);
	int lf = sel ? TF_BOLD : TF_SEMI;
	float lw = ui_font_width_as_is(lf, cap_of(scr, 28), label) / look_u(scr);
	if (row->value && *row->value) {
		bool arr = sel && row->arrows;
		float ar = arr ? 24 : 0, room = right - left - ar * 2 - 20;
		float vmax = SDL_max(room * 0.45f, room - lw), vw = SDL_min(look_text_w(scr, TF_BODY, 24, row->value), vmax);
		float vr = right - ar;
		if (arr) {
			SDL_Color ac = p->selText;
			ac.a = 191;
			ui_shape(scr, SHAPE_ARROW, look_rect(scr, right - 13, cy - 8, 13, 16), ac, 0);
			ui_shape(scr, SHAPE_ARROW, look_rect(scr, vr - vw - ar, cy - 8, 13, 16), ac, 180);
			arrowR = look_rect(scr, right - 13 - 12, y, 13 + 24, LOOK_ROW);
			arrowL = look_rect(scr, vr - vw - ar - 16, y, 13 + 24, LOOK_ROW);
		}
		look_text(scr, TF_BODY, vr, cy, 24, row->value, ink, 1, vw + 1);
		right = vr - vw - ar - 16;
	}
	if (row->tag) {
		float tw = look_text_w(scr, TF_SEMI, 17, row->tag);
		SDL_Rect b = look_rect(scr, right - tw - 16, cy - 13, tw + 16, 26);
		ui_fill_round(scr, b, sel ? (SDL_Color) { 255, 255, 255, 48 } : p->header, look ? look_px(scr, 6) : 0);
		look_text(scr, TF_SEMI, right - 8, cy, 17, row->tag, sel ? p->selText : p->headerText, 1, 0);
		right -= tw + 16 + 10;
	}
	if (row->star) {
		ui_shape(scr, SHAPE_STAR, look_rect(scr, right - 24, cy - 13, 24, 24), sel ? p->selText : look ? C_YELLOW : p->sel, 0);
		right -= 24 + 12;
	}
	(void) soft;
	look_text_raw(scr, lf, left, cy, 28, label, ink, -1, right - left);
}

void look_scrollbar(int scr, const LookList* l) {
	int vis = look_vis(scr) - l->pinned, n = l->n - l->pinned;
	if (n <= vis) return;
	const LookPal* p = look_pal();
	float w = look_w(scr), y = LOOK_HEAD + l->pinned * LOOK_ROW + 4, h = vis * LOOK_ROW - 8, bw = 6, x = w - 9;
	SDL_Color track = p->header;
	track.a = 150;
	ui_fill_round(scr, look_rect(scr, x, y, bw, h), track, look ? look_px(scr, bw / 2) : 0);
	float bh = SDL_max(28, h * vis / n), by = y + (h - bh) * l->top / (n - vis);
	bool under = !look && l->sel >= l->pinned; /* (the thumb may cross the selected row: its strip's colour shows on both) */
	ui_fill_round(scr, look_rect(scr, x, by, bw, bh), under ? p->bar : p->dim, look ? look_px(scr, bw / 2) : 0);
}

int look_list_touch(LookList* l, const Pointer* p, int* side) {
	int scr = p->screen;
	*side = 0;
	if (p->kind == 1) {
		l->press = -1, l->dragged = false, l->touching = false;
		for (int i = 0; i < l->n; ++i) {
			SDL_Rect r;
			if (!look_row_rect(scr, l, i, &r) || !in(r, p->x, p->y)) continue;
			l->press = i, l->onSelected = l->sel == i, l->sel = i;
			l->touching = true, l->dragY = p->y, l->dragTop = l->top;
		}
	} else if (p->kind == 3 && l->touching) {
		int rh = SDL_max(1, look_px(scr, LOOK_ROW)), dy = l->dragY - p->y;
		if (abs(dy) > rh / 3) l->dragged = true;
		if (l->dragged) {
			int most = SDL_max(0, l->n - l->pinned - (look_vis(scr) - l->pinned));
			l->top = SDL_clamp(l->dragTop + (int) lroundf((float) dy / rh), 0, most);
		}
	} else if (p->kind == 2 && l->touching) {
		l->touching = false;
		SDL_Rect r;
		if (l->dragged) {
			/* (the selection stays with what's on screen) */
			int first = l->top + l->pinned, last = SDL_min(l->n - 1, l->top + look_vis(scr) - 1);
			if (l->sel >= l->pinned) l->sel = SDL_clamp(l->sel, first, last);
		} else if (look_row_rect(scr, l, l->press, &r) && in(r, p->x, p->y)) {
			*side = in(arrowL, p->x, p->y) ? -1 : in(arrowR, p->x, p->y) ? 1 : 0;
			return l->press;
		}
	}
	return -1;
}

/* ---------------------------------------------------------------- the button bar */

static struct { SDL_Rect r; int btn; } hintZone[2][12];
static int hintZones[2];
static char message[240];
static Uint32 messageAt;

void look_message(const char* text) {
	snprintf(message, sizeof(message), "%s", text);
	messageAt = SDL_GetTicks();
}
const char* look_message_now(void) {
	return message[0] && SDL_GetTicks() - messageAt < 2500 ? message : NULL;
}

static float glyph_w(int g) { return g == LG_LR ? 27 * 2 + 5 : g == LG_START ? 60 : g == LG_SELECT ? 68 : 30; }
static void zone(int scr, SDL_Rect r, int btn) {
	if (hintZones[scr] >= 12) return;
	hintZone[scr][hintZones[scr]].r = r;
	hintZone[scr][hintZones[scr]++].btn = btn;
}
static void pill(int scr, float x, float cy, float w, const char* text) {
	ui_fill_round(scr, look_rect(scr, x, cy - 13, w, 26), (SDL_Color) RGB(0x6d6c74), look_px(scr, 13));
	look_text_raw(scr, TF_BOLD, x + w / 2, cy, 17, text, WHITE, 0, 0);
}
static void draw_glyph(int scr, float x, float cy, int g) {
	if (g <= LG_Y) {
		look_button(scr, x + 15, cy, 30, g, false);
	} else if (g == LG_PAD) {
		SDL_Color c = RGB(0x8d8c94);
		ui_fill_round(scr, look_rect(scr, x + 11, cy - 13, 8, 26), c, look_px(scr, 2));
		ui_fill_round(scr, look_rect(scr, x + 2, cy - 4, 26, 8), c, look_px(scr, 2));
	} else if (g == LG_LR) {
		pill(scr, x, cy, 27, "L");
		pill(scr, x + 32, cy, 27, "R");
	} else {
		pill(scr, x, cy, glyph_w(g), g == LG_START ? "START" : "SELECT");
	}
}

void look_bar(int scr, const LookHint* h, int n, const char* msg) {
	const LookPal* p = look_pal();
	float w = look_w(scr), y = look_h(scr) - LOOK_BAR, cy = y + LOOK_BAR / 2;
	SDL_Rect bar = look_rect(scr, 0, y, w, LOOK_BAR);
	bar.h = screens[scr].rect.h - bar.y;
	ui_fill(scr, bar, p->bar);
	hintZones[scr] = 0;
	if (msg && *msg) {
		if (look_text_w(scr, TF_SEMI, 22, msg) <= w - 48) {
			look_text(scr, TF_SEMI, w / 2, cy, 22, msg, p->barText, 0, 0);
		} else {
			float size = 19, room = w - 48;
			float mh = look_wrap(scr, TF_SEMI, 0, 0, room, size, msg, p->barText, false);
			while (mh > LOOK_BAR - 8 && size > 13) size -= 1, mh = look_wrap(scr, TF_SEMI, 0, 0, room, size, msg, p->barText, false);
			look_wrap(scr, TF_SEMI, 24, cy - mh / 2, room, size, msg, p->barText, true);
		}
		return;
	}
	float size = 22, total = 0;
	for (;; size -= 1) {
		total = 0;
		for (int i = 0; i < n; ++i) total += glyph_w(h[i].glyph) + 8 + look_text_w(scr, TF_SEMI, size, h[i].word);
		if (total + 14 * (n - 1) <= w - 40 || size <= 14) break;
	}
	float margin = SDL_min(24, SDL_max(12, (w - total - 14 * (n - 1)) / 2));
	float gap = n > 1 ? (w - margin * 2 - total) / (n - 1) : 0, x = margin;
	if (n > 1 && gap > 60) gap = 60, x = (w - total - gap * (n - 1)) / 2; /* (few: together in the middle) */
	if (n == 1) x = (w - total) / 2;
	for (int i = 0; i < n; ++i) {
		float gw = glyph_w(h[i].glyph), tw = look_text_w(scr, TF_SEMI, size, h[i].word);
		draw_glyph(scr, x, cy, h[i].glyph);
		look_text(scr, TF_SEMI, x + gw + 8, cy, size, h[i].word, p->barText, -1, 0);
		static const int btn[] = { B_A, B_B, B_X, B_Y, -1, -1, B_START, B_SELECT };
		float half = SDL_min(gap, 24) / 2;
		if (h[i].glyph == LG_LR) {
			zone(scr, look_rect(scr, x - half, y, half + 29.5f, LOOK_BAR), B_L);
			zone(scr, look_rect(scr, x + 29.5f, y, 29.5f + 8 + tw + half, LOOK_BAR), B_R);
		} else if (btn[h[i].glyph] >= 0) {
			zone(scr, look_rect(scr, x - half, y, gw + 8 + tw + half * 2, LOOK_BAR), btn[h[i].glyph]);
		}
		x += gw + 8 + tw + gap;
	}
}

bool look_bar_touch(const Pointer* p) {
	if (p->y < look_px(p->screen, look_h(p->screen) - LOOK_BAR)) return false;
	if (p->kind == 1)
		for (int i = 0; i < hintZones[p->screen]; ++i)
			if (in(hintZone[p->screen][i].r, p->x, p->y)) ui_tap_button(hintZone[p->screen][i].btn);
	return p->kind == 1;
}

/* ---------------------------------------------------------------- others */

void look_notice(int scr, const char* title, const char* line) {
	const LookPal* p = look_pal();
	float w = look_w(scr), h = look_h(scr);
	look_body(scr);
	look_text(scr, TF_BOLD, w / 2, h / 2 - 18, 30, title, p->text, 0, w - 60);
	if (line && *line) look_text(scr, TF_BODY, w / 2, h / 2 + 24, 22, line, p->dim, 0, w - 60);
}

SDL_Rect look_sign(int scr, float x, float y, const char* text, bool centred, int font, float size) {
	float h = size * 2, w = SDL_min(look_text_w(scr, font, size, text), look_w(scr) - 32 - size) + size;
	SDL_Rect r = centred ? look_rect(scr, x - w / 2, y - h / 2, w, h) : look_rect(scr, x, y - h, w, h);
	look_box(scr, r, look_pal()->bar);
	look_text(scr, font, (centred ? x - w / 2 : x) + size / 2, centred ? y : y - h / 2, size, text, look_pal()->barText, -1, w - size + 1);
	return r;
}

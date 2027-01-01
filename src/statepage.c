/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
#include "statepage.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "emu.h"
#include "i18n.h"
#include "look.h"
#include "statepic.h"
#include "textfont.h"

typedef struct {
	char path[1024], name[60], when[60];
	bool there, tried, has;
	SDL_Texture *game[2], *second[2];
} Entry;
static Entry e[13];
static LookList list;
static int page;

static void drop(Entry* x) {
	ui_free_image(x->game);
	ui_free_image(x->second);
	x->tried = x->has = false;
}
void statepage_forget(void) {
	for (int i = 0; i < 13; ++i) drop(&e[i]);
}
int statepage_now(void) { return page; }
void statepage_close(void) {
	statepage_forget();
	page = SP_CLOSED;
}

static void when_text(time_t at, char* out, size_t n) {
	struct tm t, now;
	time_t s = time(NULL);
	localtime_r(&at, &t);
	localtime_r(&s, &now);
	static const char* const mon[12] = { N_("Jan"), N_("Feb"), N_("Mar"), N_("Apr"), N_("May"), N_("Jun"), N_("Jul"), N_("Aug"), N_("Sep"), N_("Oct"), N_("Nov"), N_("Dec") };
	if (t.tm_year != now.tm_year) snprintf(out, n, tr("%s %d, %d"), tr(mon[t.tm_mon]), t.tm_mday, t.tm_year + 1900);
	else snprintf(out, n, tr("%s %d, %d:%02d %s"), tr(mon[t.tm_mon]), t.tm_mday, (t.tm_hour + 11) % 12 + 1, t.tm_min, t.tm_hour < 12 ? tr("AM") : tr("PM"));
}

static time_t add(const char* path, const char* name) {
	struct stat st;
	const bool there = !stat(path, &st);
	if (!there && page == SP_LOAD) return 0;
	Entry* x = &e[list.n++];
	snprintf(x->path, sizeof(x->path), "%s", path);
	snprintf(x->name, sizeof(x->name), "%s", name);
	x->there = there;
	if (there) when_text(st.st_mtime, x->when, sizeof(x->when));
	else snprintf(x->when, sizeof(x->when), "%s", tr("Empty"));
	return there ? st.st_mtime : 0;
}

void statepage_open(int what, const GamePaths* p) {
	statepic_finish(); /* (one saved just now) */
	statepage_forget();
	memset(&list, 0, sizeof(list));
	page = what;
	time_t best = 0;
	for (int i = 1; i <= 10; ++i) {
		char name[60];
		snprintf(name, sizeof(name), tr("Slot %d"), i % 10);
		const time_t t = add(p->slot[i % 10], name);
		if (t > best) best = t, list.sel = list.n - 1;
	}
	if (what == SP_LOAD) {
		const int slots = list.n;
		add(p->quick, tr("Quick save"));
		add(p->autoState, tr("Last time"));
		add(p->before, tr("Before starting over"));
		if (!slots) list.sel = 0;
	}
	look_keep(ui_touch_screen(), &list);
	look_message("");
}

static void split(Entry* x) {
	x->tried = true;
	SDL_Surface* all = x->there ? statepic_load(x->path) : NULL;
	if (!all) return;
	for (int i = 0; i < 2; ++i) {
		int w, h;
		SDL_Surface* half = SDL_CreateRGBSurfaceWithFormat(0, SNES_W, SNES_H, 32, all->format->format);
		if (!half) break;
		SDL_SetSurfaceBlendMode(all, SDL_BLENDMODE_NONE);
		SDL_BlitSurface(all, &(SDL_Rect) { 0, i * SNES_H, SNES_W, SNES_H }, half, NULL);
		x->has = ui_load_surface(half, i ? x->second : x->game, &w, &h, true) && (i == 0 || x->has);
	}
	SDL_FreeSurface(all);
}

static void picture(int scr, SDL_Texture* const* t, SDL_Rect r, SDL_Color edge) {
	const int b = SDL_max(1, look_px(scr, 1.5f));
	ui_fill(scr, (SDL_Rect) { r.x - b, r.y - b, r.w + 2 * b, r.h + 2 * b }, edge);
	ui_image(scr, t, SNES_W, SNES_H, "stretch", &r);
}

void statepage_draw(int scr) {
	const LookPal* p = look_pal();
	look_body(scr);
	look_header(scr, page == SP_SAVE ? "Save" : "Load", NULL);
	/* one is read a frame, the selected first, so the page is up at once */
	if (list.n && !e[list.sel].tried) split(&e[list.sel]);
	else {
		for (int i = 0; i < list.n; ++i) {
			SDL_Rect r;
			if (e[i].tried || !look_row_rect(scr, &list, i, &r)) continue;
			split(&e[i]);
			break;
		}
	}
	for (int i = 0; i < list.n; ++i) {
		Entry* x = &e[i];
		LookRow o = { .label = x->name, .raw = true, .value = x->when, .indent = 70 };
		if (i == list.sel) o.action = page == SP_SAVE ? "Save" : "Load";
		look_row(scr, &list, i, &o);
		SDL_Rect r;
		if (!look_row_rect(scr, &list, i, &r)) continue;
		SDL_Rect t = look_rect(scr, 28, 0, 56, 46);
		t.y = r.y + (r.h - t.h) / 2;
		if (x->has) picture(scr, x->game, t, i == list.sel ? p->selText : p->sep);
		else {
			SDL_Color c = i == list.sel ? p->selText : p->dim;
			c.a = 60;
			ui_fill(scr, t, c);
		}
	}
	look_scrollbar(scr, &list);
	if (!list.n) look_notice(scr, "Nothing saved yet.", NULL);
	const LookHint h[] = { { LG_PAD, N_("Move") }, { LG_A, page == SP_SAVE ? "Save" : "Load" }, { LG_B, "Back" } };
	look_bar(scr, h, 3, look_message_now());
}

void statepage_draw_top(int scr) {
	if (!list.n) return;
	const LookPal* p = look_pal();
	Entry* x = &e[list.sel];
	const float w = look_w(scr), h = look_h(scr);
	ui_fill(scr, look_rect(scr, 0, 0, w, h + 1), p->body);
	look_header(scr, NULL, NULL);
	look_text_raw(scr, TF_BOLD, 26, LOOK_HEAD / 2, 24, x->name, p->headerText, -1, w * 0.5f);
	look_text_raw(scr, TF_SEMI, w - 26, LOOK_HEAD / 2, 22, x->when, p->headerText, 1, w * 0.45f);
	const float pw = (w - 26 * 2 - 16) / 2, ph = pw * SNES_H / SNES_W, y = LOOK_HEAD + (h - LOOK_HEAD - ph) / 2;
	if (x->has) {
		picture(scr, x->game, look_rect(scr, 26, y, pw, ph), p->sep);
		picture(scr, x->second, look_rect(scr, 26 + pw + 16, y, pw, ph), p->sep);
	} else if (x->tried) {
		const char* say = !x->there ? N_("Nothing is saved here yet.") : N_("This one has no picture: an older SNES DS saved it. It gets one when you load it.");
		const float th = look_wrap(scr, TF_BODY, 0, 0, w - 120, 24, say, p->text, false);
		look_wrap(scr, TF_BODY, 60, LOOK_HEAD + (h - LOOK_HEAD - th) / 2, w - 120, 24, say, p->text, true);
	}
}

static const char* chosen(int i, const char** label) {
	if (i < 0 || i >= list.n) return NULL;
	*label = e[i].name;
	return e[i].path;
}
const char* statepage_buttons(const char** label) {
	static int held[2];
	const int scr = ui_touch_screen();
	for (int k = 0; k < 2; ++k) {
		held[k] = btnNow[k ? B_DOWN : B_UP] ? held[k] + 1 : 0;
		if (held[k] == 1 || (held[k] > 20 && held[k] % 4 == 0)) look_message(""), look_move(scr, &list, k ? 1 : -1);
	}
	if (btn_pressed(B_B)) statepage_close();
	else if (btn_pressed(B_A)) return chosen(list.sel, label);
	return NULL;
}
const char* statepage_touch(const Pointer* p, const char** label) {
	int side;
	const int i = look_list_touch(&list, p, &side);
	return i >= 0 && list.onSelected ? chosen(i, label) : NULL; /* (selected first, seen, then tapped again) */
}

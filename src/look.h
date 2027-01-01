/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* The menus' look: two sets of colours, after the two SNES consoles (Settings
 * > Display > Look), and the parts every menu is made of: a header or a row
 * of tabs, rows, and a bar that says what each button does. Everything is laid
 * out for a 640x480 screen and scaled to the screen it's on. */
#ifndef LOOK_H
#define LOOK_H

#include "ui.h"

void look_set(const char* id); /* "purple" or "colors" */
bool look_colors(void);        /* the four-color one */

typedef struct {
	SDL_Color body, header, headerText, sep, bar, barText, text, dim, sel, selText, accent;
} LookPal;
const LookPal* look_pal(void);

/* 640x480 units: the scale, the screen's size in them, a rectangle in pixels */
float look_u(int scr);
int look_px(int scr, float v);
float look_w(int scr);
float look_h(int scr);
SDL_Rect look_rect(int scr, float x, float y, float w, float h);

/* Text, `size` a font size in units, its capitals centred on cy; made smaller,
 * then cut with "...", to fit maxW (0: as it is). Translated; look_text_raw not. */
void look_text(int scr, int font, float x, float cy, float size, const char* text, SDL_Color c, int align, float maxW);
void look_text_raw(int scr, int font, float x, float cy, float size, const char* text, SDL_Color c, int align, float maxW);
float look_text_w(int scr, int font, float size, const char* text);
/* wrapped, its first line's top at y, lines 1.35 sizes apart; the y below it. draw false: only measures */
float look_wrap(int scr, int font, float x, float y, float w, float size, const char* text, SDL_Color c, bool draw);

#define LOOK_HEAD 60.0f /* the header's height */
#define LOOK_ROW 58.0f
#define LOOK_BAR 72.0f  /* the button bar's */

void look_body(int scr);
void look_header(int scr, const char* left, const char* right);
/* a row of tabs in the header's place (at most four); look_tab_at: the one at x, y, or -1 */
void look_tabs(int scr, const char* const* names, int n, int cur);
int look_tab_at(int scr, int n, int x, int y);

/* A row. value: at the right; arrows: it can be changed (shown when selected);
 * action: what A does here, beside an A button when selected; tag: a small
 * label before the value; star: a favorite's star. raw: the label isn't
 * translated (a file's name). */
typedef struct {
	const char* label;
	const char* value;
	const char* action;
	const char* tag;
	bool arrows, star, raw;
	float indent; /* the label starts that much further right (a picture is there) */
} LookRow;

/* A list of rows on the screen, between the header and the button bar. The
 * first `pinned` rows stay where they are, the others scroll under them. */
typedef struct {
	int n, pinned, sel, top;
	int press, dragY, dragTop; /* touch */
	bool dragged, touching;
	bool onSelected; /* the row was the selected one before this touch */
} LookList;
int look_vis(int scr);                        /* rows a screen shows */
void look_keep(int scr, LookList* l);         /* scrolls to the selected row */
void look_move(int scr, LookList* l, int dir); /* up / down a row, round at the ends */
/* where row i is now; false: scrolled away */
bool look_row_rect(int scr, const LookList* l, int i, SDL_Rect* r);
void look_row(int scr, const LookList* l, int i, const LookRow* row);
void look_scrollbar(int scr, const LookList* l);
/* A touch: a finger down selects a row, dragged it scrolls, lifted it returns
 * the row (else -1); *side: -1 on the left arrow, 1 on the right one, else 0 */
int look_list_touch(LookList* l, const Pointer* p, int* side);

/* The bar at the bottom: what the buttons do now, or (msg) a message instead
 * for a moment. A touch on a hint presses its button (look_bar_touch: true
 * when it was one). */
enum { LG_A, LG_B, LG_X, LG_Y, LG_PAD, LG_LR, LG_START, LG_SELECT };
typedef struct {
	int glyph;
	const char* word;
} LookHint;
void look_bar(int scr, const LookHint* h, int n, const char* msg);
bool look_bar_touch(const Pointer* p);
void look_message(const char* text); /* shown in the bar for 2.5 s ("" takes it away) */
const char* look_message_now(void);

/* a button: a disc with its letter, d across, centred on cx, cy */
void look_button(int scr, float cx, float cy, float d, int glyph, bool onSel);
/* a dark box with rounded corners or square ones, as the look has them */
void look_box(int scr, SDL_Rect r, SDL_Color c);
/* centred lines on the plain background (a wait, a notice) */
void look_notice(int scr, const char* title, const char* line);
/* a small dark sign with a text, its bottom left or its centre at x, y */
SDL_Rect look_sign(int scr, float x, float y, const char* text, bool centred, int font, float size);

#endif

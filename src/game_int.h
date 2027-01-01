/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* One play session: the game, its second screen, the quick bar and the pause
 * menu. The quick bar and the loop's shape are GBA DS's game.c.
 * What the files of game.h (game*.c) share between them; for nobody else. */
#ifndef GAME_INT_H
#define GAME_INT_H

#include "game.h"
#include "clocks.h"
#include "emu.h"
#include "hotkeys.h"
#include "i18n.h"
#include "library.h"
#include "logo.h"
#include "look.h"
#include "overlay.h"
#include "paths.h"
#include "platform.h"
#include "profiles.h"
#include "ra.h"
#include "record.h"
#include "report.h"
#include "reportpage.h"
#include "screen2.h"
#include "sound.h"
#include "statepage.h"
#include "statepic.h"
#include "textfont.h"
#include "trace.h"
#include "ui.h"
#include <dirent.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

/* The pause menu: four tabs of rows. Game holds actions; Display, Controls
 * and Speed the settings (config.c config_page), under a first row that says
 * which games a change is for: this one (states/<game>.cfg) or all of them
 * (states/prefs.cfg). */
enum MenuItem { M_SETTING, M_SCOPE, M_RESUME, M_SAVE, M_LOAD, M_ACH, M_RESTART, M_LIBRARY, M_SHOT, M_REPORT, M_EXIT };
enum { TB_GAME, TB_DISPLAY, TB_CONTROLS, TB_SPEED, TB_COUNT };
#define MENU_ROWS 24
typedef struct {
	int item;        /* M_* */
	const char* key; /* M_SETTING: which */
} MenuRow;
enum { G_NONE, G_TRACK, G_DONE, G_BTN, G_PIN };

/* game.c */
extern Config* gameCfg;
extern Emu emu;
extern GamePaths gp;
extern const Profile* prof;
extern Screen2* s2;
double now_s(void);
extern double fps, speedPct;
extern bool menuOpen;
extern bool pacedFallback;
extern const char* romPath;
bool state_save(const char* path);
bool state_load(const char* path);
const char* load_failed(void);
void quick_save(void);
bool quick_load(void);
void restart_game(void);
void buttons_setup(void);
void pacing_update(void);
void rewind_setup(void);
extern bool shotPending;
extern bool reportPending;
extern ReportWants reportWants;
void record_setting(const Setting* st);
/* game_menu.c */
extern bool achOpen;
extern Config uniCfg;
void draw_menu(void);
void save_prefs(void);
void swap_screens(void);
void set_shader(int sh);
void close_ach(void);
void menu_layout_sync(void);
void open_menu(void);
void game_keys_reload(void);
void menu_rows(bool fromLibrary);
bool menu_touch(const Pointer* p, enum GameExit* exitTo);
bool menu_buttons(bool justOpened, enum GameExit* exitTo);
/* game_bar.c */
extern bool barOpen;
extern float barShown;
extern Uint32 barSince;
extern int barGesture;
void bar_close(void);
void bar_toggle(void);
void clock_text(char* out, size_t n);
void draw_bar(void);
extern int hintState;
bool hint_showing(void);
void hint_dismiss(void);
void draw_hint(void);
extern int rewindBox;
extern bool ffBox;
void draw_rewind(void);
bool rewind_showing(void);
bool play_touch(const Pointer* p);
/* game_draw.c */
typedef struct {
	uint32_t game[SNES_W * SNES_H];   /* rows from y0 on */
	uint32_t second[SNES_W * SNES_H];
	int y0, y1;       /* the lines of the game's picture its screen shows */
	bool empty;       /* the second screen has nothing of its own behind the HUD */
	int freeY0, freeY1; /* the lines the HUD leaves then */
	bool have, secondNew;
	unsigned pictures; /* screen2_pictures of `second` */
	int white, black; /* over the second screen (screen2_fade) */
} ShownState;
extern ShownState shown;
extern int gameTexH;
extern uint32_t logoGen;
extern bool singleShowsMap;
void take_pictures(void);
void save_thumb(void);
int game_screen(void);
extern bool texAll;
extern bool redrawSecond;
void free_textures(void);
void upload(void);
void logo_drop(void);
void logo_load(void);
void rebuild_textures(void);
const char* profile_title_or(const char* base);
void draw_picture(int s, bool second);
extern double secondDrawn;
void draw_game(void);
void take_screenshot(void);

#endif

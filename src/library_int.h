/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* What the files of library.h (library*.c) share between them; for nobody else. */
#ifndef LIBRARY_INT_H
#define LIBRARY_INT_H

#include "library.h"
#include "logo.h"
#include "trace.h"
#include "paths.h"
#include "profiles.h"
#include "i18n.h"
#include "look.h"
#include "overlay.h"
#include "ui.h"
#include "emu.h"
#include "platform.h"
#include "hotkeys.h"
#include "fileutil.h"
#include "romfile.h"
#include "mapper.h"
#include "ra.h"
#include "report.h"
#include "clocks.h"
#include "game.h"
#include <ctype.h>
#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <math.h>
#include <sys/resource.h>
#include <sys/syscall.h>

typedef struct {
	char path[1024];
	char name[160];
	char code[9]; /* the ROM's CRC32 in hex, or "--------": no profile's game (emu.h) */
	bool supported;
	bool fav;            /* a favorite: listed first, whatever the sort */
	long long played;    /* when it was last started (seconds), 0: never */
} GameEntry;
/* Favorites and when each game was last played, kept by ROM path in
 * <state_dir>/favorites.txt (one path a line) and played.txt ("seconds path"
 * a line). They stay when a game isn't listed for a while (Supported / All,
 * a folder that's away). The list's order: favorites first, then A to Z or
 * the most recently played first (the ones never played after them, A to Z),
 * by library_sort. */
typedef struct {
	char path[1024];
	bool fav;
	long long played;
} Mark;
/* ------------------------------------------------------------ settings
 * A page of categories, each a page of rows. Most rows are config.c's
 * settings, in the pause menu's order; a change is kept in states/prefs.cfg,
 * for all games (a game's own values are for the pause menu). The others
 * (their ids start with '@') are below. */
enum { SP_HOME = -1, SP_GAMES, SP_DISPLAY, SP_CONTROLS, SP_SPEED, SP_SYSTEM, SP_ABOUT, SP_COUNT };

/* library.c */
void set_view(const Config* cfg);
void save_library_cfg(const Config* cfg);
/* library_scan.c */
extern GameEntry* libGames;
extern int nGames, capGames;
extern int sortMode;
Mark* mark_find(const char* path, bool create);
void marks_save(const Config* cfg);
void sort_games(const Config* cfg);
const Profile* game_profile(const char* code);
bool library_changed(const Config* cfg);
void scan(Config* cfg);
/* library_settings.c */
extern LookList setList, setHomeList;
extern bool setRescan;
void page_open(int page);
void draw_settings(const Config* cfg, int scr);
void draw_settings_top(const Config* cfg, int scr);
extern bool homeCarried;
bool home_released(void);
bool key_repeat(int b);
bool settings_input(Config* cfg, int scr);

#endif

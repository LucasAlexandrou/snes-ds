/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
#ifndef PATHS_H
#define PATHS_H

#include "config.h"

#include <stdbool.h>
#include <stddef.h>

typedef struct {
	char base[256];       /* ROM file name without extension */
	char sav[1024];       /* battery save (next to the ROM unless save_dir is set) */
	char savBackup[1024]; /* where the one found there is copied before it's first written */
	char quick[1024];     /* the quick bar's save state (and HOME + R1 / L1) */
	char slot[10][1024];  /* the pause menu's save states, slots 0 to 9 */
	char autoState[1024]; /* written on exit, loaded on launch */
	char before[1024];    /* the one kept when the game was started over */
	char thumb[1024];     /* last game frame, for the library */
	char settings[1024];  /* this game's own settings, over the others: <state_dir>/<game>.cfg */
} GamePaths;

void game_paths(const Config* cfg, const char* rom, GamePaths* out);
bool file_exists(const char* path);
void mkdirs(const char* path);

/* key = value files (snes-dual.cfg's form): one key's value (the last line
 * with it), and setting one key, the file's other lines kept (header: the
 * first line of a new file) */
bool kv_get(const char* file, const char* key, char* out, size_t n);
bool kv_set(const char* file, const char* key, const char* val, const char* header);

/* SNES DS's data folder: states/ (settings, save states,
 * thumbnails...), logos/ and screenshots/. By default the app's folder (Linux) or "SNES DS" on the
 * internal storage (Android: defDir). `want` (data_dir) puts it elsewhere;
 * `record` is the file that says where it is now (data_dir_now, written
 * here). When want and the record differ, what's there is moved over (or,
 * if `want` already has SNES DS's data, that's used as it is). On Linux only
 * SNES DS's own folders move (the app folder keeps the program); with
 * `all`, everything in the old folder does (Android) and the emptied folder
 * goes. Writes the folder to use into out. */
void data_dir_setup(const char* defDir, const char* record, const char* want, bool all, char* out, size_t n);
/* what went wrong, for the game list's header ("" if nothing) */
const char* data_dir_note(void);

#endif

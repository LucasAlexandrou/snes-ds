/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* A bug report in one file: reports/<game>-<time>.zip in the data folder, for
 * the player to pass on if they like. Nothing is sent. In it: the last logs,
 * the settings, pictures, the version and the device; if the player has them
 * put in, this session's recording, and the battery save with a save state.
 * Never the game, an account's name, password or token, or a folder's name
 * that could be a person's. */
#ifndef SNESDS_REPORT_H
#define SNESDS_REPORT_H

#include <stdbool.h>
#include <stddef.h>

#include "config.h"

typedef struct {
	const char *name, *path; /* in the zip; on the card */
	bool text;               /* cleaned (report_clean) */
} ReportFile;
/* game: its file's name, or NULL; about: more lines for about.txt. out: where
 * it went, from the data folder on */
bool report_make(const Config* cfg, const char* game, const char* about, const ReportFile* files, int n, char* out, size_t size);

/* The text without what could say who wrote it: lines that set an account, the
 * secrets themselves wherever they are (a NULL ends them), the user's name in a
 * path, mail addresses. Allocated. */
char* report_clean(const char* text, const char* const* secrets);

#endif

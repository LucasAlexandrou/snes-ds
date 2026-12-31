/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
#ifndef LIBRARY_H
#define LIBRARY_H

#include "config.h"

#include <stdbool.h>
#include <stddef.h>

/* Shows the game list (rescanned from cfg->romDir every time it opens).
 * Returns true with the chosen ROM in outPath, or false to quit the app. */
bool library_run(Config* cfg, char* outPath, size_t outSize);
/* The first-run language question: whether this build asks it, and the screen itself,
 * shown until the player keeps a language (cfg->languageAsked false: a first install). */
bool library_language_ask_built(void);
void library_language_ask(Config* cfg);

/* Show ROM path: the game's path on a band that ends at y (look.h's units) on screen scr; where the
 * band starts (y when it's off) */
float library_rom_path_band(const Config* cfg, int scr, const char* path, float y);

#endif

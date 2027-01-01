/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* Each save state's picture: both screens as it was saved, a PNG beside it
 * (<state>.png). The state's own file is as it always was. A mark after the
 * PNG's end says which state it's of: one written over without its picture
 * (by an older version) doesn't show a wrong one. */
#ifndef SNESDS_STATEPIC_H
#define SNESDS_STATEPIC_H

#include <SDL.h>
#include <stdbool.h>
#include <stdint.h>

/* The pictures are copied and written in the background, after the state is.
 * game: lines y0 to y1 of it; both SNES_W wide, in the textures' order
 * (ABGR8888). missing: only if the state has none yet */
void statepic_write(const char* state, const uint32_t* game, int y0, int y1, const uint32_t* second, bool missing);
/* waits for it (before a state is written over, and at a game's end) */
void statepic_finish(void);
/* the state's picture, 256x448, the game over its second screen; NULL: it has none */
SDL_Surface* statepic_load(const char* state);

#endif

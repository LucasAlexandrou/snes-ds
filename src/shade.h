/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
/* How a game's picture is enlarged to its place on the screen: sharp at any
 * size with no shimmer, with an optional LCD or CRT pattern (config.h SH_*,
 * Settings > Display > Shader), by one small shader on SDL's own OpenGL ES 2
 * context. On any other renderer shade_run gives NULL and the caller draws
 * the picture plainly. */
#ifndef SHADE_H
#define SHADE_H

#include "config.h"

#include <SDL.h>
#include <stdbool.h>

/* whether ren can run them (the first call sets it up and logs it) */
bool shade_ready(SDL_Renderer* ren);

/* src (w x h) enlarged to dw x dh: a texture owned by this module, kept until
 * the slot's next call, or NULL. slot: which of the frame's pictures it is (the
 * screen it goes on), so the two screens' don't replace each other's. strength:
 * the pattern's, 0 to 100. */
#define SHADE_SLOTS 2
SDL_Texture* shade_run(SDL_Renderer* ren, SDL_Texture* src, int w, int h, int dw, int dh, int shader, int strength, int slot);

/* ren is about to be destroyed: forget what was made for it */
void shade_forget(SDL_Renderer* ren);

#endif

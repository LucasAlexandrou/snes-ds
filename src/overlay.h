/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* What's drawn round a game's picture where it leaves room on its screen
 * (Display > Overlay): SNES DS's own, or the player's PNGs. After GBA DS's
 * overlays (its bezel.c and game.c): the same file names and rules. */
#ifndef OVERLAY_H
#define OVERLAY_H

#include "config.h"

#include <stdbool.h>

/* the settings to follow and the game's name ("" for none): its own files come first */
void overlay_setup(const Config* c, const char* base);
/* drops every picture made and lists the player's again; the next draw reads the files anew */
void overlay_forget(void);
/* over screen s, round a w x h picture shown in this mode (ui_image_rect) */
void overlay_draw(int s, int w, int h, const char* mode);
/* does a w x h picture shown in this mode leave room on screen s? */
bool overlay_room(int s, int w, int h, const char* mode);
/* does screen s have a file of the player's for this mode? */
bool overlay_own_file(int s, const char* mode);

#endif

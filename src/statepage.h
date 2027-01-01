/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* The pause menu's Save and Load pages: the game's save states, each with its
 * picture and when it was made, and the chosen one's two screens on the other
 * screen. */
#ifndef SNESDS_STATEPAGE_H
#define SNESDS_STATEPAGE_H

#include "paths.h"
#include "ui.h"

enum { SP_CLOSED, SP_SAVE, SP_LOAD };
void statepage_open(int what, const GamePaths* p); /* the newest slot selected */
void statepage_close(void);
int statepage_now(void); /* SP_* */
void statepage_forget(void); /* the renderer's pictures are gone: read again */

void statepage_draw(int screen);
void statepage_draw_top(int screen); /* the selected state, over the dimmed game */
/* A chosen state's file (*label: its name), or NULL; B closes the page */
const char* statepage_buttons(const char** label);
const char* statepage_touch(const Pointer* p, const char** label);

#endif

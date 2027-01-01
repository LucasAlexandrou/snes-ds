/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* The pause menu's Bug report page: what goes in, said and chosen. */
#ifndef SNESDS_REPORTPAGE_H
#define SNESDS_REPORTPAGE_H

#include <stdbool.h>

#include "ui.h"

typedef struct {
	bool recording, saves; /* put in */
} ReportWants;

void reportpage_open(bool recorded); /* there's a recording of this session */
void reportpage_close(void);
bool reportpage_now(void);
void reportpage_draw(int screen);
void reportpage_draw_top(int screen); /* what's in the file */
/* true: make it, with *w; B closes the page */
bool reportpage_buttons(ReportWants* w);
bool reportpage_touch(const Pointer* p, ReportWants* w);

#endif

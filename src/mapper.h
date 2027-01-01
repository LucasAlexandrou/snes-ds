/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
/* The button mapper (Settings > Map Buttons): asks for each button SNES DS
 * uses in turn, by where it is on a GBA-style layout (A the right face
 * button, B the bottom one, X the top, Y the left), and records which raw
 * button, hat or axis of the controller it is. The result is an SDL game
 * controller mapping for that controller, used at once and kept in
 * <state_dir>/controllers.txt (with a comment naming the device and the
 * system), and written to the log so it can be built into
 * dist/gamecontrollerdb.txt for everyone with that device. */
#ifndef SNESDUAL_MAPPER_H
#define SNESDUAL_MAPPER_H

#include "config.h"

void mapper_run(const Config* cfg);
void mapper_device(char* out, size_t n); /* the device and its system, for logs */

#endif

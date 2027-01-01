/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from SNES-DS (github.com/lunasvalle02-design/SNES-DS). */
/* The second screen: what it shows for the game being played (its map, its
 * HUD, its menu), from the game's profile. Kept apart from SDL so the
 * harness can drive it too. */
#ifndef SNESDS_SCREEN2_H
#define SNESDS_SCREEN2_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core.h"
#include "mapcap.h"
#include "profiles.h"

typedef struct Screen2 Screen2;

/* rom is needed for the hidden map core; profile may be NULL */
Screen2* screen2_new(const Profile* p, const uint8_t* rom, size_t romSize, bool mapCapture);
void screen2_free(Screen2* s);

/* around each game frame: before sets the game's layer split for the frame
 * about to run, after collects it and updates the picture */
void screen2_before_frame(Screen2* s, Core* game);
void screen2_after_frame(Screen2* s, Core* game);

/* the picture, 256x224 0xAARRGGBB: the menu while it's up, else the map
 * with the HUD over it where the game has it. Opaque, but for what's left
 * empty when see-through (screen2_set_see_through) */
const uint32_t* screen2_picture(Screen2* s);
/* how often it was made again: while this stays, so does the picture */
unsigned screen2_pictures(Screen2* s);

/* nothing of its own behind the HUD now: no map (a game without one, or
 * before the first capture) and no menu */
bool screen2_empty(Screen2* s);
/* the lines [*y0, *y1) without the HUD: the largest such part, for what is
 * drawn where it's empty. It only ever gets smaller while the HUD is up, so
 * what's there doesn't move about */
void screen2_free_lines(Screen2* s, int* y0, int* y1);
/* see-through: while empty, the picture leaves that space clear (and the
 * HUD's lines half dark), for a background drawn under it */
void screen2_set_see_through(Screen2* s, bool on);

/* the place the game is in behind the HUD and the logo, for a game with a
 * BackdropSpec (off: the plain colour) */
void screen2_set_back(Screen2* s, bool on);
bool screen2_has_back(Screen2* s); /* it has one, of the place the game is in */

/* the game fades its picture to black or white, or back: how much white goes
 * over the second screen, and then how much black, both 0 to 255. Not over
 * the logo alone */
void screen2_fade(Screen2* s, int* white, int* black);

/* the colour (0xRRGGBB) where it has nothing */
void screen2_set_backdrop(Screen2* s, uint32_t rgb);

/* the lines of the game's picture its screen shows now (the profile's
 * gameShowY0/Y1 while its HUD is down here, else all of them) */
void screen2_game_lines(Screen2* s, int* y0, int* y1);

/* map captures so far and their times (ms); false without a map core */
bool screen2_map_stats(Screen2* s, int* count, double* avgMs, double* maxMs);

/* what the second screen has done so far, for the log and the tests */
typedef struct {
	int changes;  /* the title, the map, the dimmed map, the menu: one to another */
	int toTitle;  /* of those, back to the title */
	int hudGaps;  /* no HUD rule for under 2 seconds, with a picture on the HUD's
	               * lines of the game screen (not one that's off, loading) */
	int hudGapFrames;
	int captures[MAPCAP_RESULTS]; /* by MapResult */
} Screen2Counts;
void screen2_counts(Screen2* s, Screen2Counts* out);
/* each change in the log, with why: at most a few at once (0), all (1) */
void screen2_log(Screen2* s, bool all);
/* for tests: a capture is handed over this many frames after it was asked
 * for, no matter how fast this computer is (0: when it's done) */
void screen2_set_delay(Screen2* s, int frames);

/* what the last frame did, for a recording of the session (record.h) */
typedef struct {
	bool asked;  /* for a map capture */
	int handed;  /* the MapResult of one handed over; -1: none */
	int showing; /* 0 the title, 1 the map, 2 the map dimmed, 3 the menu */
	int hudGap;  /* the HUD is back from this many frames on the game's screen */
} Screen2Frame;
void screen2_last_frame(Screen2* s, Screen2Frame* out);
/* for tests: a HUD rule held for the last frame (1), or held on (2); the second screen has a HUD */
int screen2_hud_rule(Screen2* s);
bool screen2_has_hud(Screen2* s);
/* a replay: the next frame asks for a capture, and is handed the one it's
 * waiting for, when these say so and at no other time (handed: the MapResult it got then, or -1) */
void screen2_follow(Screen2* s, bool ask, int handed);

/* what it took since the last call, before and after each frame */
typedef struct {
	double ms, worst; /* in all, and the worst frame's */
	int asks;         /* and of that, copying the game's state for a map capture */
	double askMs, askWorst;
} Screen2Cost;
void screen2_cost(Screen2* s, Screen2Cost* out);

/* the state was swapped under it (a save state was loaded) */
void screen2_reset(Screen2* s);
void screen2_forget_map(Screen2* s); /* the game starts over */

/* the map on or off while the game runs (rom: as for screen2_new) */
void screen2_set_map(Screen2* s, bool on, const uint8_t* rom, size_t romSize);
/* how often the map is made again: 60 as the profile says, 30 twice as often... */
void screen2_set_refresh(Screen2* s, int interval);

/* turn the layer split off (everything back on the game screen) */
void screen2_set_split(Screen2* s, bool on);

#endif

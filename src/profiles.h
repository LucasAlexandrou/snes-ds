/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from SNES-DS (github.com/lunasvalle02-design/SNES-DS). */
/* What a game's second screen is made of, as data: one Profile per game,
 * each in its own directory (games/<id>/profile.c, listed in games/games.c),
 * so no game's settings or code mix with another's. Find a game's values
 * with tools/harness. */
#ifndef PROFILES_H
#define PROFILES_H

#include <stdbool.h>
#include <stdint.h>

#include "core.h"

/* the languages a profile's `about` is written in */
enum { LANG_EN, LANG_ES, LANGS };

#define PROBES 4

/* a byte in memory: (byte & mask) == val, or == alt when hasAlt.
 * addr 0 ends a list; lists match when every probe matches */
typedef struct {
	uint32_t addr; /* full address, $7E0010 */
	uint8_t mask, val;
	bool hasAlt;
	uint8_t alt;
} MemProbe;

/* a byte equal to v (or to v or w) */
#define PROBE(a, v) { (a), 0xFF, (v), false, 0 }
#define PROBE_EITHER(a, v, w) { (a), 0xFF, (v), true, (w) }

/* buttons held for some frames (buttons 0: just wait) */
typedef struct {
	uint16_t buttons;
	int frames;
} Step;

#define STEPS 6

/* layers the second screen takes from the game's picture */
typedef enum {
	SPLIT_HUD,  /* a strip, drawn over the second screen's top */
	SPLIT_FULL, /* a whole screen (a menu), shown instead of the map */
} SplitKind;

typedef struct {
	MemProbe when[PROBES];
	SplitKind kind;
	uint8_t layers; /* LAYER_* */
	int y0, y1;     /* picture lines */
	/* of the sprites (LAYER_OBJ), only the first this many (0: all) whose
	 * attributes (vhoopppN) & spriteMask are spriteAttr: a HUD made of
	 * sprites, among the game's own */
	uint8_t sprites, spriteMask, spriteAttr;
} SplitRule;

#define SPLITS 4

typedef struct MapSpec {
	bool enabled;
	/* bytes set in the hidden copy first, never in the game itself: a menu
	 * that remembers where its cursor was, put back at its start (addr 0 ends) */
	struct { uint32_t addr; uint8_t val; } poke[2];
	Step open[STEPS];          /* opens the map from normal play */
	MemProbe open2If[PROBES];  /* then, when these match... */
	int open2Delay;            /* ...after this many frames... */
	Step open2[STEPS];         /* ...this (another zoom level) */
	MemProbe live[PROBES];     /* normal play: a capture can start */
	MemProbe shown[PROBES];    /* the map is on screen */
	uint32_t room[4];          /* 16-bit values whose change starts a capture */
	int openWithin;            /* frames for `shown` to match, else no map here */
	int settleMax;             /* frames for the picture to settle */
	int stableFrames;          /* frames in a row that differ by under maxDiff pixels */
	int maxDiff;
	int minForeground;         /* pixels not bgColor, or the capture is empty */
	uint32_t bgColor;
	int animFrames, animStep;  /* frames recorded, frames between them */
	/* one steady picture of a map with a blinking marker: the brightest of
	 * this many frames (0: record animFrames instead) */
	int brightestOf;
	/* a part of the capture that's always the same on this screen, such as
	 * its labels: which of its pixels are lit (red, green or blue at
	 * least `bright`), as a checksum (the harness's `map` prints it). Any
	 * other and it's another screen, not to be shown (w 0: not checked) */
	struct { int x, y, w, h; uint8_t bright; uint32_t is[3]; } sign;
	int refresh;               /* frames between captures in normal play */
	/* layers the capture leaves out on lines [hideY0, hideY1): for a map
	 * screen that has something of its own where the HUD strip is drawn
	 * over it, which would show through the HUD (0: none) */
	uint8_t hideLayers;        /* LAYER_* */
	int hideY0, hideY1;
	/* take only these layers, on black, for a map drawn over the paused game
	 * (0: the whole picture) */
	uint8_t onlyLayers;        /* LAYER_* */
	int spriteLo, spriteHi;    /* and only sprites with these tile numbers (hi 0: all) */
	/* and only sprites whose attributes (the high byte: vhoopppN) match
	 * (mask 0: all) */
	uint8_t spriteMask, spriteAttr;
	/* the part to show, and where it goes on the second screen, `zoom` times
	 * its size, on black (cutW 0: the picture as it is) */
	int cutX, cutY, cutW, cutH;
	/* addresses of bytes taken off cutX and cutY, for a map that sits a few
	 * pixels off depending on where the game has scrolled to (0: none) */
	uint32_t cutLessX, cutLessY;
	int atX, atY, zoom;
	/* the capture didn't work: keep the last picture as it is, not dimmed
	 * (for a map that opens only at some moments, not in some places) */
	bool keep;
	/* where this one doesn't open, another screen to try */
	const struct MapSpec* orElse;
} MapSpec;

#define LOGO_STEPS 8

/* where the game's own logo is (logo.c): from power-on to its title screen,
 * then the layers it's drawn on, without what else is on them. Only this is
 * in snes-ds: the picture comes from the player's ROM */
typedef struct {
	Step steps[LOGO_STEPS];
	uint8_t layers;     /* LAYER_*; 0: not known, the game's name instead */
	int x0, y0, x1, y1; /* the part of the picture it's in (x1, y1 0: to the edge) */
	uint8_t dark;       /* pixels no brighter than this (red, green and blue) are the background */
	int rev;            /* one more when this changes, so it's made again */
} LogoSpec;

typedef struct {
	const char* id;    /* its directory under games/ */
	const char* title;
	const char* shortTitle; /* for the game list's cards; NULL: title */
	const char* brief; /* the same in a few words (N_: translated) */
	const char* about[LANGS]; /* what its second screen shows, for the game list */
	const char* header; /* the title in the ROM's own header */
	uint32_t crc32[4]; /* of the ROM without a copier header */
	SplitRule split[SPLITS]; /* first match wins */
	/* the lines of a SPLIT_HUD worth showing (its strip on the second
	 * screen); 0, 0: the rule's lines */
	int hudShowY0, hudShowY1;
	/* a SPLIT_HUD with fewer pixels than this isn't up (0: always is) */
	int hudMin;
	/* hudMin counts only pixels at least this bright (their brightest colour,
	 * 0-255): while the HUD fades out or in, the last whole one stays */
	uint8_t hudBright;
	/* a SPLIT_HUD stays off the game screen this many frames after its rule
	 * stops matching (the second screen keeps the last whole one): for a
	 * flag that drops for a frame now and then */
	uint8_t hudHold;
	/* no HUD for this many frames: the game is somewhere else (a title, a
	 * briefing), so the second screen goes back to the title (0: never) */
	int idleAfter;
	/* while a SPLIT_HUD is on the second screen, the game screen's lines
	 * worth showing: for a game whose HUD has a strip of its own, with
	 * nothing of the game under it, so the game fills its screen instead of
	 * leaving that strip black (0, 0: all of them) */
	int gameShowY0, gameShowY1;
	/* the game is on its title or between missions: no map there, so the
	 * second screen goes back to the title (none: never) */
	MemProbe home[PROBES];
	/* after power-on, the sound stays off for this many frames: for a game
	 * that makes a noise while it starts up, before anything is shown
	 * (0: none) */
	int bootMuteFrames;
	LogoSpec logo;
	MapSpec map;
} Profile;

/* the profile for a ROM, or NULL */
const Profile* profile_find(const uint8_t* rom, size_t size);
/* the same by the CRC32 of the ROM without a copier header */
const Profile* profile_find_crc(uint32_t crc);
/* whether any profile's ROM has this title in its header */
bool profile_has_header(const char* title);
uint32_t rom_crc32(const uint8_t* rom, size_t size);

bool probes_match(Core* c, const MemProbe* p);
/* the split rule that matches now, or NULL */
const SplitRule* profile_split(const Profile* p, Core* c);

#endif

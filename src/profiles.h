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

#define PROBES 8

/* A rule: a list of probes, each a question about a byte in memory. It holds
 * when all of them do; with OR between them, when all of them on either side
 * of an OR do: { PROBE(A, 1), PROBE(B, 2), OR, PROBE(C, 3) } is (A and B) or C.
 * An empty list always holds. Write them with the macros below only. */
typedef struct {
	uint32_t addr; /* full address, $7E0010, or AT_LAYERS, AT_MODE, AT_VRAM (core.h); 0 ends a list */
	uint8_t mask;  /* of the byte, these bits */
	bool not, range;
	uint8_t n, v[8]; /* one of these n; range: v[0] to v[1] */
} MemProbe;

#define PROBE_COUNT(...) (sizeof((uint8_t[]) { __VA_ARGS__ }))
/* the byte is v */
#define PROBE(a, value) { .addr = (a), .mask = 0xFF, .n = 1, .v = { (value) } }
/* it's one of these (up to 8); none of them */
#define PROBE_IN(a, ...) { .addr = (a), .mask = 0xFF, .n = PROBE_COUNT(__VA_ARGS__), .v = { __VA_ARGS__ } }
#define PROBE_NOT(a, ...) { .addr = (a), .mask = 0xFF, .not = true, .n = PROBE_COUNT(__VA_ARGS__), .v = { __VA_ARGS__ } }
/* it's from lo to hi, both included; outside of that */
#define PROBE_RANGE(a, lo, hi) { .addr = (a), .mask = 0xFF, .range = true, .v = { (lo), (hi) } }
#define PROBE_OUTSIDE(a, lo, hi) { .addr = (a), .mask = 0xFF, .not = true, .range = true, .v = { (lo), (hi) } }
/* its bits `bits` are v */
#define PROBE_BITS(a, bits, value) { .addr = (a), .mask = (bits), .n = 1, .v = { (value) } }
#define OR_ADDR 0xFFFFFFFFu
#define OR { .addr = OR_ADDR }

/* A part of a picture that is always the same on the screen it's from, such as
 * a label: which of its pixels are lit (red, green or blue at least `bright`),
 * as a checksum (the harness's `sign` finds it) */
typedef struct {
	int x, y, w, h;
	uint8_t bright;
	uint32_t is;
} PictureSign;
#define SIGNS 4

/* A word in a background's tilemap, such as a HUD's "SCORE:", wherever it is on rows y0 to y1 (both included).
 * Its tiles are told by how far each is from the first, as a stage may keep its letters, and its tilemap,
 * somewhere else in video memory: a HUD is there when what it's drawn from is, whatever a counter in
 * memory says (the harness's `tiles` prints them) */
typedef struct {
	uint8_t bg;      /* 1 to 4; 0: none */
	uint8_t y0, y1;
	uint8_t n;       /* tiles in a row (up to 8) */
	int16_t from[8]; /* minus the first one: from[0] is 0 */
} TileSign;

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
	TileSign word; /* and this is in the tilemap */
	/* of background `mapOf` (1 to 4; 0: off), only the lines that the game draws from the tilemap at word address
	 * `map`: a HUD with a tilemap of its own, on a layer that has something else (rain, a wave) in another one. Told
	 * line by line as the picture is drawn, so what isn't the HUD never leaves the game's screen */
	uint8_t mapOf;
	uint16_t map;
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
	/* what says that the picture is this screen: any of these in it, as it's
	 * shown (after cut, at and zoom). Without one it's another screen, never to be seen.
	 * Every map has one; or noSign says why not, and it isn't checked */
	PictureSign sign[SIGNS];
	const char* noSign;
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

/* For a game whose second screen is its HUD alone: behind the HUD and the
 * logo, a picture of the place the game is in. It's taken in a hidden copy,
 * without the player, enemies or anything else that moves, darkened, held
 * still, and taken again when the place changes. For a game with a map:
 * while there is none, and (underMap) round its map window */
typedef struct {
	MemProbe take[PROBES]; /* in play... */
	int wait;              /* ...and for this many frames: lit by then */
	uint32_t room[4];      /* 16-bit values whose change is another place; none: when the screen has been black */
	uint8_t layers;        /* LAYER_*: the place's own; 0: no backdrop */
	int x, y, w, h;        /* the part of the picture it's in (w 0: all) */
	uint8_t bright;        /* of 255 (0: 102) */
	bool underMap;         /* the map is a window (MapSpec.cutW): all round it */
} BackdropSpec;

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
	const char* thinRule;    /* why one of them rests on a single byte (else that's an error) */
	/* the lines of a SPLIT_HUD worth showing (its strip on the second
	 * screen); 0, 0: the rule's lines */
	int hudShowY0, hudShowY1;
	/* a SPLIT_HUD with fewer pixels than this isn't up (0: always is) */
	int hudMin;
	/* a HUD is taken only from a frame that has all of hudShowY0 to hudShowY1, lit and from the rule's tilemap
	 * (a game may switch the screen on, or the tilemap, a few lines late): else the last whole one stays */
	bool hudWhole;
	/* hudMin counts only pixels at least this bright (their brightest colour,
	 * 0-255): while the HUD fades out or in, the last whole one stays */
	uint8_t hudBright;
	/* a SPLIT_HUD stays off the game screen this many frames after its rule
	 * stops matching (the second screen keeps the last whole one): for a
	 * flag that drops for a frame now and then */
	uint8_t hudHold;
	/* no HUD for this many frames: the game is somewhere else (a title, a
	 * briefing), so the second screen goes back to the title (0: never;
	 * 300 at most while `home` matches) */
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
	BackdropSpec back;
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
bool tiles_match(Core* c, const TileSign* t); /* (one without a bg always does) */
/* every profile: rules that can't be right, maps without a picture sign.
 * How many; say() gets each, and what profiles say isn't checked */
int profiles_check(void (*say)(const char* id, const char* what));
/* the split rule that matches now, or NULL */
const SplitRule* profile_split(const Profile* p, Core* c);

#endif

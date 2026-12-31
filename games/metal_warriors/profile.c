/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* Metal Warriors. Everything known about this game is here and in this
 * directory (README.md: the rules, the memory and how each value was found;
 * tests/: harness scripts). */
#include "profiles.h"

/* $7E0036: 7E in a mission (part of a pointer), 00 on the title, the menus
 * and between missions. $7E002A: 1 while the pause map is up */
#define IN_MISSION PROBE(0x7E0036, 0x7E)
#define MAP_UP     PROBE(0x7E002A, 1)

const Profile game_metal_warriors = {
	.id = "metal_warriors",
	.title = "Metal Warriors",
	.brief = "Map",
	.about = {
		[LANG_EN] = "The mission's map with your position (the one the pause shows) on the bottom screen.",
		[LANG_ES] = "El mapa de la misión con tu posición (el de la pausa) en la pantalla de abajo.",
	},
	.header = "METAL WARRIORS",
	.crc32 = { 0xF2AB92D4 }, /* USA */
	/* the title screen's logo */
	.logo = { .steps = { { 0, 900 }, { PAD_START, 4 }, { 0, 244 }, { PAD_START, 4 }, { 0, 244 }, { PAD_START, 4 }, { 0, 240 } }, .layers = LAYER_BG1 },
	/* the game has no HUD, and nothing of it is taken off its screen */
	.home = { PROBE(0x7E0036, 0) },
	.map = {
		.enabled = true,
		/* Start; the window is drawn some frames after the flag (in mission 5
		 * the mountains behind are on its layer until then) */
		.open = { { PAD_START, 6 }, { 0, 30 } },
		.live = { IN_MISSION, PROBE(0x7E002A, 0) },
		.shown = { IN_MISSION, MAP_UP },
		.openWithin = 40,
		.settleMax = 60,
		.stableFrames = 3,
		.maxDiff = 700, /* the marker and the arrows blink */
		.minForeground = 1200,
		.sign = { 66, 32, 34, 6, 150, { 0x34A68745 } }, /* the label "MAP" */
		/* a window on BG3 over the darkened game, with its marker and arrows,
		 * the only sprites of palette 6 in front of everything */
		.onlyLayers = LAYER_BG3 | LAYER_OBJ,
		.spriteMask = 0x3E, .spriteAttr = 0x3C,
		/* it scrolls with the mission by up to 15 and 7 pixels */
		.cutX = 96, .cutY = 32, .cutW = 160, .cutH = 157,
		.cutLessX = 0x7E0D58, .cutLessY = 0x7E0D5A,
		.atX = 48, .atY = 32,
		/* the marker blinks: 8 frames */
		.brightestOf = 8,
		.refresh = 60,
		.keep = true, /* no pausing during a radio message */
	},
};

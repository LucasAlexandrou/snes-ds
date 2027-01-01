/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* Cybernator. Everything known about this game is here and in this directory
 * (README.md: the rules, the memory and how each value was found; tests/:
 * harness scripts). */
#include "profiles.h"

/* $7E01FC: 1 while paused */
#define PAUSED 0x7E01FC
/* the game keeps BG3's tilemap at $7E8000 before copying it to video memory:
 * the S of SCORE at row 10, column 10, in every stage and in no menu */
#define SCORE_S 0x7E8294
/* and the top left corner of the pause map's frame, row 13, column 28 */
#define FRAME 0x7E8378
/* its bottom left corner, row 20: drawn last */
#define FRAME_END 0x7E8538

const Profile game_cybernator = {
	.id = "cybernator",
	.title = "Cybernator",
	.brief = "Stage map and HUD",
	.about = {
		[LANG_EN] = "The stage's map with where you are, and the HUD (score, armor and weapon) over it, on the bottom screen.",
		[LANG_ES] = "El mapa de la fase con tu posición, y el HUD (puntos, blindaje y arma) encima, en la pantalla de abajo.",
	},
	.header = "CYBERNATOR",
	.crc32 = { 0x4DFA05B3 }, /* USA */
	/* the title screen's logo */
	.logo = { .steps = { { 0, 2050 } }, .layers = LAYER_BG1, .y1 = 92 },
	/* BG3: the HUD on lines 5-22. A stage's short notices ("GOOD LUCK",
	 * lines 24-29), the pause map (from line 34) and the radio messages (from line 160) are on BG3 too and stay */
	.split = {
		{ .when = { PROBE(SCORE_S, 0x1D), PROBE(SCORE_S + 1, 0x20) }, .kind = SPLIT_HUD, .layers = LAYER_BG3, .y0 = 0, .y1 = 23 },
	},
	.hudShowY0 = 0, .hudShowY1 = 23,
	/* its tiles are there some time before the HUD slides in: it's up once
	 * it's drawn (about 900 pixels) */
	.hudMin = 300, .idleAfter = 120,
	/* the stage where it starts, round the map's window (no stage number is
	 * known: after each black screen) */
	.back = { .take = { PROBE(SCORE_S, 0x1D), PROBE(PAUSED, 0) }, .wait = 90, .layers = LAYER_BG1 | LAYER_BG2, .y = 8, .w = 256, .h = 208,
		.underMap = true },
	.map = {
		.enabled = true,
		/* Start pauses; the window comes up at once, the map in it 22
		 * frames after the press */
		.open = { { PAD_START, 6 }, { 0, 24 } },
		.live = { PROBE(SCORE_S, 0x1D), PROBE(PAUSED, 0) },
		.shown = { PROBE(PAUSED, 1), PROBE(FRAME, 0x6C), PROBE(FRAME_END, 0x6E) },
		/* there is no pausing during a stage's opening or a radio message */
		.openWithin = 40, .settleMax = 60, .stableFrames = 4, .maxDiff = 500, /* the marker blinks */
		.minForeground = 1800, /* more than the empty window */ .bgColor = 0x000000,
		/* the window's top left corner, or its bottom right one (the marker
		 * may be over either) */
		.sign = { { 36, 64, 20, 5, 150, 0xCB90FD6B }, { 198, 178, 22, 6, 150, 0xB79F3A81 } },
		.brightestOf = 8, /* with the marker: 4 frames on, 4 off */
		.refresh = 60,
		/* the map's window (BG3) with the marker (the only sprite with tile
		 * $06A), twice its size under the HUD */
		.onlyLayers = LAYER_BG3 | LAYER_OBJ, .spriteLo = 0x06A, .spriteHi = 0x06A,
		.cutX = 155, .cutY = 34, .cutW = 90, .cutH = 58,
		.atX = 38, .atY = 66, .zoom = 2,
		.keep = true,
	},
};

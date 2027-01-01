/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* Illusion of Gaia. Everything known about this game is here and in this
 * directory (README.md: the rules, the memory and how each value was found;
 * tests/: harness scripts). */
#include "profiles.h"

/* the game keeps BG3's tilemap at $7F0200 before copying it to video memory
 * (a row is $40 bytes). The HUD's P of PLAYER: row 1, column 4 */
#define HUD_P 0x7F0248
/* the radar's frame, its top left corner: row 7, column 10 */
#define RADAR 0x7F03D4
/* the item screen's "Items": row 22, column 3 */
#define ITEMS 0x7F0786

#define HUD_THERE PROBE(HUD_P, 0x01), PROBE(HUD_P + 1, 0x34)

/* the room's number, the enemies left in it (in decimal, as the radar says) */
#define ROOM 0x7E0644
#define ENEMIES 0x7E0AEE

/* where there is no radar (towns, houses): the item stone */
static const MapSpec items = {
	.enabled = true,
	.open = { { PAD_SELECT, 6 } },
	.live = { HUD_THERE },
	.shown = { PROBE(ITEMS, 0x49), PROBE(ITEMS + 2, 0x74) },
	.openWithin = 90, .settleMax = 120, .stableFrames = 4, .maxDiff = 9000, /* the sea moves */
	.minForeground = 10000, .bgColor = 0x000000,
	.animFrames = 1, .animStep = 1,
	/* what's on the stone changes seldom; a new room starts one anyway */
	.refresh = 300,
	/* the stone, without the menu under it */
	.cutX = 0, .cutY = 10, .cutW = 256, .cutH = 140,
	.atX = 0, .atY = 60, .zoom = 1,
	/* the stone's carved front, under its holes: no sea, no items */
	.sign = { { 84, 176, 88, 22, 150, 0xF266DD42 } },
};

const Profile game_illusion_of_gaia = {
	.id = "illusion_of_gaia",
	.title = "Illusion of Gaia",
	.brief = "Radar, items and HUD",
	.about = {
		[LANG_EN] = "The radar in dungeons (enemies, items and force), your items elsewhere, and the HUD over them, on the bottom screen.",
		[LANG_ES] = "El radar en las mazmorras (enemigos, objetos y fuerza), tus objetos en el resto, y el HUD encima, en la pantalla de abajo.",
	},
	.header = "ILLUSION OF GAIA USA",
	.crc32 = { 0x1C3848C0 },
	/* the title screen's logo */
	.logo = { .steps = { { 0, 1100 } }, .layers = LAYER_BG2 | LAYER_OBJ, .y1 = 148 },
	/* BG3: the HUD on lines 4-38; text boxes start at line 41 and stay on
	 * the game screen, and so does the radar when the player opens it */
	.split = {
		{ .when = { HUD_THERE }, .kind = SPLIT_HUD, .layers = LAYER_BG3, .y0 = 0, .y1 = 40 },
	},
	.hudShowY0 = 0, .hudShowY1 = 40,
	.hudMin = 300,
	/* long enough to use the item screen, which has no HUD */
	.idleAfter = 1200,
	.map = {
		.enabled = true,
		.open = { { PAD_START, 6 } },
		.live = { HUD_THERE },
		.shown = { PROBE(RADAR, 0xE1), PROBE(RADAR + 1, 0x2E) },
		.room = { ROOM, ENEMIES },
		.openWithin = 30, .settleMax = 60, .stableFrames = 4, .maxDiff = 200,
		.minForeground = 3000, .bgColor = 0x000000,
		/* Will and the force's gem fade between blue and white */
		.brightestOf = 32,
		/* the label ENEMY (FORCE isn't in every room) */
		.sign = { { 20, 99, 44, 12, 150, 0x261E0286 } },
		.refresh = 45,
		/* the radar is all on BG3; on black, without the room behind it */
		.onlyLayers = LAYER_BG3,
		.cutX = 0, .cutY = 40, .cutW = 256, .cutH = 184,
		.atX = 0, .atY = 40, .zoom = 1,
		/* neither opens while someone talks */
		.keep = true,
		.orElse = &items,
	},
};

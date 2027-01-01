/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* Axelay. Everything known about this game is here and in this directory
 * (README.md: the rules, the memory and how each value was found; tests/:
 * harness scripts). */
#include "profiles.h"

/* the HUD has a tilemap of its own, at word $5800 of video memory. Its row 1
 * has "1P" (tiles $2002 $201A) and "HI" ($2012 $2013) */
#define HUD_MAP 0x5800
#define HUD_TILES PROBE(AT_VRAM(0xB042), 0x02), PROBE(AT_VRAM(0xB044), 0x1A), PROBE(AT_VRAM(0xB056), 0x12), PROBE(AT_VRAM(0xB058), 0x13)
/* at the second stage's boss it's at word $3800, and the boss's own tiles are where it was */
#define BOSS_MAP 0x3800
#define BOSS_TILES PROBE(AT_VRAM(0x7042), 0x02), PROBE(AT_VRAM(0x7044), 0x1A), PROBE(AT_VRAM(0x7056), 0x12), PROBE(AT_VRAM(0x7058), 0x13)

const Profile game_axelay = {
	.id = "axelay",
	.title = "Axelay",
	.brief = "HUD",
	.about = {
		[LANG_EN] = "The HUD (score, high score, lives and the three weapons) on the bottom screen.",
		[LANG_ES] = "El HUD (puntos, récord, vidas y las tres armas) en la pantalla de abajo.",
	},
	.header = "AXELAY",
	.crc32 = { 0xF812B533 }, /* USA */
	/* the title screen's logo: the letters are sprites, their frame is on BG1 */
	.logo = { .steps = { { 0, 700 }, { PAD_START, 4 }, { 0, 480 } }, .layers = LAYER_OBJ | LAYER_BG1, .y0 = 24, .y1 = 92 },
	/* BG3, lines 7-22. Below it, BG3 has another tilemap: the stars, and the
	 * water in the cave */
	.split = {
		{ .when = { HUD_TILES }, .kind = SPLIT_HUD, .layers = LAYER_BG3, .y0 = 0, .y1 = 24, .mapOf = 3, .map = HUD_MAP },
		{ .when = { BOSS_TILES }, .kind = SPLIT_HUD, .layers = LAYER_BG3, .y0 = 0, .y1 = 24, .mapOf = 3, .map = BOSS_MAP },
	},
	.hudShowY0 = 7, .hudShowY1 = 24,
	.hudMin = 700, .hudWhole = true, .idleAfter = 180,
	/* the stage where it starts, below the HUD's strip */
	.back = { .take = { HUD_TILES }, .wait = 60, .layers = LAYER_BG1 | LAYER_BG2 | LAYER_BG3, .y = 24, .w = 256, .h = 200 },
	/* the weapons are chosen before a stage, so nothing opens that screen in one: .map stays off */
};

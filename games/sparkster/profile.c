/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* Sparkster. Everything known about this game is here and in this directory
 * (README.md: the rules, the memory and how each value was found; tests/:
 * harness scripts). */
#include "profiles.h"

/* the HUD has a tilemap of its own, at word $5800 of video memory. Its row 1
 * has "SCORE" (S $1D, E $1C) and "REST" (E $1C, T $1E) */
#define HUD_MAP 0x5800
#define HUD_TILES PROBE(AT_VRAM(0xB042), 0x1D), PROBE(AT_VRAM(0xB048), 0x1C), PROBE(AT_VRAM(0xB052), 0x1C), PROBE(AT_VRAM(0xB058), 0x1E)

const Profile game_sparkster = {
	.id = "sparkster",
	.title = "Sparkster",
	.brief = "HUD",
	.about = {
		[LANG_EN] = "The HUD (score, lives, gems, rocket power and hearts) on the bottom screen.",
		[LANG_ES] = "El HUD (puntos, vidas, gemas, energía del cohete y corazones) en la pantalla de abajo.",
	},
	.header = "SPARKSTER",
	.crc32 = { 0x40D11C94 }, /* USA */
	/* the title screen's logo */
	.logo = { .steps = { { 0, 400 }, { PAD_START, 4 }, { 0, 120 } }, .layers = LAYER_BG1, .y0 = 39, .y1 = 97 },
	.split = {
		{ .when = { HUD_TILES }, .kind = SPLIT_HUD, .layers = LAYER_BG3, .y0 = 8, .y1 = 24, .mapOf = 3, .map = HUD_MAP },
	},
	.hudShowY0 = 8, .hudShowY1 = 24,
	/* (950 pixels at least) */
	.hudMin = 700, .hudWhole = true, .idleAfter = 120,
	/* the stage where it starts; the next one after the screen has been black */
	.back = { .take = { HUD_TILES }, .wait = 60, .layers = LAYER_BG1 | LAYER_BG2 },
	/* no map or status screen in the game: .map stays off */
};

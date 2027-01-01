/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* Super Star Wars. Everything known about this game is here and in this
 * directory (README.md: the rules, the memory and how each value was found;
 * tests/: harness scripts). */
#include "profiles.h"

/* $7E038D: 01 from a stage's loading to the game over, 00 on the title
 * and in the opening */
#define IN_STAGE PROBE_NOT(0x7E038D, 0x00)
/* the HUD's "SCORE:" on BG3. The landspeeder's stage has its letters and its tilemap elsewhere than the
 * Dune Sea, and a HUD of its own, but the word is in both, in one font */
#define SCORE .word = { .bg = 3, .y0 = 0, .y1 = 3, .n = 6, .from = { 0, -0x10, 0x08, -0x01, -0x0E, 0x12 } }

const Profile game_super_star_wars = {
	.id = "super_star_wars",
	.title = "Super Star Wars",
	.brief = "HUD",
	.about = {
		[LANG_EN] = "The HUD (character, lives, health, score, time and weapon) on the bottom screen.",
		[LANG_ES] = "El HUD (personaje, vidas, salud, puntos, tiempo y arma) en la pantalla de abajo.",
	},
	.header = "SUPER STAR WARS",
	.crc32 = { 0xACBCAE7C }, /* USA */
	/* the title screen's logo */
	.logo = { .steps = { { 0, 1000 } }, .layers = LAYER_OBJ },
	/* BG3 lines 7-30, and the character's face, always the first sprite; the
	 * stage's title card is on BG3 too, from line 32, and stays */
	.split = {
		{ .when = { IN_STAGE }, SCORE, .kind = SPLIT_HUD, .layers = LAYER_BG3 | LAYER_OBJ, .y0 = 0, .y1 = 31,
		  .sprites = 1, .spriteMask = 0x3E, .spriteAttr = 0x3E },
	},
	.hudShowY0 = 0, .hudShowY1 = 31,
	/* it fades to black between lives (its palette does): only bright pixels
	 * count, some 900 of them */
	.hudMin = 400, .hudBright = 240,
	/* the last HUD stays from one stage to the next (17 seconds, with the
	 * bonuses counted), and while one starts again */
	.idleAfter = 1800, .home = { PROBE(0x7E038D, 0) },
	/* the stage where it starts (no stage number is known: after each black screen) */
	.back = { .take = { IN_STAGE }, .wait = 90, .layers = LAYER_BG1 | LAYER_BG2 },
	/* the game has no map: .map stays off */
};

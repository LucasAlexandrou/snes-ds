/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* Super Star Wars. Everything known about this game is here and in this
 * directory (README.md: the rules, the memory and how each value was found;
 * tests/: harness scripts). */
#include "profiles.h"

/* $7E00BB counts up and down as parts of a frame nest: 3 in a stage, 2
 * for a few frames whenever it gets busy, rarely less for one; 0 on the
 * title, in the opening and at the game over (hudHold bridges those) */
/* $7E038D: 01 from a stage's loading to the game over, 00 on the title
 * and in the opening */
#define IN_STAGE PROBE_BITS(0x7E00BB, 0x02, 0x02), PROBE_NOT(0x7E038D, 0x00)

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
	.hudHold = 6,
	.split = {
		{ .when = { IN_STAGE }, .kind = SPLIT_HUD, .layers = LAYER_BG3 | LAYER_OBJ, .y0 = 0, .y1 = 31,
		  .sprites = 1, .spriteMask = 0x3E, .spriteAttr = 0x3E },
	},
	.hudShowY0 = 0, .hudShowY1 = 31,
	/* it fades to black between lives (its palette does): only bright pixels
	 * count, some 900 of them. A stage takes a while to load */
	.hudMin = 400, .hudBright = 240, .idleAfter = 300,
	/* the stage where it starts (no stage number is known: after each black screen) */
	.back = { .take = { IN_STAGE }, .wait = 90, .layers = LAYER_BG1 | LAYER_BG2 },
	/* the game has no map: .map stays off */
};

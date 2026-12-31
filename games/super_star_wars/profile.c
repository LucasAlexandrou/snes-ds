/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* Super Star Wars. Everything known about this game is here and in this
 * directory (README.md: the rules, the memory and how each value was found;
 * tests/: harness scripts). */
#include "profiles.h"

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
	/* BG3 lines 7-30, and the character's face, always the first sprite; the
	 * stage's title card is on BG3 too, from line 32, and stays */
	.split = {
		{ .when = { PROBE(0x7E00BB, 3) }, .kind = SPLIT_HUD, .layers = LAYER_BG3 | LAYER_OBJ, .y0 = 0, .y1 = 31,
		  .sprites = 1, .spriteMask = 0x3E, .spriteAttr = 0x3E },
	},
	.hudShowY0 = 0, .hudShowY1 = 31,
	/* it fades to black between lives (its palette does): only bright pixels
	 * count, some 900 of them. A stage takes a while to load */
	.hudMin = 400, .hudBright = 240, .idleAfter = 300,
	/* the game has no map: .map stays off */
};

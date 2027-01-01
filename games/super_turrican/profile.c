/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* Super Turrican. Everything known about this game is here and in this
 * directory (README.md: the rules, the memory and how each value was found;
 * tests/: harness scripts). */
#include "profiles.h"

/* the first sprite of the HUD ("PTS", at 4, 2) in the game's sprite list */
#define HUD_X    0x7E431C
#define HUD_Y    0x7E431D
#define HUD_TILE 0x7E431E
#define HUD_ATTR 0x7E431F
#define HUD_UP PROBE(HUD_X, 4), PROBE(HUD_Y, 2), PROBE(HUD_TILE, 0xC6), PROBE(HUD_ATTR, 0x32)

const Profile game_super_turrican = {
	.id = "super_turrican",
	.title = "Super Turrican",
	.brief = "HUD",
	.about = {
		[LANG_EN] = "The HUD (score, time, energy, special weapon, lives and power lines) on the bottom screen.",
		[LANG_ES] = "El HUD (puntos, tiempo, energía, arma especial, vidas y líneas de energía) en la pantalla de abajo.",
	},
	.header = "SUPER TURRICAN",
	.crc32 = { 0x3A7E8215 }, /* USA */
	/* the title screen's logo */
	.logo = { .steps = { { 0, 900 }, { PAD_START, 4 }, { 0, 300 } }, .layers = LAYER_BG1 | LAYER_OBJ, .y1 = 118 },
	/* the HUD is the first 20 sprites (palette 1, in front of everything), at
	 * the top and the bottom of the screen; the shots, of the same palette,
	 * come after them */
	.split = {
		{ .when = { HUD_UP }, .kind = SPLIT_HUD,
		  .layers = LAYER_OBJ, .y0 = 0, .y1 = 224, .sprites = 20, .spriteMask = 0x3E, .spriteAttr = 0x32 },
	},
	.hudShowY0 = 0, .hudShowY1 = 224,
	/* (about 2500 pixels; the list keeps it on the continue screen too, where
	 * it isn't drawn) */
	.hudMin = 600, .idleAfter = 120,
	/* the stage where it starts ($7E049E: its number) */
	.back = { .take = { HUD_UP }, .wait = 60, .room = { 0x7E049E }, .layers = LAYER_BG1 | LAYER_BG2 | LAYER_BG3 },
	/* the game has no map: .map stays off */
};

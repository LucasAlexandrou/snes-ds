/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* Skyblazer. Everything known about this game is here and in this directory
 * (README.md: the rules, the memory and how each value was found; tests/:
 * harness scripts). */
#include "profiles.h"

/* the HUD has a tilemap of its own, at word $7800 of video memory. Its row 2
 * starts with the frame round the E: tiles $2001 $203A $2430 */
#define HUD_MAP 0x7800
#define HUD_TILES PROBE(AT_VRAM(0xF080), 0x01), PROBE(AT_VRAM(0xF081), 0x20), PROBE(AT_VRAM(0xF082), 0x3A), PROBE(AT_VRAM(0xF084), 0x30)

const Profile game_skyblazer = {
	.id = "skyblazer",
	.title = "Skyblazer",
	.brief = "HUD",
	.about = {
		[LANG_EN] = "The HUD (energy, magic and its power, lives and gems) on the bottom screen.",
		[LANG_ES] = "El HUD (energía, magia y su poder, vidas y gemas) en la pantalla de abajo.",
	},
	.header = "SKYBLAZER",
	.crc32 = { 0xF13B00B0 }, /* USA */
	/* the title screen's logo */
	.logo = { .steps = { { 0, 400 }, { PAD_START, 4 }, { 0, 1440 } }, .layers = LAYER_BG1, .y0 = 42, .y1 = 129 },
	/* BG3, lines 15-30. The rest of BG3 has another tilemap: the first stage's
	 * rain, the old man's words, and the waves that wash over the whole screen
	 * and the HUD's place on the ship: those stay on the game's screen */
	.split = {
		{ .when = { HUD_TILES }, .kind = SPLIT_HUD, .layers = LAYER_BG3, .y0 = 8, .y1 = 32, .mapOf = 3, .map = HUD_MAP },
	},
	.hudShowY0 = 15, .hudShowY1 = 31,
	/* (2100 pixels at least; a stage starts again 2 seconds after the HUD has gone) */
	.hudMin = 530, .hudWhole = true, .idleAfter = 180,
	/* the place where it starts (after each black screen) */
	.back = { .take = { HUD_TILES }, .wait = 60, .layers = LAYER_BG1 | LAYER_BG2 },
	/* the game's own map is the world's, between stages: nothing opens it in one, so .map stays off */
};

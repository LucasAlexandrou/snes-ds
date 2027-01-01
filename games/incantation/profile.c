/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* Incantation. Everything known about this game is here and in this directory
 * (README.md: the rules, the memory and how each value was found; tests/:
 * harness scripts). */
#include "profiles.h"

/* $7E0052: 1 from a stage's loading to its end, paused, dying and starting
 * again included; 0 on the title and on "Press Start to continue" */
/* $7E0000: the address of the stage's data, its bank ($7E0002) never 00 in a
 * stage; all 00 on the title */
#define IN_STAGE PROBE(0x7E0052, 1), PROBE_NOT(0x7E0002, 0x00)

const Profile game_incantation = {
	.id = "incantation",
	.title = "Incantation",
	.brief = "HUD",
	.about = {
		[LANG_EN] = "The HUD (lives, energy, a boss's power, feathers, coins and potions) on the bottom screen.",
		[LANG_ES] = "El HUD (vidas, energía, la fuerza del jefe, plumas, monedas y pociones) en la pantalla de abajo.",
	},
	.header = "INCANTATION",
	.crc32 = { 0xD0FF7E9F }, /* USA */
	/* the title screen's logo */
	.logo = { .steps = { { 0, 600 } }, .layers = LAYER_OBJ, .y0 = 100, .y1 = 200 },
	/* the HUD is all there is on BG3: lines 4-18, to 27 with a boss's power bar.
	 * "Stage 1, get ready" is made of sprites and stays with the game */
	.split = {
		{ .when = { IN_STAGE }, .kind = SPLIT_HUD, .layers = LAYER_BG3, .y0 = 0, .y1 = 32 },
	},
	.hudShowY0 = 0, .hudShowY1 = 32,
	/* (some 1200 pixels; none while a stage loads with the screen off) */
	.hudMin = 300, .idleAfter = 120,
	/* the stage where it starts; the lines from 205 on are black */
	.back = { .take = { IN_STAGE }, .wait = 30, .room = { 0x7E0000 }, .layers = LAYER_BG1 | LAYER_BG2, .w = 256, .h = 204 },
	/* the game has no map: .map stays off */
};

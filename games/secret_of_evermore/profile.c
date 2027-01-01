/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* Secret of Evermore. Everything known about this game is here and in this
 * directory (README.md: the rules, the memory and how each value was found;
 * tests/: harness scripts). */
#include "profiles.h"

/* $7E0377: 0 in play, 2 the ring of icons, 3 a whole-screen page.
 * $7E0812 and $7E0836: the boy's and the dog's place on the ring, kept between
 * openings; 0 is "Player Status" */
#define SCREEN   0x7E0377
#define RING_BOY 0x7E0812
#define RING_DOG 0x7E0836

const Profile game_secret_of_evermore = {
	.id = "secret_of_evermore",
	.title = "Secret of Evermore",
	.brief = "Status",
	.about = {
		[LANG_EN] = "The status page (health, level, experience, money, weapon, attack and defence) of the one you're playing, the boy or the dog, on the bottom screen.",
		[LANG_ES] = "La página de estado (vida, nivel, experiencia, dinero, arma, ataque y defensa) de quien estés llevando, el chico o el perro, en la pantalla de abajo.",
	},
	.header = "SECRET OF EVERMORE",
	.crc32 = { 0xA5C0045E }, /* USA */
	/* the title screen's logo */
	.logo = { .steps = { { 0, 2050 } }, .layers = LAYER_BG1 | LAYER_BG2, .y1 = 100, .dark = 40 },
	/* the health bars stay on the game screen: the charge of an attack is
	 * read there while fighting */
	/* the title: the menu's tables, filled once from the name entry on and
	 * never emptied while playing, aren't there yet */
	.home = { PROBE(0x7E0343, 0), PROBE(0x7E0347, 0), PROBE(0x7E0349, 0), PROBE(0x7E0435, 0) },
	.map = {
		.enabled = true,
		/* Y opens the ring (25 frames later), B its first icon, "Player Status" */
		.poke = { { RING_BOY, 0 }, { RING_DOG, 0 } },
		.open = { { PAD_Y, 6 }, { 0, 30 }, { PAD_B, 6 } },
		.live = { PROBE(SCREEN, 0) },
		.shown = { PROBE(SCREEN, 3) },
		/* the ring doesn't open while someone talks or a scene plays */
		.openWithin = 60, .settleMax = 60, .stableFrames = 4, .maxDiff = 20,
		.minForeground = 20000, .bgColor = 0x000000,
		/* its labels "HP:", "Level:", "Exp:", "Needed:". SCREEN is 3 in scenes
		 * too, and their picture holds still while someone talks */
		.sign = { { 14, 36, 48, 44, 150, 0x183DA60D } },
		.refresh = 60,
		.keep = true,
	},
};

/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from SNES-DS (github.com/lunasvalle02-design/SNES-DS). */
/* The games snes-ds has a profile for. Each one lives in its own directory
 * (games/<id>/profile.c) and is only reached through this list: adding a
 * game is a new directory and one line here, and touches no other game. */
#include "profiles.h"

extern const Profile game_zelda_alttp;
extern const Profile game_super_metroid;
extern const Profile game_super_castlevania_iv;
extern const Profile game_super_mario_world;
extern const Profile game_super_mario_world_2_yoshis_island;
extern const Profile game_cybernator;
extern const Profile game_illusion_of_gaia;
extern const Profile game_incantation;
extern const Profile game_metal_warriors;
extern const Profile game_secret_of_evermore;
extern const Profile game_super_star_wars;
extern const Profile game_super_turrican;

const Profile* const games[] = {
	&game_zelda_alttp,
	&game_super_metroid,
	&game_super_castlevania_iv,
	&game_super_mario_world,
	&game_super_mario_world_2_yoshis_island,
	&game_cybernator,
	&game_illusion_of_gaia,
	&game_incantation,
	&game_metal_warriors,
	&game_secret_of_evermore,
	&game_super_star_wars,
	&game_super_turrican,
	NULL,
};

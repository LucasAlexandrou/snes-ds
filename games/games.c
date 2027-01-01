/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from SNES-DS (github.com/lunasvalle02-design/SNES-DS). */
/* The games snes-ds has a profile for. Each one lives in its own directory
 * (games/<id>/profile.c) and is only reached through this list, which
 * tools/gamelists.py makes: adding a game touches no other game. */
#include "profiles.h"

extern const Profile game_zelda_alttp;
extern const Profile game_axelay;
extern const Profile game_cybernator;
extern const Profile game_super_castlevania_iv;
extern const Profile game_super_metroid;
extern const Profile game_illusion_of_gaia;
extern const Profile game_metal_warriors;
extern const Profile game_secret_of_evermore;
extern const Profile game_incantation;
extern const Profile game_super_star_wars;
extern const Profile game_skyblazer;
extern const Profile game_sparkster;
extern const Profile game_super_turrican;
extern const Profile game_super_mario_world;
extern const Profile game_super_mario_world_2_yoshis_island;

const Profile* const games[] = {
	&game_zelda_alttp,
	&game_axelay,
	&game_cybernator,
	&game_super_castlevania_iv,
	&game_super_metroid,
	&game_illusion_of_gaia,
	&game_metal_warriors,
	&game_secret_of_evermore,
	&game_incantation,
	&game_super_star_wars,
	&game_skyblazer,
	&game_sparkster,
	&game_super_turrican,
	&game_super_mario_world,
	&game_super_mario_world_2_yoshis_island,
	NULL,
};

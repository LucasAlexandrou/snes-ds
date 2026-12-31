/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
/* SNES DS in BananaOS's own Super Nintendo list (Settings > System).
 *
 * The card's /data/banana/systems.conf is laid over the system's list per
 * [section]. Switching this on puts a marked block in its [snes] section:
 *
 *   pick = ...  where the system knows that key: asked just before a game
 *               starts, for the command to run it with, or nothing. Games
 *               with second-screen support start in SNES DS, the rest in
 *               the list's own emulator, untouched.
 *   run = ...   on an older system: banana-play.sh, which decides the same.
 *
 * Both do nothing once SNES DS is gone from the card. Switching it off takes
 * the block out and leaves everything else as it was. BananaOS reads the list
 * when its menu starts. */
#ifndef ESINTEG_H
#define ESINTEG_H

#include <stdbool.h>
#include <stddef.h>

bool banana_present(void);
bool banana_integration_on(void);
/* msg gets a short message for the player */
bool banana_integration_set(bool on, char* msg, size_t msgSize);
/* at start: if it's on, the block as it would be written now (SNES DS may
 * have moved, the system may have learnt pick) */
void banana_integration_refresh(void);
/* --pick ROM: prints the command for a game that is ours. The exit status. */
int banana_pick(const char* rom);

#endif

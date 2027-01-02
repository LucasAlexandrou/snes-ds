/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* When the achievements' signs in the corner of the screen show: a challenge under way, a counter that went on.
 * Each for SIGN_MS and then gone, whatever the achievement goes on doing. Times in ms, from any clock. */
#ifndef RA_SIGNS_H
#define RA_SIGNS_H

#include <stdbool.h>
#include <stdint.h>

#define SIGN_MS 4000
#define CHALLENGE_REST_MS 60000 /* a challenge shows again only when it wasn't under way for this long */
#define COUNTER_REST_MS 10000   /* a counter that never stands still: this long between two signs, and a tenth further */

/* another game: nothing was shown yet */
void signs_clear(void);
/* A challenge began or ended. begins: whether its sign should come up now. settled: false right after a load, a
 * rewind or the start, when nothing began but the game was put somewhere. */
bool signs_challenge_begins(uint32_t id, uint32_t now, bool settled);
void signs_challenge_ends(uint32_t id, uint32_t now);
/* A counter went on, to percent of what it needs: whether its sign should come up now. */
bool signs_counter(uint32_t id, float percent, uint32_t now, bool settled);

#endif

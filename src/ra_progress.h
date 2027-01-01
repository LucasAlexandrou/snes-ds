/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* The achievements' progress across jumps: a state loaded, a rewind, a restart, a set that arrives late.
 *
 * rcheevos remembers each watched address's value in the frame before and the last other value it had, and counts
 * hits. After a jump those are from another moment of the game, and "was 0, is 1 now" can look like something the
 * player did. So after every jump the achievements either go on with progress saved with exactly that state, or start
 * clean: nothing counted, and everything remembered is the game's memory as it is now.
 *
 * Needs only rcheevos and fileutil.h (tools/test_ra.c). */
#ifndef SNESDS_RA_PROGRESS_H
#define SNESDS_RA_PROGRESS_H

#include <stdbool.h>

#include "rc_client.h"

enum {
	PROGRESS_OK,     /* goes on where the state was saved */
	PROGRESS_NONE,   /* (from here on: started clean) no file */
	PROGRESS_NO_ID,  /* from before 0.3.1: it doesn't say which state it belongs to */
	PROGRESS_OTHER,  /* another state's */
	PROGRESS_BAD,    /* rcheevos can't read it */
	PROGRESS_MEMORY, /* what it remembers isn't what's in the game's memory */
};
const char* ra_progress_word(int result);

/* <state>.ra for the state file just written, of the frame last evaluated. false: there is none now */
bool ra_progress_save(rc_client_t* c, const char* statePath);
/* For the state just loaded, before its first frame. */
int ra_progress_load(rc_client_t* c, const char* statePath);
/* The same for a place with no progress of its own. */
void ra_progress_clean(rc_client_t* c);
/* An achievement's conditions as they are now, to the log: what it was that unlocked it. */
void ra_progress_log(rc_client_t* c, uint32_t id);

#endif

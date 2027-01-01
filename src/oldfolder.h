/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* Up to 0.2.0 SNES DS lived in roms/ports/snes-dual; from 0.3.0 it's roms/ports/snes-ds. The first start in the new
 * folder brings over everything of the player's from the old one beside it:
 *
 *   1  Another program, lunasvalle02's SNES-DS, uses the same folder name. If its files are in here (our zip was
 *      unzipped over it), they're moved into OTHER_DIR: never read as ours, never deleted.
 *   2  The old folder's files are copied to a folder of their own in here, and every copy is read back from the card and
 *      compared. Nothing is taken from the old folder. If there isn't room, or anything fails, the copies go and SNES DS
 *      works on in the old folder; the next start tries again.
 *   3  The copies take their places (renames). A file that is here already and newer stays, the other is kept in KEPT_DIR.
 *   4  The old folder's scripts pass on to the new ones (BananaOS's menu reads its list only when it starts), and the
 *      old entry leaves Ports, for the old folder.
 *
 * folder.txt says which step is done, each written once the one before is on the card: a power cut anywhere is taken
 * up again by the next start. */
#ifndef OLDFOLDER_H
#define OLDFOLDER_H

#include <stdbool.h>
#include <stddef.h>

#define OTHER_DIR "other-snes-ds"
#define KEPT_DIR "kept-from-snes-dual"

/* Before any setting is read. home: the folder whose settings and states to use, app itself or, while the move can't be
 * made, the old one (then false). */
bool old_folder_move(const char* app, char* home, size_t n);
/* the settings file's name in that folder */
const char* old_folder_cfg(const char* app, const char* home);

enum { OLD_TELL_NOTHING, OLD_TELL_MOVED, OLD_TELL_OTHER, OLD_TELL_BOTH, OLD_TELL_NO_ROOM, OLD_TELL_FAILED };
/* what the player is to be told (once; the last two at every start that fails), and mb: the room missing */
int old_folder_news(const char* app, int* mb);
void old_folder_told(const char* app);

#endif

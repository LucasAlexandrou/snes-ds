/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
/* RetroAchievements, casual (softcore) mode, through rcheevos' rc_client.
 *
 * The account is ROCKNIX's (EmulationStation's RetroAchievements settings,
 * global.retroachievements.* in system.cfg) unless snes-ds.cfg names one; on
 * Android, the one signed in in the game list's Settings (ra_sign_in), kept
 * as a token in <state_dir>/ra/login.cfg. Server requests run in a
 * background thread (the system's curl; Android: Java's HttpURLConnection);
 * their results are handed to rc_client on the main thread. Unlocks and the
 * game's progress show as popups on the second screen.
 *
 * Built where SNESDS_RA is defined; elsewhere these are no-ops. */
#if !defined(SNESDS_RA_H)
#define SNESDS_RA_H

#include "config.h"
#include "emu.h"

#include <SDL.h>

#include <stdbool.h>

/* ra_account's answer */
enum { RA_ACCOUNT_NONE, RA_ACCOUNT_BUSY, RA_ACCOUNT_OK, RA_ACCOUNT_FAILED, RA_ACCOUNT_OFF };

/* Whether the pause menu offers Hardcore. RetroAchievements hasn't approved SNES DS for hardcore, so the
 * owner's rule (Nov 22, 2026) is: hidden until and unless they do. Set to 1 when they do (while 0, the item
 * still shows for a player who has ra_hardcore = 1 in snes-ds.cfg, to try it and to switch it off). */
#define RA_HARDCORE_MENU 0
static inline bool ra_hardcore_menu(bool pref) { return RA_HARDCORE_MENU || pref; }

/* At start-up: reads the account and starts signing in. */
void ra_init(const Config* cfg);
void ra_shutdown(void);
/* A game started / ended (the core running it stays valid in between). */
void ra_game_start(Emu* e, const char* romPath);
/* A game played with a patch: no achievements (RetroAchievements
 * doesn't allow patched games), the banner says so instead */
void ra_game_patched(void);
bool ra_hardcore(void);                           /* hardcore is on for this game */
bool ra_host_override_active(void);              /* the Android proxy app has set the server (hardcore stays off) */
void ra_start_mode(bool hardcore, bool casualOnly); /* before ra_game_start */
void ra_set_hardcore(bool on);
void ra_show_banner(void);                        /* the start banner again (the mode just switched) */
bool ra_reset_wanted(void);                       /* switching to hardcore asks for a reset (once) */
void ra_game_end(void);
/* After each emulated frame. */
void ra_frame(void);
/* Each loop iteration without emulation (paused, menus). */
void ra_idle(void);
/* The game was restarted. */
void ra_reset(void);
/* A rewind ended: the game goes on from an earlier place. */
void ra_rewound(void);
/* Save states: the achievement progress goes in <state>.ra beside them. */
void ra_state_saved(const char* statePath);
void ra_state_loaded(const char* statePath);
/* Popups, at the top of the given screen. */
void ra_draw(int screen);
/* it has something to draw now */
bool ra_showing(void);
/* Signed in (or trying): the pause menu offers the achievement list. */
bool ra_enabled(void);
bool ra_loading(void); /* the game's achievements are still loading (see ra.c) */
/* The achievement list, drawn in a screen-local area; scrolls in pixels. */
void ra_list_open(void);
void ra_list_close(void);
void ra_list_draw(int screen, SDL_Rect area);
void ra_list_scroll(int screen, int dy);
int ra_list_step(int screen); /* one achievement's height */
int ra_list_scroll_pos(void);
void ra_list_set_scroll(int screen, int y);
/* The Settings screen's sign-in (Android): the account's state, its user
 * name and the last error; signing in with a password (in the background:
 * watch ra_account, and call ra_idle meanwhile); signing out (forgets the
 * token). Both do nothing while a sign-in is under way. */
int ra_account(char* user, size_t userSize, char* msg, size_t msgSize);
void ra_sign_in(const char* user, const char* password);
void ra_sign_out(void);
/* what a bug report must not hold (the account's name, password, tokens), a NULL after the last */
void ra_secrets(const char** out, int room);

#endif

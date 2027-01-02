/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* What the files of ra.h (ra*.c) share between them; for nobody else. */
#ifndef RA_INT_H
#define RA_INT_H

#include "ra.h"
#include "trace.h"
#include "i18n.h"
#include "paths.h"
#include "platform.h"
#include "textfont.h"
#include "look.h"
#include "ui.h"
#include "rc_api_runtime.h"
#include "rc_client.h"
#include "rc_util.h"
#include "rhash/md5.h"
#include <SDL.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* The server adds "Warning: ..." achievements (unknown emulator, outdated
 * client...) with ids from here on: not real ones, so never listed. */
#define WARNING_ID 101000001u
/* One request for the worker thread: a server call for rc_client (its
 * response goes back to the main thread), or a file to download. */
typedef struct Job {
	struct Job* next;
	char* url;
	char* post;  /* NULL: GET */
	char* ctype;
	rc_client_server_callback_t cb;
	void* cbData;
	char* outPath; /* download: the file to write */
	char* body;
	size_t len;
	int status;
	char qkey[96]; /* an unlock or leaderboard entry kept on disk until the server has it (see Pending) */
} Job;
enum { LOGIN_OFF, LOGIN_BUSY, LOGIN_OK, LOGIN_FAILED };
enum { POP_UNLOCK, POP_GAME, POP_DONE, POP_NOTE }; /* NOTE: a status message, no badge */
typedef struct {
	int kind;
	char kicker[64], title[160], desc[300];
	int points;
	char badge[1200];
	SDL_Texture* tex[2];
	int texW, texH;
	bool texTried;
	Uint32 shownMs, lastMs;
} Popup;
#define MAX_POPUPS 8

/* ra.c */
extern rc_client_t* client;
extern char userAgent[160];
extern char cacheDir[1100];
const char* ra_host(void);
void begin_load(void);
/* ra_net.c */
extern pthread_mutex_t qLock;
extern pthread_cond_t qCond;
extern Job *calls, *downloads, *done;
extern bool workerUp, workerQuit, workerIdle;
extern pthread_t worker;
extern int replayBusy;
extern bool gameWanted, gameLoaded, loadFailed;
extern bool resetWanted;
extern int loginState;
void pending_replay(const char* user, const char* token);
void server_call(const rc_api_request_t* req, rc_client_server_callback_t cb, void* cbData, rc_client_t* c);
void pump(void);
void badge_path(const char* url, char* out, size_t n);
void fetch_badge(const char* url, bool soon);
/* ra_show.c */
extern Popup popups[MAX_POPUPS];
extern int nPopups;
void popup_add(int kind, const char* kicker, const char* title, const char* desc, int points, const char* badgeUrl);
extern char listStatus[300];
void note(const char* title, const char* desc);
extern bool progressOn;
void overlays_clear(void);
void tracker_set(uint32_t id, const char* text);
void tracker_hide(uint32_t id);
void challenge_show(const rc_client_achievement_t* a, bool settled); /* settled: see ra_signs.h */
void challenge_hide(uint32_t id);
void progress_show(const rc_client_achievement_t* a, bool settled);

#endif

/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* What the files of ui.h (ui*.c) share between them; for nobody else. */
#ifndef UI_INT_H
#define UI_INT_H

#include <limits.h>
#include "ui.h"
#include "logo.h"
#include "look.h"
#include "trace.h"
#include "font.h"
#include "textfont.h"
#include "fonts_data.h"
#include "rgba.h"
#include "paths.h"
#include "platform.h"
#include "shade.h"
#include "profiles.h"
#include "i18n.h"
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <ctype.h>
#include <string.h>
#include <unistd.h>
#include <dirent.h>
#include <strings.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>

/* Per-view caches for the pixel pipeline. Several entries, because the game
 * and the map can differ in size (e.g. the cropped Metroid maps); a single
 * slot made them evict each other twice per frame. */
#define PIPE_CACHE 4
typedef struct {
	SDL_Texture* tex;
	int w, h, k, strength;
	uint64_t used;
} PipeEntry;
#define PQ 64

/* ui.c */
extern bool stickDpad;
extern float stickX, stickY;
extern Config* uiCfg;
extern uint64_t ticks;
extern SDL_GameController* pads[8];
void view_size(int v, int* w, int* h);
extern bool padUserMapped[8];
extern char userGuids[16][40];
extern int nUserGuids;
extern SDL_Joystick* rawJoys[8];
extern bool padTap[8][SDL_CONTROLLER_BUTTON_MAX];
extern bool debug;
extern PipeEntry pipeTargets[2][PIPE_CACHE], pipeGrids[2][PIPE_CACHE];
extern uint64_t pipeClock;
extern Pointer pq[PQ];
extern int pqHead, pqTail;
extern char osdText[96];
extern uint64_t osdUntil;
extern bool oneDisplay;
extern bool stripMode;
extern float stripPx;
extern enum UiFace face;
/* ui_input.c */
extern char pendingShot[160];
void run_script(void);
void load_user_guids(const char* path);
extern bool flipPadIn;
void open_pads(void);
/* ui_text.c */
void disc_drop(void);
void text_cache_drop(void);

#endif

/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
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

/* the left stick presses the D-pad: game.c turns it off for a game
 * with left_stick_dpad = 0, and on again for its menus and the game list */
static bool stickDpad = true;
void ui_stick_dpad(bool on) {
	stickDpad = on;
}

/* the left stick as it was last read (the pad pushed furthest), -1 to 1, right and down positive
 * (a Game Boy cartridge's tilt) */
static float stickX, stickY;
void ui_left_stick(float* x, float* y) {
	*x = stickX, *y = stickY;
}

/* Retained views (below): Android's, and a leased panel's on Linux */
#define UI_RETAINED 0

View views[2];
int nViews;
Screen screens[2];
int nScreens;
bool btnNow[B_COUNT], btnPrev[B_COUNT];
volatile int uiQuit;

static Config* cfg;
static uint64_t ticks;
static SDL_GameController* pads[8];

/* A view's drawing size. */
static void view_size(int v, int* w, int* h) {
	SDL_GetRendererOutputSize(views[v].ren, w, h);
}
static bool padUserMapped[8]; /* its mapping came from the button mapper (controllers.txt) */
static char userGuids[16][40]; /* the controllers.txt GUIDs */
static int nUserGuids;
static SDL_Joystick* rawJoys[8];
/* Controller buttons pressed since the last read (ui_read_buttons): a press let
 * go of before the next frame still counts for one frame (taps lost
 * while the screen was held up) */
static bool padTap[8][SDL_CONTROLLER_BUTTON_MAX];
static bool debug;

/* Per-view caches for the pixel pipeline. Several entries, because the game
 * and the map can differ in size (e.g. the cropped Metroid maps); a single
 * slot made them evict each other twice per frame. */
#define PIPE_CACHE 4
typedef struct {
	SDL_Texture* tex;
	int w, h, k, strength;
	uint64_t used;
} PipeEntry;
static PipeEntry pipeTargets[2][PIPE_CACHE], pipeGrids[2][PIPE_CACHE];
static uint64_t pipeClock;

#define PQ 64
static Pointer pq[PQ];
static int pqHead, pqTail;

static char osdText[96];
static uint64_t osdUntil;

/* ------------------------------------------------------------- script */

typedef struct {
	long tick;
	uint32_t btns;
	char action[160];
} ScriptLine;
static ScriptLine* script;
static int scriptLen, scriptPos;
static uint32_t scriptBtns;
static void raw_push(int kind, SDL_JoystickID which, int index, int value);
static bool scriptKeys[SDL_NUM_SCANCODES]; /* input scripts' KEY:n */
static long scriptTapUp = -1;
static float tapX, tapY;
/* SWIPE:x0,y0,x1,y1 (fractions of the window): down, 4 moves a tick apart, up */
static float swipe[4];
static int swipeStep = -1;
/* DRAG:x,y puts a finger down and leaves it there, MOVE:x,y moves it, LIFT lifts it (WarioWare: Twisted!'s dial) */
static float dragX, dragY;
static bool dragDown;
static char pendingShot[160];
static char pendingLoad[160]; /* LOAD:file in an input script (regression tests) */

static void script_joy(const char* a);
static void script_virtual_pad(void);

static uint32_t parse_btns(const char* s) {
	static const char* names[B_COUNT] = { "A", "B", "X", "Y", "START", "SELECT", "HOME", "L", "R", "L2", "R2", "L3",
		                                  "UP", "DOWN", "LEFT", "RIGHT", "R3" };
	uint32_t m = 0;
	char buf[128];
	snprintf(buf, sizeof(buf), "%s", s);
	for (char* t = strtok(buf, "+"); t; t = strtok(NULL, "+")) {
		for (int i = 0; i < B_COUNT; ++i) {
			if (!strcmp(t, names[i])) m |= 1u << i;
		}
	}
	return m;
}


void ui_load_script(const char* path) {
	FILE* f = fopen(path, "r");
	if (!f) {
		fprintf(stderr, "cannot open input script %s\n", path);
		return;
	}
	char line[256];
	while (fgets(line, sizeof(line), f)) {
		long t;
		char what[160];
		if (line[0] == '#' || sscanf(line, "%ld %159s", &t, what) != 2) continue;
		ScriptLine* grown = realloc(script, sizeof(*script) * (scriptLen + 1));
		if (!grown) break;
		script = grown;
		ScriptLine* s = &script[scriptLen++];
		s->tick = t;
		s->btns = 0;
		s->action[0] = 0;
		if (!strncmp(what, "TAP:", 4) || !strncmp(what, "SWIPE:", 6) || !strncmp(what, "DRAG:", 5) || !strncmp(what, "MOVE:", 5) || !strcmp(what, "LIFT") || !strncmp(what, "SHOT:", 5) || !strncmp(what, "LOAD:", 5) || !strcmp(what, "QUIT") ||
		    !strncmp(what, "JOY", 3) || !strncmp(what, "KEY:", 4)) {
			snprintf(s->action, sizeof(s->action), "%s", what);
		} else {
			s->btns = parse_btns(what);
		}
	}
	fclose(f);
	script_virtual_pad();
}

/* SNESDUAL_DRAW_SHOTS_ONLY (tools/regress.py): nothing needs drawing this
 * frame, as an input script runs with no screenshot due and no touch,
 * swipe, load or joystick line within 30 ticks (the quick bar's layout and
 * hit areas are worked out as it's drawn). The game, map and HUD
 * pictures are still made every frame; only the screens aren't put
 * together. */
bool ui_scripted(void) { return scriptLen > 0; }

bool ui_script_quiet(void) {
	static int on = -1;
	if (on < 0) on = getenv("SNESDUAL_DRAW_SHOTS_ONLY") != NULL;
	if (!on || !scriptLen || pendingShot[0] || swipeStep >= 0 || scriptTapUp >= 0) return false;
	for (int i = 0; i < scriptLen; ++i) {
		if (!script[i].action[0] || !strncmp(script[i].action, "SHOT:", 5) || !strcmp(script[i].action, "QUIT")) continue;
		long d = script[i].tick - (long) ticks;
		if (d > -30 && d < 30) return false;
	}
	return true;
}

const char* ui_script_load(void) {
	static char path[160];
	if (!pendingLoad[0]) return NULL;
	snprintf(path, sizeof(path), "%s", pendingLoad);
	pendingLoad[0] = 0;
	return path;
}

static void push_finger(Uint32 type, float x, float y) {
	SDL_Event ev;
	memset(&ev, 0, sizeof(ev));
	ev.type = type;
	ev.tfinger.touchId = 1;
	ev.tfinger.fingerId = 1;
	ev.tfinger.x = x;
	ev.tfinger.y = y;
	ev.tfinger.windowID = SDL_GetWindowID(views[0].win);
	SDL_PushEvent(&ev);
}


static void run_script(void) {
	while (scriptPos < scriptLen && script[scriptPos].tick <= (long) ticks) {
		ScriptLine* s = &script[scriptPos++];
		if (!strncmp(s->action, "TAP:", 4)) {
			sscanf(s->action + 4, "%f,%f", &tapX, &tapY);
			push_finger(SDL_FINGERDOWN, tapX, tapY);
			scriptTapUp = (long) ticks + 2;
		} else if (!strncmp(s->action, "SWIPE:", 6)) {
			if (sscanf(s->action + 6, "%f,%f,%f,%f", &swipe[0], &swipe[1], &swipe[2], &swipe[3]) == 4) {
				push_finger(SDL_FINGERDOWN, swipe[0], swipe[1]);
				swipeStep = 0;
			}
		} else if (!strncmp(s->action, "DRAG:", 5)) {
			if (sscanf(s->action + 5, "%f,%f", &dragX, &dragY) == 2) push_finger(SDL_FINGERDOWN, dragX, dragY), dragDown = true;
		} else if (!strncmp(s->action, "MOVE:", 5)) {
			if (dragDown && sscanf(s->action + 5, "%f,%f", &dragX, &dragY) == 2) push_finger(SDL_FINGERMOTION, dragX, dragY);
		} else if (!strcmp(s->action, "LIFT")) {
			if (dragDown) push_finger(SDL_FINGERUP, dragX, dragY);
			dragDown = false;
		} else if (!strncmp(s->action, "SHOT:", 5)) {
			snprintf(pendingShot, sizeof(pendingShot), "%s", s->action + 5);
		} else if (!strncmp(s->action, "LOAD:", 5)) {
			snprintf(pendingLoad, sizeof(pendingLoad), "%s", s->action + 5);
		} else if (!strcmp(s->action, "QUIT")) {
			uiQuit = 1;
		} else if (!strncmp(s->action, "JOY", 3)) {
			script_joy(s->action);
		} else if (!strncmp(s->action, "KEY:", 4)) {
			/* a key by scancode, held until KEY:- (the button mapper's keys) */
			int sc;
			if (!strcmp(s->action, "KEY:-")) memset(scriptKeys, 0, sizeof(scriptKeys));
			else if (sscanf(s->action + 4, "%d", &sc) == 1 && sc > 0 && sc < SDL_NUM_SCANCODES) {
				if (!scriptKeys[sc]) raw_push('k', -1, sc, 1);
				scriptKeys[sc] = true;
			}
		} else {
			scriptBtns = s->btns;
		}
	}
	if (swipeStep >= 0) {
		float t = ++swipeStep / 4.0f;
		if (t > 1) t = 1;
		float x = swipe[0] + (swipe[2] - swipe[0]) * t, y = swipe[1] + (swipe[3] - swipe[1]) * t;
		push_finger(swipeStep <= 4 ? SDL_FINGERMOTION : SDL_FINGERUP, x, y);
		if (swipeStep > 4) swipeStep = -1;
	}
	if (scriptTapUp >= 0 && (long) ticks >= scriptTapUp) {
		push_finger(SDL_FINGERUP, tapX, tapY);
		scriptTapUp = -1;
	}
}

/* ------------------------------------------------------------- setup */

static void touch_ren(SDL_Renderer* ren);
static bool create_view(View* v, int display, const char* title, bool fullscreen, int ww, int wh) {
	Uint32 flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
	if (fullscreen) flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
	if (getenv("SNESDUAL_WINDOW")) sscanf(getenv("SNESDUAL_WINDOW"), "%dx%d", &ww, &wh);
	v->win = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED_DISPLAY(display), SDL_WINDOWPOS_CENTERED_DISPLAY(display),
	                          ww, wh, flags);
	if (!v->win) {
		fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
		return false;
	}
	v->ren = SDL_CreateRenderer(v->win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_TARGETTEXTURE |
	                                            (cfg->vsync ? SDL_RENDERER_PRESENTVSYNC : 0));
	if (!v->ren) {
		fprintf(stderr, "no GPU renderer: %s\n", SDL_GetError());
		v->ren = SDL_CreateRenderer(v->win, -1, 0);
	}
	if (!v->ren) {
		fprintf(stderr, "SDL_CreateRenderer: %s\n", SDL_GetError());
		return false;
	}
	{
		/* which renderer, and for OpenGL which GPU driver (a software one,
		 * such as llvmpipe, would mean no GPU at all) */
		SDL_RendererInfo ri;
		const char* gl = NULL;
		if (SDL_GetRendererInfo(v->ren, &ri) == 0 && !strncmp(ri.name, "opengl", 6)) {
			typedef const unsigned char* (*GetString)(unsigned int);
			GetString gs = (GetString) SDL_GL_GetProcAddress("glGetString");
			if (gs) gl = (const char*) gs(0x1F01); /* GL_RENDERER */
		}
		fprintf(stderr, "renderer: %s%s%s\n", SDL_GetRendererInfo(v->ren, &ri) == 0 ? ri.name : "?", gl ? ", " : "", gl ? gl : "");
	}
	SDL_SetRenderDrawBlendMode(v->ren, SDL_BLENDMODE_BLEND);
	SDL_SetRenderDrawColor(v->ren, 0, 0, 0, 255);
	SDL_RenderClear(v->ren);
	SDL_RenderPresent(v->ren);
	return true;
}


static void open_pads(void);
static void check_flip_pad(void);

/* ------------------------------------------------------- raw input */

/* The button mapper's view of the controllers: raw buttons, hats and axes
 * (and keys, which it can't map), queued while capturing. */
static bool rawCapture;
static RawInput rawQ[64];
static int rawHead, rawTail;

void ui_raw_capture(bool on) {
	rawCapture = on;
	rawHead = rawTail = 0;
}

static void raw_push(int kind, SDL_JoystickID which, int index, int value) {
	if (!rawCapture || (rawTail + 1) % 64 == rawHead) return;
	rawQ[rawTail] = (RawInput) { kind, which, index, value };
	rawTail = (rawTail + 1) % 64;
}

bool ui_next_raw(RawInput* r) {
	if (rawHead == rawTail) return false;
	*r = rawQ[rawHead];
	rawHead = (rawHead + 1) % 64;
	return true;
}

void ui_mapping_file(char* out, size_t n) {
	snprintf(out, n, "%s/controllers.txt", cfg->stateDir);
}

void ui_mapped_by_user(const char* guid) {
	for (int i = 0; i < nUserGuids; ++i) {
		if (!strcmp(userGuids[i], guid)) return;
	}
	if (nUserGuids < 16) snprintf(userGuids[nUserGuids++], sizeof(userGuids[0]), "%s", guid);
}

/* The GUIDs that controllers.txt has mappings for. */
static void load_user_guids(const char* path) {
	FILE* f = fopen(path, "r");
	if (!f) return;
	char line[1024];
	while (fgets(line, sizeof(line), f)) {
		if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') continue;
		line[strcspn(line, ",")] = 0;
		if (line[0]) ui_mapped_by_user(line);
	}
	fclose(f);
}

static void update_user_mapped(void) {
	for (int i = 0; i < 8; ++i) {
		padUserMapped[i] = false;
		if (!pads[i]) continue;
		char guid[40];
		SDL_JoystickGetGUIDString(SDL_JoystickGetGUID(SDL_GameControllerGetJoystick(pads[i])), guid, sizeof(guid));
		for (int k = 0; k < nUserGuids; ++k) {
			if (!strcmp(userGuids[k], guid)) padUserMapped[i] = true;
		}
	}
}

void ui_reopen_pads(void) {
	open_pads();
	update_user_mapped(); /* (an open controller's mapping changes in place) */
}

/* Keyboard keys set with the button mapper (a phone's keypad,
 * such as the CAT S22 Flip's, arrives as keys, not as a controller), kept in
 * <state_dir>/keys.txt as "name = scancode" lines, the names a controller
 * mapping's (dpup, b, start, lefttrigger...). Each counts as that controller
 * button, so it goes through the same A / B swap as a controller's. A key
 * set here no longer does what the built-in keys give it (Return: Start). */
#define KEYMAP_MAX 32
static struct {
	int sc;
	int btn; /* an SDL_GameControllerButton, or KEY_L2 / KEY_R2 */
} keyMap[KEYMAP_MAX];
static int nKeyMap;
enum { KEY_L2 = 1000, KEY_R2 };

void ui_key_file(char* out, size_t n) {
	snprintf(out, n, "%s/keys.txt", cfg->stateDir);
}

int ui_key_button(const char* name) {
	if (!strcmp(name, "lefttrigger")) return KEY_L2;
	if (!strcmp(name, "righttrigger")) return KEY_R2;
	SDL_GameControllerButton b = SDL_GameControllerGetButtonFromString(name);
	return b == SDL_CONTROLLER_BUTTON_INVALID ? -1 : (int) b;
}

/* one "name = scancode" binding (keys.txt's lines, deviceKeys' words) */
static void key_bind(const char* name, int sc) {
	int btn = ui_key_button(name);
	if (nKeyMap >= KEYMAP_MAX || btn < 0 || sc <= 0 || sc >= SDL_NUM_SCANCODES) return;
	keyMap[nKeyMap].sc = sc;
	keyMap[nKeyMap].btn = btn;
	++nKeyMap;
}

/* Devices whose keypad has keys built in, used while there's no keys.txt
 * (Map Buttons writes one, which then wins): by Android's ro.product.model
 * (SNESDUAL_KEYS_MODEL stands in for it in tests). The D-pad's arrows are the
 * built-in keys already. */
static const struct {
	const char* model;
	const char* keys;
} deviceKeys[] = {
	/* the CAT S22 Flip's keypad, the player's layout:
	 * A 3, B 1, X 2, Y 5, L 4, R 6, L2 7, R2 9, Select 8, Start 0 */
	{ "S22 FLIP", "b=32 a=30 x=31 y=34 leftshoulder=33 rightshoulder=35 lefttrigger=36 righttrigger=38 back=37 start=39" },
};

static void device_keys(void) {
	char model[96] = "";
	if (getenv("SNESDUAL_KEYS_MODEL")) snprintf(model, sizeof(model), "%s", getenv("SNESDUAL_KEYS_MODEL"));
	for (size_t d = 0; model[0] && d < SDL_arraysize(deviceKeys); ++d) {
		if (SDL_strcasecmp(model, deviceKeys[d].model)) continue;
		const char* p = deviceKeys[d].keys;
		char name[32];
		int sc, n;
		while (sscanf(p, " %31[a-z0-9]=%d%n", name, &sc, &n) == 2) key_bind(name, sc), p += n;
		fprintf(stderr, "keyboard keys: built in for %s (%d set; Map Buttons replaces them)\n", model, nKeyMap);
		return;
	}
}

void ui_load_keys(void) {
	nKeyMap = 0;
	char path[600];
	ui_key_file(path, sizeof(path));
	FILE* f = fopen(path, "r");
	if (!f) {
		device_keys();
		return;
	}
	char line[256];
	while (fgets(line, sizeof(line), f)) {
		char name[32];
		int sc;
		if (line[0] == '#' || sscanf(line, " %31[a-z0-9] = %d", name, &sc) != 2) continue;
		key_bind(name, sc);
	}
	fclose(f);
	fprintf(stderr, "keyboard keys: %s (%d set)\n", path, nKeyMap);
}

static bool key_down(const Uint8* k, int sc) {
	return k[sc] || scriptKeys[sc];
}

bool ui_keys_held(void) {
	int n;
	const Uint8* k = SDL_GetKeyboardState(&n);
	for (int i = 1; i < n && i < SDL_NUM_SCANCODES; ++i) {
		if (key_down(k, i)) return true;
	}
	return false;
}

/* a built-in key, unless the player set that key to something */
static bool builtin_key(const Uint8* k, int sc) {
	for (int i = 0; i < nKeyMap; ++i) {
		if (keyMap[i].sc == sc) return false;
	}
	return key_down(k, sc);
}

/* Input scripts can press a virtual controller's raw inputs (testing the
 * mapper): JOYBTN:n, JOYHAT:v, JOYAXIS:n,v; JOYBTN:- lets go of them all. */
static SDL_Joystick* scriptPad;
static Sint16 scriptPadRest[6];
static void script_virtual_pad(void) {
	bool wanted = false;
	for (int i = 0; i < scriptLen; ++i) wanted |= !strncmp(script[i].action, "JOY", 3);
	if (!wanted) return;
	int idx = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, 6, 20, 1);
	if (idx >= 0) scriptPad = SDL_JoystickOpen(idx);
	SDL_JoystickUpdate();
	for (int i = 0; scriptPad && i < 6; ++i) scriptPadRest[i] = SDL_JoystickGetAxis(scriptPad, i);
	if (!scriptPad) fprintf(stderr, "no virtual controller: %s\n", SDL_GetError());
	open_pads();
}

static void script_joy(const char* a) {
	if (!scriptPad) return;
	int n, v;
	if (!strcmp(a, "JOYBTN:-")) {
		for (int i = 0; i < 20; ++i) SDL_JoystickSetVirtualButton(scriptPad, i, 0);
		SDL_JoystickSetVirtualHat(scriptPad, 0, SDL_HAT_CENTERED);
		for (int i = 0; i < 6; ++i) SDL_JoystickSetVirtualAxis(scriptPad, i, scriptPadRest[i]);
	} else if (sscanf(a, "JOYBTN:%d", &n) == 1) {
		SDL_JoystickSetVirtualButton(scriptPad, n, 1);
	} else if (sscanf(a, "JOYHAT:%d", &v) == 1) {
		SDL_JoystickSetVirtualHat(scriptPad, 0, (Uint8) v);
	} else if (sscanf(a, "JOYAXIS:%d,%d", &n, &v) == 2) {
		SDL_JoystickSetVirtualAxis(scriptPad, n, (Sint16) v);
	}
}

/* A controller that folds over the bottom of a phone held upright (8BitDo's
 * FlipPad): with pad_cover = auto, the screens are kept above it
 * while one is plugged in. Known by its name; SNESDUAL_TEST_PAD names a pretend
 * one (tests). */
static bool flipPadIn;

static bool flip_pad_name(const char* name) {
	if (!name) return false;
	char low[128];
	size_t n = 0;
	for (; name[n] && n < sizeof(low) - 1; ++n) low[n] = (char) tolower((unsigned char) name[n]);
	low[n] = 0;
	return strstr(low, "flippad") || strstr(low, "flip pad");
}

static void check_flip_pad(void) {
	bool in = flip_pad_name(getenv("SNESDUAL_TEST_PAD"));
	for (int i = 0; i < SDL_NumJoysticks() && !in; ++i) in = flip_pad_name(SDL_JoystickNameForIndex(i));
	if (in == flipPadIn) return;
	flipPadIn = in;
	fprintf(stderr, "controller over the screen (FlipPad): %s (pad_cover = %s)\n", in ? "plugged in" : "gone", cfg->padCover);
	if (views[0].ren && !strcmp(cfg->padCover, "auto")) ui_layout();
}

static void open_pads(void) {
	for (int i = 0; i < SDL_NumJoysticks() && i < 8; ++i) {
		if (!pads[i] && SDL_IsGameController(i)) {
			pads[i] = SDL_GameControllerOpen(i);
			if (pads[i]) {
				fprintf(stderr, "controller: %s (%04x:%04x)\n", SDL_GameControllerName(pads[i]), SDL_JoystickGetDeviceVendor(i), SDL_JoystickGetDeviceProduct(i));
				char* map = SDL_GameControllerMapping(pads[i]);
				if (map) fprintf(stderr, "  mapping: %s\n", map), SDL_free(map);
			}
		} else if (!pads[i] && rawJoys[i] && SDL_IsGameController(i)) {
			/* mapped since (the button mapper): a controller now */
			SDL_JoystickClose(rawJoys[i]);
			rawJoys[i] = NULL;
			pads[i] = SDL_GameControllerOpen(i);
			if (pads[i]) fprintf(stderr, "controller: %s (mapped)\n", SDL_GameControllerName(pads[i]));
		} else if (!pads[i] && !rawJoys[i]) {
			rawJoys[i] = SDL_JoystickOpen(i);
			if (rawJoys[i]) fprintf(stderr, "joystick without mapping: %s (%04x:%04x)\n", SDL_JoystickName(rawJoys[i]), SDL_JoystickGetDeviceVendor(i), SDL_JoystickGetDeviceProduct(i));
		}
	}
	update_user_mapped();
	check_flip_pad();
}

bool ui_init(Config* c, bool wantDual) {
	double tUi = trace_ms();
	cfg = c;
	debug = getenv("SNESDUAL_DEBUG") != NULL;
	SDL_SetHint(SDL_HINT_APP_NAME, "SNES DS");
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
	/* SDL drops controller events while the window isn't focused. Under sway
	 * with both panels (stock ROCKNIX on the RG DS) our window may
	 * never get focus, and a tap doesn't give it any: keep the buttons
	 * coming regardless. The environment variable still overrides this. */
	SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
	setenv("SDL_VIDEO_WAYLAND_WMCLASS", "snes-dual", 0);
	/* (the web build's sound too: web/sdl_audio_web.c, pulled by the page) */
	const Uint32 audioInit = SDL_INIT_AUDIO;
	if (SDL_Init(SDL_INIT_VIDEO | audioInit | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS) != 0) {
		fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
		return false;
	}
	tUi = trace_since("ui_init: SDL_Init (video, audio, controllers)", tUi);
	SDL_ShowCursor(SDL_DISABLE);
	SDL_GameControllerAddMappingsFromFile("gamecontrollerdb.txt");
	if (getenv("SDL_GAMECONTROLLERCONFIG_FILE")) {
		SDL_GameControllerAddMappingsFromFile(getenv("SDL_GAMECONTROLLERCONFIG_FILE"));
	}
	/* mappings made with the button mapper on this device (they win) */
	char mapFile[600];
	ui_mapping_file(mapFile, sizeof(mapFile));
	if (SDL_GameControllerAddMappingsFromFile(mapFile) > 0) fprintf(stderr, "button mappings: %s\n", mapFile);
	load_user_guids(mapFile);
	ui_load_keys();
	open_pads();
	tUi = trace_since("ui_init: controllers opened", tUi);

	int displays = SDL_GetNumVideoDisplays();
	const char* driver = SDL_GetCurrentVideoDriver();
	bool underSway = getenv("SWAYSOCK") != NULL;
	bool dual = !strcmp(cfg->layout, "dual") ||
	            (wantDual && !strcmp(cfg->layout, "auto") && displays >= 2 && !underSway);
	bool fullscreen = strcmp(driver, "offscreen") && strcmp(driver, "dummy") && strcmp(driver, "x11") &&
	                  strcmp(driver, "windows") && strcmp(driver, "cocoa") && !getenv("SNESDUAL_WINDOWED");
	const bool two = getenv("SNESDUAL_TWO_WINDOWS") != NULL; /* (tests: a window per screen, as on BananaOS, on one display) */
	if (two) dual = true, displays = 2, fullscreen = false;
	fprintf(stderr, "video driver %s, %d display(s)%s -> %s\n", driver, displays, underSway ? ", sway" : "",
	        dual && displays >= 2 ? "two windows" : "one window");
	for (int i = 0; i < displays && i < 4; ++i) {
		SDL_Rect b = { 0 };
		SDL_GetDisplayBounds(i, &b);
		const char* name = SDL_GetDisplayName(i);
		fprintf(stderr, "  display %d: %s, %dx%d at %d,%d\n", i, name ? name : "?", b.w, b.h, b.x, b.y);
	}
	fprintf(stderr, "touch devices: %d\n", SDL_GetNumTouchDevices());
	if (dual && displays >= 2) {
		nViews = 2;
		/* ROCKNIX's KWin session (Dec 2026) sends every fullscreen
		 * window to the top panel unless its title has a word such as "Bottom"
		 * (its dualscreen.js), and lights the second panel (DEVICE_SECOND_SCREEN,
		 * DSI-1) only while a window covers it: the window on that panel says so */
		const char* secondOut = getenv("DEVICE_SECOND_SCREEN");
		const char* titles[2] = { "SNES DS", "SNES DS map" };
		for (int i = 0; i < 2 && secondOut && secondOut[0]; ++i) {
			const char* name = SDL_GetDisplayName(i);
			if (name && !strcmp(name, secondOut)) {
				titles[i] = "SNES DS Bottom screen";
				fprintf(stderr, "display %d (%s) is the system's second screen: its window is named for it\n", i, name);
			}
		}
		if (!create_view(&views[0], 0, titles[0], !two, 720, 480) ||
		    !create_view(&views[1], two ? 0 : 1, titles[1], !two, 720, 480)) {
			return false;
		}
	} else {
		nViews = 1;
		bool single = !strcmp(cfg->layout, "single");
		int ww = single ? 720 : 1440, wh = 480;
		if (getenv("SDL_BANANA_PANELS")) {
			/* BananaOS (no compositor): Banana's SDL makes the display both
			 * panels together; the window covers it, and is split like sway's */
			SDL_DisplayMode m;
			if (SDL_GetDesktopDisplayMode(0, &m) == 0 && m.w > 0 && m.h > 0) ww = m.w, wh = m.h;
			fprintf(stderr, "BananaOS: both panels as one window, %dx%d\n", ww, wh);
		}
		if (!create_view(&views[0], 0, "SNES DS", fullscreen, ww, wh)) return false;
	}
	ui_layout();
	return true;
}

static void text_cache_drop(void);
static void disc_drop(void);

/* After a wake (or a renderer reset): the textures ui.c keeps for itself
 * (the scaling pipeline's, the text images, the disc) are let go, to be
 * made again as they're next needed. */
/* the scaling pipeline's cached textures (render targets, shader masks) let go */
static void pipe_drop(void) {
	for (int v = 0; v < 2; ++v) {
		for (int i = 0; i < PIPE_CACHE; ++i) {
			if (pipeTargets[v][i].tex) SDL_DestroyTexture(pipeTargets[v][i].tex);
			if (pipeGrids[v][i].tex) SDL_DestroyTexture(pipeGrids[v][i].tex);
			memset(&pipeTargets[v][i], 0, sizeof(pipeTargets[v][i]));
			memset(&pipeGrids[v][i], 0, sizeof(pipeGrids[v][i]));
		}
	}
}

void ui_textures_reset(void) {
	pipe_drop();
	text_cache_drop();
	disc_drop();
}

void ui_shutdown(void) {
	double tSd = trace_ms();
	pipe_drop();
	tSd = trace_since("ui_shutdown: scaling textures destroyed", tSd);
	for (int i = 0; i < nViews; ++i) {
		if (i == 0 || views[i].ren != views[0].ren) shade_forget(views[i].ren), SDL_DestroyRenderer(views[i].ren);
		if (views[i].win) SDL_DestroyWindow(views[i].win);
		if (views[i].surf) SDL_FreeSurface(views[i].surf);
		views[i] = (View) { 0 };
	}
	tSd = trace_since("ui_shutdown: renderers and windows destroyed", tSd);
	SDL_Quit();
	trace_since("ui_shutdown: SDL_Quit", tSd);
}

static void layout_screens(void);

void ui_layout(void) {
	layout_screens();
	ui_layout_pictures();
}

bool ui_screens_differ(void) {
	if (nScreens < 2) return false;
	double a0 = (double) screens[0].rect.w / SDL_max(1, screens[0].rect.h);
	double a1 = (double) screens[1].rect.w / SDL_max(1, screens[1].rect.h);
	return fabs(a0 - a1) > 0.02 * SDL_max(a0, a1);
}

/* Dual-screen handhelds whose screens' sizes we know: the
 * top and bottom screens' resolutions (either way round) and diagonals in
 * inches, for their pixels per inch, which what Android reports doesn't
 * always match. Two with the same resolutions (the Retroid Pocket Duo and
 * Duo Lite): the one nearer what the system reports, else the first. */
static const struct {
	const char* name;
	int tw, th; float tin;
	int bw, bh; float bin;
} knownDevices[] = {
	{ "AYN Thor", 1920, 1080, 6.0f, 1240, 1080, 3.92f },
	{ "Retroid Pocket Duo", 1920, 1080, 5.5f, 1280, 960, 4.5f },
	{ "Retroid Pocket Duo Lite", 1920, 1080, 5.5f, 1280, 960, 4.2f },
	{ "AYANEO Pocket DS", 1920, 1080, 7.0f, 1024, 768, 5.0f },
	{ "Anbernic RG DDS", 1200, 720, 4.7f, 960, 720, 4.0f },
	{ "Anbernic RG DS Plus", 1024, 768, 4.3f, 1024, 768, 4.3f },
	{ "Anbernic RG DS", 640, 480, 4.0f, 640, 480, 4.0f },
};

static bool same_res(int w, int h, int kw, int kh) {
	return (w == kw && h == kh) || (w == kh && h == kw);
}

/* the system's own figure: Android's DisplayMetrics, or SDL's with a window per display */
static float reported_ppi(int screen) {
	int v = screens[screen].view;
	float ppi = 0;
	if (nViews == 2) {
		float d = 0;
		int di = SDL_GetWindowDisplayIndex(views[v].win);
		if (di >= 0 && SDL_GetDisplayDPI(di, &d, NULL, NULL) == 0) ppi = d;
	}
	return ppi >= 80 && ppi <= 1000 ? ppi : 0; /* (anything else is a made-up value) */
}

float ui_screen_ppi(int screen) {
	if (screen < 0 || screen >= nScreens) return 0;
	float top = 0, bottom = 0;
	if (cfg->screenPpi[0] && sscanf(cfg->screenPpi, "%f,%f", &top, &bottom) == 2 && top > 0 && bottom > 0) return screen ? bottom : top;
	if (nScreens == 2) {
		const SDL_Rect* t = &screens[0].rect;
		const SDL_Rect* b = &screens[1].rect;
		int pick = -1;
		float best = 1e9f, rb = reported_ppi(1);
		for (int i = 0; i < (int) SDL_arraysize(knownDevices); ++i) {
			if (!same_res(t->w, t->h, knownDevices[i].tw, knownDevices[i].th) || !same_res(b->w, b->h, knownDevices[i].bw, knownDevices[i].bh)) continue;
			float bp = hypotf(knownDevices[i].bw, knownDevices[i].bh) / knownDevices[i].bin;
			float d = rb > 0 ? fabsf(bp - rb) : (pick < 0 ? 0 : 1e9f);
			if (d < best) best = d, pick = i;
		}
		if (pick >= 0) {
			static int logged = -1;
			if (logged != pick) logged = pick, fprintf(stderr, "screens: known device, %s\n", knownDevices[pick].name);
			return screen ? hypotf(knownDevices[pick].bw, knownDevices[pick].bh) / knownDevices[pick].bin
			              : hypotf(knownDevices[pick].tw, knownDevices[pick].th) / knownDevices[pick].tin;
		}
	}
	return reported_ppi(screen);
}

/* screen_match (Display: screen shapes; experimental): the wider screen's
 * pictures keep to the other screen's shape (aspect: the largest such area,
 * centred), or also its real size (size: by the screens' pixels per inch,
 * against the edge nearest the other screen: a top screen's bottom), so a
 * picture that goes on over both (Pokémon Pinball's table) carries on
 * across. Nothing when the shapes already match. */
void ui_layout_pictures(void) {
	/* screen_placement = no_gap: with two screens, the top one's
	 * pictures against its bottom edge and the bottom one's against its
	 * top, so the two are as close together as they can be */
	bool gap = !strcmp(cfg->screenPlace, "no_gap") && nScreens == 2;
	for (int i = 0; i < nScreens; ++i) {
		screens[i].pic = (SDL_Rect) { 0, 0, screens[i].rect.w, screens[i].rect.h };
		screens[i].align = gap ? (i == 0 ? 1 : -1) : 0;
	}
	bool aspect = !strcmp(cfg->screenMatch, "aspect"), size = !strcmp(cfg->screenMatch, "size");
	static char logged[96];
	char note[64] = "";
	if ((aspect || size) && ui_screens_differ()) {
		double a0 = (double) screens[0].rect.w / screens[0].rect.h, a1 = (double) screens[1].rect.w / screens[1].rect.h;
		int wide = a0 > a1 ? 0 : 1, narrow = 1 - wide;
		const SDL_Rect* W = &screens[wide].rect;
		const SDL_Rect* N = &screens[narrow].rect;
		double a = (double) N->w / N->h;
		int w = W->h * a + 0.5, h = W->h;
		float pw = ui_screen_ppi(wide), pn = ui_screen_ppi(narrow);
		if (size && pw > 0 && pn > 0) w = N->w * pw / pn + 0.5, h = N->h * pw / pn + 0.5;
		else if (size) snprintf(note, sizeof(note), " (sizes not known: shapes only)");
		if (w > W->w) h = h * W->w / w, w = W->w;
		if (h > W->h) w = w * W->h / h, h = W->h;
		int y = size ? (wide == 0 ? W->h - h : 0) : (W->h - h) / 2;
		screens[wide].pic = (SDL_Rect) { (W->w - w) / 2, y, w, h };
		snprintf(note + strlen(note), sizeof(note) - strlen(note), " %dx%d on screen %d", w, h, wide);
	}
	char line[96];
	snprintf(line, sizeof(line), "%s%s, placement %s", cfg->screenMatch, note, gap ? "no_gap" : "center");
	if (strcmp(line, logged)) {
		snprintf(logged, sizeof(logged), "%s", line);
		fprintf(stderr, "screen shapes: %s (ppi %.0f / %.0f)\n", line, ui_screen_ppi(0), ui_screen_ppi(1));
	}
}

static bool oneDisplay; /* (set by layout_screens) */
static bool stripMode; /* the game list's strip over the list (set by layout_screens) */
static bool gameAlone; /* the game's second screen only ever shows its logo (ui_set_game_alone) */
static float stripPx;  /* the strip's layout unit */
static int stripExtra; /* pixels the strip needs beyond UI_STRIP_UNITS (a larger ROM path) */
bool ui_list_strip(void) { return stripMode; }
static enum UiFace face = UI_FACE_GAME; /* what is up: decides how one display is cut */

/* The one place that says how one display is cut, by what is up:
 * - the game: both screens on it as One display says (Game only: one);
 * - a menu (the pause menu and its screens, the game list's Settings and
 *   its screens, the update notice): one screen over the whole display;
 * - the game list: both screens as One display says, as on a two-screen
 *   device (the list on the touch screen, the game's preview on the
 *   other), unless the list's part would be too small or the wrong shape
 *   (list_part_fits): then the list alone.
 * Two displays (or a window over two panels) aren't cut: this changes nothing there. */
void ui_face(enum UiFace f) {
	if (f == face) return;
	face = f;
	if (oneDisplay) ui_layout();
}

/* the game playing has nothing but its logo for the second screen
 * (second_logo_only_game): on a small display it has all of it */
void ui_set_game_alone(bool alone) {
	if (alone == gameAlone) return;
	gameAlone = alone;
	if (oneDisplay && face == UI_FACE_GAME) ui_layout();
}

enum UiFace ui_face_now(void) {
	return face;
}

bool ui_one_display(void) {
	return oneDisplay;
}

/* the game list's part of one display is big enough and of a shape its
 * header, sort bar and tiles are laid out for (they're sized by its height):
 * at least the RG DS's 640x480 screen, and from a little narrower than
 * square (a phone held upright, stacked: 1080x1200) to twice as wide as tall */
static bool list_part_fits(SDL_Rect r) {
	return r.w >= 640 && r.h >= 480 && r.w * 10 >= r.h * 8 && r.w <= r.h * 2;
}

/* How many of the window's rows, from the bottom, a controller over the
 * display covers (pad_cover; above): only held upright, with one display;
 * pad_cover_mm by the display's pixels per inch, else 45 % of it, and never
 * more than 60 %. */
static int pad_cover(int w, int h) {
	if (nViews != 1 || h <= w || !strcmp(cfg->padCover, "off") || (!strcmp(cfg->padCover, "auto") && !flipPadIn)) return 0;
	float hd = 0, vd = 0;
	int di = views[0].win ? SDL_GetWindowDisplayIndex(views[0].win) : -1;
	if (di >= 0 && SDL_GetDisplayDPI(di, NULL, &hd, &vd) == 0 && hd > 0) vd = (hd + vd) / 2;
	int px = vd >= 80 && vd <= 1000 ? (int) (SDL_clamp(cfg->padCoverMm, 0, 200) / 25.4f * vd) : h * 45 / 100;
	px = SDL_min(px, h * 60 / 100);
	static int logged = -1;
	if (px != logged) logged = px, fprintf(stderr, "screens: %d rows kept for the controller over the screen (%d mm at %.0f ppi)\n", px, cfg->padCoverMm, vd);
	return px;
}

static void layout_screens(void) {
	oneDisplay = false;
	stripMode = false;
	if (nViews == 2) {
		nScreens = 2;
		/* a window per display, the top screen the one whose display is
		 * higher in the layout (ROCKNIX's KWin, Dec 2026, numbers the bottom
		 * panel DSI-1 display 0, at 0,768 below DSI-2). Displays side by side
		 * or all at 0,0 (SDL's KMSDRM on BananaOS) keep display 0 on top, as
		 * before. top_screen = app / second says which instead. */
		SDL_Rect b0 = { 0 }, b1 = { 0 };
		int d0 = SDL_GetWindowDisplayIndex(views[0].win), d1 = SDL_GetWindowDisplayIndex(views[1].win);
		bool placed = d0 >= 0 && d1 >= 0 && d0 != d1 && SDL_GetDisplayBounds(d0, &b0) == 0 && SDL_GetDisplayBounds(d1, &b1) == 0;
		bool appOnTop = !strcmp(cfg->topScreen, "app") ? true
		                : !strcmp(cfg->topScreen, "second") ? false
		                : !(placed && b1.y + b1.h <= b0.y);
		static int logged = -1;
		if (logged != appOnTop) {
			logged = appOnTop;
			fprintf(stderr, "screens: display %d on top (display %d at %d,%d, display %d at %d,%d; top_screen = %s)\n", appOnTop ? d0 : d1,
			        d0, b0.x, b0.y, d1, b1.x, b1.y, cfg->topScreen);
		}
		for (int i = 0; i < 2; ++i) {
			int w, h;
			view_size(i, &w, &h);
			screens[appOnTop ? i : 1 - i] = (Screen) { i, { 0, 0, w, h } };
		}
		return;
	}
	int w, h;
	SDL_GetRendererOutputSize(views[0].ren, &w, &h);
	/* tests: two screens of other sizes stacked in the window (the top one
	 * first), as on devices whose screens differ: SNESDUAL_SCREENS=1920x1080,1240x1080
	 * (with SNESDUAL_WINDOW the larger width x the heights together) */
	int tw0, th0, tw1, th1;
	if (getenv("SNESDUAL_SCREENS") && sscanf(getenv("SNESDUAL_SCREENS"), "%dx%d,%dx%d", &tw0, &th0, &tw1, &th1) == 4) {
		nScreens = 2;
		screens[0] = (Screen) { 0, { (w - tw0) / 2, 0, tw0, th0 } };
		screens[1] = (Screen) { 0, { (w - tw1) / 2, th0, tw1, th1 } };
		return;
	}
	/* a controller over the bottom of the display (above): the screens cut
	 * from the part above it */
	int cover = pad_cover(w, h);
	h -= cover;
	const char* lay = cfg->layout;
	/* a hinge across the middle of one display (Surface Duo spanned over
	 * both screens): a screen each side of it, the hinge's
	 * pixels left out */
	int gap = 0;
	if (!strcmp(lay, "auto") || !strcmp(lay, "dual")) {
		if (gap > 0) lay = h > w ? "span-v" : "span-h";
		else lay = w >= h * 18 / 10 ? "span-h" : h >= w * 12 / 10 ? "span-v" : "single";
	}
	/* a small display cut in two by itself (Android, no hinge; the CAT
	 * S22 Flip's 480x640): each half too small for the game list (the list's
	 * measure), so it's cut as one display is instead, One display's Game only
	 * standing for automatic there (smallSplit, below) */
	bool smallSplit = false;
	static char logged[64];
	char line[64];
	snprintf(line, sizeof(line), "%dx%d %s gap %d cover %d", w, h + cover, lay, gap, cover);
	if (strcmp(line, logged)) snprintf(logged, sizeof(logged), "%s", line), fprintf(stderr, "screens: one window, %s\n", line);
	if (!strcmp(lay, "span-h")) {
		nScreens = 2;
		int s = (w - gap) / 2;
		screens[0] = (Screen) { 0, { 0, 0, s, h } };
		screens[1] = (Screen) { 0, { s + gap, 0, w - s - gap, h } };
	} else if (!strcmp(lay, "span-v")) {
		nScreens = 2;
		int s = (h - gap) / 2;
		screens[0] = (Screen) { 0, { 0, 0, w, s } };
		screens[1] = (Screen) { 0, { 0, s + gap, w, h - s - gap } };
	} else {
		/* one display, both screens on it: the game and the
		 * second screen side by side (the long way of the display with
		 * "auto") or stacked, the second one's share of it 50 / 40 / 30 %.
		 * Where the game is (swap) is the player's, as with two screens. */
		oneDisplay = true;
		const char* sl = cfg->singleLayout;
		/* a small display's Game only (the default) is automatic: both screens,
		 * but the whole display for a game with nothing but its logo for the second */
		if (smallSplit && !strcmp(sl, "off") && !(face == UI_FACE_GAME && gameAlone)) sl = "auto";
		bool together = strcmp(sl, "off") != 0 && strcmp(sl, "single") != 0 && face != UI_FACE_MENU;
		if (together) {
			bool side = !strcmp(sl, "side") || (!strcmp(sl, "auto") && w >= h);
			int pct = !strcmp(cfg->singleSize, "small") ? 30 : !strcmp(cfg->singleSize, "medium") ? 40 : 50;
			int total = side ? w : h;
			int sec = total * pct / 100, gm = total - sec;
			int a = cfg->swap ? sec : gm; /* screen 0's length, screen 1's the rest */
			nScreens = 2;
			if (side) {
				screens[0] = (Screen) { 0, { 0, 0, a, h } };
				screens[1] = (Screen) { 0, { a, 0, w - a, h } };
			} else {
				screens[0] = (Screen) { 0, { 0, 0, w, a } };
				screens[1] = (Screen) { 0, { 0, a, w, h - a } };
			}
			static char loggedS[96];
			char ls[96];
			bool fits = true;
			if (face == UI_FACE_LIST) fits = list_part_fits(screens[ui_touch_screen()].rect);
			snprintf(ls, sizeof(ls), "%dx%d %s %d%% swap %d%s", w, h, side ? "side" : "stacked", pct, cfg->swap,
			         face == UI_FACE_LIST ? (fits ? " (game list)" : " (game list: its part too small, the strip over the list)") : "");
			if (strcmp(ls, loggedS)) snprintf(loggedS, sizeof(loggedS), "%s", ls), fprintf(stderr, "screens: both on one display, %s\n", ls);
			if (fits) return;
		}
		nScreens = 1;
		screens[0] = (Screen) { 0, { 0, 0, w, h } };
		if (face == UI_FACE_LIST) {
			/* never the list alone on one display: the selected game's details
			 * in a strip across the top (a unit of a 256th of the width, as the RG DS
			 * Plus's other screen is across, the strip at most a quarter of the height),
			 * the list under it */
			stripPx = SDL_max(2.0f, SDL_min(w / 256.0f, h / 4.0f / UI_STRIP_UNITS));
			int s = SDL_min((int) (stripPx * UI_STRIP_UNITS) + stripExtra, h / 2);
			nScreens = 2;
			stripMode = true;
			screens[0] = (Screen) { 0, { 0, 0, w, s } };
			screens[1] = (Screen) { 0, { 0, s, w, h - s } };
			static char loggedS[64];
			char ls[64];
			snprintf(ls, sizeof(ls), "%dx%d, strip %d", w, h, s);
			if (strcmp(ls, loggedS)) snprintf(loggedS, sizeof(loggedS), "%s", ls), fprintf(stderr, "screens: game list strip, %s\n", ls);
		}
	}
}

static void sway_span(void) {
	if (!cfg->sway || !getenv("SWAYSOCK") || nViews != 1 || !strcmp(cfg->layout, "single")) return;
	char cmd[256];
	snprintf(cmd, sizeof(cmd), "swaymsg '[pid=%d] fullscreen enable global' >/dev/null 2>&1", (int) getpid());
	if (system(cmd) != 0) fprintf(stderr, "note: swaymsg global fullscreen failed\n");
}

void ui_tick(void) {
	++ticks;
	if (ticks == 2 || ticks == 30 || ticks == 120) sway_span();
	run_script();
	if (cfg->quitAfter && (long) ticks >= cfg->quitAfter) uiQuit = 1;
}

uint64_t ui_ticks(void) {
	return ticks;
}

int ui_touch_screen(void) {
	if (nScreens < 2) return 0;
	if (stripMode) return 1; /* (the list, under the strip) */
	return !strcmp(cfg->touchScreen, "first") ? 0 : 1;
}

int ui_other_screen(void) {
	if (nScreens < 2) return 0;
	return 1 - ui_touch_screen();
}

/* ------------------------------------------------------------- input */

static int view_of_window(Uint32 id) {
	for (int i = 0; i < nViews; ++i) {
		if (views[i].win && SDL_GetWindowID(views[i].win) == id) return i;
	}
	return -1;
}

static void queue_pointer(int kind, int view, float px, float py, bool normalized) {
	Pointer p = { kind, 0, 0, 0 };
	int ts = ui_touch_screen();
	if (normalized && !strcmp(cfg->touchMap, "screen")) {
		/* touch panel coordinates cover just the touch screen (a finger on
		 * its right or bottom edge comes as 1.0, or a little past 0-1 as it
		 * slides off: kept on the screen, so a lift there isn't lost) */
		p.screen = ts;
		p.x = SDL_clamp((int) (px * screens[ts].rect.w), 0, screens[ts].rect.w - 1);
		p.y = SDL_clamp((int) (py * screens[ts].rect.h), 0, screens[ts].rect.h - 1);
	} else {
		if (view < 0) view = screens[ts].view;
		int w, h;
		view_size(view, &w, &h);
		int x, y;
		if (normalized) {
			/* (kept in the view: 1.0 at the right or bottom edge, a little
			 * past 0-1 sliding off; dropped, a lift there would be lost) */
			x = SDL_clamp((int) (px * w), 0, w - 1);
			y = SDL_clamp((int) (py * h), 0, h - 1);
		} else {
			int ww, wh;
			SDL_GetWindowSize(views[view].win, &ww, &wh);
			x = (int) (px * w / (ww ? ww : 1));
			y = (int) (py * h / (wh ? wh : 1));
		}
		p.screen = -1;
		for (int i = 0; i < nScreens; ++i) {
			SDL_Rect* r = &screens[i].rect;
			if (screens[i].view == view && x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h) {
				p.screen = i;
				p.x = x - r->x;
				p.y = y - r->y;
			}
		}
		if (p.screen < 0) return;
	}
	if (debug) fprintf(stderr, "pointer kind %d screen %d at %d,%d\n", p.kind, p.screen, p.x, p.y);
	int next = (pqTail + 1) % PQ;
	if (next != pqHead) {
		pq[pqTail] = p;
		pqTail = next;
	}
}

bool ui_next_pointer(Pointer* p) {
	if (pqHead == pqTail) return false;
	*p = pq[pqHead];
	pqHead = (pqHead + 1) % PQ;
	return true;
}

static bool mouseDown;
static void (*backgroundFn)(void);

void ui_on_background(void (*fn)(void)) {
	backgroundFn = fn;
}

static void (*foregroundFn)(void);

void ui_on_foreground(void (*fn)(void)) {
	foregroundFn = fn;
}

#if defined(__linux__)
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
/* touch_device: the touchscreen read straight from its input device. One
 * finger: its position and whether it's down, sent on as SDL's would be. */
static int evTouchFd = -2; /* -2: not opened yet; -1: none */
static int evVolFd = -2;   /* the volume keys' device, the same way */
static struct { int min, max; } evAx[2];
static int evX, evY, evDown, evWasDown, evLogged;
static bool evMoved;

static void evdev_touch_poll(void) {
	if (evTouchFd == -2) {
		evTouchFd = -1;
		if (!cfg->touchDevice[0]) return;
		/* the system call itself, not libc's open: on the AYN Thor, started
		 * from Steam (Armada's Game Mode), open answered ENODEV for the
		 * touchscreens in MHGU Recomp's DRM lease build while the system call
		 * worked (Steam's preloaded overlay library is the likely cause) */
		evTouchFd = (int) syscall(SYS_openat, AT_FDCWD, cfg->touchDevice, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
		if (evTouchFd < 0) {
			fprintf(stderr, "touch device %s: can't open it\n", cfg->touchDevice);
			return;
		}
		for (int a = 0; a < 2; ++a) {
			struct input_absinfo ai = { 0 };
			if (ioctl(evTouchFd, EVIOCGABS(a ? ABS_MT_POSITION_Y : ABS_MT_POSITION_X), &ai) < 0 || ai.maximum <= ai.minimum) {
				ioctl(evTouchFd, EVIOCGABS(a ? ABS_Y : ABS_X), &ai);
			}
			evAx[a].min = ai.minimum, evAx[a].max = ai.maximum;
		}
		if (cfg->touchRotate < 0) cfg->touchRotate = evAx[0].max - evAx[0].min >= evAx[1].max - evAx[1].min ? 0 : 90;
		/* ours alone while SNES DS runs (fails if another program holds it) */
		int grab = ioctl(evTouchFd, EVIOCGRAB, 1);
		char name[64] = "?";
		ioctl(evTouchFd, EVIOCGNAME(sizeof(name)), name);
		fprintf(stderr, "touch device %s (%s): x %d..%d, y %d..%d, turned %d degrees%s\n", cfg->touchDevice, name, evAx[0].min,
		        evAx[0].max, evAx[1].min, evAx[1].max, cfg->touchRotate, grab < 0 ? ", held by another program" : "");
	}
	if (evTouchFd < 0) return;
	struct input_event ie[64];
	ssize_t n;
	while ((n = read(evTouchFd, ie, sizeof(ie))) > 0) {
		for (int i = 0; i < (int) (n / sizeof(ie[0])); ++i) {
			const struct input_event* e = &ie[i];
			static int rawEv;
			if (debug && rawEv < 24 && e->type != EV_SYN) {
				++rawEv;
				fprintf(stderr, "touch device event: type %d code %d value %d\n", e->type, e->code, e->value);
			}
			if (e->type == EV_ABS && (e->code == ABS_MT_POSITION_X || e->code == ABS_X)) evX = e->value, evMoved = true;
			else if (e->type == EV_ABS && (e->code == ABS_MT_POSITION_Y || e->code == ABS_Y)) evY = e->value, evMoved = true;
			else if (e->type == EV_KEY && e->code == BTN_TOUCH) evDown = e->value != 0;
			else if (e->type == EV_ABS && e->code == ABS_MT_TRACKING_ID) evDown = e->value >= 0;
			else if (e->type == EV_SYN && e->code == SYN_REPORT) {
				float fx = (float) (evX - evAx[0].min) / SDL_max(1, evAx[0].max - evAx[0].min);
				float fy = (float) (evY - evAx[1].min) / SDL_max(1, evAx[1].max - evAx[1].min);
				float nx = fx, ny = fy;
				switch (cfg->touchRotate) {
				case 90: nx = fy, ny = 1 - fx; break;
				case 180: nx = 1 - fx, ny = 1 - fy; break;
				case 270: nx = 1 - fy, ny = fx; break;
				}
				nx = SDL_clamp(nx, 0.0f, 1.0f), ny = SDL_clamp(ny, 0.0f, 1.0f);
				int kind = evDown && !evWasDown ? 1 : !evDown && evWasDown ? 2 : evDown && evMoved ? 3 : 0;
				if (kind && kind != 3 && (debug || evLogged < 6)) {
					++evLogged;
					fprintf(stderr, "touch %s: raw %d,%d -> %.3f,%.3f\n", kind == 1 ? "down" : "up", evX, evY, nx, ny);
				}
				if (kind) queue_pointer(kind, -1, nx, ny, true);
				evWasDown = evDown;
				evMoved = false;
			}
		}
	}
}

/* SNES DS's own volume, where the system leaves the volume keys to the
 * program running (launch.sh sets SNESDUAL_VOLUME to the file that keeps it:
 * the RG DS Plus's Stock Linux OS, whose ports play straight to the sound card).
 * The keys come as key events, from their input device, or as raw joystick
 * buttons (SNESDUAL_VOLUME_BUTTONS=up,down). */
static int softVolume = -1; /* 0-100; -1: not read yet */

static const char* volume_file(void) {
	return getenv("SNESDUAL_VOLUME");
}

int ui_volume(void) {
	if (softVolume < 0) {
		softVolume = 100;
		FILE* f = volume_file() ? fopen(volume_file(), "r") : NULL;
		if (f) {
			int v;
			if (fscanf(f, "%d", &v) == 1) softVolume = SDL_clamp(v, 0, 100);
			fclose(f);
		}
	}
	return softVolume;
}

static void volume_key(bool up) {
	if (!volume_file()) return;
	softVolume = SDL_clamp(ui_volume() + (up ? 5 : -5), 0, 100);
	FILE* f = fopen(volume_file(), "w");
	if (f) {
		fprintf(f, "%d\n", softVolume);
		fclose(f);
	}
	static int volLogged;
	if (debug || volLogged++ < 8) fprintf(stderr, "volume %s: %d%%\n", up ? "up" : "down", softVolume);
	ui_osd("Volume %d%%", softVolume);
}

static void volume_button(int button) {
	static int vb[2] = { -2, -2 };
	if (vb[0] == -2) {
		vb[0] = vb[1] = -1;
		const char* e = getenv("SNESDUAL_VOLUME_BUTTONS");
		if (e) sscanf(e, "%d,%d", &vb[0], &vb[1]);
	}
	if (button >= 0 && button == vb[0]) volume_key(true);
	else if (button >= 0 && button == vb[1]) volume_key(false);
}

#define EVBIT(b, n) ((b)[(n) / 8] & (1 << ((n) % 8)))
static void evdev_volume_poll(void) {
	if (evVolFd == -2) {
		evVolFd = -1;
		if (!volume_file()) return;
		for (int i = 0; i < 32 && evVolFd < 0; ++i) {
			char path[32];
			snprintf(path, sizeof(path), "/dev/input/event%d", i);
			int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
			if (fd < 0) continue;
			unsigned char keys[KEY_MAX / 8 + 1] = { 0 };
			unsigned char abs[ABS_MAX / 8 + 1] = { 0 };
			ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys);
			ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(abs)), abs);
			bool other = false, anyAbs = false;
			for (int k = 0; k < KEY_MAX; ++k) {
				if (EVBIT(keys, k) && k != KEY_VOLUMEUP && k != KEY_VOLUMEDOWN && k != KEY_MUTE) other = true;
			}
			for (int a = 0; a < ABS_MAX; ++a) anyAbs |= EVBIT(abs, a) != 0;
			if (!EVBIT(keys, KEY_VOLUMEUP) || anyAbs) {
				close(fd);
				continue;
			}
			char name[64] = "?";
			ioctl(fd, EVIOCGNAME(sizeof(name)), name);
			int grab = other ? -1 : ioctl(fd, EVIOCGRAB, 1);
			fprintf(stderr, "volume keys: %s (%s)%s\n", path, name, grab == 0 ? ", ours alone" : other ? ", shared (it has other keys)" : ", shared (held by another program)");
			evVolFd = fd;
		}
		if (evVolFd < 0) fprintf(stderr, "volume keys: no input device has them\n");
	}
	if (evVolFd < 0) return;
	struct input_event ie[16];
	ssize_t n;
	while ((n = read(evVolFd, ie, sizeof(ie))) > 0) {
		for (int i = 0; i < (int) (n / sizeof(ie[0])); ++i) {
			/* presses and auto-repeats */
			if (ie[i].type == EV_KEY && ie[i].value && (ie[i].code == KEY_VOLUMEUP || ie[i].code == KEY_VOLUMEDOWN)) {
				volume_key(ie[i].code == KEY_VOLUMEUP);
			}
		}
	}
}
#else
static void evdev_touch_poll(void) {}
static void evdev_volume_poll(void) {}
static void volume_key(bool up) { (void) up; }
int ui_volume(void) { return 100; }
static void volume_button(int button) { (void) button; }
static const int evVolFd = -1;
#endif

static bool renderReset; /* the renderer lost its textures (SDL told us) */

bool ui_render_reset(void) {
	bool r = renderReset;
	renderReset = false;
	return r;
}

bool ui_events(void) {
	evdev_touch_poll();
	evdev_volume_poll();
	SDL_Event ev;
	while (SDL_PollEvent(&ev)) {
		switch (ev.type) {
		case SDL_QUIT:
			trace("sdl: quit requested");
			uiQuit = 1;
			break;
		case SDL_APP_TERMINATING:
		case SDL_APP_LOWMEMORY:
		case SDL_APP_DIDENTERBACKGROUND:
		case SDL_APP_WILLENTERFOREGROUND:
			trace("sdl: %s", ev.type == SDL_APP_TERMINATING ? "app terminating" : ev.type == SDL_APP_LOWMEMORY ? "LOW MEMORY"
			                 : ev.type == SDL_APP_DIDENTERBACKGROUND ? "did enter background" : "will enter foreground");
			break;
		case SDL_APP_WILLENTERBACKGROUND:
			/* now: SDL stops this thread at its next event pump (Android) */
			trace("sdl: will enter background");
			fprintf(stderr, "going to the background\n");
			if (backgroundFn) backgroundFn();
			break;
		case SDL_RENDER_DEVICE_RESET:
		case SDL_RENDER_TARGETS_RESET:
			fprintf(stderr, "the renderer was reset (%s)\n", ev.type == SDL_RENDER_DEVICE_RESET ? "device" : "targets");
			renderReset = true;
			break;
		case SDL_APP_DIDENTERFOREGROUND:
			trace("sdl: did enter foreground");
			fprintf(stderr, "back in the foreground\n");
			if (foregroundFn) foregroundFn();
			break;
		case SDL_CONTROLLERDEVICEADDED:
		case SDL_JOYDEVICEADDED:
			open_pads();
			break;
		case SDL_JOYDEVICEREMOVED:
			check_flip_pad();
			break;
		case SDL_WINDOWEVENT: {
			static const char* const wnames[] = { "none", "shown", "hidden", "exposed", "moved", "resized", "size changed", "minimized", "maximized",
				                                  "restored", "mouse enter", "mouse leave", "focus gained", "focus lost", "close", "take focus", "hit test" };
			if (ev.window.event >= SDL_WINDOWEVENT_SHOWN && ev.window.event != SDL_WINDOWEVENT_MOVED && ev.window.event != SDL_WINDOWEVENT_ENTER &&
			    ev.window.event != SDL_WINDOWEVENT_LEAVE)
				trace("sdl: window %u %s %d,%d", (unsigned) ev.window.windowID, ev.window.event < 17 ? wnames[ev.window.event] : "?", ev.window.data1, ev.window.data2);
		}
			if (ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED || ev.window.event == SDL_WINDOWEVENT_RESIZED) {
				ui_layout();
			}
			break;
		case SDL_JOYHATMOTION:
			if (ev.jhat.value != SDL_HAT_CENTERED) raw_push('h', ev.jhat.which, ev.jhat.hat, ev.jhat.value);
			break;
		case SDL_JOYAXISMOTION:
			raw_push('a', ev.jaxis.which, ev.jaxis.axis, ev.jaxis.value);
			break;
		case SDL_JOYBUTTONDOWN:
			raw_push('b', ev.jbutton.which, ev.jbutton.button, 1);
			{
				static int rawLogged;
				if (debug || rawLogged++ < 8) fprintf(stderr, "raw joystick %d button %d (use home_button = %d to make it HOME)\n",
				                                      (int) ev.jbutton.which, ev.jbutton.button, ev.jbutton.button);
			}
			volume_button(ev.jbutton.button);
			break;
		case SDL_CONTROLLERBUTTONDOWN:
			{
				static int padLogged;
				if (debug || padLogged++ < 8) fprintf(stderr, "controller button %s\n", SDL_GameControllerGetStringForButton(ev.cbutton.button));
			}
			for (int p = 0; p < 8; ++p) {
				if (pads[p] && ev.cbutton.button < SDL_CONTROLLER_BUTTON_MAX &&
				    SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pads[p])) == ev.cbutton.which) padTap[p][ev.cbutton.button] = true;
			}
			break;
		case SDL_KEYDOWN: {
			if (!ev.key.repeat) raw_push('k', -1, ev.key.keysym.scancode, 1);
			static int keysLogged;
			if (debug || keysLogged++ < 6) fprintf(stderr, "key %s\n", SDL_GetKeyName(ev.key.keysym.sym));
#if defined(__linux__)
			/* the volume keys, where the system leaves them to us */
			SDL_Scancode sc = ev.key.keysym.scancode;
			if ((sc == SDL_SCANCODE_VOLUMEUP || sc == SDL_SCANCODE_VOLUMEDOWN) && evVolFd < 0) volume_key(sc == SDL_SCANCODE_VOLUMEUP);
#endif
			break;
		}
		case SDL_FINGERDOWN:
		case SDL_FINGERUP:
		case SDL_FINGERMOTION:
#if defined(__linux__)
			if (evTouchFd >= 0) break; /* (touch_device: read there) */
#endif
			static int touchesLogged;
			if ((debug || touchesLogged < 6) && ev.type != SDL_FINGERMOTION) {
				++touchesLogged;
				fprintf(stderr, "finger %s %.3f,%.3f window %u\n", ev.type == SDL_FINGERDOWN ? "down" : "up",
				        ev.tfinger.x, ev.tfinger.y, ev.tfinger.windowID);
			}
			queue_pointer(ev.type == SDL_FINGERDOWN ? 1 : ev.type == SDL_FINGERUP ? 2 : 3,
			              view_of_window(ev.tfinger.windowID), ev.tfinger.x, ev.tfinger.y, true);
			break;
		case SDL_MOUSEBUTTONDOWN:
		case SDL_MOUSEBUTTONUP: {
			static int clicksLogged;
			if (clicksLogged < 6 && ev.type == SDL_MOUSEBUTTONDOWN) {
				++clicksLogged;
				fprintf(stderr, "mouse down %d,%d window %u%s\n", ev.button.x, ev.button.y, ev.button.windowID,
				        ev.button.which == SDL_TOUCH_MOUSEID ? " (from touch)" : "");
			}
		}
			if (ev.button.which == SDL_TOUCH_MOUSEID) break;
			mouseDown = ev.type == SDL_MOUSEBUTTONDOWN;
			queue_pointer(mouseDown ? 1 : 2, view_of_window(ev.button.windowID), ev.button.x, ev.button.y, false);
			break;
		case SDL_MOUSEMOTION:
			if (ev.motion.which == SDL_TOUCH_MOUSEID || !mouseDown) break;
			queue_pointer(3, view_of_window(ev.motion.windowID), ev.motion.x, ev.motion.y, false);
			break;
		}
	}
	return !uiQuit;
}

/* The buttons as they are now, into now[] (B_COUNT). consume: a real read (the
 * loop's), which takes the taps latched since the last one; a peek (another
 * thread, while the loop is held up in a present) leaves them and the loop's
 * own state alone. */
static void read_buttons_into(bool* btnNow, bool consume) {
	memset(btnNow, 0, sizeof(bool) * B_COUNT);
	bool phys[SDL_CONTROLLER_BUTTON_MAX] = { 0 };
	bool l2 = false, r2 = false;
	float sx = 0, sy = 0;
	for (int p = 0; p < 8; ++p) {
		SDL_GameController* gc = pads[p];
		if (!gc) continue;
		bool pb[SDL_CONTROLLER_BUTTON_MAX];
		for (int b = 0; b < SDL_CONTROLLER_BUTTON_MAX; ++b) {
			pb[b] = SDL_GameControllerGetButton(gc, b) || (consume && padTap[p][b]);
			if (consume) padTap[p][b] = false;
		}
		for (int b = 0; b < SDL_CONTROLLER_BUTTON_MAX; ++b) {
			if (pb[b]) phys[b] = true;
		}
		if (SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 16000) l2 = true;
		if (SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000) r2 = true;
		int lx = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTX);
		int ly = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTY);
		if (fabsf(lx / 32767.0f) + fabsf(ly / 32767.0f) > fabsf(sx) + fabsf(sy)) sx = SDL_clamp(lx / 32767.0f, -1.0f, 1.0f), sy = SDL_clamp(ly / 32767.0f, -1.0f, 1.0f);
		if (stickDpad) { /* (left_stick_dpad: off in a game, the stick does nothing there) */
			if (lx < -16000) phys[SDL_CONTROLLER_BUTTON_DPAD_LEFT] = true;
			if (lx > 16000) phys[SDL_CONTROLLER_BUTTON_DPAD_RIGHT] = true;
			if (ly < -16000) phys[SDL_CONTROLLER_BUTTON_DPAD_UP] = true;
			if (ly > 16000) phys[SDL_CONTROLLER_BUTTON_DPAD_DOWN] = true;
		}
	}
	if (consume) stickX = sx, stickY = sy;
	/* keys set with the button mapper count as those controller buttons */
	const Uint8* k = SDL_GetKeyboardState(NULL);
	for (int i = 0; i < nKeyMap; ++i) {
		if (!key_down(k, keyMap[i].sc)) continue;
		if (keyMap[i].btn == KEY_L2) l2 = true;
		else if (keyMap[i].btn == KEY_R2) r2 = true;
		else phys[keyMap[i].btn] = true;
	}
	bool rawHome = false;
	if (cfg->homeButton >= 0) {
		for (int p = 0; p < 8; ++p) {
			SDL_Joystick* j = pads[p] ? SDL_GameControllerGetJoystick(pads[p]) : rawJoys[p];
			if (j && cfg->homeButton < SDL_JoystickNumButtons(j) && SDL_JoystickGetButton(j, cfg->homeButton)) rawHome = true;
		}
	}
	/* as on a SNES pad: A is the right face button, B the bottom one */
	btnNow[B_A] = phys[SDL_CONTROLLER_BUTTON_B];
	btnNow[B_B] = phys[SDL_CONTROLLER_BUTTON_A];
	btnNow[B_X] = phys[SDL_CONTROLLER_BUTTON_X];
	btnNow[B_Y] = phys[SDL_CONTROLLER_BUTTON_Y];
	btnNow[B_START] = phys[SDL_CONTROLLER_BUTTON_START];
	btnNow[B_SELECT] = phys[SDL_CONTROLLER_BUTTON_BACK];
	btnNow[B_HOME] = phys[SDL_CONTROLLER_BUTTON_GUIDE] || rawHome;
	btnNow[B_L] = phys[SDL_CONTROLLER_BUTTON_LEFTSHOULDER];
	btnNow[B_R] = phys[SDL_CONTROLLER_BUTTON_RIGHTSHOULDER];
	btnNow[B_L2] = l2;
	btnNow[B_R2] = r2;
	btnNow[B_L3] = phys[SDL_CONTROLLER_BUTTON_LEFTSTICK];
	btnNow[B_UP] = phys[SDL_CONTROLLER_BUTTON_DPAD_UP];
	btnNow[B_DOWN] = phys[SDL_CONTROLLER_BUTTON_DPAD_DOWN];
	btnNow[B_LEFT] = phys[SDL_CONTROLLER_BUTTON_DPAD_LEFT];
	btnNow[B_RIGHT] = phys[SDL_CONTROLLER_BUTTON_DPAD_RIGHT];
	btnNow[B_R3] = phys[SDL_CONTROLLER_BUTTON_RIGHTSTICK];

	/* the built-in keys (desktop testing, and devices whose HOME key arrives as a key) */
	if (builtin_key(k, SDL_SCANCODE_X)) btnNow[B_A] = true;
	if (builtin_key(k, SDL_SCANCODE_Z)) btnNow[B_B] = true;
	if (builtin_key(k, SDL_SCANCODE_C)) btnNow[B_X] = true;
	if (builtin_key(k, SDL_SCANCODE_V)) btnNow[B_Y] = true;
	if (builtin_key(k, SDL_SCANCODE_A)) btnNow[B_L] = true;
	if (builtin_key(k, SDL_SCANCODE_S)) btnNow[B_R] = true;
	if (builtin_key(k, SDL_SCANCODE_RETURN)) btnNow[B_START] = true;
	if (builtin_key(k, SDL_SCANCODE_BACKSPACE) || builtin_key(k, SDL_SCANCODE_RSHIFT)) btnNow[B_SELECT] = true;
	if (builtin_key(k, SDL_SCANCODE_UP)) btnNow[B_UP] = true;
	if (builtin_key(k, SDL_SCANCODE_DOWN)) btnNow[B_DOWN] = true;
	if (builtin_key(k, SDL_SCANCODE_LEFT)) btnNow[B_LEFT] = true;
	if (builtin_key(k, SDL_SCANCODE_RIGHT)) btnNow[B_RIGHT] = true;
	if (builtin_key(k, SDL_SCANCODE_TAB)) btnNow[B_L2] = true;
	if (builtin_key(k, SDL_SCANCODE_SPACE)) btnNow[B_R2] = true;
	if (builtin_key(k, SDL_SCANCODE_Q)) btnNow[B_L3] = true;
	if (builtin_key(k, SDL_SCANCODE_W)) btnNow[B_R3] = true;
	if (builtin_key(k, SDL_SCANCODE_ESCAPE) || builtin_key(k, SDL_SCANCODE_F1) || builtin_key(k, SDL_SCANCODE_HOME) || builtin_key(k, SDL_SCANCODE_AC_HOME) ||
	    builtin_key(k, SDL_SCANCODE_MENU) || builtin_key(k, SDL_SCANCODE_APPLICATION)) {
		btnNow[B_HOME] = true;
	}

	for (int i = 0; i < B_COUNT; ++i) {
		if (scriptBtns & (1u << i)) btnNow[i] = true;
	}
}

/* a hint in the button bar touched: its button is down for the next read */
static bool tapBtn[B_COUNT];
void ui_tap_button(int b) {
	if (b >= 0 && b < B_COUNT) tapBtn[b] = true;
}

void ui_read_buttons(void) {
	memcpy(btnPrev, btnNow, sizeof(btnNow));
	read_buttons_into(btnNow, true);
	for (int b = 0; b < B_COUNT; ++b) {
		if (tapBtn[b]) btnNow[b] = true;
		tapBtn[b] = false;
	}
}

/* For a thread other than the loop's, while the loop is held up in a present
 * (game.c's keeper): the controllers' buttons as they are this moment.
 * SDL updates them as the system hands them over (Android: from its input
 * thread), so they're current though the loop pumps no events meanwhile. */
void ui_peek_buttons(bool* now) {
	SDL_LockJoysticks();
	read_buttons_into(now, false);
	SDL_UnlockJoysticks();
}

/* ------------------------------------------------------------- drawing */

void ui_update_texture(SDL_Texture* t, const void* px, int pitch) {
	if (t) SDL_UpdateTexture(t, NULL, px, pitch);
}

static void font_text_raw(int screen, int font, int x, int cy, int capPx, const char* text, SDL_Color c, int align);

void ui_clip(int screen, const SDL_Rect* clip) {
	SDL_RenderSetClipRect(views[screens[screen].view].ren, clip);
}

static bool dimmed[2]; /* this frame's brightness layer is on (a present without a redraw must not add it again) */
static int heldView = -1;
void ui_hold_view(int view) {
	heldView = nViews > 1 && !pendingShot[0] ? view : -1;
}
bool ui_view_held(int view) {
	return view == heldView;
}

void ui_clear(void) {
	dimmed[0] = dimmed[1] = false;
	for (int i = 0; i < nViews; ++i) {
		if (i == heldView) continue;
		SDL_SetRenderDrawColor(views[i].ren, 0, 0, 0, 255);
		SDL_RenderClear(views[i].ren);
	}
}

static int lastRedraws;
static double lastPresentMs[2];

int ui_last_redraws(void) {
	return lastRedraws;
}

double ui_last_present_ms(int view) {
	return view >= 0 && view < 2 ? lastPresentMs[view] : 0;
}

void ui_present_budget(int first, Uint64 frameStart, double ms) {
	(void) first, (void) frameStart, (void) ms;
}

void ui_sync_view(int view) {
	/* Present that view in step with its display (vsync), the others not.
	 * Applied when it changes: a call costs a renderer round trip. */
	static int applied = -2;
	if (view == applied) return;
	for (int i = 0; i < nViews; ++i) {
		if (views[i].ren) SDL_RenderSetVSync(views[i].ren, view == i ? 1 : 0);
	}
	if (applied != -2 || view >= 0) {
		fprintf(stderr, "presenting %s in step with its display\n",
		        view < 0 ? "no screen" : view == screens[0].view ? "the top screen" : "the bottom screen");
	}
	applied = view;
}

/* The refresh rate (Hz) of the display a view is on; 0 if unknown. Under
 * sway, its exact rate (outputs' current modes, in mHz; when the window
 * spans several, the slowest); otherwise SDL's, a whole number. */
double ui_display_hz(int view) {
	static double cached = -1;
	if (view < 0 || view >= nViews || !views[view].win) return 0;
	if (getenv("SNESDUAL_DISPLAY_HZ")) return atof(getenv("SNESDUAL_DISPLAY_HZ")); /* testing */
	double hz = 0;
	if (cached >= 0) return cached;
	if (getenv("SWAYSOCK")) {
		FILE* f = popen("swaymsg -r -t get_outputs 2>/dev/null", "r");
		if (f) {
			static char buf[65536];
			size_t n = fread(buf, 1, sizeof(buf) - 1, f);
			buf[n] = 0;
			pclose(f);
			/* each output's "current_mode": { ..., "refresh": 60000, ... } */
			for (char* p = strstr(buf, "\"current_mode\""); p; p = strstr(p + 1, "\"current_mode\"")) {
				char* r = strstr(p, "\"refresh\"");
				char* end = strchr(p, '}');
				if (!r || (end && r > end)) continue;
				r = strchr(r, ':');
				int mhz = r ? atoi(r + 1) : 0;
				fprintf(stderr, "display output: %.3f Hz\n", mhz / 1000.0);
				if (mhz > 0 && (hz == 0 || mhz / 1000.0 < hz)) hz = mhz / 1000.0;
			}
		}
	}
	if (hz <= 0) {
		SDL_DisplayMode m;
		int d = SDL_GetWindowDisplayIndex(views[view].win);
		if (d >= 0 && SDL_GetCurrentDisplayMode(d, &m) == 0 && m.refresh_rate > 0) hz = m.refresh_rate;
	}
	cached = hz;
	return hz;
}

/* This app's brightness for each screen, 20..100: a black layer over
 * everything at the end of the frame (not in screenshots), never the system's
 * own brightness. */
static int brightPct[2] = { 100, 100 };
void ui_brightness(int top, int bottom) {
	brightPct[0] = SDL_clamp(top, 20, 100);
	brightPct[1] = SDL_clamp(bottom, 20, 100);
}

/* tests: told each scripted screenshot's name as it's taken (SNESDUAL_MODULE_TRACE) */
static void (*shotHook)(const char* name);
void ui_on_shot(void (*fn)(const char* name)) { shotHook = fn; }

void ui_present(void) {
	{
		/* testing: SNESDUAL_TEST_PRESENT_STALL=MS,EVERY holds every
		 * EVERY-th present up for MS ms, as one player's system did */
		static int stallMs = -1, stallEvery, presents;
		if (stallMs < 0) {
			const char* e = getenv("SNESDUAL_TEST_PRESENT_STALL");
			stallMs = 0;
			if (e && sscanf(e, "%d,%d", &stallMs, &stallEvery) != 2) stallMs = 0;
		}
		if (stallMs > 0 && stallEvery > 0 && ++presents % stallEvery == 0) SDL_Delay((Uint32) stallMs);
	}
	if (pendingShot[0]) {
		if (shotHook) shotHook(pendingShot);
		if (nViews == 2) ui_screenshot_stacked(pendingShot);
		else ui_screenshot(pendingShot);
		pendingShot[0] = 0;
	}
	for (int s = 0; s < nScreens && s < 2; ++s) {
		if (brightPct[s] < 100 && !dimmed[s]) dimmed[s] = true, ui_dim(s, (Uint8) (255 * (100 - brightPct[s]) / 100));
	}
	lastRedraws = 0;
	for (int i = 0; i < nViews; ++i) {
		Uint64 vt0 = SDL_GetPerformanceCounter();
		if (i != heldView) {
			touch_ren(views[i].ren);
			SDL_RenderPresent(views[i].ren);
			lastRedraws |= 1 << i;
		}
		lastPresentMs[i] = (double) (SDL_GetPerformanceCounter() - vt0) * 1000.0 / (double) SDL_GetPerformanceFrequency();
	}
	heldView = -1;
}

SDL_Renderer* ui_ren(int screen) {
	return views[screens[screen].view].ren;
}


/* Where a w x h picture goes in area, by mode (config.h scale):
 * fill: 4:3, as a television shows it (one with lines left out too); square: square
 * pixels (8:7), also called fit; integer: those at a whole multiple; stretch:
 * all of the area. align: where one shorter than the area goes (Screen.align). */
static void fit_rect_at(const SDL_Rect* area, int w, int h, const char* mode, int align, SDL_Rect* out) {
	if (!strcmp(mode, "stretch")) {
		*out = *area;
		return;
	}
	double aw = !strcmp(mode, "fill") ? h * 4.0 / 3.0 : w;
	double s = SDL_min(area->w / aw, (double) area->h / h);
	if (!strcmp(mode, "integer") && s >= 1.0) s = (int) s;
	out->w = SDL_max(1, SDL_min(area->w, (int) lround(aw * s)));
	out->h = SDL_max(1, SDL_min(area->h, (int) lround(h * s)));
	out->x = area->x + (area->w - out->w) / 2;
	out->y = area->y + (align > 0 ? area->h - out->h : align < 0 ? 0 : (area->h - out->h) / 2);
}
static void fit_rect(const SDL_Rect* area, int w, int h, const char* mode, SDL_Rect* out) {
	fit_rect_at(area, w, h, mode, 0, out);
}

void ui_image(int screen, SDL_Texture* const* texPerView, int w, int h, const char* mode, const SDL_Rect* areaLocal) {
	Screen* s = &screens[screen];
	SDL_Rect area = areaLocal ? *areaLocal : (SDL_Rect) { 0, 0, s->rect.w, s->rect.h };
	area.x += s->rect.x;
	area.y += s->rect.y;
	SDL_Rect dst;
	fit_rect(&area, w, h, mode, &dst);
	SDL_RenderCopy(views[s->view].ren, texPerView[s->view], NULL, &dst);
}


void ui_image_part(int screen, SDL_Texture* const* texPerView, SDL_Rect r) {
	Screen* s = &screens[screen];
	SDL_Rect to = { s->rect.x + r.x, s->rect.y + r.y, r.w, r.h };
	if (texPerView[s->view]) SDL_RenderCopy(views[s->view].ren, texPerView[s->view], &r, &to);
}

static PipeEntry* pipe_lookup(PipeEntry* cache, int w, int h, int k, int strength, bool* hit) {
	PipeEntry* victim = &cache[0];
	for (int i = 0; i < PIPE_CACHE; ++i) {
		PipeEntry* e = &cache[i];
		if (e->tex && e->w == w && e->h == h && e->k == k && e->strength == strength) {
			e->used = ++pipeClock;
			*hit = true;
			return e;
		}
		if (!e->tex || e->used < victim->used) victim = e;
	}
	if (victim->tex) SDL_DestroyTexture(victim->tex);
	memset(victim, 0, sizeof(*victim));
	victim->w = w, victim->h = h, victim->k = k, victim->strength = strength;
	victim->used = ++pipeClock;
	*hit = false;
	return victim;
}

static SDL_Texture* pipe_target(int v, int w, int h) {
	bool hit;
	PipeEntry* e = pipe_lookup(pipeTargets[v], w, h, 0, 0, &hit);
	if (!hit) {
		e->tex = SDL_CreateTexture(views[v].ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, w, h);
		if (e->tex) SDL_SetTextureBlendMode(e->tex, SDL_BLENDMODE_NONE);
	}
	return e->tex;
}

/* A game's picture (the game's own, the map, a menu) on its screen, enlarged
 * as Display > Shader says (shade.h). */
static void draw_pixels(SDL_Renderer* ren, int v, int slot, SDL_Texture* src, int w, int h, const SDL_Rect* dst) {
	if (!src) return;
	int sh = cfg->shader;
	bool exact = dst->w % w == 0 && dst->h % h == 0;
	if (sh == SH_SOFT || sh == SH_NEAREST || (sh == SH_SHARP && exact)) {
		SDL_SetTextureScaleMode(src, sh == SH_SOFT ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
		SDL_RenderCopy(ren, src, NULL, dst);
		return;
	}
	SDL_Texture* big = shade_run(ren, src, w, h, dst->w, dst->h, sh, cfg->lcdStrength, slot);
	if (big) {
		SDL_SetTextureScaleMode(big, SDL_ScaleModeNearest);
		SDL_RenderCopy(ren, big, NULL, dst);
		return;
	}
	/* no OpenGL ES 2 (or a picture made smaller): at the whole multiple over
	 * its size, then linear down to it, which blends a screen pixel at most */
	int kx = SDL_clamp((dst->w + w - 1) / w, 1, 8), ky = SDL_clamp((dst->h + h - 1) / h, 1, 8);
	SDL_Texture* target = SDL_RenderTargetSupported(ren) ? pipe_target(v, w * kx, h * ky) : NULL;
	SDL_SetTextureScaleMode(src, SDL_ScaleModeNearest);
	if (!target) {
		SDL_RenderCopy(ren, src, NULL, dst);
		return;
	}
	SDL_Rect clip;
	SDL_RenderGetClipRect(ren, &clip);
	bool clipped = SDL_RenderIsClipEnabled(ren);
	SDL_RenderSetClipRect(ren, NULL); /* (the clip is the screen's, not the target's) */
	SDL_SetRenderTarget(ren, target);
	SDL_RenderCopy(ren, src, NULL, NULL);
	SDL_SetRenderTarget(ren, NULL);
	if (clipped) SDL_RenderSetClipRect(ren, &clip);
	SDL_SetTextureScaleMode(target, SDL_ScaleModeLinear);
	SDL_RenderCopy(ren, target, NULL, dst);
}

void ui_image_pixels(int screen, SDL_Texture* const* texPerView, int w, int h, const char* mode) {
	Screen* s = &screens[screen];
	SDL_Rect dst, pic = { s->rect.x + s->pic.x, s->rect.y + s->pic.y, s->pic.w, s->pic.h };
	fit_rect_at(&pic, w, h, mode, s->align, &dst);
	draw_pixels(views[s->view].ren, s->view, screen > 0 ? 1 : 0, texPerView[s->view], w, h, &dst);
}

SDL_Rect ui_image_rect(int screen, int w, int h, const char* mode) {
	SDL_Rect area = screens[screen].pic, dst;
	fit_rect_at(&area, w, h, mode, screens[screen].align, &dst);
	return dst;
}

void ui_fill(int screen, SDL_Rect r, SDL_Color c) {
	Screen* s = &screens[screen];
	r.x += s->rect.x;
	r.y += s->rect.y;
	SDL_Renderer* ren = views[s->view].ren;
	SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a);
	SDL_RenderFillRect(ren, &r);
}

void ui_dim(int screen, Uint8 alpha) {
	ui_fill(screen, (SDL_Rect) { 0, 0, screens[screen].rect.w, screens[screen].rect.h }, (SDL_Color) { 0, 0, 0, alpha });
}

float ui_px(int screen) {
	if (stripMode && screen == 0) return stripPx;
	/* the game list on one display: on a part much taller than wide its sizes follow the
	 * width, so the header's buttons fit */
	if (oneDisplay && face == UI_FACE_LIST && screen == ui_touch_screen())
		return SDL_max(2.0f, SDL_min(screens[screen].rect.h / 192.0f, screens[screen].rect.w / 160.0f));
	return SDL_max(2.0f, screens[screen].rect.h / 192.0f);
}

int ui_text_width(const char* s, int px) {
	int n = (int) strlen(s);
	return n ? n * 6 * px - px : 0;
}

void ui_text(int screen, int x, int y, int px, const char* str, SDL_Color c) {
	Screen* s = &screens[screen];
	x += s->rect.x;
	y += s->rect.y;
	SDL_Renderer* ren = views[s->view].ren;
	SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a);
	SDL_Rect rects[256];
	int n = 0;
	for (; *str; ++str, x += 6 * px) {
		const uint8_t* g = font_glyph(*str);
		for (int row = 0; row < 7; ++row) {
			for (int col = 0; col < 5; ++col) {
				if ((g[row] >> (4 - col)) & 1) {
					rects[n++] = (SDL_Rect) { x + col * px, y + row * px, px, px };
					if (n == 256) {
						SDL_RenderFillRects(ren, rects, n);
						n = 0;
					}
				}
			}
		}
	}
	if (n) SDL_RenderFillRects(ren, rects, n);
}

SDL_Surface* image_load(const char* path); /* image.c */
const char* image_why(const char* path); /* image.c */

SDL_Surface* image_load_mem(const unsigned char* data, size_t size); /* image.c */

static bool textures_from(SDL_Surface* s, SDL_Texture* out[2], int* w, int* h, bool smooth) {
	out[0] = out[1] = NULL;
	if (!s) return false;
	*w = s->w;
	*h = s->h;
	for (int v = 0; v < nViews; ++v) {
		out[v] = SDL_CreateTextureFromSurface(views[v].ren, s);
		if (out[v]) SDL_SetTextureBlendMode(out[v], SDL_BLENDMODE_BLEND);
		if (out[v] && smooth) SDL_SetTextureScaleMode(out[v], SDL_ScaleModeLinear);
	}
	SDL_FreeSurface(s);
	return true;
}

bool ui_load_image(const char* path, SDL_Texture* out[2], int* w, int* h, bool smooth) {
	return textures_from(image_load(path), out, w, h, smooth);
}

bool ui_load_surface(SDL_Surface* s, SDL_Texture* out[2], int* w, int* h, bool smooth) {
	return textures_from(s, out, w, h, smooth);
}

void ui_free_image(SDL_Texture* tex[2]) {
	for (int v = 0; v < 2; ++v) {
		if (tex[v]) SDL_DestroyTexture(tex[v]);
		tex[v] = NULL;
	}
}

static bool file_there(const char* p) {
	FILE* f = fopen(p, "rb");
	if (f) fclose(f);
	return f != NULL;
}

/* The player's own logo for the game: <asset_dir>/logos/<CODE>.png|.bmp|.jpg|.webp. */
static bool own_logo(const Config* c, const char* code, char* path, size_t n) {
	const char* exts[] = { "png", "bmp", "jpg", "jpeg", "webp" };
	for (int i = 0; i < 5; ++i) {
		snprintf(path, n, "%s/logos/%.8s.%s", c->assetDir, code, exts[i]);
		if (file_there(path)) return true;
	}
	return false;
}

/* A name's title: lower case, cut at its first "(" or "[" (the type info:
 * region, revision, dump flags), spaces at its end dropped. */
static void title_key(const char* name, size_t len, char* out, size_t n) {
	size_t o = 0;
	for (size_t i = 0; i < len && name[i] && name[i] != '(' && name[i] != '[' && o + 1 < n; ++i)
		out[o++] = (char) SDL_tolower((unsigned char) name[i]);
	while (o > 0 && (out[o - 1] == ' ' || out[o - 1] == '_')) --o;
	out[o] = 0;
}

/* logo_folder's image files, listed once (and again when it changes). */
static struct {
	char dir[512];
	time_t mtime;
	char** names;
	int n;
} logoDir;

static void logo_dir_list(const char* dir) {
	struct stat st;
	if (stat(dir, &st) != 0) st.st_mtime = 0;
	if (logoDir.names && !strcmp(logoDir.dir, dir) && logoDir.mtime == st.st_mtime) return;
	for (int i = 0; i < logoDir.n; ++i) free(logoDir.names[i]);
	free(logoDir.names);
	logoDir.names = NULL, logoDir.n = 0;
	snprintf(logoDir.dir, sizeof(logoDir.dir), "%s", dir);
	logoDir.mtime = st.st_mtime;
	DIR* d = opendir(dir);
	if (!d) return;
	int cap = 0;
	struct dirent* e;
	while ((e = readdir(d))) {
		const char* dot = strrchr(e->d_name, '.');
		if (!dot || (strcasecmp(dot, ".png") && strcasecmp(dot, ".jpg") && strcasecmp(dot, ".jpeg") && strcasecmp(dot, ".webp"))) continue;
		if (logoDir.n == cap) {
			cap = cap ? cap * 2 : 256;
			char** nn = realloc(logoDir.names, sizeof(char*) * cap);
			if (!nn) break;
			logoDir.names = nn;
		}
		char* name = strdup(e->d_name);
		if (name) logoDir.names[logoDir.n++] = name;
	}
	closedir(d);
}

/* A scraped logo: in logo_folder, the image whose name is the ROM
 * file's, whatever type info either has: "Game Name (USA).png",
 * "Game Name.jpg" and "Game Name-marquee.png" all go with
 * "Game Name (USA) (Rev 1).gba". Best first: the ROM's whole name, then
 * the same title, then the title with -marquee / -wheel / -logo, then with
 * any other -suffix; PNG or WebP before JPG (they can be transparent); then by name. */
static bool scraped_logo(const Config* c, const char* rom, char* path, size_t n) {
	if (!c->logoFolder[0] || !rom || !rom[0]) return false;
	const char* base = strrchr(rom, '/');
	base = base ? base + 1 : rom;
	const char* rdot = strrchr(base, '.');
	size_t rlen = rdot && rdot != base ? (size_t) (rdot - base) : strlen(base);
	char rkey[512];
	title_key(base, rlen, rkey, sizeof(rkey));
	size_t klen = strlen(rkey);
	if (!klen) return false;
	logo_dir_list(c->logoFolder);
	int best = -1, bestScore = 1 << 30;
	for (int i = 0; i < logoDir.n; ++i) {
		const char* f = logoDir.names[i];
		const char* fdot = strrchr(f, '.');
		size_t flen = (size_t) (fdot - f);
		char fkey[512];
		title_key(f, flen, fkey, sizeof(fkey));
		int rank;
		if (flen == rlen && !strncasecmp(f, base, rlen)) rank = 0;
		else if (!strcmp(fkey, rkey)) rank = 1;
		else if (!strncmp(fkey, rkey, klen) && (fkey[klen] == '-' || fkey[klen] == '_' || fkey[klen] == '.')) {
			const char* tail = fkey + klen + 1;
			rank = !strcmp(tail, "marquee") || !strcmp(tail, "wheel") || !strcmp(tail, "logo") ? 2 : 3;
		} else continue;
		int score = rank * 2 + (strcasecmp(fdot, ".png") && strcasecmp(fdot, ".webp") ? 1 : 0); /* PNG and WebP can be transparent */
		if (score < bestScore || (score == bestScore && strcmp(f, logoDir.names[best]) < 0)) best = i, bestScore = score;
	}
	if (best < 0) return false;
	snprintf(path, n, "%s/%s", c->logoFolder, logoDir.names[best]);
	return true;
}

/* A pixel unlike the background: any alpha, or, in a JPEG (no alpha to cut
 * by), a colour away from its top-left corner's (JPEG noise allowed for). */
static bool drawn_px(const uint8_t* p, const uint8_t* bg) {
	if (!bg) return p[3] != 0;
	return abs(p[0] - bg[0]) > 24 || abs(p[1] - bg[1]) > 24 || abs(p[2] - bg[2]) > 24;
}

/* What's drawn, the rest cut away: a PNG's transparent padding, or a
 * JPEG's plain border (its background inside the logo's box stays). A PNG
 * with no transparency is kept whole: its background is the logo's. */
static SDL_Surface* trim_alpha(SDL_Surface* s, bool jpeg) {
	uint8_t corner[4];
	memcpy(corner, s->pixels, 4);
	const uint8_t* bg = jpeg ? corner : NULL;
	int x0 = s->w, y0 = s->h, x1 = -1, y1 = -1;
	for (int y = 0; y < s->h; ++y) {
		const uint8_t* row = (const uint8_t*) s->pixels + (size_t) y * s->pitch;
		for (int x = 0; x < s->w; ++x) {
			if (!drawn_px(row + x * 4, bg)) continue;
			if (x < x0) x0 = x;
			if (x > x1) x1 = x;
			if (y < y0) y0 = y;
			y1 = y;
		}
	}
	if (x1 < 0 || (x0 == 0 && y0 == 0 && x1 == s->w - 1 && y1 == s->h - 1)) return s;
	SDL_Surface* t = SDL_CreateRGBSurfaceWithFormat(0, x1 - x0 + 1, y1 - y0 + 1, 32, SDL_PIXELFORMAT_RGBA32);
	if (!t) return s;
	for (int y = 0; y < t->h; ++y)
		memcpy((uint8_t*) t->pixels + (size_t) y * t->pitch, (const uint8_t*) s->pixels + (size_t) (y0 + y) * s->pitch + (size_t) x0 * 4, (size_t) t->w * 4);
	SDL_FreeSurface(s);
	return t;
}

/* s resampled to w x h: each output pixel the average of the source pixels
 * it covers (weighted by alpha, so transparent edges don't darken), or the
 * nearest one when it's enlarged. RGBA32 in and out. */
SDL_Surface* ui_resample(const SDL_Surface* s, int w, int h) {
	SDL_Surface* o = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_RGBA32);
	if (!o) return NULL;
	rgba_resample(s->pixels, s->w, s->h, s->pitch, o->pixels, w, h, o->pitch); /* (rgba.c) */
	return o;
}

/* A screen of two lines on every screen (a start-up that would otherwise look
 * like a hang); not in the regression tests (SNESDUAL_SYNC). */
void ui_notice(const char* title, const char* line) {
	if (getenv("SNESDUAL_SYNC") && atoi(getenv("SNESDUAL_SYNC"))) return;
	ui_events(); /* (keeps the system from thinking the app has hung) */
	ui_clear();
	for (int scr = 0; scr < nScreens; ++scr) {
		look_notice(scr, title, line);
	}
	ui_present();
	ui_events();
}

/* s (freed) at w x h: sharp (logo_scale) */
SDL_Surface* ui_logo_sized(SDL_Surface* s, int w, int h) {
	uint8_t* px = s && s->pitch == s->w * 4 ? logo_scale(s->pixels, s->w, s->h, w, h) : NULL;
	SDL_FreeSurface(s);
	SDL_Surface* o = px ? SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_RGBA32) : NULL;
	for (int y = 0; o && y < h; ++y) memcpy((uint8_t*) o->pixels + (size_t) y * o->pitch, px + (size_t) y * w * 4, (size_t) w * 4);
	free(px);
	return o;
}

/* states/logos/<CODE>-<rev>.png, made from the game (logo.c) */
SDL_Surface* ui_made_logo(const Config* c, const char* rom, const char* code) {
	uint32_t crc = (uint32_t) strtoul(code, NULL, 16);
	const Profile* p = crc ? profile_find_crc(crc) : NULL;
	char path[1200];
	if (!p || !p->logo.layers || own_logo(c, code, path, sizeof(path)) || scraped_logo(c, rom, path, sizeof(path))) return NULL;
	snprintf(path, sizeof(path), "%s/logos", c->stateDir);
	mkdirs(path);
	snprintf(path, sizeof(path), "%s/logos/%.8s-%d.png", c->stateDir, code, p->logo.rev);
	if (!file_there(path)) {
		logo_request(rom, crc, path);
		return NULL;
	}
	SDL_Surface* s = image_load(path);
	if (!s) {
		fprintf(stderr, "logo: %s can't be read, made again\n", path);
		remove(path);
		logo_request(rom, crc, path);
	}
	return s;
}

/* The game's logo in tex: the player's own file, else a scraped one, else the
 * one made from the game, made no larger than it's ever drawn. */
#define LOGO_MAX_W 640
#define LOGO_MAX_H 256
bool ui_load_logo(const Config* c, const char* rom, const char* code, SDL_Texture* tex[2], int* w, int* h) {
	char path[1200];
	if (!own_logo(c, code, path, sizeof(path)) && !scraped_logo(c, rom, path, sizeof(path))) {
		/* (large and sharp: the lists draw it smaller. A TV's pixels are 7/6 as wide as high) */
		SDL_Surface* s = ui_made_logo(c, rom, code);
		if (!s) return false;
		int k = SDL_max(1, SDL_min(LOGO_MAX_W * 6 / 7 / s->w, LOGO_MAX_H / s->h));
		return textures_from(ui_logo_sized(s, s->w * k * 7 / 6, s->h * k), tex, w, h, true);
	}
	SDL_Surface* img = image_load(path);
	if (!img) {
		fprintf(stderr, "logo: %s can't be read: %s\n", path, image_why(path));
		return false;
	}
	const char* ext = strrchr(path, '.');
	img = trim_alpha(img, ext && (!strcasecmp(ext, ".jpg") || !strcasecmp(ext, ".jpeg")));
	float sc = SDL_min((float) LOGO_MAX_W / img->w, (float) LOGO_MAX_H / img->h);
	if (sc < 1) {
		SDL_Surface* o = ui_resample(img, SDL_max(1, (int) (img->w * sc)), SDL_max(1, (int) (img->h * sc)));
		if (o) SDL_FreeSurface(img), img = o;
	}
	return textures_from(img, tex, w, h, true);
}

void ui_screenshot(const char* path) {
	View* v = &views[0];
	int w, h;
	SDL_GetRendererOutputSize(v->ren, &w, &h);
	SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
	if (!s) {
		fprintf(stderr, "screenshot failed: %s\n", SDL_GetError());
		return;
	}
	if (SDL_RenderReadPixels(v->ren, NULL, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch) == 0) {
		SDL_SaveBMP(s, path);
		fprintf(stderr, "screenshot %dx%d -> %s\n", w, h, path);
	} else {
		fprintf(stderr, "screenshot failed: %s\n", SDL_GetError());
	}
	SDL_FreeSurface(s);
}

/* stb_image_write is compiled in logo.c */
int stbi_write_png(char const* filename, int w, int h, int comp, const void* data, int stride_in_bytes);

/* With a window each, SDL's OpenGL ES renderer reads from, and shows, whichever window it drew in last unless
 * something is waiting to be drawn in this one: a point that can't be seen. */
static void touch_ren(SDL_Renderer* ren) {
	if (nViews < 2) return;
	SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
	SDL_SetRenderDrawColor(ren, 0, 0, 0, 0);
	SDL_RenderDrawPoint(ren, 0, 0);
}

bool ui_screenshot_stacked(const char* pngPath) {
	int W = 0, H = 0;
	for (int i = 0; i < nScreens; ++i) {
		W = SDL_max(W, screens[i].rect.w);
		H += screens[i].rect.h;
	}
	if (!W || !H) return false;
	unsigned char* img = calloc((size_t) W * H, 4);
	if (!img) return false;
	bool ok = true;
	int y = 0;
	for (int i = 0; i < nScreens && ok; ++i) {
		SDL_Rect r = screens[i].rect;
		/* ABGR8888 is R, G, B, A in memory: what the PNG writer wants */
		unsigned char* dst = img + (size_t) y * W * 4 + (size_t) (W - r.w) / 2 * 4;
		touch_ren(views[screens[i].view].ren);
		ok = SDL_RenderReadPixels(views[screens[i].view].ren, &r, SDL_PIXELFORMAT_ABGR8888, dst, W * 4) == 0;
		y += r.h;
	}
	for (size_t p = 0; ok && p < (size_t) W * H; ++p) img[p * 4 + 3] = 255;
	if (ok) ok = stbi_write_png(pngPath, W, H, 4, img, W * 4) != 0;
	fprintf(stderr, "screenshot %dx%d -> %s: %s\n", W, H, pngPath, ok ? "ok" : SDL_GetError());
	free(img);
	return ok;
}

void ui_osd(const char* fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(osdText, sizeof(osdText), tr(fmt), ap);
	va_end(ap);
	osdUntil = ticks + 120;
}

void ui_osd_long(const char* fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(osdText, sizeof(osdText), tr(fmt), ap);
	va_end(ap);
	osdUntil = ticks + 300;
}

const char* ui_osd_text(void) {
	return ticks < osdUntil ? osdText : NULL;
}

/* ------------------------------------------------------------ rounded boxes, shapes */

/* Every circle, corner, arrow and star is a white picture made at the very size
 * it is drawn at, and drawn pixel for pixel: a stretched one is blurry. */
typedef struct {
	SDL_Texture* tex;
	int view, shape, w, h, degrees; /* shape SHAPE_COUNT: a disc */
	uint64_t used;
} ShapeEntry;
#define SHAPE_CACHE 64
static ShapeEntry shapeCache[SHAPE_CACHE];
static uint64_t shapeUse;

static void disc_drop(void) {
	for (int i = 0; i < SHAPE_CACHE; ++i) {
		if (shapeCache[i].tex) SDL_DestroyTexture(shapeCache[i].tex);
		memset(&shapeCache[i], 0, sizeof(shapeCache[i]));
	}
}

/* For text and shapes: a picture's part to a place of the same size. Anything
 * else is a mistake, and said in the log (tools/test_sharp.py looks for it). */
static void copy_exact(int view, SDL_Texture* t, const SDL_Rect* src, const SDL_Rect* dst) {
	SDL_Rect all = { 0, 0, 0, 0 };
	if (!src) SDL_QueryTexture(t, NULL, NULL, &all.w, &all.h), src = &all;
	static int said;
	if ((src->w != dst->w || src->h != dst->h) && said++ < 20)
		fprintf(stderr, "stretched: a %dx%d picture drawn at %dx%d\n", src->w, src->h, dst->w, dst->h);
	SDL_RenderCopy(views[view].ren, t, src, dst);
}

/* is (x, y), each 0..1, inside the shape? */
static bool shape_has(int shape, float x, float y) {
	if (shape == SHAPE_ARROW) return fabsf(y - 0.5f) <= (1 - x) / 2;
	if (shape == SHAPE_STAR) {
		/* five points: the radius of the edge at this angle */
		float dx = x - 0.5f, dy = y - 0.53f, r = sqrtf(dx * dx + dy * dy);
		float a = fmodf(atan2f(dx, -dy) + 6.2831853f, 1.2566371f), in = 0.21f, out = 0.53f;
		if (a > 0.62831853f) a = 1.2566371f - a;
		/* the line from the tip (out, angle 0) to the notch (in, 36 degrees) */
		float nx = in * sinf(0.62831853f), ny = in * cosf(0.62831853f), px = r * sinf(a), py = r * cosf(a);
		return nx * (py - out) - (ny - out) * px <= 0;
	}
	float dx = x - 0.5f, dy = y - 0.5f;
	return dx * dx + dy * dy <= 0.25f;
}
/* a white picture of a shape turned by degrees, its edges smoothed once */
static SDL_Texture* shape_picture(int view, int shape, int w, int h, int degrees) {
	SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_RGBA32);
	if (!s) return NULL;
	const float a = (float) degrees * 0.017453293f, co = cosf(a), si = sinf(a);
	for (int y = 0; y < h; ++y) {
		for (int x = 0; x < w; ++x) {
			int in = 0; /* of 8 x 8 samples */
			for (int k = 0; k < 64; ++k) {
				float u = (x + (k % 8 + 0.5f) / 8) / w - 0.5f, v = (y + (k / 8 + 0.5f) / 8) / h - 0.5f;
				in += shape_has(shape, u * co + v * si + 0.5f, v * co - u * si + 0.5f);
			}
			((Uint32*) s->pixels)[y * (s->pitch / 4) + x] = SDL_MapRGBA(s->format, 255, 255, 255, (Uint8) (in * 255 / 64));
		}
	}
	SDL_Texture* t = SDL_CreateTextureFromSurface(views[view].ren, s);
	SDL_FreeSurface(s);
	if (t) SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND), SDL_SetTextureScaleMode(t, SDL_ScaleModeNearest);
	return t;
}
static SDL_Texture* shape_texture(int view, int shape, int w, int h, int degrees, SDL_Color c) {
	ShapeEntry* e = &shapeCache[0];
	for (int i = 0; i < SHAPE_CACHE; ++i) {
		ShapeEntry* o = &shapeCache[i];
		if (o->tex && o->view == view && o->shape == shape && o->w == w && o->h == h && o->degrees == degrees) {
			e = o;
			goto found;
		}
		if (o->used < e->used) e = o; /* (the longest unused, or an empty one) */
	}
	if (e->tex) SDL_DestroyTexture(e->tex);
	*e = (ShapeEntry) { shape_picture(view, shape, w, h, degrees), view, shape, w, h, degrees, 0 };
	if (!e->tex) return NULL;
found:
	e->used = ++shapeUse;
	SDL_SetTextureColorMod(e->tex, c.r, c.g, c.b);
	SDL_SetTextureAlphaMod(e->tex, c.a);
	return e->tex;
}

void ui_shape(int screen, int shape, SDL_Rect r, SDL_Color c, int degrees) {
	Screen* s = &screens[screen];
	if (r.w < 1 || r.h < 1) return;
	SDL_Texture* t = shape_texture(s->view, shape, r.w, r.h, degrees, c);
	if (!t) return;
	r.x += s->rect.x, r.y += s->rect.y;
	copy_exact(s->view, t, NULL, &r);
}

void ui_fill_round(int screen, SDL_Rect r, SDL_Color c, int radius) {
	radius = SDL_min(radius, SDL_min(r.w, r.h) / 2);
	if (radius <= 0) {
		ui_fill(screen, r, c);
		return;
	}
	/* the middle as three non-overlapping rects (so translucent fills stay even) */
	ui_fill(screen, (SDL_Rect) { r.x + radius, r.y, r.w - 2 * radius, r.h }, c);
	ui_fill(screen, (SDL_Rect) { r.x, r.y + radius, radius, r.h - 2 * radius }, c);
	ui_fill(screen, (SDL_Rect) { r.x + r.w - radius, r.y + radius, radius, r.h - 2 * radius }, c);
	Screen* s = &screens[screen];
	const int h = radius;
	SDL_Texture* t = shape_texture(s->view, SHAPE_COUNT, h * 2, h * 2, 0, c);
	if (!t) return;
	SDL_Rect src[4] = { { 0, 0, h, h }, { h, 0, h, h }, { 0, h, h, h }, { h, h, h, h } };
	int ox = s->rect.x + r.x, oy = s->rect.y + r.y;
	SDL_Rect dst[4] = { { ox, oy, radius, radius }, { ox + r.w - radius, oy, radius, radius },
		                { ox, oy + r.h - radius, radius, radius }, { ox + r.w - radius, oy + r.h - radius, radius, radius } };
	for (int i = 0; i < 4; ++i) copy_exact(s->view, t, &src[i], &dst[i]);
}

/* ---------------------------------------------------------- text
 * Rasterized by textfont.c, kept as white textures (tinted when drawn), per
 * view; the least recently drawn are dropped when the cache is full. */
typedef struct {
	char* text;
	int view, font, cap;
	SDL_Texture* tex; /* NULL: nothing to draw (empty, or rendering failed) */
	int w, h, baseline, left;
	uint64_t used;
} TextEntry;
#define TEXT_CACHE 256
static TextEntry textCache[TEXT_CACHE];

static void text_cache_drop(void) {
	for (int i = 0; i < TEXT_CACHE; ++i) {
		if (textCache[i].tex) SDL_DestroyTexture(textCache[i].tex);
		free(textCache[i].text);
		memset(&textCache[i], 0, sizeof(textCache[i]));
	}
}
static uint64_t textUse;
static int textsMade;
int ui_texts_made(void) { return textsMade; }

static TextEntry* text_entry(int view, int font, int cap, const char* text) {
	TextEntry* slot = NULL;
	for (int i = 0; i < TEXT_CACHE; ++i) {
		TextEntry* e = &textCache[i];
		if (e->text && e->view == view && e->font == font && e->cap == cap && !strcmp(e->text, text)) {
			e->used = ++textUse;
			return e;
		}
		if (!slot || !e->text || (slot->text && e->used < slot->used)) slot = e;
	}
	if (slot->text) {
		if (slot->tex) SDL_DestroyTexture(slot->tex);
		free(slot->text);
	}
	memset(slot, 0, sizeof(*slot));
	slot->text = strdup(text);
	slot->view = view, slot->font = font, slot->cap = cap;
	slot->used = ++textUse;
	TfBitmap b;
	++textsMade;
	if (slot->text && tf_render(font, cap, text, &b)) {
		SDL_Surface* surf = SDL_CreateRGBSurfaceWithFormat(0, b.w, b.h, 32, SDL_PIXELFORMAT_ARGB8888);
		if (surf) {
			for (int y = 0; y < b.h; ++y) {
				Uint32* row = (Uint32*) ((Uint8*) surf->pixels + y * surf->pitch);
				for (int x = 0; x < b.w; ++x) row[x] = ((Uint32) b.alpha[y * b.w + x] << 24) | 0xFFFFFFu;
			}
			slot->tex = SDL_CreateTextureFromSurface(views[view].ren, surf);
			SDL_FreeSurface(surf);
			if (slot->tex) SDL_SetTextureBlendMode(slot->tex, SDL_BLENDMODE_BLEND);
			slot->w = b.w, slot->h = b.h, slot->baseline = b.baseline, slot->left = b.left;
		}
		tf_free(&b);
	}
	return slot;
}

/* Text widths, remembered: measuring Jost text (kerning for every pair of
 * letters) costs real time on the handhelds' small cores, and the same
 * strings are measured every frame (centred labels, wrapped text, the
 * achievement popups fitting their lines). Direct-mapped by hash. */
#define WIDTH_CACHE 1024
static struct {
	uint64_t hash;
	char* text;
	int font, cap, w;
} widthCache[WIDTH_CACHE];

static int text_width(int font, int capPx, const char* text) {
	uint64_t h = 1469598103934665603ull ^ (uint64_t) (font * 131 + capPx);
	for (const unsigned char* p = (const unsigned char*) text; *p; ++p) h = (h ^ *p) * 1099511628211ull;
	unsigned slot = (unsigned) (h ^ (h >> 32)) % WIDTH_CACHE;
	if (widthCache[slot].text && widthCache[slot].hash == h && widthCache[slot].font == font &&
	    widthCache[slot].cap == capPx && !strcmp(widthCache[slot].text, text)) {
		return widthCache[slot].w;
	}
	int w = tf_width(font, capPx, text);
	char* copy = strdup(text);
	if (copy) {
		free(widthCache[slot].text);
		widthCache[slot].hash = h, widthCache[slot].text = copy;
		widthCache[slot].font = font, widthCache[slot].cap = capPx, widthCache[slot].w = w;
	}
	return w;
}

int ui_font_width(int font, int capPx, const char* text) {
	return text_width(font, capPx, tr(text));
}

/* Text as it is: ui_font_text (what the interface says: translated) and
 * ui_title_block (a game's title: the player's own) both end here. */
static void font_text_raw(int screen, int font, int x, int cy, int capPx, const char* text, SDL_Color c, int align) {
	if (!text || !text[0] || capPx <= 0) return;
	Screen* s = &screens[screen];
	TextEntry* e = text_entry(s->view, font, capPx, text);
	if (!e->tex) return;
	int w = align < 0 ? 0 : text_width(font, capPx, text);
	int left = align < 0 ? x : align > 0 ? x - w : x - w / 2;
	/* capitals centred on cy */
	SDL_Rect dst = { s->rect.x + left - e->left, s->rect.y + cy + capPx / 2 - e->baseline, e->w, e->h };
	SDL_SetTextureColorMod(e->tex, c.r, c.g, c.b);
	SDL_SetTextureAlphaMod(e->tex, c.a);
	copy_exact(s->view, e->tex, NULL, &dst);
}

void ui_font_text(int screen, int font, int x, int cy, int capPx, const char* text, SDL_Color c, int align) {
	font_text_raw(screen, font, x, cy, capPx, tr(text), c, align);
}

/* the same for text not to be translated (a language's own name, a line kept in English) */
void ui_font_text_as_is(int screen, int font, int x, int cy, int capPx, const char* text, SDL_Color c, int align) {
	font_text_raw(screen, font, x, cy, capPx, text, c, align);
}
int ui_font_width_as_is(int font, int capPx, const char* text) {
	return text_width(font, capPx, text);
}

/* The language changed (i18n_set): the pictures and widths of the old text are
 * dropped, and the fonts the new language's script needs are the fallbacks. */
void ui_language_changed(void) {
	text_cache_drop();
	for (int i = 0; i < WIDTH_CACHE; ++i) {
		free(widthCache[i].text);
		memset(&widthCache[i], 0, sizeof(widthCache[i]));
	}
	tf_fallback_for_script(i18n_script());
}

void ui_title_block(int screen, SDL_Rect area, const char* text, int capMax, SDL_Color c) {
	if (!text || !text[0] || area.w <= 0 || area.h <= 0) return;
	/* one line if it fits at a good size, else the break that leaves the
	 * longer line shortest ("Tactics Ogre: / The Knight of Lodis") */
	char one[256], two[2][256];
	snprintf(one, sizeof(one), "%s", text);
	int best = -1, bestW = 0;
	for (int i = 1; one[i]; ++i) {
		if (one[i] != ' ') continue;
		snprintf(two[0], sizeof(two[0]), "%.*s", i, one);
		int w = SDL_max(text_width(TF_BOLD, 100, two[0]), text_width(TF_BOLD, 100, one + i + 1));
		if (best < 0 || w < bestW) best = i, bestW = w;
	}
	/* a subtitle after a colon goes on its own line */
	const char* colon = strstr(one, ": ");
	if (colon) {
		best = (int) (colon - one) + 1;
		snprintf(two[0], sizeof(two[0]), "%.*s", best, one);
		bestW = SDL_max(text_width(TF_BOLD, 100, two[0]), text_width(TF_BOLD, 100, one + best + 1));
	}
	int oneW = text_width(TF_BOLD, 100, one);
	/* capitals at most capMax, a line's width at most the area's; two lines
	 * need 3.2 capitals of height */
	int capOne = SDL_min(capMax, SDL_min(area.w * 100 / SDL_max(1, oneW), area.h * 10 / 18));
	int capTwo = best < 0 ? 0 : SDL_min(capMax, SDL_min(area.w * 100 / SDL_max(1, bestW), area.h * 10 / 32));
	int cx = area.x + area.w / 2, cy = area.y + area.h / 2;
	if (capOne >= capTwo * 9 / 10 || best < 0) {
		font_text_raw(screen, TF_BOLD, cx, cy, capOne, one, c, 0);
		return;
	}
	snprintf(two[0], sizeof(two[0]), "%.*s", best, one);
	snprintf(two[1], sizeof(two[1]), "%s", one + best + 1);
	int gap = capTwo * 8 / 10;
	font_text_raw(screen, TF_BOLD, cx, cy - (capTwo + gap) / 2, capTwo, two[0], c, 0);
	font_text_raw(screen, TF_BOLD, cx, cy + (capTwo + gap) / 2, capTwo, two[1], c, 0);
}

/* Line breaking: a Latin word is one piece, a Chinese character (with the closing punctuation that
 * may not start a line after it, and an opening mark with the character it opens) is one piece. */
static int utf8_cp(const char* p, int* len) {
	unsigned char c = (unsigned char) p[0];
	int n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4, cp = n == 1 ? c : c & (0xFF >> (n + 1));
	for (int i = 1; i < n; ++i) {
		if (!p[i]) { n = i; break; }
		cp = cp << 6 | (p[i] & 0x3F);
	}
	*len = n;
	return cp;
}
static bool cp_cjk(int cp) { return (cp >= 0x2E80 && cp <= 0xA4CF) || (cp >= 0xF900 && cp <= 0xFAFF) || (cp >= 0xFE30 && cp <= 0xFE4F) || (cp >= 0xFF00 && cp <= 0xFFEF); }
static bool cp_no_start(int cp) { /* closing and sentence punctuation, which stays with the character before */
	switch (cp) {
		case 0x3001: case 0x3002: case 0xFF0C: case 0xFF0E: case 0xFF1A: case 0xFF1B: case 0xFF1F: case 0xFF01: case 0xFF09:
		case 0x3009: case 0x300B: case 0x300D: case 0x300F: case 0x3011: case 0x2026: case 0x2014: case 0xFF05: case 0x30FC:
		case 0x201D: case 0x2019: case 0x00B7: case 0x203A:
		/* Japanese: the long-vowel mark, the middle dot and the small kana stay with the kana before them */
		case 0x30FB: case 0x3041: case 0x3043: case 0x3045: case 0x3047: case 0x3049: case 0x3063: case 0x3083: case 0x3085:
		case 0x3087: case 0x308E: case 0x30A1: case 0x30A3: case 0x30A5: case 0x30A7: case 0x30A9: case 0x30C3: case 0x30E3:
		case 0x30E5: case 0x30E7: case 0x30EE: case 0x301C:
			return true;
	}
	return false;
}
static bool cp_no_end(int cp) { /* opening marks, which stay with the character after */
	return cp == 0xFF08 || cp == 0x3008 || cp == 0x300A || cp == 0x300C || cp == 0x300E || cp == 0x3010 || cp == 0x201C || cp == 0x2018;
}
static int piece_end(const char* p, int n) {
	int len, cp = utf8_cp(p + n, &len);
	int e = n;
	if (cp_cjk(cp) || cp_no_end(cp)) {
		e = n + len;
		while (p[e]) { /* closing marks join; an opening mark needs the next character too */
			int l2, c2 = utf8_cp(p + e, &l2);
			if (cp_no_start(c2)) e += l2;
			else if (cp_no_end(cp) && cp_cjk(c2) && e == n + len) { e += l2; cp = 0; }
			else break;
		}
		return e;
	}
	while (p[e] && p[e] != ' ') {
		int l2, c2 = utf8_cp(p + e, &l2);
		if (e > n && cp_cjk(c2) && !cp_no_start(c2)) break; /* a Latin word ends where Chinese starts */
		e += l2;
	}
	return e;
}

static int wrap_impl(int screen, int font, int x, int y, int width, int capPx, int lineH, const char* text, SDL_Color c, bool draw) {
	char line[512];
	const char* p = tr(text); /* (the lines below are drawn as they are) */
	while (*p) {
		/* as many words as fit */
		int n = 0, fit = 0;
		while (p[n]) {
			int e = piece_end(p, n);
			if (e >= (int) sizeof(line)) break;
			memcpy(line, p, e);
			line[e] = 0;
			if (fit && text_width(font, capPx, line) > width) break;
			fit = e;
			n = e;
			while (p[n] == ' ') ++n;
		}
		if (!fit) fit = n ? n : (int) strlen(p);
		snprintf(line, sizeof(line), "%.*s", fit, p);
		if (draw) font_text_raw(screen, font, x, y + lineH / 2, capPx, line, c, -1);
		y += lineH;
		p += fit;
		while (*p == ' ') ++p;
	}
	return y;
}
int ui_font_wrap(int screen, int font, int x, int y, int width, int capPx, const char* text, SDL_Color c) {
	return wrap_impl(screen, font, x, y, width, capPx, capPx * 2, text, c, true);
}
int ui_font_wrap_lines(int screen, int font, int x, int y, int width, int capPx, int lineH, const char* text, SDL_Color c, bool draw) {
	return wrap_impl(screen, font, x, y, width, capPx, lineH, text, c, draw);
}

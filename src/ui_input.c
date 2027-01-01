/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
/* The buttons, keys and touches (see ui.h): controllers, volume keys, the touchscreens, and scripts of them for tests. */
#include "ui_int.h"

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
char pendingShot[160];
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

void run_script(void) {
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
	snprintf(out, n, "%s/controllers.txt", uiCfg->stateDir);
}

void ui_mapped_by_user(const char* guid) {
	for (int i = 0; i < nUserGuids; ++i) {
		if (!strcmp(userGuids[i], guid)) return;
	}
	if (nUserGuids < 16) snprintf(userGuids[nUserGuids++], sizeof(userGuids[0]), "%s", guid);
}

/* The GUIDs that controllers.txt has mappings for. */
void load_user_guids(const char* path) {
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
	snprintf(out, n, "%s/keys.txt", uiCfg->stateDir);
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
bool flipPadIn;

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
	fprintf(stderr, "controller over the screen (FlipPad): %s (pad_cover = %s)\n", in ? "plugged in" : "gone", uiCfg->padCover);
	if (views[0].ren && !strcmp(uiCfg->padCover, "auto")) ui_layout();
}

void open_pads(void) {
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
	if (normalized && !strcmp(uiCfg->touchMap, "screen")) {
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
		if (!uiCfg->touchDevice[0]) return;
		/* the system call itself, not libc's open: on the AYN Thor, started
		 * from Steam (Armada's Game Mode), open answered ENODEV for the
		 * touchscreens in MHGU Recomp's DRM lease build while the system call
		 * worked (Steam's preloaded overlay library is the likely cause) */
		evTouchFd = (int) syscall(SYS_openat, AT_FDCWD, uiCfg->touchDevice, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
		if (evTouchFd < 0) {
			fprintf(stderr, "touch device %s: can't open it\n", uiCfg->touchDevice);
			return;
		}
		for (int a = 0; a < 2; ++a) {
			struct input_absinfo ai = { 0 };
			if (ioctl(evTouchFd, EVIOCGABS(a ? ABS_MT_POSITION_Y : ABS_MT_POSITION_X), &ai) < 0 || ai.maximum <= ai.minimum) {
				ioctl(evTouchFd, EVIOCGABS(a ? ABS_Y : ABS_X), &ai);
			}
			evAx[a].min = ai.minimum, evAx[a].max = ai.maximum;
		}
		if (uiCfg->touchRotate < 0) uiCfg->touchRotate = evAx[0].max - evAx[0].min >= evAx[1].max - evAx[1].min ? 0 : 90;
		/* ours alone while SNES DS runs (fails if another program holds it) */
		int grab = ioctl(evTouchFd, EVIOCGRAB, 1);
		char name[64] = "?";
		ioctl(evTouchFd, EVIOCGNAME(sizeof(name)), name);
		fprintf(stderr, "touch device %s (%s): x %d..%d, y %d..%d, turned %d degrees%s\n", uiCfg->touchDevice, name, evAx[0].min,
		        evAx[0].max, evAx[1].min, evAx[1].max, uiCfg->touchRotate, grab < 0 ? ", held by another program" : "");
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
				switch (uiCfg->touchRotate) {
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
	if (uiCfg->homeButton >= 0) {
		for (int p = 0; p < 8; ++p) {
			SDL_Joystick* j = pads[p] ? SDL_GameControllerGetJoystick(pads[p]) : rawJoys[p];
			if (j && uiCfg->homeButton < SDL_JoystickNumButtons(j) && SDL_JoystickGetButton(j, uiCfg->homeButton)) rawHome = true;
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

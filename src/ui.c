/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
#include "ui_int.h"

/* the left stick presses the D-pad: game.c turns it off for a game
 * with left_stick_dpad = 0, and on again for its menus and the game list */
bool stickDpad = true;

void ui_stick_dpad(bool on) {
	stickDpad = on;
}

/* the left stick as it was last read (the pad pushed furthest), -1 to 1, right and down positive
 * (a Game Boy cartridge's tilt) */
float stickX, stickY;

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

Config* uiCfg;
uint64_t ticks;
SDL_GameController* pads[8];

/* A view's drawing size. */
void view_size(int v, int* w, int* h) {
	SDL_GetRendererOutputSize(views[v].ren, w, h);
}

bool padUserMapped[8]; /* its mapping came from the button mapper (controllers.txt) */
char userGuids[16][40]; /* the controllers.txt GUIDs */
int nUserGuids;
SDL_Joystick* rawJoys[8];

/* Controller buttons pressed since the last read (ui_read_buttons): a press let
 * go of before the next frame still counts for one frame (taps lost
 * while the screen was held up) */
bool padTap[8][SDL_CONTROLLER_BUTTON_MAX];
bool debug;

PipeEntry pipeTargets[2][PIPE_CACHE], pipeGrids[2][PIPE_CACHE];
uint64_t pipeClock;

Pointer pq[PQ];
int pqHead, pqTail;

char osdText[96];
uint64_t osdUntil;

/* ------------------------------------------------------------- setup */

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
	                                            (uiCfg->vsync ? SDL_RENDERER_PRESENTVSYNC : 0));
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

bool ui_init(Config* c, bool wantDual) {
	double tUi = trace_ms();
	uiCfg = c;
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
	bool dual = !strcmp(uiCfg->layout, "dual") ||
	            (wantDual && !strcmp(uiCfg->layout, "auto") && displays >= 2 && !underSway);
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
		bool single = !strcmp(uiCfg->layout, "single");
		int ww = single ? 720 : 1440, wh = 480;
		if (platform_joins_panels()) {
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
	if (uiCfg->screenPpi[0] && sscanf(uiCfg->screenPpi, "%f,%f", &top, &bottom) == 2 && top > 0 && bottom > 0) return screen ? bottom : top;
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
	bool gap = !strcmp(uiCfg->screenPlace, "no_gap") && nScreens == 2;
	for (int i = 0; i < nScreens; ++i) {
		screens[i].pic = (SDL_Rect) { 0, 0, screens[i].rect.w, screens[i].rect.h };
		screens[i].align = gap ? (i == 0 ? 1 : -1) : 0;
	}
	bool aspect = !strcmp(uiCfg->screenMatch, "aspect"), size = !strcmp(uiCfg->screenMatch, "size");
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
	snprintf(line, sizeof(line), "%s%s, placement %s", uiCfg->screenMatch, note, gap ? "no_gap" : "center");
	if (strcmp(line, logged)) {
		snprintf(logged, sizeof(logged), "%s", line);
		fprintf(stderr, "screen shapes: %s (ppi %.0f / %.0f)\n", line, ui_screen_ppi(0), ui_screen_ppi(1));
	}
}

bool oneDisplay; /* (set by layout_screens) */
bool stripMode; /* the game list's strip over the list (set by layout_screens) */
static bool gameAlone; /* the game's second screen only ever shows its logo (ui_set_game_alone) */
float stripPx;  /* the strip's layout unit */
static int stripExtra; /* pixels the strip needs beyond UI_STRIP_UNITS (a larger ROM path) */

bool ui_list_strip(void) { return stripMode; }

enum UiFace face = UI_FACE_GAME; /* what is up: decides how one display is cut */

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
	if (nViews != 1 || h <= w || !strcmp(uiCfg->padCover, "off") || (!strcmp(uiCfg->padCover, "auto") && !flipPadIn)) return 0;
	float hd = 0, vd = 0;
	int di = views[0].win ? SDL_GetWindowDisplayIndex(views[0].win) : -1;
	if (di >= 0 && SDL_GetDisplayDPI(di, NULL, &hd, &vd) == 0 && hd > 0) vd = (hd + vd) / 2;
	int px = vd >= 80 && vd <= 1000 ? (int) (SDL_clamp(uiCfg->padCoverMm, 0, 200) / 25.4f * vd) : h * 45 / 100;
	px = SDL_min(px, h * 60 / 100);
	static int logged = -1;
	if (px != logged) logged = px, fprintf(stderr, "screens: %d rows kept for the controller over the screen (%d mm at %.0f ppi)\n", px, uiCfg->padCoverMm, vd);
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
		bool appOnTop = !strcmp(uiCfg->topScreen, "app") ? true
		                : !strcmp(uiCfg->topScreen, "second") ? false
		                : !(placed && b1.y + b1.h <= b0.y);
		static int logged = -1;
		if (logged != appOnTop) {
			logged = appOnTop;
			fprintf(stderr, "screens: display %d on top (display %d at %d,%d, display %d at %d,%d; top_screen = %s)\n", appOnTop ? d0 : d1,
			        d0, b0.x, b0.y, d1, b1.x, b1.y, uiCfg->topScreen);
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
	const char* lay = uiCfg->layout;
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
		const char* sl = uiCfg->singleLayout;
		/* a small display's Game only (the default) is automatic: both screens,
		 * but the whole display for a game with nothing but its logo for the second */
		if (smallSplit && !strcmp(sl, "off") && !(face == UI_FACE_GAME && gameAlone)) sl = "auto";
		bool together = strcmp(sl, "off") != 0 && strcmp(sl, "single") != 0 && face != UI_FACE_MENU;
		if (together) {
			bool side = !strcmp(sl, "side") || (!strcmp(sl, "auto") && w >= h);
			int pct = !strcmp(uiCfg->singleSize, "small") ? 30 : !strcmp(uiCfg->singleSize, "medium") ? 40 : 50;
			int total = side ? w : h;
			int sec = total * pct / 100, gm = total - sec;
			int a = uiCfg->swap ? sec : gm; /* screen 0's length, screen 1's the rest */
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
			snprintf(ls, sizeof(ls), "%dx%d %s %d%% swap %d%s", w, h, side ? "side" : "stacked", pct, uiCfg->swap,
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
	if (!uiCfg->sway || !getenv("SWAYSOCK") || nViews != 1 || !strcmp(uiCfg->layout, "single")) return;
	char cmd[256];
	snprintf(cmd, sizeof(cmd), "swaymsg '[pid=%d] fullscreen enable global' >/dev/null 2>&1", (int) getpid());
	if (system(cmd) != 0) fprintf(stderr, "note: swaymsg global fullscreen failed\n");
}

void ui_tick(void) {
	++ticks;
	if (ticks == 2 || ticks == 30 || ticks == 120) sway_span();
	run_script();
	if (uiCfg->quitAfter && (long) ticks >= uiCfg->quitAfter) uiQuit = 1;
}

uint64_t ui_ticks(void) {
	return ticks;
}

int ui_touch_screen(void) {
	if (nScreens < 2) return 0;
	if (stripMode) return 1; /* (the list, under the strip) */
	return !strcmp(uiCfg->touchScreen, "first") ? 0 : 1;
}

int ui_other_screen(void) {
	if (nScreens < 2) return 0;
	return 1 - ui_touch_screen();
}

/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from SNES-DS (github.com/lunasvalle02-design/SNES-DS). */
/* Headless test harness: drives the core frame by frame from a script, to
 * find a game's memory flags and check second-screen ideas without the
 * device (like gba-ds' tools/harness.c).
 *
 *   harness ROM OUTDIR SCRIPT        (ROM: .sfc/.smc/.zip; SCRIPT "-" reads stdin)
 *   harness --find ID ROMDIR         print the path of the ROM in ROMDIR (or its
 *                                    subfolders) whose profile is games/ID
 *
 *   harness --profiles               check every profile's rules and picture signs (profiles_check)
 *   harness --replay ...             a recorded play session (replay.c)
 *
 * Script commands, one per line (# starts a comment):
 *   wait N                     run N frames, no buttons
 *   hold BUTTONS N             run N frames holding BUTTONS (A+B+UP...; - none)
 *   tap BUTTONS                hold 4 frames, release 4
 *   until ADDR MASK VAL MAX [BUTTONS]
 *                              run until (byte & MASK) == VAL, at most MAX frames
 *   untiltap ADDR MASK VAL MAX BUTTONS
 *                              tap BUTTONS every 30 frames until it matches
 *                              (fails after MAX frames)
 *   mash BUTTONS[,BUTTONS...] EVERY N
 *                              N frames, tapping the next of these every EVERY frames
 *   pad2 BUTTONS               the second controller holds these from now on (- none)
 *   control                    whether the player moves something: RIGHT, LEFT and nothing for 45
 *                              frames each, from here, and back (for tools/newgame.py)
 *   layers NAME                OUTDIR/NAME.lay: each layer alone, a byte a pixel (0: nothing there)
 *   tiles BG X Y N             N tiles of that background's tilemap from there, minus the first (for a TileSign)
 *   signhere X Y W H [BRIGHT]  that part of the game's picture now, as a PictureSign
 *   shot NAME                  OUTDIR/NAME.png
 *   layershot NAME             NAME_bg1..bg4, _obj, _nobg3 (next frame, each alone)
 *   hide MASK [Y0 Y1]          leave layers out (1 BG1, 2 BG2, 4 BG3, 8 BG4, 16 OBJ)
 *   split MASK [Y0 Y1]         draw those layers in the split picture instead
 *   splitmap BG MAP            the split picture takes that background (1-4; 0: any) only where it's drawn
 *                              from the tilemap at this word of video memory (hex)
 *   splitbox                   where the split picture has pixels
 *   splitshot NAME             the split picture: NAME.png (transparent where
 *                              empty; on dark grey in the sheet)
 *   peek ADDR [LEN]            print bytes
 *   expect ADDR HEX...         fail (exit 1) unless the bytes from ADDR are these
 *   poke ADDR VAL              write a byte
 *   freeze ADDR VAL            write it before every frame from now on (unfreeze: stop)
 *   watch ADDR [LEN]           print those bytes whenever they change (unwatch: stop)
 *   dumpram NAME               NAME.wram / .vram / .cgram / .oam
 *   save NAME / load NAME      OUTDIR/NAME.state
 *   savesram NAME / loadsram NAME   OUTDIR/NAME.srm
 *   sheet NAME                 the shots since the last sheet, 4 per row, in NAME.png
 *   scale N                    shot size multiplier (default 1)
 *   bench N                    run N frames as fast as possible, print fps
 *   map NAME [RESULT]          run the profile's map capture on a hidden core:
 *                              NAME_0..N.png and the result; fail unless it's
 *                              RESULT (ok, not_live, no_map, unsettled, empty)
 *   sign X Y W H [BRIGHT]      that part of the last map, as a PictureSign (profiles.h)
 *   both N NAME [BUTTONS|empty|full]
 *                              run N frames (holding BUTTONS) with the second
 *                              screen as the app does, and save both screens,
 *                              one over the other; `back` / `noback`: fail unless it has a
 *                              picture of this stage behind the HUD / has none; `full` / `empty`: fail
 *                              unless the second screen has a map / has none
 *   fades N [BUTTONS]          run up to N frames (holding BUTTONS) until the game has
 *                              faded out and in again; fail if the second screen didn't
 *                              go along: dark when the game is, lit when it's back
 *   long N DELAY [BUTTONS]     run N frames with the second screen, a capture
 *                              being handed over DELAY frames after it was asked
 *                              for (as on a slower device); prints each change,
 *                              and pictures of both screens at it (chg_*.png)
 *   logo NAME [WxH CRC]        the game's logo as the app makes it (logo.h), NAME.png; fail
 *                              unless it has this size and this CRC32 of its pixels
 *   random SEED N [EVERY NAME [DIRS [BUTTONS]]]
 *                              N frames of random play, the same for the same SEED; a shot NAME_FRAME every
 *                              EVERY. DIRS: r l u d, i right and up, j right and down, - none, each as often as
 *                              it's there; BUTTONS: A B X Y L R -
 *   trial NAME PICS            the second screen runs along from now on: both screens as NAME_00.png ...
 *                              whenever its HUD comes, goes or has hardly a pixel, at most PICS
 *   trialend [MAXGAPS]         what it came to; fail if the HUD was back on the game's screen more often
 *   counts [MAXTITLE MAXGAPS]  what changed since the last counts; fail if it
 *                              went back to the title, or the HUD to the game
 *                              screen, more often
 *   hash                       CRC32s of the picture, the split picture, WRAM
 *   audio N [NAME]             run N frames recording the sound to NAME.wav,
 *                              printing each frame's loudness and the APU
 *                              ports / DSP setup when a sound starts
 *   threads on|off             draw on a thread of its own (core_set_threaded)
 *   echo TEXT / frame / quit
 * ADDR is hex; below 0x20000 it's an offset into WRAM ($7E0000), so 0x10
 * means $7E0010. 1000001: the layers on screen, 1000002: the background mode, 2000000 and on: video memory (core.h core_probe).
 * Full addresses ($7EF36D, 0x00FFC0) work too.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "core.h"
#include "logo.h"
#include "mapcap.h"
#include "profiles.h"
#include "romfile.h"
#include "screen2.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

static Core* core;
static Core* hidden; /* for map, made on first use */
static Screen2* second; /* for both, the same */
static const Profile* profile;
static uint8_t* romData;
static size_t romSize;
static const char* outdir;
static int scale = 1;
static int lineNo;

static uint32_t lastMap[CORE_W * CORE_H]; /* the last map captured, for sign */
static bool haveLastMap;

#define MAX_WATCH 16
static struct { uint32_t addr; int len; uint8_t last[16]; } watches[MAX_WATCH];
static int watchCount;

/* wall-clock seconds (clock() adds up every thread's time on Linux) */
static double now_s(void) {
	struct timespec t;
	timespec_get(&t, TIME_UTC);
	return t.tv_sec + t.tv_nsec / 1e9;
}

static void fail(const char* msg, const char* arg) {
	fprintf(stderr, "line %d: %s%s%s\n", lineNo, msg, arg ? ": " : "", arg ? arg : "");
	exit(1);
}

static uint32_t parse_addr(const char* s) {
	if (!s) fail("missing address", NULL);
	if (*s == '$') s++;
	uint32_t a = (uint32_t)strtoul(s, NULL, 16);
	return a < 0x20000 ? 0x7E0000 + a : a;
}

static long parse_num(const char* s) {
	if (!s) fail("missing number", NULL);
	return strtol(s, NULL, 0);
}

static uint16_t parse_buttons(const char* s) {
	static const struct { const char* name; uint16_t bit; } names[] = {
		{ "A", PAD_A }, { "B", PAD_B }, { "X", PAD_X }, { "Y", PAD_Y },
		{ "L", PAD_L }, { "R", PAD_R }, { "START", PAD_START }, { "SELECT", PAD_SELECT },
		{ "UP", PAD_UP }, { "DOWN", PAD_DOWN }, { "LEFT", PAD_LEFT }, { "RIGHT", PAD_RIGHT },
	};
	if (!s || !strcmp(s, "-")) return 0;
	uint16_t pad = 0;
	char buf[128];
	snprintf(buf, sizeof(buf), "%s", s);
	for (char* t = strtok(buf, "+"); t; t = strtok(NULL, "+")) {
		size_t i;
		for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
			if (!strcmp(t, names[i].name)) break;
		}
		if (i == sizeof(names) / sizeof(names[0])) fail("unknown button", t);
		pad |= names[i].bit;
	}
	return pad;
}

static void path(char* out, size_t n, const char* name, const char* ext) {
	snprintf(out, n, "%s/%s%s", outdir, name, ext);
}

static void check_watches(void) {
	for (int i = 0; i < watchCount; i++) {
		uint8_t now[16];
		for (int j = 0; j < watches[i].len; j++) now[j] = core_peek(core, watches[i].addr + j);
		if (memcmp(now, watches[i].last, watches[i].len)) {
			printf("frame %u: $%06X:", core_frame_count(core), watches[i].addr);
			for (int j = 0; j < watches[i].len; j++) printf(" %02X", now[j]);
			printf("\n");
			memcpy(watches[i].last, now, watches[i].len);
		}
	}
}

/* both screens, one over the other */
static void write_both(const char* p) {
	static uint8_t rgb[CORE_W * CORE_H * 2 * 3];
	const uint32_t* pics[2] = { core_frame(core), screen2_picture(second) };
	int white, black;
	screen2_fade(second, &white, &black);
	for (int i = 0; i < CORE_W * CORE_H * 2; i++) {
		uint32_t v = pics[i / (CORE_W * CORE_H)][i % (CORE_W * CORE_H)];
		for (int c = 0; c < 3; c++) {
			int p = v >> (16 - c * 8) & 255;
			if (i >= CORE_W * CORE_H) p = (p + (255 - p) * white / 255) * (255 - black) / 255;
			rgb[i * 3 + c] = (uint8_t) p;
		}
	}
	stbi_write_png(p, CORE_W, CORE_H * 2, 3, rgb, CORE_W * 3);
}

/* FADES=1: when the second screen fades, and both screens then, every 6th frame (fade_*.png) */
static void log_fade(void) {
	static int pics, since;
	static bool on;
	if (!getenv("FADES")) return;
	int white, black;
	screen2_fade(second, &white, &black);
	if (!white && !black) {
		if (on) printf("fade: over at frame %u, after %d\n", core_frame_count(core), since);
		on = false, since = 0;
		return;
	}
	on = true;
	if (since++ % 6 || pics >= 400) return;
	char p[1024], name[64];
	snprintf(name, sizeof(name), "fade_%03d_%u_w%d_b%d", pics++, core_frame_count(core), white, black);
	path(p, sizeof(p), name, ".png");
	write_both(p);
}

/* freeze: bytes written before every frame */
static struct { uint32_t addr; uint8_t val; } frozen[16];
static int frozenCount;

/* trial: the second screen runs along, and what it does is counted */
static struct { bool on; char name[64]; int pics, maxPics; int hud, hudDim, none; int was; } trial;

static void trial_frame(void) {
	static int nth;
	struct timespec t = { 0, 1000000 };
	if (++nth % 8 == 0) nanosleep(&t, NULL); /* (the hidden copy's thread gets its turn) */
	const uint32_t* f = core_split_frame(core);
	int lit = 0;
	for (int i = 0; i < CORE_W * CORE_H; i++) lit += f[i] >> 24 != 0;
	int now = !screen2_has_hud(second) ? 0 : lit < (profile ? profile->hudMin : 1) ? 1 : 2;
	++*(now == 0 ? &trial.none : now == 1 ? &trial.hudDim : &trial.hud);
	if (now != trial.was && trial.pics < trial.maxPics) {
		char name[96], p[1024];
		snprintf(name, sizeof(name), "%s_%02d", trial.name, trial.pics++);
		path(p, sizeof(p), name, ".png");
		write_both(p);
		printf("trial %s: frame %u, %s (%d pixels)\n", name, core_frame_count(core),
			now == 0 ? "no HUD" : now == 1 ? "the last HUD" : "HUD", lit);
	}
	trial.was = now;
}

static void step(uint16_t pad) {
	core_set_pad(core, 0, pad);
	for (int i = 0; i < frozenCount; i++) core_poke(core, frozen[i].addr, frozen[i].val);
	if (trial.on) {
		screen2_before_frame(second, core);
		core_run_frame(core);
		screen2_after_frame(second, core);
		trial_frame();
		check_watches();
		return;
	}
	if (getenv("FADES") && !second) second = screen2_new(profile, romData, romSize, true);
	if (getenv("FADES")) screen2_before_frame(second, core);
	core_run_frame(core);
	if (getenv("FADES")) screen2_after_frame(second, core), log_fade();
	check_watches();
}

static void run(uint16_t pad, long frames) {
	for (long i = 0; i < frames; i++) step(pad);
	core_set_pad(core, 0, 0);
}

#define MAX_SHEET 32
static uint32_t* sheetFrames[MAX_SHEET];
static int sheetCount;

static void write_png(const char* name) {
	if (sheetCount < MAX_SHEET) {
		sheetFrames[sheetCount] = malloc(sizeof(uint32_t) * CORE_W * CORE_H);
		memcpy(sheetFrames[sheetCount++], core_frame(core), sizeof(uint32_t) * CORE_W * CORE_H);
	}
	char p[1024];
	path(p, sizeof(p), name, ".png");
	int w = CORE_W * scale, h = CORE_H * scale;
	uint8_t* rgb = malloc((size_t)w * h * 3);
	const uint32_t* f = core_frame(core);
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			uint32_t c = f[(y / scale) * CORE_W + x / scale];
			uint8_t* d = rgb + ((size_t)y * w + x) * 3;
			d[0] = c >> 16;
			d[1] = c >> 8;
			d[2] = c;
		}
	}
	if (!stbi_write_png(p, w, h, 3, rgb, w * 3)) fail("can't write", p);
	free(rgb);
	printf("shot %s\n", p);
}

static void write_split(const char* name) {
	char p[1024];
	path(p, sizeof(p), name, ".png");
	const uint32_t* f = core_split_frame(core);
	uint8_t* rgba = malloc((size_t)CORE_W * CORE_H * 4);
	if (sheetCount < MAX_SHEET) sheetFrames[sheetCount] = malloc(sizeof(uint32_t) * CORE_W * CORE_H);
	for (int i = 0; i < CORE_W * CORE_H; i++) {
		uint32_t c = f[i];
		rgba[i * 4 + 0] = c >> 16;
		rgba[i * 4 + 1] = c >> 8;
		rgba[i * 4 + 2] = c;
		rgba[i * 4 + 3] = c >> 24;
		if (sheetCount < MAX_SHEET) sheetFrames[sheetCount][i] = c >> 24 ? c & 0xFFFFFF : 0x202020;
	}
	if (sheetCount < MAX_SHEET) sheetCount++;
	if (!stbi_write_png(p, CORE_W, CORE_H, 4, rgba, CORE_W * 4)) fail("can't write", p);
	free(rgba);
	printf("splitshot %s\n", p);
}

/* the shots since the last sheet in a grid, 4 to a row, 2 px apart */
static void write_sheet(const char* name) {
	if (!sheetCount) return;
	int cols = sheetCount < 4 ? sheetCount : 4, rows = (sheetCount + 3) / 4;
	int w = cols * (CORE_W + 2) - 2, h = rows * (CORE_H + 2) - 2;
	uint8_t* rgb = calloc((size_t)w * h, 3);
	for (int i = 0; i < sheetCount; i++) {
		int ox = (i % 4) * (CORE_W + 2), oy = (i / 4) * (CORE_H + 2);
		for (int y = 0; y < CORE_H; y++) {
			for (int x = 0; x < CORE_W; x++) {
				uint32_t c = sheetFrames[i][y * CORE_W + x];
				uint8_t* d = rgb + ((size_t)(oy + y) * w + ox + x) * 3;
				d[0] = c >> 16;
				d[1] = c >> 8;
				d[2] = c;
			}
		}
		free(sheetFrames[i]);
	}
	char p[1024];
	path(p, sizeof(p), name, ".png");
	if (!stbi_write_png(p, w, h, 3, rgb, w * 3)) fail("can't write", p);
	free(rgb);
	printf("sheet %s (%d shots)\n", p, sheetCount);
	sheetCount = 0;
}

static void write_file(const char* name, const char* ext, const void* data, size_t n) {
	char p[1024];
	path(p, sizeof(p), name, ext);
	FILE* f = fopen(p, "wb");
	if (!f || fwrite(data, 1, n, f) != n) fail("can't write", p);
	fclose(f);
}

static uint8_t* read_file(const char* p, size_t* size) {
	FILE* f = fopen(p, "rb");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	uint8_t* data = malloc(n > 0 ? n : 1);
	if (fread(data, 1, n, f) != (size_t)n) {
		free(data);
		fclose(f);
		return NULL;
	}
	fclose(f);
	*size = (size_t)n;
	return data;
}

static void layershot(const char* name) {
	static const struct { const char* suffix; uint8_t hide; } views[] = {
		{ "_bg1", 0x1E }, { "_bg2", 0x1D }, { "_bg3", 0x1B }, { "_bg4", 0x17 },
		{ "_obj", 0x0F }, { "_nobg3", 0x04 }, { "_all", 0x00 },
	};
	size_t n = core_state_size(core);
	uint8_t* st = malloc(n);
	core_save_state(core, st);
	uint32_t frames = core_frame_count(core);
	for (size_t i = 0; i < sizeof(views) / sizeof(views[0]); i++) {
		core_load_state(core, st, n);
		core_hide_layers(core, views[i].hide, 0, 240);
		core_set_pad(core, 0, 0);
		core_run_frame(core);
		char full[256];
		snprintf(full, sizeof(full), "%s%s", name, views[i].suffix);
		write_png(full);
	}
	core_hide_layers(core, 0, 0, 240);
	core_load_state(core, st, n);
	(void)frames;
	free(st);
}

/* The player is in control if holding RIGHT takes some 16-bit value one way, and LEFT
 * the other way, from where it is without a button; a start at the left edge counts too */
static void control(void) {
	const int frames = 45;
	const uint16_t pads[3] = { 0, PAD_RIGHT, PAD_LEFT };
	size_t n = core_state_size(core);
	uint8_t* st = malloc(n);
	uint8_t* ram[3];
	uint32_t* pic[3];
	core_save_state(core, st);
	for (int i = 0; i < 3; i++) {
		core_load_state(core, st, n);
		core_set_pad(core, 0, pads[i]);
		for (int k = 0; k < frames; k++) core_run_frame(core);
		ram[i] = malloc(0x20000), pic[i] = malloc(sizeof(uint32_t) * CORE_W * CORE_H);
		memcpy(ram[i], core_wram(core), 0x20000);
		memcpy(pic[i], core_frame(core), sizeof(uint32_t) * CORE_W * CORE_H);
	}
	core_set_pad(core, 0, 0);
	core_load_state(core, st, n);
	int both = 0, one = 0, px = 0;
	uint32_t at = 0;
	for (uint32_t a = 0; a + 1 < 0x20000; a++) {
		const int16_t v = (int16_t)(ram[0][a] | ram[0][a + 1] << 8);
		const int r = (int16_t)((ram[1][a] | ram[1][a + 1] << 8) - v), l = (int16_t)((ram[2][a] | ram[2][a + 1] << 8) - v);
		if (r < 16 || r > 300) continue;
		if (l <= -16 && l >= -300) {
			if (!both++) at = a;
		} else if (l > -16 && l <= 0) one++;
	}
	for (int i = 0; i < CORE_W * CORE_H; i++) px += pic[1][i] != pic[2][i];
	printf("control: %s, %d both ways (first $%06X), %d to the right only, %d pixels\n",
	       px > 300 && (both || one > 1) ? "yes" : "no", both, 0x7E0000 + at, one, px);
	for (int i = 0; i < 3; i++) free(ram[i]), free(pic[i]);
	free(st);
}

static void write_layers(const char* name) {
	size_t n = core_state_size(core);
	uint8_t* st = malloc(n);
	uint8_t* out = malloc(5 * CORE_W * CORE_H);
	core_save_state(core, st);
	for (int i = 0; i < 5; i++) {
		core_load_state(core, st, n);
		core_split_layers(core, (uint8_t)(1 << i), 0, 240);
		core_set_pad(core, 0, 0);
		core_run_frame(core);
		const uint32_t* f = core_split_frame(core);
		for (int k = 0; k < CORE_W * CORE_H; k++) /* (black is something too) */
			out[i * CORE_W * CORE_H + k] = f[k] >> 24 ? 1 + ((f[k] >> 3 & 31) + (f[k] >> 11 & 31) * 7 + (f[k] >> 19 & 31) * 49) % 255 : 0;
	}
	core_split_layers(core, 0, 0, 240);
	core_load_state(core, st, n);
	write_file(name, ".lay", out, 5 * CORE_W * CORE_H);
	free(out), free(st);
}

static void command(char* line) {
	char* hash = strchr(line, '#');
	if (hash) *hash = 0;
	char* argv[8] = { 0 };
	int argc = 0;
	for (char* t = strtok(line, " \t\r\n"); t && argc < 8; t = strtok(NULL, " \t\r\n")) argv[argc++] = t;
	if (!argc) return;
	const char* cmd = argv[0];

	if (!strcmp(cmd, "wait")) {
		run(0, parse_num(argv[1]));
	} else if (!strcmp(cmd, "hold")) {
		run(parse_buttons(argv[1]), parse_num(argv[2]));
	} else if (!strcmp(cmd, "tap")) {
		run(parse_buttons(argv[1]), 4);
		run(0, 4);
	} else if (!strcmp(cmd, "mash")) {
		uint16_t seq[8];
		int count = 0;
		char buf[128];
		snprintf(buf, sizeof(buf), "%s", argv[1] ? argv[1] : "");
		for (char* b = buf; b && *b && count < 8;) {
			char* next = strchr(b, ',');
			if (next) *next++ = 0;
			seq[count++] = parse_buttons(b);
			b = next;
		}
		const long every = parse_num(argv[2]), n = parse_num(argv[3]);
		if (!count || every < 8) fail("mash BUTTONS[,BUTTONS...] EVERY N", NULL);
		for (long i = 0; i < n; i++) step(i % every < 4 ? seq[i / every % count] : 0);
		core_set_pad(core, 0, 0);
	} else if (!strcmp(cmd, "pad2")) {
		core_set_pad(core, 1, parse_buttons(argv[1]));
	} else if (!strcmp(cmd, "control")) {
		control();
	} else if (!strcmp(cmd, "layers")) {
		write_layers(argv[1] ? argv[1] : "layers");
	} else if (!strcmp(cmd, "signhere")) {
		if (!argv[4]) fail("signhere X Y W H [BRIGHT]", NULL);
		const PictureSign s = { (int)parse_num(argv[1]), (int)parse_num(argv[2]), (int)parse_num(argv[3]), (int)parse_num(argv[4]), argv[5] ? (uint8_t)parse_num(argv[5]) : 150, 0 };
		if (s.x < 0 || s.y < 0 || s.x + s.w > CORE_W || s.y + s.h > CORE_H) fail("signhere: outside the picture", NULL);
		printf("sign: { %d, %d, %d, %d, %d, 0x%08X }\n", s.x, s.y, s.w, s.h, s.bright, mapcap_sign(&s, core_frame(core)));
	} else if (!strcmp(cmd, "tiles")) {
		const int bg = (int)parse_num(argv[1]), x = (int)parse_num(argv[2]), y = (int)parse_num(argv[3]), n = (int)parse_num(argv[4]);
		const uint16_t first = core_tile(core, bg, x, y);
		printf("tiles: BG%d %d,%d first %04X, minus it:", bg, x, y, first);
		for (int i = 0; i < n; i++) printf(" %d", (int16_t) (core_tile(core, bg, x + i, y) - first));
		printf("\n");
	} else if (!strcmp(cmd, "until")) {
		uint32_t a = parse_addr(argv[1]);
		uint8_t mask = (uint8_t)parse_num(argv[2]), val = (uint8_t)parse_num(argv[3]);
		long max = parse_num(argv[4]);
		uint16_t pad = parse_buttons(argv[5]);
		long i;
		for (i = 0; i < max && (core_peek(core, a) & mask) != val; i++) step(pad);
		core_set_pad(core, 0, 0);
		if ((core_peek(core, a) & mask) != val) {
			printf("until $%06X: timed out after %ld frames (%02X)\n", a, max, core_peek(core, a));
		} else {
			printf("until $%06X: %ld frames\n", a, i);
		}
	} else if (!strcmp(cmd, "untiltap")) {
		/* tap BUTTONS every 30 frames until (byte & MASK) == VAL */
		uint32_t a = parse_addr(argv[1]);
		uint8_t mask = (uint8_t)parse_num(argv[2]), val = (uint8_t)parse_num(argv[3]);
		long max = parse_num(argv[4]), i = 0;
		uint16_t pad = parse_buttons(argv[5]);
		while (i < max && (core_peek(core, a) & mask) != val) {
			step(i % 30 < 4 ? pad : 0);
			i++;
		}
		core_set_pad(core, 0, 0);
		if ((core_peek(core, a) & mask) != val) {
			char msg[64];
			snprintf(msg, sizeof(msg), "$%06X is %02X after %ld frames", a, core_peek(core, a), max);
			fail("untiltap timed out", msg);
		}
		printf("untiltap $%06X: %ld frames\n", a, i);
	} else if (!strcmp(cmd, "shot")) {
		write_png(argv[1] ? argv[1] : "shot");
	} else if (!strcmp(cmd, "layershot")) {
		layershot(argv[1] ? argv[1] : "layers");
	} else if (!strcmp(cmd, "hide")) {
		int y0 = argv[2] ? (int)parse_num(argv[2]) : 0, y1 = argv[3] ? (int)parse_num(argv[3]) : 240;
		core_hide_layers(core, 0, 0, 240);
		core_hide_layers(core, (uint8_t)parse_num(argv[1]), y0, y1);
	} else if (!strcmp(cmd, "split")) {
		int y0 = argv[2] ? (int)parse_num(argv[2]) : 0, y1 = argv[3] ? (int)parse_num(argv[3]) : 240;
		core_split_layers(core, 0, 0, 240);
		core_split_layers(core, (uint8_t)parse_num(argv[1]), y0, y1);
	} else if (!strcmp(cmd, "splitmap")) {
		core_split_map(core, (int)parse_num(argv[1]), argv[2] ? (uint16_t)strtoul(argv[2], NULL, 16) : 0);
	} else if (!strcmp(cmd, "splitbox")) {
		/* where the split picture has pixels: per band of 8 lines, and overall */
		const uint32_t* f = core_split_frame(core);
		int x0 = CORE_W, y0 = CORE_H, x1 = -1, y1 = -1;
		for (int y = 0; y < CORE_H; y++) {
			int n = 0;
			for (int x = 0; x < CORE_W; x++) {
				if (!(f[y * CORE_W + x] >> 24)) continue;
				n++;
				if (x < x0) x0 = x;
				if (x > x1) x1 = x;
				if (y < y0) y0 = y;
				if (y > y1) y1 = y;
			}
			if (n) printf("  line %3d: %d px\n", y, n);
		}
		printf("splitbox: x %d-%d, y %d-%d\n", x0, x1, y0, y1);
	} else if (!strcmp(cmd, "splitshot")) {
		write_split(argv[1] ? argv[1] : "split");
	} else if (!strcmp(cmd, "freeze")) {
		if (frozenCount == (int)(sizeof(frozen) / sizeof(frozen[0]))) fail("freeze: too many", NULL);
		frozen[frozenCount].addr = parse_addr(argv[1]);
		frozen[frozenCount++].val = (uint8_t)strtoul(argv[2], NULL, 16);
	} else if (!strcmp(cmd, "unfreeze")) {
		frozenCount = 0;
	} else if (!strcmp(cmd, "random")) {
		uint32_t r = (uint32_t)parse_num(argv[1]) * 2654435761u + 1;
		long n = parse_num(argv[2]), every = argv[3] && argv[4] ? parse_num(argv[3]) : 0;
		const char* dirs = every && argv[5] ? argv[5] : "rrrrrlud-ij";
		const char* btns = every && argv[5] && argv[6] ? argv[6] : "BBYYA-XB";
		uint16_t held = 0;
		int left = 0;
		bool tap = false;
		for (long i = 0; i < n; i++) {
			if (!left--) {
				r = r * 1664525 + 1013904223;
				char d = dirs[(r >> 16) % strlen(dirs)], b = btns[(r >> 24) % strlen(btns)];
				held = d == 'r' ? PAD_RIGHT : d == 'l' ? PAD_LEFT : d == 'u' ? PAD_UP : d == 'd' ? PAD_DOWN
					: d == 'i' ? PAD_RIGHT | PAD_UP : d == 'j' ? PAD_RIGHT | PAD_DOWN : 0;
				held |= b == 'A' ? PAD_A : b == 'B' ? PAD_B : b == 'X' ? PAD_X : b == 'Y' ? PAD_Y : b == 'L' ? PAD_L : b == 'R' ? PAD_R : 0;
				left = 7 + (r >> 8) % 50;
				tap = r >> 5 & 1;
			}
			step(tap && i % 10 < 5 ? held & ~(PAD_Y | PAD_A | PAD_X) : held);
			if (every && i % every == every - 1) {
				char name[128];
				snprintf(name, sizeof(name), "%s_%ld", argv[4], i + 1);
				write_png(name);
			}
		}
		core_set_pad(core, 0, 0);
	} else if (!strcmp(cmd, "trial")) {
		if (!second) second = screen2_new(profile, romData, romSize, true);
		screen2_set_back(second, true);
		memset(&trial, 0, sizeof(trial));
		snprintf(trial.name, sizeof(trial.name), "%s", argv[1]);
		trial.maxPics = (int)parse_num(argv[2]);
		trial.was = -1;
		trial.on = true;
		Screen2Counts c;
		screen2_counts(second, &c); /* (from here on) */
	} else if (!strcmp(cmd, "trialend")) {
		Screen2Counts c;
		screen2_counts(second, &c);
		trial.on = false;
		printf("trial %s: %d frames with the HUD, %d with the last one, %d without; back on the game's screen %d times (%d frames)\n",
			trial.name, trial.hud, trial.hudDim, trial.none, c.hudGaps, c.hudGapFrames);
		if (argv[1] && c.hudGaps > parse_num(argv[1])) fail("trialend: the HUD was back on the game's screen more often than", argv[1]);
	} else if (!strcmp(cmd, "peek")) {
		uint32_t a = parse_addr(argv[1]);
		long len = argv[2] ? parse_num(argv[2]) : 1;
		for (long i = 0; i < len; i++) {
			if (i % 16 == 0) printf("%s$%06X:", i ? "\n" : "", a + (uint32_t)i);
			printf(" %02X", core_probe(core, a + (uint32_t)i));
		}
		printf("\n");
	} else if (!strcmp(cmd, "expect")) {
		/* expect ADDR VAL...: consecutive bytes, or the script fails */
		uint32_t a = parse_addr(argv[1]);
		for (int i = 2; i < argc; i++) {
			uint8_t want = (uint8_t)strtoul(argv[i], NULL, 16), got = core_probe(core, a + i - 2);
			if (got != want) {
				char msg[64];
				snprintf(msg, sizeof(msg), "$%06X is %02X, expected %02X", a + i - 2, got, want);
				fail("expect failed", msg);
			}
		}
		printf("expect $%06X ok\n", a);
	} else if (!strcmp(cmd, "poke")) {
		core_poke(core, parse_addr(argv[1]), (uint8_t)parse_num(argv[2]));
	} else if (!strcmp(cmd, "watch")) {
		if (watchCount == MAX_WATCH) fail("too many watches", NULL);
		watches[watchCount].addr = parse_addr(argv[1]);
		watches[watchCount].len = argv[2] ? (int)parse_num(argv[2]) : 1;
		if (watches[watchCount].len > 16) watches[watchCount].len = 16;
		for (int j = 0; j < watches[watchCount].len; j++)
			watches[watchCount].last[j] = core_peek(core, watches[watchCount].addr + j);
		watchCount++;
	} else if (!strcmp(cmd, "unwatch")) {
		watchCount = 0;
	} else if (!strcmp(cmd, "dumpram")) {
		const char* n = argv[1] ? argv[1] : "ram";
		write_file(n, ".wram", core_wram(core), 0x20000);
		write_file(n, ".vram", core_vram(core), 0x10000);
		write_file(n, ".cgram", core_cgram(core), 0x200);
		write_file(n, ".oam", core_oam(core), 544);
		printf("dumpram %s\n", n);
	} else if (!strcmp(cmd, "save") || !strcmp(cmd, "load")) {
		char p[1024];
		path(p, sizeof(p), argv[1] ? argv[1] : "state", ".state");
		if (cmd[0] == 's') {
			size_t n = core_state_size(core);
			uint8_t* st = malloc(n);
			core_save_state(core, st);
			write_file(argv[1] ? argv[1] : "state", ".state", st, n);
			free(st);
		} else {
			size_t n;
			uint8_t* st = read_file(p, &n);
			if (!st || !core_load_state(core, st, n)) fail("can't load state", p);
			free(st);
		}
		if (second) screen2_reset(second); /* as the app does */
	} else if (!strcmp(cmd, "savesram") || !strcmp(cmd, "loadsram")) {
		char p[1024];
		const char* n = argv[1] ? argv[1] : "game";
		path(p, sizeof(p), n, ".srm");
		if (cmd[0] == 's') {
			size_t sz = core_sram(core, NULL);
			uint8_t* d = malloc(sz ? sz : 1);
			core_sram(core, d);
			write_file(n, ".srm", d, sz);
			free(d);
		} else {
			size_t sz;
			uint8_t* d = read_file(p, &sz);
			if (!d || !core_load_sram(core, d, sz)) fail("can't load sram", p);
			free(d);
		}
	} else if (!strcmp(cmd, "sheet")) {
		write_sheet(argv[1] ? argv[1] : "sheet");
	} else if (!strcmp(cmd, "scale")) {
		scale = (int)parse_num(argv[1]);
		if (scale < 1) scale = 1;
	} else if (!strcmp(cmd, "bench")) {
		long n = parse_num(argv[1]);
		double t0 = now_s();
		run(0, n);
		double s = now_s() - t0;
		printf("bench: %ld frames in %.2f s = %.1f fps (%.0f%% of real time)\n", n, s, n / s, n / s / 60.0988 * 100);
	} else if (!strcmp(cmd, "map")) {
		const char* n = argv[1] ? argv[1] : "map";
		if (!profile || !profile->map.enabled) fail("no map for this game", NULL);
		if (!hidden) {
			hidden = core_new();
			core_load_rom(hidden, romData, romSize);
		}
		size_t sz = core_state_size(core);
		uint8_t* st = malloc(sz);
		core_save_state(core, st);
		static MapImage img;
		uint32_t f0 = core_frame_count(hidden);
		double t0 = now_s();
		MapResult r = mapcap_capture(hidden, &profile->map, st, sz, &img);
		double ms = (now_s() - t0) * 1000;
		free(st);
		printf("map: %s, %d frames, %u game frames, %.0f ms\n", mapcap_result_name(r), img.frames,
		       core_frame_count(hidden) - f0, ms);
		static const char* codes[] = { "ok", "not_live", "no_map", "unsettled", "empty", "wrong" };
		if (r == MAPCAP_OK || r == MAPCAP_WRONG) memcpy(lastMap, img.pixels[0], sizeof(lastMap)), haveLastMap = true;
		if (r == MAPCAP_WRONG) {
			for (const MapSpec* m = &profile->map; m; m = m->orElse)
				for (int k = 0; k < SIGNS && m->sign[k].w; k++) printf("sign %d is 0x%08X here\n", k, mapcap_sign(&m->sign[k], lastMap));
			img.frames = 1; /* (to see it) */
		}
		if (argv[2] && strcmp(argv[2], codes[r])) fail("map: expected", argv[2]);
		for (int k = 0; k < img.frames; k++) {
			char full[256], p[1024];
			snprintf(full, sizeof(full), "%s_%d", n, k);
			path(p, sizeof(p), full, ".png");
			uint8_t* rgb = malloc(CORE_W * CORE_H * 3);
			for (int i = 0; i < CORE_W * CORE_H; i++) {
				rgb[i * 3] = img.pixels[k][i] >> 16;
				rgb[i * 3 + 1] = img.pixels[k][i] >> 8;
				rgb[i * 3 + 2] = img.pixels[k][i];
			}
			stbi_write_png(p, CORE_W, CORE_H, 3, rgb, CORE_W * 3);
			free(rgb);
			if (sheetCount < MAX_SHEET) {
				sheetFrames[sheetCount] = malloc(sizeof(img.pixels[k]));
				memcpy(sheetFrames[sheetCount++], img.pixels[k], sizeof(img.pixels[k]));
			}
		}
	} else if (!strcmp(cmd, "sign")) {
		if (!haveLastMap || !argv[4]) fail("sign: after a map, with X Y W H [BRIGHT]", NULL);
		const PictureSign s = { (int)parse_num(argv[1]), (int)parse_num(argv[2]), (int)parse_num(argv[3]), (int)parse_num(argv[4]), argv[5] ? (uint8_t)parse_num(argv[5]) : 150, 0 };
		if (s.x < 0 || s.y < 0 || s.x + s.w > CORE_W || s.y + s.h > CORE_H) fail("sign: outside the picture", NULL);
		printf("sign: { %d, %d, %d, %d, %d, 0x%08X }\n", s.x, s.y, s.w, s.h, s.bright, mapcap_sign(&s, lastMap));
	} else if (!strcmp(cmd, "long")) {
		int n = (int)parse_num(argv[1]);
		if (!second) second = screen2_new(profile, romData, romSize, true);
		screen2_set_back(second, true);
		screen2_log(second, true);
		screen2_set_delay(second, (int)parse_num(argv[2]));
		core_set_pad(core, 0, parse_buttons(argv[3]));
		static int pics;
		for (int i = 0; i < n; i++) {
			Screen2Counts a, b;
			screen2_counts(second, &a);
			screen2_before_frame(second, core);
			core_run_frame(core);
			check_watches();
			screen2_after_frame(second, core);
			log_fade();
			screen2_counts(second, &b);
			if (getenv("LIT")) { /* LIT=x0,x1,y0,y1: lit split pixels there, when they change by a third */
				int x0, x1, y0, y1, n = 0;
				static int last = -1;
				sscanf(getenv("LIT"), "%d,%d,%d,%d", &x0, &x1, &y0, &y1);
				const uint32_t* f = core_split_frame(core);
				for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) n += f[y * CORE_W + x] >> 24 != 0;
				if (abs(n - last) * 3 > last) printf("lit %u: %d, was %d\n", core_frame_count(core), n, last), last = n;
			}
			if ((a.changes != b.changes || a.hudGaps != b.hudGaps || (getenv("CAPS") && a.captures[MAPCAP_OK] != b.captures[MAPCAP_OK])) && pics < 200) {
				char p[1024], full[64];
				snprintf(full, sizeof(full), "chg_%03d_%u", pics++, core_frame_count(core));
				path(p, sizeof(p), full, ".png");
				write_both(p);
				fprintf(stderr, "  game frame %u -> %s\n", core_frame_count(core), full);
			}
		}
		core_set_pad(core, 0, 0);
		core_split_layers(core, 0, 0, 240);
	} else if (!strcmp(cmd, "logo")) {
		int w, h;
		uint8_t* px = profile ? logo_make(romData, romSize, profile, &w, &h, NULL, NULL) : NULL;
		if (!px) fail("no logo", NULL);
		char p[1024];
		snprintf(p, sizeof(p), "%s/%s.png", outdir, argv[1]);
		stbi_write_png(p, w, h, 4, px, w * 4);
		char is[40];
		snprintf(is, sizeof(is), "%dx%d %08X", w, h, rom_crc32(px, (size_t)w * h * 4));
		printf("logo: %s\n", is);
		char want[40];
		snprintf(want, sizeof(want), "%s %s", argv[2] ? argv[2] : "", argv[3] ? argv[3] : "");
		if (argv[2] && strcmp(is, want)) fail("another logo", is);
		free(px);
	} else if (!strcmp(cmd, "counts")) {
		static Screen2Counts was;
		Screen2Counts c;
		if (!second) fail("counts without long", NULL);
		screen2_counts(second, &c);
		int title = c.toTitle - was.toTitle, gaps = c.hudGaps - was.hudGaps;
		printf("counts: %d changes, %d to the title, HUD on the game screen %d times (%d frames); captures", c.changes - was.changes, title, gaps,
		       c.hudGapFrames - was.hudGapFrames);
		for (int i = 0; i < MAPCAP_RESULTS; i++) printf(" %s %d", mapcap_result_name(i), c.captures[i] - was.captures[i]);
		printf("\n");
		was = c;
		if (argv[1] && title > parse_num(argv[1])) fail("back to the title too often", NULL);
		if (argv[1] && argv[2] && gaps > parse_num(argv[2])) fail("HUD on the game screen too often", NULL);
	} else if (!strcmp(cmd, "both")) {
		int n = (int)parse_num(argv[1]);
		const char* want = argv[3];
		bool back = want && !strcmp(want, "back"), noback = want && !strcmp(want, "noback");
		bool full = want && !strcmp(want, "full"), empty = want && !strcmp(want, "empty");
		if (!second) second = screen2_new(profile, romData, romSize, true);
		screen2_set_back(second, true);
		core_set_pad(core, 0, want && !full && !empty && !back && !noback ? parse_buttons(want) : 0);
		for (int i = 0; i < n; i++) {
			screen2_before_frame(second, core);
			core_run_frame(core);
			screen2_after_frame(second, core);
			log_fade();
			/* about the app's pace: the captures run beside it */
			struct timespec t = { 0, 4000000 };
			nanosleep(&t, NULL);
		}
		core_set_pad(core, 0, 0);
		core_split_layers(core, 0, 0, 240);
		char p[1024];
		path(p, sizeof(p), argv[2], ".png");
		write_both(p);
		int caps = 0;
		double avg = 0, max = 0;
		screen2_map_stats(second, &caps, &avg, &max);
		printf("both: second screen %s, %d captures, %.0f ms each\n", screen2_empty(second) ? "empty" : "full", caps, avg);
		if ((full && screen2_empty(second)) || (empty && !screen2_empty(second))) fail("second screen: expected", want);
		if ((back && !screen2_has_back(second)) || (noback && screen2_has_back(second))) fail("second screen: expected", want);
	} else if (!strcmp(cmd, "fades")) {
		const int n = (int)parse_num(argv[1]);
		const uint16_t pad = argv[2] ? parse_buttons(argv[2]) : 0;
		if (!second) second = screen2_new(profile, romData, romSize, true);
		int dark = 0, off = 0, lit = 0, white, black;
		for (int i = 0; i < n && lit < 30; i++) {
			screen2_before_frame(second, core);
			core_set_pad(core, 0, pad);
			core_run_frame(core);
			screen2_after_frame(second, core);
			log_fade();
			screen2_fade(second, &white, &black);
			dark = core_light(core) ? 0 : dark + 1;
			if (dark > 9) { /* (a short gap isn't followed, and the way there is a step a frame) */
				++off;
				if (black < 250) fail("fades: the second screen is lit while the game is", "black");
			}
			lit = off && core_light(core) == 15 && !black ? lit + 1 : 0;
			struct timespec t = { 0, 4000000 };
			nanosleep(&t, NULL);
		}
		core_set_pad(core, 0, 0);
		if (!off) fail("fades: the game didn't fade in", argv[1]);
		if (lit < 30) fail("fades: the second screen stayed dark for", argv[1]);
		printf("fades: %d frames of black\n", off);
	} else if (!strcmp(cmd, "audio")) {
		/* N frames of sound into OUTDIR/NAME.wav (48 kHz stereo), and per
		 * frame its loudest sample and how much it jumps between samples
		 * (noise jumps a lot) */
		long n = parse_num(argv[1]);
		char p[1024];
		path(p, sizeof(p), argv[2] ? argv[2] : "audio", ".wav");
		FILE* f = fopen(p, "wb");
		if (!f) fail("can't write", p);
		uint32_t bytes = (uint32_t)(n * 800 * 4);
		uint8_t hdr[44] = "RIFF____WAVEfmt \x10\0\0\0\x01\0\x02\0\x80\xbb\0\0\0\xee\x02\0\x04\0\x10\0data____";
		uint32_t riff = bytes + 36;
		memcpy(hdr + 4, &riff, 4);
		memcpy(hdr + 40, &bytes, 4);
		fwrite(hdr, 1, 44, f);
		int16_t s[800 * 2];
		for (long i = 0; i < n; i++) {
			step(0);
			core_audio(core, s, 800);
			/* what the CPU tells the sound CPU, when it changes */
			static uint8_t lastIn[4] = { 0xAA, 0xAA, 0xAA, 0xAA };
			uint8_t in[4], out[4];
			core_apu_ports(core, in, out);
			if (memcmp(in, lastIn, 4))
				printf("frame %u: ports to apu %02X %02X %02X %02X, from apu %02X %02X %02X %02X\n", core_frame_count(core),
				       in[0], in[1], in[2], in[3], out[0], out[1], out[2], out[3]);
			memcpy(lastIn, in, 4);
			fwrite(s, sizeof(s), 1, f);
			int peak = 0;
			long jump = 0;
			for (int k = 0; k < 800 * 2; k++) {
				if (abs(s[k]) > peak) peak = abs(s[k]);
				if (k >= 2) jump += abs(s[k] - s[k - 2]);
			}
			if (peak) printf("audio frame %u: peak %d, jump %ld\n", core_frame_count(core), peak, jump / 1600);
			/* the DSP's echo and voice setup when a sound starts or every 30
			 * frames while there is one */
			static bool was;
			if (peak && (!was || i % 30 == 0)) {
				const uint8_t* d = core_dsp(core);
				printf("  dsp: MVOL %d/%d EVOL %d/%d EFB %d ESA $%02X00 EDL %d FLG $%02X KON-ish ENDX $%02X NON $%02X EON $%02X\n",
				       (int8_t)d[0x0c], (int8_t)d[0x1c], (int8_t)d[0x2c], (int8_t)d[0x3c], (int8_t)d[0x0d], d[0x6d],
				       d[0x7d] & 15, d[0x6c], d[0x7c], d[0x3d], d[0x4d]);
				for (int v = 0; v < 8; v++) {
					const uint8_t* r = d + v * 16;
					if (!(r[8] || r[9])) continue;
					printf("  voice %d: vol %d/%d srcn %d envx %d outx %d pitch $%04X adsr $%02X%02X\n", v, (int8_t)r[0],
					       (int8_t)r[1], r[4], r[8], (int8_t)r[9], r[2] | r[3] << 8, r[5], r[6]);
					/* where its sample is, and how it starts */
					const uint8_t* aram = core_aram(core);
					int dir = d[0x5d] << 8, e = (dir + r[4] * 4) & 0xffff;
					int start = aram[e] | aram[(e + 1) & 0xffff] << 8, loop = aram[(e + 2) & 0xffff] | aram[(e + 3) & 0xffff] << 8;
					printf("    DIR $%04X: sample $%04X loop $%04X:", dir, start, loop);
					for (int k = 0; k < 18; k++) printf(" %02X", aram[(start + k) & 0xffff]);
					printf("\n");
				}
			}
			was = peak != 0;
		}
		fclose(f);
		core_set_pad(core, 0, 0);
	} else if (!strcmp(cmd, "threads")) {
		core_set_threaded(core, argv[1] && !strcmp(argv[1], "on"));
	} else if (!strcmp(cmd, "hash")) {
		/* CRC32s of the picture, the split picture and WRAM: to check that a
		 * change to the core gives the very same results */
		printf("hash frame %u: picture %08X split %08X wram %08X\n", core_frame_count(core),
		       rom_crc32((const uint8_t*)core_frame(core), CORE_W * CORE_H * 4),
		       rom_crc32((const uint8_t*)core_split_frame(core), CORE_W * CORE_H * 4),
		       rom_crc32(core_wram(core), 0x20000));
	} else if (!strcmp(cmd, "echo")) {
		for (int i = 1; i < argc; i++) printf("%s%s", argv[i], i + 1 < argc ? " " : "\n");
	} else if (!strcmp(cmd, "frame")) {
		printf("frame %u\n", core_frame_count(core));
	} else if (!strcmp(cmd, "quit")) {
		exit(0);
	} else {
		fail("unknown command", cmd);
	}
	fflush(stdout);
}

static void say_profile(const char* id, const char* what) { printf("%s: %s\n", id, what); }

int replay_main(int argc, char** argv); /* replay.c */

int main(int argc, char** argv) {
	if (argc > 1 && !strcmp(argv[1], "--profiles")) {
		const int bad = profiles_check(say_profile);
		printf("profiles: %d wrong\n", bad);
		return bad > 0;
	}
	if (argc > 1 && !strcmp(argv[1], "--replay")) return replay_main(argc - 1, argv + 1);
	if (argc < 4) {
		fprintf(stderr, "usage: harness ROM OUTDIR SCRIPT\n");
		return 2;
	}
	outdir = argv[2];
	size_t size;
	uint8_t* rom = romfile_read(argv[1], &size);
	if (!rom) {
		fprintf(stderr, "can't read %s\n", argv[1]);
		return 1;
	}
	core = core_new();
	if (!core || !core_load_rom(core, rom, size)) {
		fprintf(stderr, "can't load %s\n", argv[1]);
		return 1;
	}
	romData = rom;
	romSize = size;
	profile = profile_find(rom, size);
	printf("rom: \"%s\", crc32 %08X, profile: %s\n", core_title(core), rom_crc32(rom, size),
	       profile ? profile->title : "none");
	FILE* script = strcmp(argv[3], "-") ? fopen(argv[3], "r") : stdin;
	if (!script) {
		fprintf(stderr, "can't read %s\n", argv[3]);
		return 1;
	}
	char line[512];
	while (fgets(line, sizeof(line), script)) {
		lineNo++;
		command(line);
	}
	core_free(core);
	return 0;
}

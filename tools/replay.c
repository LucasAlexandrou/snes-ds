/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. After GBA DS 2.0's tools/replay.c (github.com/kyannon/gba-ds). */
/* Plays a session recorded by a test build (src/record.h, recordings/*.snrec) again: the same game, the same second
 * screen, on this computer. Part of the harness:
 *
 *   harness --replay info FILE             what's in it
 *   harness --replay check ROM FILE        play it, held against its checksums and what its second screen did; what
 *                                          the second screen did is listed. Fails if the game went another way.
 *   harness --replay state ROM FILE FRAME OUT[.state]   the game before that frame, for the harness's `load`
 *                                          (with --app: a save state for SNES DS itself)
 * check's options:
 *   --from F --to F      only these frames (from the last state before them)
 *   --out DIR            where pictures go
 *   --shots N            both screens every N frames
 *   --changes            and whenever the second screen changes to something else or something looks wrong
 *   --watch FILE A,B..   what each frame ran with, a line each, into FILE: its number, if a HUD rule held (1) or held
 *                        on (2), the lit pixels the split picture has, and of them those as bright as hudBright, if
 *                        the second screen has a HUD, how often its picture was made so far, then the bytes at these addresses (hex; core.h's AT_* too)
 *   --delay N            captures as the profile now asks for them, N frames each, not when the recording had them
 *                        (after a change to a profile: what would the player have seen?)
 *   --not-worse          fail if it went back to the title, or the HUD to the game's screen, more often than then, or
 *                        flickered (changed and back within half a second) more often
 *   --max-title N --max-gaps N   fail if it went back to the title, or the HUD to the game's screen, more often */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core.h"
#include "mapcap.h"
#include "profiles.h"
#include "record.h"
#include "romfile.h"
#include "screen2.h"
#include "stb_image_write.h"

#define MINIZ_HEADER_FILE_ONLY
#include "miniz.h"

typedef struct {
	RecState h;
	const uint8_t* z;
	size_t zn;
} State;
typedef struct {
	uint64_t frame;
	char* s;
} Text;

static char* info;
static uint16_t (*pads)[2];
static uint64_t frames, padCap;
static RecEvent* events;
static State* states;
static Text* texts;
static int nEvents, nStates, nTexts;
static bool ended;

static void die(const char* what, const char* arg) {
	fprintf(stderr, "replay: %s%s%s\n", what, arg ? ": " : "", arg ? arg : "");
	exit(2);
}
static void* grow(void* p, size_t n) {
	p = realloc(p, n);
	if (!p) die("no memory", NULL);
	return p;
}
static char* text_of(const uint8_t* p, size_t n) {
	char* s = grow(NULL, n + 1);
	memcpy(s, p, n);
	s[n] = 0;
	return s;
}

static void read_recording(const char* path) {
	FILE* f = fopen(path, "rb");
	if (!f) die("can't read", path);
	fseek(f, 0, SEEK_END);
	size_t n = (size_t) ftell(f), at = REC_MAGIC_N;
	rewind(f);
	uint8_t* d = grow(NULL, n + 1);
	if (fread(d, 1, n, f) != n || n < REC_MAGIC_N || memcmp(d, REC_MAGIC, REC_MAGIC_N)) die("not a recording of this kind", path);
	fclose(f);
	while (n - at >= 12 && !ended) {
		const uint8_t* tag = d + at;
		uint32_t h[2];
		memcpy(h, d + at + 4, 8);
		const uint8_t* p = d + at + 12;
		if (h[0] > n - at - 12 || rom_crc32(p, h[0]) != h[1]) break; /* (cut short there) */
		const uint32_t size = h[0];
		at += 12 + (size_t) size;
		if (!memcmp(tag, "INFO", 4)) {
			info = text_of(p, size);
		} else if (!memcmp(tag, "STAT", 4) && size > sizeof(RecState)) {
			states = grow(states, sizeof(State) * (size_t) (nStates + 1));
			memcpy(&states[nStates].h, p, sizeof(RecState));
			states[nStates].z = p + sizeof(RecState);
			states[nStates++].zn = size - sizeof(RecState);
		} else if (!memcmp(tag, "KEYS", 4) && size >= 8) {
			uint64_t from;
			memcpy(&from, p, 8);
			if (from != frames) die("its buttons have a gap", path);
			for (uint32_t i = 8; i + 6 <= size; i += 6) {
				uint16_t r[3];
				memcpy(r, p + i, 6);
				if (frames + r[2] > padCap) pads = grow(pads, sizeof(*pads) * (padCap = (frames + r[2]) * 2));
				for (int k = 0; k < r[2]; ++k) pads[frames][0] = r[0], pads[frames++][1] = r[1];
			}
		} else if (!memcmp(tag, "EVNT", 4)) {
			const int k = (int) (size / sizeof(RecEvent));
			events = grow(events, sizeof(RecEvent) * (size_t) (nEvents + k + 1));
			memcpy(events + nEvents, p, sizeof(RecEvent) * (size_t) k);
			nEvents += k;
		} else if (!memcmp(tag, "TEXT", 4) && size >= 8) {
			texts = grow(texts, sizeof(Text) * (size_t) (nTexts + 1));
			memcpy(&texts[nTexts].frame, p, 8);
			texts[nTexts++].s = text_of(p + 8, size - 8);
		} else if (!memcmp(tag, "ENDS", 4)) {
			ended = true;
		}
	}
	if (!info || !nStates || states[0].h.frame != 0) die("nothing playable in it", path);
}

static const char* const showing[] = { "the title", "the map", "the map, dimmed", "the menu" };
static const char* shown_name(uint32_t k) { return k < 4 ? showing[k] : "?"; }

/* "1:02:03.45 (frame 223407)": the game's own time */
static const char* when(uint64_t f) {
	static char b[4][60];
	static int k;
	k = (k + 1) & 3;
	const double s = (double) f / (strstr(info, "hz: 50") ? 50 : 60);
	snprintf(b[k], sizeof(b[0]), "%d:%02d:%05.2f (frame %llu)", (int) (s / 3600), (int) (s / 60) % 60, s - 60 * (int) (s / 60), (unsigned long long) f);
	return b[k];
}
static const char* why_name(uint32_t w) {
	return w & REC_START ? "start" : w & REC_RESTARTED ? "restarted" : w & REC_LOADED ? "state loaded" : w & REC_REWOUND ? "rewound" : "timed";
}

static int cmd_info(void) {
	printf("%slength: %s%s\n", info, when(frames), ended ? "" : ", cut short");
	size_t z = 0;
	int counts[16] = { 0 }, si = 0, ti = 0;
	for (int i = 0; i < nStates; ++i) z += states[i].zn;
	for (int i = 0; i < nEvents; ++i) ++counts[events[i].what & 15];
	printf("states: %d, %zu KB; checksums: %d; battery saves: %d; map captures: %d; HUD gaps: %d\n", nStates, z >> 10, counts[REC_CHECK], counts[REC_SAVED], counts[REC_HANDED], counts[REC_HUD_GAP]);
	for (int ei = 0;;) {
		while (ei < nEvents && events[ei].what != REC_SHOWING && events[ei].what != REC_SAVED) ++ei;
		const uint64_t e = ei < nEvents ? events[ei].frame : UINT64_MAX, s = si < nStates ? states[si].h.frame : UINT64_MAX, t = ti < nTexts ? texts[ti].frame : UINT64_MAX;
		if (e == UINT64_MAX && s == UINT64_MAX && t == UINT64_MAX) break;
		if (t <= s && t <= e) {
			printf("  %s: %s\n", when(t), texts[ti++].s);
		} else if (s <= e) {
			if (states[si].h.why != REC_TIMED) printf("  %s: %s\n", when(s), why_name(states[si].h.why));
			++si;
		} else {
			if (events[ei].what == REC_SAVED) printf("  %s: battery save written\n", when(e));
			else printf("  %s: second screen: %s\n", when(e), shown_name(events[ei].a));
			++ei;
		}
	}
	return 0;
}

/* ------------------------------------------------------------ playing it */

static Core* core;
static Screen2* s2;
static const char* outDir;
static uint8_t *stateBuf, *nowBuf;
static size_t stateSize;

static bool state_unpack(const State* s) {
	mz_ulong n = (mz_ulong) stateSize;
	return s->h.size == stateSize && mz_uncompress(stateBuf, &n, s->z, (mz_ulong) s->zn) == MZ_OK && n == stateSize;
}
static void state_use(const State* s) {
	if (!state_unpack(s) || !core_load_state(core, stateBuf, stateSize)) die("a state in it can't be used (another version's?)", NULL);
}

static void picture(uint64_t f, const char* what) {
	static uint8_t rgb[CORE_W * CORE_H * 2 * 3];
	const uint32_t* pics[2] = { core_frame(core), screen2_picture(s2) };
	for (int i = 0; i < CORE_W * CORE_H * 2; i++) {
		const uint32_t v = pics[i / (CORE_W * CORE_H)][i % (CORE_W * CORE_H)];
		rgb[i * 3] = (uint8_t) (v >> 16), rgb[i * 3 + 1] = (uint8_t) (v >> 8), rgb[i * 3 + 2] = (uint8_t) v;
	}
	char p[1200];
	snprintf(p, sizeof(p), "%s/%07llu%s%s.png", outDir, (unsigned long long) f, what[0] ? "_" : "", what);
	if (!stbi_write_png(p, CORE_W, CORE_H * 2, 3, rgb, CORE_W * 3)) die("can't write", p);
}
static bool one_colour(const uint32_t* p) {
	for (int i = 1; i < CORE_W * CORE_H; ++i)
		if ((p[i] ^ p[0]) & 0xFFFFFF) return false;
	return true;
}

/* a setting of the recording's that changes the second screen's picture */
static void setting(const char* s, const uint8_t* rom, size_t size) {
	int v;
	if (sscanf(s, "map = %d", &v) == 1) screen2_set_map(s2, v != 0, rom, size);
	else if (sscanf(s, "map_interval = %d", &v) == 1) screen2_set_refresh(s2, v);
	else if (sscanf(s, "backdrop = %d", &v) == 1) screen2_set_back(s2, v != 0);
	else if (!strncmp(s, "logo_background = ", 18)) screen2_set_backdrop(s2, !strcmp(s + 18, "black") ? 0 : 0x101418);
}

static void rom_open(const char* path, uint8_t** rom, size_t* size) {
	*rom = romfile_read(path, size);
	core = core_new();
	if (!*rom || !core || !core_load_rom(core, *rom, *size)) die("can't load", path);
	const char* crc = strstr(info, "rom crc32: ");
	if (!crc || strtoul(crc + 11, NULL, 16) != rom_crc32(*rom, *size)) die("it's a recording of another ROM", path);
	stateSize = core_state_size(core);
	stateBuf = grow(NULL, stateSize);
	nowBuf = grow(NULL, stateSize);
}
static int state_before(uint64_t f) {
	int i = 0;
	while (i + 1 < nStates && states[i + 1].h.frame <= f) ++i;
	return i;
}

static int cmd_state(const char* romPath, uint64_t frame, const char* out, bool app) {
	uint8_t* rom;
	size_t size;
	rom_open(romPath, &rom, &size);
	if (frame > frames) die("it ends before that frame", NULL);
	const int i = state_before(frame);
	state_use(&states[i]);
	for (uint64_t f = states[i].h.frame; f < frame; ++f) {
		core_set_pad(core, 0, pads[f][0]), core_set_pad(core, 1, pads[f][1]);
		core_run_frame(core);
	}
	core_save_state(core, nowBuf);
	FILE* o = fopen(out, "wb");
	const uint32_t head[3] = { 1, rom_crc32(rom, size), (uint32_t) stateSize }; /* (as emu.c's) */
	if (!o || (app && (fwrite("SNESDUAL", 1, 8, o) != 8 || fwrite(head, 4, 3, o) != 3)) || fwrite(nowBuf, 1, stateSize, o) != stateSize || fclose(o)) die("can't write", out);
	printf("%s: the game before %s\n", out, when(frame));
	return 0;
}

static int checks, wrong;
static void check_memory(const RecEvent* e, uint64_t f) {
	const uint64_t h = core_memory_hash(core);
	++checks;
	if (e->a == (uint32_t) h && e->b == (uint32_t) (h >> 32)) return;
	if (!wrong++) printf("  %s: the game isn't what it was then (it went another way since the check before this)\n", when(f));
}

/* changed to something else and back within half a second */
typedef struct {
	uint64_t at;
	uint32_t from;
	int n;
} Flicker;
static bool flicker(Flicker* k, uint32_t was, uint32_t now, uint64_t f) {
	const bool yes = k->at != UINT64_MAX && f - k->at < 30 && now == k->from;
	k->n += yes, k->at = f, k->from = was;
	return yes;
}

static int cmd_check(const char* romPath, int argc, char** argv) {
	uint64_t from = 0, to = frames;
	long shots = 0, delay = 0, maxTitle = -1, maxGaps = -1;
	bool changes = false, notWorse = false;
	FILE* watch = NULL;
	uint32_t at[40];
	int nAt = 0;
	for (int i = 0; i < argc; ++i) {
		const char* v = i + 1 < argc ? argv[i + 1] : NULL;
		if (!strcmp(argv[i], "--changes")) { changes = true; continue; }
		if (!strcmp(argv[i], "--not-worse")) { notWorse = true; continue; }
		if (!strcmp(argv[i], "--watch") && i + 2 < argc) {
			if (!(watch = fopen(argv[i + 1], "w"))) die("can't write", argv[i + 1]);
			for (const char* a = argv[i + 2]; a && nAt < 40; a = strchr(a, ','), a = a ? a + 1 : a) at[nAt++] = (uint32_t) strtoul(a, NULL, 16);
			i += 2;
			continue;
		}
		if (!v) die("an option without its value", argv[i]);
		if (!strcmp(argv[i], "--from")) from = strtoull(v, NULL, 10);
		else if (!strcmp(argv[i], "--to")) to = strtoull(v, NULL, 10);
		else if (!strcmp(argv[i], "--out")) outDir = v;
		else if (!strcmp(argv[i], "--shots")) shots = atol(v);
		else if (!strcmp(argv[i], "--delay")) delay = atol(v);
		else if (!strcmp(argv[i], "--max-title")) maxTitle = atol(v);
		else if (!strcmp(argv[i], "--max-gaps")) maxGaps = atol(v);
		else die("unknown option", argv[i]);
		++i;
	}
	if ((shots || changes) && !outDir) die("pictures need --out DIR", NULL);
	if (to > frames) to = frames;
	if (from > to) die("it ends before that frame", NULL);
	uint8_t* rom;
	size_t size;
	rom_open(romPath, &rom, &size);
	const Profile* prof = profile_find(rom, size);
	s2 = screen2_new(prof, rom, size, true);
	screen2_set_back(s2, true);
	if (delay) screen2_set_delay(s2, (int) delay);

	int si = state_before(from), ei = 0, ti = 0;
	uint64_t f = states[si].h.frame;
	while (ei < nEvents && events[ei].frame < f) ++ei;
	state_use(&states[si]);
	printf("%s: %s, %s to %s%s\n", core_title(core), prof ? prof->title : "no profile", when(f), when(to), ended ? "" : " (cut short there)");

	int gaps = 0, gapsWere = 0, other = 0, captureOther = 0, results[MAPCAP_RESULTS] = { 0 }, blank = 0, pics = 0, saves = 0, savesWrong = 0;
	uint32_t was = 0, wasThen = 0;
	int titles = 0, titlesThen = 0;
	Flicker fl = { .at = UINT64_MAX }, flThen = { .at = UINT64_MAX };
	bool afterRewind = false;
	uint64_t otherFrom = 0;
	for (; f < to; ++f) {
		for (; ti < nTexts && texts[ti].frame <= f; ++ti) setting(texts[ti].s, rom, size);
		for (int k = ei; k < nEvents && events[k].frame <= f; ++k)
			if (events[k].what == REC_LAST) check_memory(&events[k], f); /* (before the jump, if there's one) */
		for (; si < nStates && states[si].h.frame <= f; ++si) {
			const State* s = &states[si];
			if (s->h.why & ~REC_TIMED) {
				state_use(s);
				if (f && !(s->h.why & REC_START)) {
					screen2_reset(s2);
					if (s->h.why & REC_RESTARTED) screen2_forget_map(s2);
					printf("  %s: %s\n", when(f), why_name(s->h.why));
				}
				afterRewind = (s->h.why & REC_REWOUND) != 0;
			} else if (f != states[0].h.frame && state_unpack(s)) {
				/* the whole state, every five minutes: the same? */
				core_save_state(core, nowBuf);
				++checks;
				if (memcmp(nowBuf, stateBuf, stateSize)) {
					++wrong;
					printf("  %s: the game isn't where it was then; on from the recording's state\n", when(f));
					state_use(s);
				}
			}
		}
		bool ask = false;
		int handed = -1;
		for (; ei < nEvents && events[ei].frame <= f; ++ei) {
			const RecEvent* e = &events[ei];
			if (e->what == REC_CHECK) {
				check_memory(e, f);
			} else if (e->what == REC_SAVED) {
				const size_t n = core_sram(core, NULL);
				uint8_t* sram = grow(NULL, n + 1);
				core_sram(core, sram);
				++saves;
				if (rom_crc32(sram, n) != e->a) ++savesWrong;
				free(sram);
			} else if (e->what == REC_ASKED) {
				ask = true;
			} else if (e->what == REC_HANDED) {
				handed = (int) e->a;
			} else if (e->what == REC_HUD_GAP) {
				++gapsWere;
			} else if (e->what == REC_SHOWING) {
				if (e->a != wasThen && e->frame >= from) titlesThen += !e->a, flicker(&flThen, wasThen, e->a, f);
				wasThen = e->a;
			}
		}
		if (!delay) screen2_follow(s2, ask, handed);
		core_set_pad(core, 0, pads[f][0]), core_set_pad(core, 1, pads[f][1]);
		uint8_t byte[40];
		for (int i = 0; i < nAt; ++i) byte[i] = core_probe(core, at[i]);
		screen2_before_frame(s2, core);
		core_run_frame(core);
		screen2_after_frame(s2, core);
		if (watch && f >= from) {
			int lit = 0, bright = 0;
			const uint32_t* p = core_split_frame(core);
			for (int i = 0; i < CORE_W * CORE_H; ++i) {
				const int b = prof ? prof->hudBright : 0;
				if (p[i] >> 24) ++lit, bright += (int) (p[i] >> 16 & 255) >= b || (int) (p[i] >> 8 & 255) >= b || (int) (p[i] & 255) >= b;
			}
			fprintf(watch, "%llu %d %d %d %d %u", (unsigned long long) f, screen2_hud_rule(s2), lit, bright, screen2_has_hud(s2), screen2_pictures(s2));
			for (int i = 0; i < nAt; ++i) fprintf(watch, " %02X", byte[i]);
			fputc('\n', watch);
		}
		if (f < from) { Screen2Frame x; screen2_last_frame(s2, &x); was = (uint32_t) x.showing; continue; }

		Screen2Frame now;
		screen2_last_frame(s2, &now);
		bool picked = false;
		if (now.handed >= 0) {
			++results[now.handed];
			if (!delay && now.handed != handed && !afterRewind) {
				if (captureOther++ < 20) printf("  %s: a map capture was \"%s\" then, \"%s\" now\n", when(f), mapcap_result_name(handed), mapcap_result_name(now.handed));
				picked = true;
			}
			afterRewind = false;
		}
		if (now.hudGap) {
			++gaps, picked = true;
			printf("  %s: the HUD was on the game's screen for %d frames\n", when(f), now.hudGap);
		}
		if ((uint32_t) now.showing != was) {
			titles += !now.showing;
			if (flicker(&fl, was, (uint32_t) now.showing, f)) printf("  %s: it flickered\n", when(f));
			was = (uint32_t) now.showing, picked = true;
			printf("  %s: second screen: %s\n", when(f), shown_name(was));
		}
		if (!delay && was != wasThen) {
			if (!otherFrom && other++ < 20) printf("  %s: the second screen showed %s then, %s now\n", when(f), shown_name(wasThen), shown_name(was)), picked = true;
			otherFrom = f + 1;
		} else {
			otherFrom = 0;
		}
		/* one flat colour where there should be a picture, for a second */
		static int flat;
		if (now.showing && !one_colour(core_frame(core)) && one_colour(screen2_picture(s2))) {
			if (++flat == 60) {
				++blank, picked = true;
				printf("  %s: the second screen is blank while it should show %s\n", when(f), shown_name(was));
			}
		} else {
			flat = 0;
		}
		if (picked && changes && pics < 500) picture(f, "change"), ++pics;
		if (shots && (f - from) % (uint64_t) shots == 0) picture(f, ""), ++pics;
	}
	for (; ei < nEvents && events[ei].frame == f; ++ei)
		if (events[ei].what == REC_LAST) check_memory(&events[ei], f); /* (the last frame's) */
	Screen2Counts c;
	screen2_counts(s2, &c);
	printf("the game: %d checks, %d wrong; battery saves: %d, %d not the same\n", checks, wrong, saves, savesWrong);
	printf("second screen: %d changes, %d to the title; the HUD back on the game's screen %d times (then: %d); blank %d times, flickered %d (then: %d); captures:", c.changes, c.toTitle, gaps, gapsWere, blank, fl.n, flThen.n);
	for (int i = 0; i < MAPCAP_RESULTS; ++i)
		if (results[i]) printf(" %d %s", results[i], mapcap_result_name(i));
	printf("%s", delay ? "\n" : "; ");
	if (!delay) printf("not as then: %d\n", other + captureOther);
	if (pics) printf("%d pictures in %s\n", pics, outDir);
	if (watch) fclose(watch);
	screen2_free(s2);
	const bool worse = notWorse && (titles > titlesThen || gaps > gapsWere || fl.n > flThen.n);
	const bool bad = worse || wrong || savesWrong || blank || other || captureOther || (maxTitle >= 0 && c.toTitle > maxTitle) || (maxGaps >= 0 && gaps > maxGaps);
	puts(bad ? "replay: NOT ok" : "replay: ok");
	return bad;
}

int replay_main(int argc, char** argv) {
	setvbuf(stdout, NULL, _IOLBF, 1 << 12);
	if (argc == 3 && !strcmp(argv[1], "info")) return read_recording(argv[2]), cmd_info();
	if (argc >= 4 && !strcmp(argv[1], "check")) return read_recording(argv[3]), cmd_check(argv[2], argc - 4, argv + 4);
	if (argc >= 6 && !strcmp(argv[1], "state")) return read_recording(argv[3]), cmd_state(argv[2], strtoull(argv[4], NULL, 10), argv[5], argc > 6 && !strcmp(argv[6], "--app"));
	fputs("usage: harness --replay info FILE | check ROM FILE [options] | state ROM FILE FRAME OUT [--app]\n", stderr);
	return 2;
}

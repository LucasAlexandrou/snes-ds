/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from SNES-DS (github.com/lunasvalle02-design/SNES-DS). */
#include "screen2.h"

#include "fade.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define BACKDROP 0x101418
#define OPAQUE 0xFF000000u
/* see-through: the HUD's lines, over the background, so it reads */
#define HUD_SHADE 0xC0101418u

/* on the game's title, the last HUD goes this soon, however long idleAfter is */
#define HOME_IDLE 300

static void compose(Screen2* s);

enum { SHOW_TITLE, SHOW_MAP, SHOW_DIM, SHOW_MENU };

struct Screen2 {
	const Profile* p;
	bool splitOn;
	bool seeThrough;
	uint32_t backdrop;
	MapWorker* worker;
	/* the backdrop (BackdropSpec) */
	bool backOn;
	MapSpec backSpec;
	MapWorker* backWorker;
	MapImage* backImg;
	uint32_t* back; /* as it's shown... */
	uint32_t* backPlain; /* ...and before it's darker behind the HUD */
	bool haveBack, backDue, backShade;
	int backLit, backDark; /* frames in play; with the screen black */
	uint16_t backRoom[4];
	int backWait;
	/* the map: the last good capture, dimmed when the game has none here */
	MapImage* map;
	bool haveMap, mapDim;
	int noMaps; /* captures in a row that found none */
	bool mapLate; /* the map being taken is of before a restart */
	/* what the game screen gave up this frame */
	const SplitRule* rule; /* in force for the frame that just ran */
	const SplitRule* held; /* the last SPLIT_HUD, for hudHold more frames */
	int holdLeft;
	bool holding;          /* this frame ran with `held` */
	uint32_t hud[CORE_W * CORE_H];
	bool haveHud;
	int hudY0, hudY1;
	bool hudLine[CORE_H]; /* it has had something on this line since it came up */
	int noHud;    /* frames without the HUD */
	int cropHold; /* frames the game screen keeps gameShowY0/Y1 */
	uint32_t menu[CORE_W * CORE_H];
	bool menuUp;
	/* capture scheduling */
	uint32_t sinceCapture;
	uint16_t room[4];
	bool roomChanged;
	uint32_t ticks;
	int interval; /* the player's Map refresh, in 60ths of the profile's */
	uint32_t picture[CORE_W * CORE_H];
	/* what it was made of: it's made again only when this changes */
	struct Made {
		unsigned map, back, hud, menu; /* each grows with a change of its own picture */
		int frame, y0, y1;             /* of the map's pictures; the HUD's lines */
		bool menuUp, over, haveMap, dim, haveHud, see;
		uint32_t backdrop;
	} now, made;
	unsigned pictures;
	/* the game's fades */
	Fade fade;
	float fadeWhite, fadeBlack; /* over the second screen */
	int darkFor; /* frames */
	/* the log */
	Screen2Counts n;
	int showing;      /* SHOW_* */
	const char* why;  /* the last reason for a change */
	int noRuleLit;    /* of them, those with a picture where the HUD was */
	int noRule;       /* frames without a HUD rule, after one (-1: none yet) */
	bool logOn, logAll;
	int logRoom, logSkipped; /* lines that may still be written, those that weren't */
	int delay;
	Screen2Frame last;
	bool follow, mayAsk;
	int mayHand;  /* the MapResult to hand over, or -1 */
	double began; /* before this frame */
	Screen2Cost cost;
};

static double ms_now(void) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

Screen2* screen2_new(const Profile* p, const uint8_t* rom, size_t romSize, bool mapCapture) {
	Screen2* s = calloc(1, sizeof(Screen2));
	if (!s) return NULL;
	s->p = p;
	s->splitOn = true;
	s->backdrop = BACKDROP;
	s->interval = 60;
	fade_start(&s->fade);
	s->map = calloc(1, sizeof(MapImage));
	if (p && p->map.enabled && mapCapture) s->worker = mapworker_new(rom, romSize, &p->map);
	if (p && p->back.layers && mapCapture) {
		MapSpec* m = &s->backSpec;
		memcpy(m->live, p->back.take, sizeof(m->live));
		m->hideLayers = ~p->back.layers & 31, m->hideY1 = CORE_H;
		m->settleMax = 8, m->stableFrames = 1, m->maxDiff = CORE_W * CORE_H, m->minForeground = 4000;
		s->backImg = calloc(1, sizeof(MapImage));
		s->back = malloc(sizeof(s->picture));
		s->backPlain = malloc(sizeof(s->picture));
		s->backDue = true;
		if (s->backImg && s->back && s->backPlain) s->backWorker = mapworker_new(rom, romSize, m);
	}
	s->sinceCapture = 1000000;
	s->noRule = -1;
	s->logRoom = 12;
	s->why = "start";
	return s;
}

void screen2_free(Screen2* s) {
	if (!s) return;
	mapworker_free(s->worker);
	mapworker_free(s->backWorker);
	free(s->backImg);
	free(s->back);
	free(s->backPlain);
	free(s->map);
	free(s);
}

void screen2_reset(Screen2* s) {
	s->noRule = -1;
	s->held = NULL;
	fade_start(&s->fade);
	s->haveHud = false;
	s->cropHold = 0;
	s->menuUp = false;
	s->backDue = true;
	s->roomChanged = true;
	s->sinceCapture = 1000000;
}

/* The game starts over: the map it had is not its map any more, nor is one
 * still being taken. */
void screen2_forget_map(Screen2* s) {
	s->haveMap = s->mapDim = false;
	s->why = "the game starts over";
	MapResult r;
	if (s->follow && s->worker) mapworker_wait(s->worker); /* (one that was late then is, by what was handed over) */
	s->mapLate = s->worker && mapworker_busy(s->worker);
	if (s->worker && mapworker_poll(s->worker, &r, NULL)) s->mapLate = false;
}

void screen2_set_split(Screen2* s, bool on) { s->splitOn = on; }

void screen2_set_refresh(Screen2* s, int interval) { s->interval = interval < 1 ? 60 : interval; }

void screen2_set_map(Screen2* s, bool on, const uint8_t* rom, size_t romSize) {
	if (on == (s->worker != NULL)) return;
	if (on) {
		if (s->p && s->p->map.enabled) s->worker = mapworker_new(rom, romSize, &s->p->map);
		s->roomChanged = true;
		s->sinceCapture = 1000000;
	} else {
		mapworker_free(s->worker);
		s->worker = NULL;
		s->haveMap = false;
		compose(s);
	}
}

void screen2_before_frame(Screen2* s, Core* game) {
	const double t0 = ms_now();
	s->rule = s->splitOn ? profile_split(s->p, game) : NULL;
	s->holding = false;
	if (s->rule) {
		s->held = s->rule->kind == SPLIT_HUD ? s->rule : NULL;
		s->holdLeft = s->p->hudHold;
	} else if (s->splitOn && s->held && s->holdLeft > 0) {
		s->holdLeft--;
		s->rule = s->held;
		s->holding = true;
	}
	core_split_layers(game, 0, 0, 240);
	core_split_sprites(game, 0, 0, 0);
	core_split_map(game, 0, 0);
	core_split_lit(game, true); /* (the second screen fades as a whole: screen2_fade) */
	if (s->rule) {
		core_split_layers(game, s->rule->layers, s->rule->y0, s->rule->y1);
		core_split_sprites(game, s->rule->sprites, s->rule->spriteMask, s->rule->spriteAttr);
		if (s->rule->mapOf) core_split_map(game, s->rule->mapOf, s->rule->map);
	}
	s->began = ms_now() - t0;
}

static void schedule_capture(Screen2* s, Core* game) {
	const MapSpec* m = &s->p->map;
	for (int i = 0; i < 4 && m->room[i]; i++) {
		uint16_t v = core_peek(game, m->room[i]) | core_peek(game, m->room[i] + 1) << 8;
		if (v != s->room[i]) {
			s->room[i] = v;
			s->roomChanged = true;
		}
	}
	s->sinceCapture++;
	if (!probes_match(game, m->live)) return;
	int refresh = (s->haveMap && s->map->refresh ? s->map->refresh : m->refresh) * s->interval / 60;
	if (s->follow ? !s->mayAsk : !s->roomChanged && s->sinceCapture < (uint32_t) refresh) return;
	const double t0 = ms_now();
	if (mapworker_request(s->worker, game)) {
		const double ms = ms_now() - t0;
		s->cost.asks++;
		s->cost.askMs += ms;
		if (ms > s->cost.askWorst) s->cost.askWorst = ms;
		s->last.asked = true;
		s->roomChanged = false;
		s->sinceCapture = 0;
	}
}

static bool no_map(const Screen2* s) { return !(s->haveMap && s->map->frames); }
static bool over_back(const Screen2* s) { return s->backOn && s->haveBack && s->haveHud && (no_map(s) || s->p->back.underMap); }

/* the place's picture, filling the screen: smoothly enlarged, darkened */
static void make_back(Screen2* s) {
	const BackdropSpec* b = &s->p->back;
	const int bw = b->w ? b->w : CORE_W, bh = b->w ? b->h : CORE_H, light = b->bright ? b->bright : 102;
	/* as much of it as has the screen's shape, in 65536ths of a pixel */
	int64_t step = (int64_t) bw * 65536 / CORE_W, sh = (int64_t) bh * 65536 / CORE_H;
	if (sh < step) step = sh;
	const int64_t x0 = b->x * 65536LL + (bw * 65536LL - step * CORE_W) / 2, y0 = b->y * 65536LL + (bh * 65536LL - step * CORE_H) / 2;
	const uint32_t* src = s->backImg->pixels[0];
	for (int y = 0; y < CORE_H; y++) {
		const int64_t fy = y0 + y * step;
		const int ya = fy >> 16, yb = ya + 1 < b->y + bh ? ya + 1 : ya, wy = fy >> 8 & 255;
		for (int x = 0; x < CORE_W; x++) {
			const int64_t fx = x0 + x * step;
			const int xa = fx >> 16, xb = xa + 1 < b->x + bw ? xa + 1 : xa, wx = fx >> 8 & 255;
			uint32_t px = OPAQUE;
			for (int c = 0; c < 24; c += 8) {
				const int up = (src[ya * CORE_W + xa] >> c & 255) * (256 - wx) + (src[ya * CORE_W + xb] >> c & 255) * wx;
				const int lo = (src[yb * CORE_W + xa] >> c & 255) * (256 - wx) + (src[yb * CORE_W + xb] >> c & 255) * wx;
				px |= (uint32_t) (((up * (256 - wy) + lo * wy) >> 16) * light / 255) << c;
			}
			s->backPlain[y * CORE_W + x] = px;
		}
	}
	s->haveBack = s->backShade = true;
	s->now.back++;
}

/* darker behind the HUD's lines, and less and less so next to them */
static void shade_back(Screen2* s) {
	enum { SOFT = 20 };
	for (int y = 0; y < CORE_H; y++) {
		int near = SOFT;
		for (int d = 0; d < SOFT && near == SOFT; d++) {
			if ((y >= d && s->hudLine[y - d]) || (y + d < CORE_H && s->hudLine[y + d])) near = d;
		}
		const uint32_t k = 128 + 128 * near / SOFT;
		for (int i = y * CORE_W; i < (y + 1) * CORE_W; i++) {
			const uint32_t p = s->backPlain[i];
			s->back[i] = OPAQUE | ((p & 0xFF00FF) * k >> 8 & 0xFF00FF) | ((p & 0xFF00) * k >> 8 & 0xFF00);
		}
	}
	s->backShade = false;
	s->now.back++;
}

static bool black(const uint32_t* f) {
	for (int i = 0; i < CORE_W * CORE_H; i += 7) {
		if (f[i] & 0xF0F0F0) return false;
	}
	return true;
}

static void follow_back(Screen2* s, Core* game) {
	const BackdropSpec* b = &s->p->back;
	const bool seen = no_map(s) || b->underMap; /* (none is taken to lie under a map) */
	for (int i = 0; i < 4 && b->room[i]; i++) {
		const uint16_t v = core_peek(game, b->room[i]) | core_peek(game, b->room[i] + 1) << 8;
		if (v != s->backRoom[i]) s->backRoom[i] = v, s->backDue = true, s->backWait = 0;
	}
	if (!b->room[0]) {
		s->backDark = black(core_frame(game)) ? s->backDark + 1 : 0;
		if (s->backDark == 8) s->backDue = true, s->backWait = 0;
	}
	const bool in = !s->noHud && probes_match(game, b->take) && !s->backDark; /* (with its HUD, whole) */
	s->backLit = in ? s->backLit + 1 : 0;
	MapResult r;
	if (s->backWait > 0) s->backWait--;
	else if (s->backDue && seen && in && s->backLit > b->wait && mapworker_request(s->backWorker, game)) s->backDue = false;
	if (s->delay || s->follow) mapworker_wait(s->backWorker); /* (the same every time) */
	if (!mapworker_poll(s->backWorker, &r, s->backImg)) return;
	if (r == MAPCAP_OK && !s->backDue) make_back(s); /* (due again: it's of the place before) */
	else if (!s->backDue) s->backDue = true, s->backWait = 60;
}

static void compose(Screen2* s) {
	uint32_t* out = s->picture;
	const bool back = !s->menuUp && over_back(s);
	if (back && s->backShade) shade_back(s);
	s->now.menuUp = s->menuUp, s->now.over = back, s->now.haveMap = !no_map(s), s->now.dim = s->mapDim;
	s->now.frame = no_map(s) ? 0 : (int) (s->ticks / s->map->step % s->map->frames);
	s->now.haveHud = s->haveHud, s->now.y0 = s->hudY0, s->now.y1 = s->hudY1;
	s->now.see = s->seeThrough, s->now.backdrop = s->backdrop;
	if (s->pictures && !memcmp(&s->now, &s->made, sizeof(s->now))) return;
	memcpy(&s->made, &s->now, sizeof(s->now));
	s->pictures++;
	if (s->menuUp) {
		for (int i = 0; i < CORE_W * CORE_H; i++) out[i] = OPAQUE | (s->menu[i] >> 24 ? s->menu[i] & 0xFFFFFF : s->backdrop);
		return;
	}
	if (back) memcpy(out, s->back, sizeof(s->picture));
	if (back && !no_map(s)) {
		/* the map's window, as it is */
		const MapSpec* m = &s->p->map;
		const uint32_t* src = s->map->pixels[(s->ticks / s->map->step) % s->map->frames];
		const int z = m->zoom < 1 ? 1 : m->zoom, x1 = m->atX + m->cutW * z, y1 = m->atY + m->cutH * z;
		for (int y = m->atY; y < y1 && y < CORE_H; y++) {
			for (int x = m->atX; x < x1 && x < CORE_W; x++) {
				const uint32_t p = src[y * CORE_W + x];
				out[y * CORE_W + x] = OPAQUE | (s->mapDim ? (p >> 2) & 0x3F3F3F : p);
			}
		}
	} else if (s->haveMap && s->map->frames) {
		int k = (s->ticks / s->map->step) % s->map->frames;
		const uint32_t* src = s->map->pixels[k];
		if (s->mapDim) {
			for (int i = 0; i < CORE_W * CORE_H; i++) out[i] = OPAQUE | ((src[i] >> 2) & 0x3F3F3F);
		} else {
			for (int i = 0; i < CORE_W * CORE_H; i++) out[i] = OPAQUE | src[i];
		}
	} else if (back) {
	} else if (s->seeThrough) {
		memset(out, 0, sizeof(s->picture));
		if (s->haveHud) {
			for (int i = s->hudY0 * CORE_W; i < s->hudY1 * CORE_W; i++) out[i] = HUD_SHADE;
		}
	} else {
		for (int i = 0; i < CORE_W * CORE_H; i++) out[i] = OPAQUE | s->backdrop;
	}
	if (s->haveHud) {
		for (int y = s->hudY0; y < s->hudY1; y++) {
			for (int x = 0; x < CORE_W; x++) {
				uint32_t c = s->hud[y * CORE_W + x];
				if (c >> 24) out[y * CORE_W + x] = OPAQUE | (c & 0xFFFFFF);
			}
		}
	}
}

/* a line in the log: a dozen at once, then one every 5 seconds */
static void say(Screen2* s, const char* text) {
	if (!s->logOn) return;
	if (!s->logAll) {
		if (s->logRoom <= 0) {
			s->logSkipped++;
			return;
		}
		s->logRoom--;
	}
	fprintf(stderr, "second screen: frame %u: %s", s->ticks, text);
	if (s->logSkipped) fprintf(stderr, " (%d change(s) before it not listed)", s->logSkipped);
	fputc('\n', stderr);
	s->logSkipped = 0;
}

/* a picture on the lines [y0, y1): more than one pixel in 50 lit */
static bool lit_lines(const uint32_t* f, int y0, int y1) {
	int n = 0;
	for (int i = y0 * CORE_W; i < y1 * CORE_W; i++) n += (f[i] & 0xF0F0F0) != 0;
	return n * 50 > (y1 - y0) * CORE_W;
}

static void keep_count(Screen2* s, Core* game) {
	static const char* const names[] = { "title", "map", "dimmed map", "menu" };
	if (s->ticks % 300 == 0 && s->logRoom < 12) s->logRoom++;
	int now = s->menuUp ? SHOW_MENU : !(s->haveMap && s->map->frames) ? SHOW_TITLE : s->mapDim ? SHOW_DIM : SHOW_MAP;
	char line[160];
	if (now != s->showing) {
		snprintf(line, sizeof(line), "%s, was %s: %s", names[now], names[s->showing],
		         now == SHOW_MENU ? "opened" : s->showing == SHOW_MENU ? "menu closed" : s->why);
		say(s, line);
		s->n.changes++;
		s->n.toTitle += now == SHOW_TITLE;
		s->showing = now;
	}
	if (!s->splitOn) s->noRule = -1;
	else if (s->rule) {
		if (s->noRule > 0 && s->noRule < 120 && s->noRuleLit) {
			s->n.hudGaps++;
			s->last.hudGap = s->noRuleLit;
			s->n.hudGapFrames += s->noRuleLit;
			snprintf(line, sizeof(line), "HUD left on the game screen for %d frame(s)", s->noRuleLit);
			say(s, line);
		}
		s->noRule = s->noRuleLit = 0;
	} else if (s->noRule >= 0 && s->noRule < 120) {
		s->noRule++;
		s->noRuleLit += s->haveHud && lit_lines(core_frame(game), s->hudY0, s->hudY1);
	}
}

static void follow_fade(Screen2* s, Core* game) {
	FadeFrame f;
	fade_look(&f, core_frame(game), s->rule ? core_split_frame(game) : NULL, CORE_W * CORE_H, core_light(game));
	fade_step(&s->fade, &f);
}
/* the logo alone doesn't fade: it's no part of the game's picture. But if the
 * HUD goes while all is black, it comes up with the game's next picture, not
 * in the dark (unless that lasts) */
static void show_fade(Screen2* s) {
	const bool own = s->menuUp || s->haveHud || !no_map(s);
	const float black = 1 - s->fade.black, ease = 0.05f;
	s->darkFor = s->fade.black < 0.02f ? s->darkFor + 1 : 0;
	if (own) {
		s->fadeWhite = s->fade.white;
		s->fadeBlack = black < s->fadeBlack + 0.25f ? black : s->fadeBlack + 0.25f;
	} else {
		s->fadeWhite = s->fadeWhite > ease ? s->fadeWhite - ease : 0;
		const float less = s->fadeBlack > ease ? s->fadeBlack - ease : 0;
		s->fadeBlack = s->darkFor > 0 && s->darkFor < 600 ? s->fadeBlack : less;
	}
}
void screen2_fade(Screen2* s, int* white, int* black) {
	*white = (int) (s->fadeWhite * 255 + 0.5f);
	*black = (int) (s->fadeBlack * 255 + 0.5f);
}

void screen2_after_frame(Screen2* s, Core* game) {
	const double t0 = ms_now();
	s->last = (Screen2Frame) { .handed = -1 };
	s->ticks++;
	const SplitRule* r = s->rule;
	follow_fade(s, game);
	/* while its colours fade, the last whole HUD and menu do with the rest */
	const bool fading = s->fade.colours;
	s->menuUp = s->menuUp && fading && r && r->kind == SPLIT_FULL;
	/* the crop stays through a few frames of no rule (a game's screen-off
	 * frames between two HUD screens), so the picture doesn't jump */
	if (r && r->kind == SPLIT_HUD) s->cropHold = 30;
	else if (r || !s->splitOn) s->cropHold = 0;
	else if (s->cropHold > 0) s->cropHold--;
	if (r && !s->holding) {
		const uint32_t* f = core_split_frame(game);
		if (r->kind == SPLIT_FULL) {
			if (!s->menuUp && memcmp(s->menu, f, sizeof(s->menu))) memcpy(s->menu, f, sizeof(s->menu)), s->now.menu++;
			s->menuUp = true;
		} else {
			int lit = 0;
			for (int i = 0; s->p->hudMin && i < CORE_W * CORE_H; i++) {
				uint8_t b = s->p->hudBright;
				lit += f[i] >> 24 && (!b || (f[i] >> 16 & 255) >= b || (f[i] >> 8 & 255) >= b || (f[i] & 255) >= b);
			}
			const bool whole = !s->p->hudWhole || core_split_whole(game, s->p->hudShowY0, s->p->hudShowY1);
			if (lit < s->p->hudMin || (!whole && !s->haveHud)) {
				s->cropHold = 0;
				goto no_hud;
			}
			if (!s->haveHud) memset(s->hudLine, 0, sizeof(s->hudLine)), s->backShade = true;
			const bool had = s->haveHud;
			s->haveHud = true;
			s->noHud = -1;
			bool show = s->p->hudShowY1 > s->p->hudShowY0;
			s->hudY0 = show ? s->p->hudShowY0 : r->y0 < 0 ? 0 : r->y0;
			s->hudY1 = show ? s->p->hudShowY1 : r->y1 > CORE_H ? CORE_H : r->y1;
			const size_t from = (size_t) s->hudY0 * CORE_W, bytes = s->hudY1 > s->hudY0 ? (size_t) (s->hudY1 - s->hudY0) * CORE_W * sizeof(*f) : 0;
			if (whole && (!fading || !had) && memcmp(s->hud + from, f + from, bytes)) memcpy(s->hud + from, f + from, bytes), s->now.hud++;
			for (int y = s->hudY0; y < s->hudY1; y++) {
				const bool was = s->hudLine[y];
				for (int x = 0; x < CORE_W && !s->hudLine[y]; x++) s->hudLine[y] = f[y * CORE_W + x] >> 24;
				if (s->hudLine[y] != was) s->backShade = true;
			}
		}
	}
no_hud:
	if (!s->splitOn) s->noHud = 0; /* the HUD is on the game screen then */
	else s->noHud++;
	const bool home = s->p && s->p->home[0].addr && probes_match(game, s->p->home);
	const int idle = s->p ? s->p->idleAfter : 0, enough = home && idle > HOME_IDLE ? HOME_IDLE : idle;
	if (idle && s->noHud >= enough && (s->haveHud || s->noHud == enough)) {
		s->haveHud = s->haveMap = false;
		s->roomChanged = true;
		s->why = "no HUD for a while";
	}
	if (home) {
		if (s->haveMap) s->why = "not in play (home)";
		s->haveMap = false;
		s->roomChanged = true;
	}
	if (s->worker && home) {
		MapResult late; /* one that was still running */
		mapworker_poll(s->worker, &late, s->map);
	} else if (s->worker && s->p->idleAfter && s->noHud >= s->p->idleAfter) {
		MapResult late; /* one that was still running */
		mapworker_poll(s->worker, &late, s->map);
	} else if (s->worker) {
		MapResult res = MAPCAP_NO_MAP;
		bool got;
		if (s->follow) {
			/* (the one handed over was there before this frame's was asked for) */
			if (s->mayHand >= 0 || s->mayAsk) mapworker_wait(s->worker);
			got = s->mayHand >= 0;
			if (got && !mapworker_poll(s->worker, &res, s->map)) {
				/* asked for while rewinding, or before a restart: its map from now will do */
				res = (MapResult) s->mayHand;
				if (res == MAPCAP_OK && mapworker_request(s->worker, game)) {
					mapworker_wait(s->worker);
					mapworker_poll(s->worker, &res, s->map);
				}
			}
			schedule_capture(s, game);
		} else {
			schedule_capture(s, game);
			bool due = !s->delay || s->sinceCapture >= (uint32_t) s->delay;
			if (s->delay && due) mapworker_wait(s->worker);
			got = due && mapworker_poll(s->worker, &res, s->mapLate ? NULL : s->map);
		}
		if (got) {
			if (s->mapLate) res = MAPCAP_NO_MAP;
			s->last.handed = res;
			s->mapLate = false;
			s->sinceCapture = 0; /* the next one counts from now */
			s->n.captures[res]++;
			s->why = mapcap_result_name(res);
			if (res == MAPCAP_OK) {
				s->now.map++;
				s->haveMap = true;
				s->mapDim = false;
				s->noMaps = 0;
			} else if (res == MAPCAP_NO_MAP && !s->p->map.keep) {
				/* (once can be a door, a scene or a hit just then) */
				if (++s->noMaps > 1) s->mapDim = true;
			}
		}
	}
	if (s->backWorker && s->backOn) follow_back(s, game);
	show_fade(s);
	keep_count(s, game);
	compose(s);
	s->last.showing = s->showing;
	s->mayAsk = false, s->mayHand = -1;
	const double ms = s->began + ms_now() - t0;
	s->began = 0;
	s->cost.ms += ms;
	if (ms > s->cost.worst) s->cost.worst = ms;
}

void screen2_last_frame(Screen2* s, Screen2Frame* out) { *out = s->last; }

int screen2_hud_rule(Screen2* s) { return !s->rule || s->rule->kind != SPLIT_HUD ? 0 : s->holding ? 2 : 1; }

bool screen2_has_hud(Screen2* s) { return s->haveHud; }

void screen2_follow(Screen2* s, bool ask, int handed) {
	s->follow = true;
	s->mayAsk = ask;
	s->mayHand = handed;
}

void screen2_cost(Screen2* s, Screen2Cost* out) {
	*out = s->cost;
	memset(&s->cost, 0, sizeof(s->cost));
}

void screen2_counts(Screen2* s, Screen2Counts* out) { *out = s->n; }

void screen2_log(Screen2* s, bool all) {
	s->logOn = true;
	s->logAll = all;
}

void screen2_set_delay(Screen2* s, int frames) { s->delay = frames; }

const uint32_t* screen2_picture(Screen2* s) { return s->picture; }

unsigned screen2_pictures(Screen2* s) { return s->pictures; }

bool screen2_empty(Screen2* s) { return !s->menuUp && !(s->haveMap && s->map->frames); }

bool screen2_has_back(Screen2* s) { return over_back(s) && !s->backDue; }

void screen2_set_back(Screen2* s, bool on) {
	s->backOn = on && s->backWorker;
	compose(s);
}

void screen2_free_lines(Screen2* s, int* y0, int* y1) {
	*y0 = 0;
	*y1 = CORE_H;
	if (!s->haveHud) return;
	int best = 0;
	for (int y = 0, from = 0; y <= CORE_H; y++) {
		if (y < CORE_H && !s->hudLine[y]) continue;
		if (y - from > best) best = y - from, *y0 = from, *y1 = y;
		from = y + 1;
	}
}

void screen2_set_backdrop(Screen2* s, uint32_t rgb) { s->backdrop = rgb; }

void screen2_set_see_through(Screen2* s, bool on) {
	if (s->seeThrough == on) return;
	s->seeThrough = on;
	compose(s);
}

void screen2_game_lines(Screen2* s, int* y0, int* y1) {
	*y0 = 0;
	*y1 = CORE_H;
	const Profile* p = s->p;
	if (!p || s->cropHold <= 0 || p->gameShowY1 <= p->gameShowY0) return;
	*y0 = p->gameShowY0 < 0 ? 0 : p->gameShowY0;
	*y1 = p->gameShowY1 > CORE_H ? CORE_H : p->gameShowY1;
	if (*y1 <= *y0) {
		*y0 = 0;
		*y1 = CORE_H;
	}
}

bool screen2_map_stats(Screen2* s, int* count, double* avgMs, double* maxMs) {
	if (!s->worker) return false;
	mapworker_stats(s->worker, count, avgMs, maxMs);
	return true;
}

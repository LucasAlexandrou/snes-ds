/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
#include "game_int.h"

#define FF_MAX_RUNS 20   /* fast-forward at Max: at most this many frames a display frame */
#define REWIND_EVERY 4   /* frames between the rewind buffer's states */
#define REWIND_BYTES (96u << 20) /* its memory at most */

Config* gameCfg;
Emu emu;
GamePaths gp;
const Profile* prof; /* the game's, or NULL */
Screen2* s2;
static bool debug;
static uint64_t frameNo;    /* frames shown this session */
static uint32_t sinceReset; /* frames since power-on (Profile.bootMuteFrames) */

/* ------------------------------------------------- frames
 * With frame_buffer on, the next frame is emulated on a thread of its own while
 * the loop draws and shows the one before: a frame that runs long doesn't miss
 * the screen's refresh, for one frame more input delay. Everything else that
 * touches the core stays on the loop and runs while the thread is idle: the
 * loop waits for it at its top and starts it again just before drawing. */
static struct {
	pthread_t thread;
	pthread_mutex_t lock;
	pthread_cond_t cond;
	bool started, busy, quit;
	uint32_t keys;
} ahead = { .lock = PTHREAD_MUTEX_INITIALIZER, .cond = PTHREAD_COND_INITIALIZER };
static bool aheadInFlight; /* the thread is emulating the next frame */
static bool aheadReady;    /* it has: emulated, not yet used */
static bool aheadCounted;  /* the achievements have seen that frame already */
static bool raStale;       /* rewound, and the achievements don't know yet */

/* The achievements as far as the core is, which can be a frame ahead of the picture: before a state is saved
 * (its progress has to be of the same frame), and before that frame is dropped. */
static void achievements_catch_up(void) {
	if (aheadReady && !aheadCounted) ra_frame(), aheadCounted = true;
	if (raStale) ra_rewound(), raStale = false;
}

double now_s(void) { return (double) SDL_GetPerformanceCounter() / (double) SDL_GetPerformanceFrequency(); }

/* one frame of the game with these buttons (PAD_*); kept: it's part of the
 * session, not a picture of a rewind */
static void run_frame(uint32_t keys, bool kept) {
	if (kept) record_frame((uint16_t) keys, 0);
	core_set_pad(emu.core, 0, (uint16_t) keys);
	screen2_before_frame(s2, emu.core);
	core_run_frame(emu.core);
	screen2_after_frame(s2, emu.core);
	if (!kept || !record_on()) return;
	static int showing;
	Screen2Frame f;
	screen2_last_frame(s2, &f);
	if (f.handed >= 0) record_event(REC_HANDED, (uint32_t) f.handed);
	if (f.asked) record_event(REC_ASKED, 0);
	if (f.hudGap) record_event(REC_HUD_GAP, (uint32_t) f.hudGap);
	if (f.showing != showing || !frameNo) record_event(REC_SHOWING, (uint32_t) (showing = f.showing));
}

static void* ahead_worker(void* arg) {
	(void) arg;
	trace_thread("snes-ahead");
	pthread_mutex_lock(&ahead.lock);
	for (;;) {
		while (!ahead.busy && !ahead.quit) pthread_cond_wait(&ahead.cond, &ahead.lock);
		if (ahead.quit) break;
		uint32_t keys = ahead.keys;
		pthread_mutex_unlock(&ahead.lock);
		run_frame(keys, true);
		pthread_mutex_lock(&ahead.lock);
		ahead.busy = false;
		pthread_cond_broadcast(&ahead.cond);
	}
	pthread_mutex_unlock(&ahead.lock);
	return NULL;
}

/* false: no thread (emulated on the loop instead) */
static bool ahead_start(uint32_t keys) {
	pthread_mutex_lock(&ahead.lock);
	if (!ahead.started) {
		ahead.quit = false;
		ahead.started = pthread_create(&ahead.thread, NULL, ahead_worker, NULL) == 0;
	}
	bool ok = ahead.started;
	if (ok) {
		ahead.keys = keys;
		ahead.busy = true;
		pthread_cond_broadcast(&ahead.cond);
	}
	pthread_mutex_unlock(&ahead.lock);
	return ok;
}

/* wait for the frame being emulated, if any: then the core is the loop's again */
static void ahead_sync(void) {
	if (!aheadInFlight) return;
	pthread_mutex_lock(&ahead.lock);
	while (ahead.busy) pthread_cond_wait(&ahead.cond, &ahead.lock);
	pthread_mutex_unlock(&ahead.lock);
	aheadInFlight = false;
	aheadReady = true;
}

static void ahead_stop(void) {
	ahead_sync();
	achievements_catch_up();
	aheadReady = false;
	pthread_mutex_lock(&ahead.lock);
	bool started = ahead.started;
	ahead.quit = true;
	pthread_cond_broadcast(&ahead.cond);
	pthread_mutex_unlock(&ahead.lock);
	if (started) pthread_join(ahead.thread, NULL);
	ahead.started = false;
}

double fps, speedPct;

/* Buttons still held when the menu closes (or after a HOME combo) are kept
 * from the game until released, so e.g. the A that picked "Save"
 * doesn't make Samus jump. */
static bool suppress[B_COUNT];
#define HELD(b) (btnNow[b] && !suppress[b])
/* the hotkeys (hotkeys.c): the hotkey button, each action's button or -1 */
static int hkMod = B_HOME;
static int hkBtn[HK_COUNT];
static int hkHold[HOLD_COUNT]; /* the buttons held to rewind / fast-forward, or -1 */

static bool hk_is_action(int b) {
	for (int i = 0; i < HK_COUNT; ++i) {
		if (b >= 0 && hkBtn[i] == b) return true;
	}
	return false;
}

static void suppress_held(void) {
	for (int b = 0; b < B_COUNT; ++b) suppress[b] = btnNow[b];
}

bool menuOpen;
bool pacedFallback; /* Match display rate fell back to the game's rate (pacing_update) */

const char* romPath; /* (the game's ROM; set by game_run) */

/* ---------------------------------------------------------------- states */

/* a state from before there were pictures gets one when it's loaded: the game's
 * first picture then, and the second screen's once it's there */
static struct {
	char state[1024];
	int age, y0, y1; /* age: frames, -1: none wanted */
	uint32_t game[SNES_W * SNES_H];
} picDue = { .age = -1 };

static void pic_due_tick(void) {
	if (picDue.age < 0) return;
	if (!picDue.age++) {
		picDue.y0 = shown.y0, picDue.y1 = shown.y1;
		memcpy(picDue.game, shown.game, sizeof(picDue.game));
	}
	if (shown.empty && picDue.age < 180) return;
	statepic_write(picDue.state, picDue.game, picDue.y0, picDue.y1, shown.second, true);
	picDue.age = -1;
}

/* with the RetroAchievements progress beside it (<state>.ra), and its picture */
bool state_save(const char* path) {
	statepic_finish();
	picDue.age = -1;
	achievements_catch_up();
	bool ok = emu_state_save(&emu, path);
	if (ok) record_text("# state saved");
	if (ok) ra_state_saved(path);
	if (ok && shown.have) statepic_write(path, shown.game, shown.y0, shown.y1, shown.second, false);
	else fprintf(stderr, "save state: couldn't write %s\n", path);
	return ok;
}

static int stateResult; /* the last load's STATE_* */

bool state_load(const char* path) {
	record_last();
	picDue.age = -1;
	stateResult = emu_state_load(&emu, path);
	static const char* const words[] = { "loaded", "no file", "another game's", "from an older version", "can't be read" };
	fprintf(stderr, "load state: %s: %s\n", path, words[stateResult]);
	if (stateResult != STATE_OK) return false;
	raStale = false;
	ra_state_loaded(path);
	record_jump(REC_LOADED);
	screen2_reset(s2);
	emu_rewind_clear();
	aheadReady = false; /* (a frame emulated before the load) */
	sinceReset = 1u << 30;
	snprintf(picDue.state, sizeof(picDue.state), "%s", path);
	picDue.age = 0;
	return true;
}

/* why it failed */
const char* load_failed(void) {
	return stateResult == STATE_NONE        ? N_("Nothing saved yet.")
	       : stateResult == STATE_OTHER_GAME ? N_("That state is another version of the game's.")
	       : stateResult == STATE_OLD        ? N_("That state is from an older SNES DS.")
	                                         : N_("That state can't be read.");
}

void quick_save(void) {
	ui_osd(state_save(gp.quick) ? "State saved." : "Save failed.");
}

bool quick_load(void) {
	bool ok = state_load(gp.quick);
	ui_osd("%s", tr(ok ? N_("State loaded.") : load_failed()));
	return ok;
}

/* the game began anew (or from a newer battery save) with an auto save there */
static bool startedOver;

static void auto_save(void) {
	if (!gameCfg->autoSave) return;
	if (startedOver && file_exists(gp.autoState)) {
		/* the place from before is kept, with what's beside it: on the Load page */
		static const char* const with[] = { "", ".png", ".ra" };
		statepic_finish();
		for (int i = 0; i < 3; ++i) {
			char from[1040], to[1040];
			snprintf(from, sizeof(from), "%s%s", gp.autoState, with[i]);
			snprintf(to, sizeof(to), "%s%s", gp.before, with[i]);
			if (rename(from, to) && i) remove(to); /* (not the one before's) */
		}
		fprintf(stderr, "the game was started over: the place from before is kept in %s\n", gp.before);
	}
	startedOver = false;
	bool ok = state_save(gp.autoState);
	if (ok) save_thumb();
	statepic_finish(); /* (the app may end any moment now) */
	fprintf(stderr, ok ? "resume point saved: %s\n" : "resume point not saved: %s\n", gp.autoState);
}

void restart_game(void) {
	fprintf(stderr, "game restarted\n");
	if (sinceReset > 20 * 60) auto_save(); /* where it was: kept from the next auto save on */
	startedOver = true;
	picDue.age = -1;
	record_jump(REC_RESTARTED);
	record_last();
	emu_reset(&emu);
	screen2_reset(s2);
	screen2_forget_map(s2);
	emu_rewind_clear();
	aheadReady = raStale = false;
	sinceReset = 0;
	ra_reset();
}

/* ---------------------------------------------------------------- buttons
 * What each button gives the game, by position: Settings > Controls
 * (button_right ...), else the same button as on a SNES pad. */
static uint16_t padMap[10];
static uint16_t padTurbo[10];

void buttons_setup(void) {
	static const struct { const char* name; uint16_t bit; bool turbo; } words[] = {
		{ "a", PAD_A }, { "b", PAD_B }, { "x", PAD_X }, { "y", PAD_Y }, { "l", PAD_L }, { "r", PAD_R }, { "up", PAD_UP }, { "down", PAD_DOWN },
		{ "left", PAD_LEFT }, { "right", PAD_RIGHT }, { "start", PAD_START }, { "select", PAD_SELECT }, { "none", 0 },
		{ "turbo_a", PAD_A, true }, { "turbo_b", PAD_B, true }, { "turbo_x", PAD_X, true }, { "turbo_y", PAD_Y, true },
	};
	static const uint16_t same[10] = { PAD_A, PAD_B, PAD_X, PAD_Y, PAD_L, PAD_R, PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT };
	for (int i = 0; i < 10; ++i) {
		padMap[i] = same[i], padTurbo[i] = 0;
		for (size_t k = 0; k < sizeof(words) / sizeof(*words); ++k) {
			if (strcmp(gameCfg->faceBtn[i], words[k].name)) continue;
			padMap[i] = words[k].turbo ? 0 : words[k].bit;
			padTurbo[i] = words[k].turbo ? words[k].bit : 0;
		}
	}
}

static uint32_t build_keys(int modBtn, bool modIsGame, bool ffMod, int comboHold) {
	static const int phys[10] = { B_A, B_B, B_X, B_Y, B_L, B_R, B_UP, B_DOWN, B_LEFT, B_RIGHT };
	uint32_t keys = 0;
	if (btnNow[modBtn] && !modIsGame && !ffMod) return 0;
	/* (turbo: down and up turbo_rate times a second) */
	int period = SDL_clamp(60 / SDL_max(1, gameCfg->turboRate), 2, 12);
	bool turboOn = (int) (frameNo % (uint64_t) period) < period / 2;
	for (int i = 0; i < 10; ++i)
		if (HELD(phys[i])) keys |= padMap[i] | (turboOn ? padTurbo[i] : 0);
	if (HELD(B_START) && modBtn != B_START && comboHold != B_START) keys |= PAD_START;
	if (HELD(B_SELECT) && modBtn != B_SELECT && comboHold != B_SELECT) keys |= PAD_SELECT;
	/* a pad can't be pressed both ways at once, and some games misbehave */
	if ((keys & (PAD_UP | PAD_DOWN)) == (PAD_UP | PAD_DOWN)) keys &= ~(uint32_t) (PAD_UP | PAD_DOWN);
	if ((keys & (PAD_LEFT | PAD_RIGHT)) == (PAD_LEFT | PAD_RIGHT)) keys &= ~(uint32_t) (PAD_LEFT | PAD_RIGHT);
	return keys;
}

/* ---------------------------------------------------------------- pacing
 * A SNES runs at 60.0988 frames a second and the screens at 60.00: left alone,
 * a frame is dropped every 10 s, a small regular jerk. "Match display rate"
 * runs the game at the display's rate when it's within 1.5% (0.16% slower
 * here) and shows its picture in step with it, so each frame gets exactly one
 * refresh; the sound follows (sound.c). A game that keeps missing refreshes
 * (three seconds in a row with 3 or more) goes back to its own rate until the
 * setting is turned on again or another game starts. */
static double gameFps = SNES_FPS, frameSec = 1.0 / SNES_FPS;
static double pacedHz;     /* the display's rate when matched, else 0 */
static double soundSpeed;  /* how fast the core's 48000 samples a second come */
static int pacedMisses, pacedMissSecs;

void pacing_update(void) {
	double hz = nScreens > 0 ? ui_display_hz(screens[game_screen()].view) : 0;
	gameFps = emu.pal ? 50.007 : SNES_FPS;
	pacedHz = 0;
	pacedMisses = pacedMissSecs = 0;
	if (gameCfg->matchDisplay && !pacedFallback && hz > 0 && fabs(hz / gameFps - 1) <= 0.015) pacedHz = hz;
	double rate = pacedHz > 0 ? pacedHz : gameFps;
	frameSec = 1.0 / rate;
	soundSpeed = rate / (emu.pal ? 50.0 : 60.0);
	fprintf(stderr, "frame pacing: display %.3f Hz, game %.3f frames a second (%s)\n", hz, rate,
	        pacedHz > 0 ? "matched to the display" : gameCfg->matchDisplay && pacedFallback ? "its own rate: frames kept missing the display's refresh"
	                                             : gameCfg->matchDisplay ? "its own rate: the display's is too far off" : "its own rate");
}

/* Rewind (hold L2): a state every REWIND_EVERY frames, rewind_seconds of them */
static int rewindTick;
static bool wasRewinding;

void rewind_setup(void) {
	emu_rewind_free();
	rewindTick = 0;
	if (!gameCfg->rewind || !emu.core) return;
	int secs = SDL_clamp(gameCfg->rewindSeconds, 5, 300);
	if (!emu_rewind_init(&emu, (int) (secs * gameFps / REWIND_EVERY), REWIND_BYTES)) fprintf(stderr, "rewind: no memory for it\n");
}

static void hotkeys_setup(void) {
	hotkeys_resolve(gameCfg, &hkMod, hkBtn, true);
	hotkeys_resolve_holds(gameCfg, hkMod, hkHold, true);
}

bool shotPending; /* Take Screenshot: capture the next frame drawn */
bool reportPending; /* the bug report: made with the next frame's picture */
ReportWants reportWants;

/* the settings a replay needs, and those that help to see what the player saw;
 * none that could name a folder or an account */
static const char* const recorded[] = { "map", "map_interval", "logo_background", "backdrop", "frame_buffer", "rewind", "fast_forward", "match_display", "scale", "map_scale", "shader", "swap" };

void record_setting(const Setting* st) {
	for (size_t i = 0; record_on() && i < sizeof(recorded) / sizeof(*recorded); ++i) {
		if (strcmp(recorded[i], st->key)) continue;
		char lines[2][2][SETTING_TEXT];
		int n = config_setting_lines(gameCfg, st, lines);
		for (int k = 0; k < n; ++k) record_text("%s = %s", lines[k][0], lines[k][1]);
	}
}

static void recording_start(void) {
	const char* env = getenv("SNESDS_RECORD");
	if (env && env[0] ? env[0] != '1' : !gameCfg->recordPlay) return;
	char dir[600], info[500], day[32];
	time_t now = time(NULL);
	struct tm tm;
	strftime(day, sizeof(day), "%Y-%m-%d %H:%M", localtime_r(&now, &tm));
	snprintf(dir, sizeof(dir), "%s/recordings", gameCfg->assetDir);
	snprintf(info, sizeof(info), "version: %s\ngame: %s\nrom crc32: %s\nhz: %d\nscreens: %d\nstarted: %s\n", SNESDS_VERSION, core_title(emu.core), emu.code, emu.pal ? 50 : 60, nScreens, day);
	if (!record_start(emu.core, dir, gp.base, info)) return;
	for (size_t i = 0; i < sizeof(recorded) / sizeof(*recorded); ++i) {
		const Setting* st = config_setting(recorded[i]);
		if (st) record_setting(st);
	}
}

static void make_report(void) {
	char shot[1100], state[1100], recording[1700], out[400], about[300];
	ahead_sync(); /* (the core is read) */
	snprintf(shot, sizeof(shot), "%s/reports", gameCfg->assetDir);
	mkdirs(shot);
	snprintf(shot, sizeof(shot), "%s/reports/screens.tmp.png", gameCfg->assetDir);
	snprintf(state, sizeof(state), "%s/reports/place.tmp.state", gameCfg->assetDir);
	ReportFile f[6];
	int n = 0;
	if (ui_screenshot_stacked(shot)) f[n++] = (ReportFile) { "screens.png", shot, false };
	f[n++] = (ReportFile) { "settings/this-game.cfg", gp.settings, true };
	const char* rec = reportWants.recording ? record_file() : NULL;
	if (rec) snprintf(recording, sizeof(recording), "%s", rec), f[n++] = (ReportFile) { "recording.snrec", recording, false };
	if (reportWants.saves) {
		emu_save_flush(&emu);
		f[n++] = (ReportFile) { "save/battery.srm", gp.sav, false };
		if (emu_state_save(&emu, state)) f[n++] = (ReportFile) { "save/place.state", state, false };
	}
	snprintf(about, sizeof(about), "rom crc32: %s\nsecond screen: %s\nframes played: %llu\nscreens: %d\nrecording: %s\nsaved game: %s\n", emu.code, prof ? prof->id : "none for this game",
	         (unsigned long long) frameNo, nScreens, rec ? "yes" : "no", reportWants.saves ? "yes" : "no");
	const bool ok = report_make(gameCfg, gp.base, about, f, n, out, sizeof(out));
	remove(shot);
	remove(state);
	if (ok) ui_osd_long("Report made: %s", out);
	else ui_osd("The report couldn't be written.");
}

static void on_background(void) { ahead_sync(); record_flush(); auto_save(); }

static void on_foreground(void) { if (!menuOpen) open_menu(); }

/* ---------------------------------------------------------------- the log
 * Every 10 s, one line on how it runs: the speed, frames that came late, real
 * gaps in the sound, and where a frame's time goes. */
static struct {
	/* second: making the second screen's picture (part of emulating); ask: copying the game's state for a map
	 * capture (part of that); copy: both pictures; secondDraw: drawing it (part of drawing); rec: recording */
	double t0, emu, emuMax, second, secondMax, ask, askMax, copy, copyMax, secondDraw, secondDrawMax, rec, recMax, draw, drawMax, present, presentMax;
	int frames, shown, late, ff, asks, secondDraws;
	bool every;
} hl;

/* What drawing the pause menu costs, a log line per pause; s < 0: it closed. */
static void menu_cost(double s) {
	static double sum, worst;
	static int n, made0, making;
	if (s < 0) {
		if (n) fprintf(stderr, "menu: %d frames, %.2f ms each (worst %.1f), %d texts made, %d of the frames made some\n", n, sum * 1000 / n, worst * 1000, ui_texts_made() - made0, making);
		sum = worst = 0, n = 0, making = 0;
		return;
	}
	static int last;
	if (!n) made0 = last;
	if (ui_texts_made() != last) ++making;
	last = ui_texts_made();
	sum += s;
	if (s > worst) worst = s;
	++n;
}

static void health_start(void) {
	memset(&hl, 0, sizeof(hl));
	hl.t0 = now_s();
	SoundStats s;
	sound_stats(&s);
}

static void health_report(bool last) {
	double t = now_s(), secs = t - hl.t0;
	if ((secs < 10 && !last) || !hl.shown || secs <= 0) return;
	SoundStats s;
	sound_stats(&s);
	int caps = 0;
	double avg = 0, max = 0;
	bool map = screen2_map_stats(s2, &caps, &avg, &max);
	fprintf(stderr, "frame %llu: %.0f s at %.1f fps, %d late frame(s); sound: %d gap(s)", (unsigned long long) frameNo, secs, hl.frames / secs, hl.late, s.gaps);
	if (s.gaps) fprintf(stderr, " of %.0f ms together", s.gapMs);
	if (s.dropped) fprintf(stderr, ", %d samples dropped", s.dropped);
	fprintf(stderr, ", %.0f-%.0f ms waiting; a frame: emulating %.1f ms (at most %.1f), drawing %.1f (%.1f), showing %.1f (%.1f)", s.loMs, s.hiMs,
	        hl.emu / hl.shown, hl.emuMax, hl.draw / hl.shown, hl.drawMax, hl.present / hl.shown, hl.presentMax);
	fprintf(stderr, "; second screen: making it %.2f ms (at most %.1f), copying both %.2f (%.1f), drawing it %.2f (%.1f), in %.0f%% of the frames", hl.second / SDL_max(hl.frames, 1), hl.secondMax,
	        hl.copy / hl.shown, hl.copyMax, hl.secondDraw / hl.shown, hl.secondDrawMax, 100.0 * hl.secondDraws / hl.shown);
	if (hl.asks) fprintf(stderr, ", %d state(s) copied for the map %.2f (%.1f)", hl.asks, hl.ask / hl.asks, hl.askMax);
	if (record_on()) fprintf(stderr, "; recording %.3f (%.2f)", hl.rec / SDL_max(hl.frames, 1), hl.recMax);
	if (map) fprintf(stderr, "; map: %d capture(s), %.0f ms each (%.0f)", caps, avg, max);
	Screen2Counts c;
	screen2_counts(s2, &c);
	if (map) {
		for (int i = 0; i < MAPCAP_RESULTS; i++) {
			if (c.captures[i]) fprintf(stderr, ", %d %s", c.captures[i], mapcap_result_name(i));
		}
	}
	if (c.changes || c.hudGaps) fprintf(stderr, "; it changed %d time(s), %d to the title, HUD left on the game %d time(s)", c.changes, c.toTitle, c.hudGaps);
	char shader[60];
	config_setting_text(gameCfg, config_setting("shader"), shader, sizeof(shader));
	fprintf(stderr, "; shader: %s", shader);
	if (hl.ff) fprintf(stderr, "; %d frame(s) fast-forwarded", hl.ff);
	fputc('\n', stderr);
	memset(&hl, 0, sizeof(hl));
	hl.t0 = t;
}

/* ---------------------------------------------------------------- session */

static enum GameExit game_run_inner(const char* rom, bool fromLibrary);

/* A game's own settings (states/<game>.cfg) are put over the settings for the
 * length of the game: what the file changed goes back to what it was when the
 * game ends, unless it was changed again meanwhile (a menu choice for all
 * games, which is saved already). */
enum GameExit game_run(Config* c, const char* rom, bool fromLibrary) {
	GamePaths p;
	game_paths(c, rom, &p);
	Config before = *c;
	int n = config_load_game_file(c, p.settings);
	Config after = *c;
	uniCfg = before;
	ui_face(UI_FACE_GAME); /* (before anything asks how many screens there are) */
	if (n) {
		fprintf(stderr, "game settings: %d from %s\n", n, p.settings);
		ui_layout_pictures();
	}
	gameCfg = c;
	enum GameExit x = game_run_inner(rom, fromLibrary);
	ui_stick_dpad(true);
	const unsigned char *b = (const unsigned char*) &before, *a = (const unsigned char*) &after;
	unsigned char* cur = (unsigned char*) c;
	for (size_t i = 0; i < sizeof(Config); ++i)
		if (a[i] != b[i] && cur[i] == a[i]) cur[i] = b[i];
	for (int i = 0; i < config_setting_count(); ++i) {
		const Setting* st = config_setting_at(i);
		if (config_key_per_game(st->key)) config_setting_copy(c, &uniCfg, st);
	}
	ui_layout_pictures();
	ui_brightness(c->brightTop, c->brightBottom);
	return x;
}

/* ---- the session's loop: what its parts below hand on to each other, and to the next time round */
static struct {
	bool fromLibrary;
	enum GameExit exitTo;
	bool sound;
	bool noPace;
	/* the hotkey button. SELECT or START as the hotkey: held back from the game while it's down,
	 * handed over if it comes up with nothing pressed */
	int modBtn;
	bool modIsGame;
	bool comboUsed, ffModUsed;
	int comboHold, comboFrames;  /* menu combo: the button held back, frames since */
	bool comboOpened;            /* it opened the menu (this time) */
	int comboPulse[2], modPulse; /* SELECT, START handed to the game late */
	/* rewind and fast forward: the button held; by their on/off hotkeys, until pressed again; now */
	bool rewindHeld, ffHeld, ffMod;
	bool rewindOn, ffOn;
	bool rewinding, ff;
	int rewound; /* steps */
	/* fast forward: how many times the game's own speed it really goes (a slow
	 * device doesn't reach the one chosen), which the sound is sped up by */
	double ffRate, ffAt;
	int ffRan;
	bool wasMenu;
	uint32_t keys; /* to the game */
	int ran;       /* frames emulated */
	/* when: the loop began, the core was the loop's, the emulation, the drawing, and shown */
	double top, synced, emu0, emu1, draw0, draw1, shown1;
	double next, fpsT0, lastTop;
	int fpsFrames;
	Uint32 lastLoop;
	int loops; /* the first few */
} L;

/* the game, its pictures, sound and settings. false: it can't be played */
static bool session_open(const char* rom, bool fromLibrary) {
	memset(&L, 0, sizeof(L));
	L.fromLibrary = fromLibrary;
	double t0 = now_s();
	debug = getenv("SNESDS_DEBUG") != NULL;
	romPath = rom;
	game_paths(gameCfg, rom, &gp);
	ui_brightness(gameCfg->brightTop, gameCfg->brightBottom);
	game_keys_reload();
	if (!emu_open(&emu, rom, gp.sav, gp.savBackup)) {
		ui_osd_long("Couldn't load the game");
		return false;
	}
	emu.pal = core_pal(emu.core);
	core_set_threaded(emu.core, true);
	prof = profile_find_crc(emu.crc);
	s2 = screen2_new(prof, emu.rom, emu.romSize, gameCfg->map && nScreens > 0);
	if (!s2) {
		emu_close(&emu);
		ui_osd_long("Couldn't load the game");
		return false;
	}
	screen2_set_backdrop(s2, gameCfg->logoBlack ? 0 : 0x101418);
	screen2_set_see_through(s2, false);
	screen2_set_refresh(s2, gameCfg->mapInterval);
	screen2_set_back(s2, gameCfg->backdrop);
	screen2_log(s2, false);
	fprintf(stderr, "game %s (%s), %s; second screen: %s; save %s\n", gp.base, emu.code, emu.pal ? "50 Hz" : "60 Hz", prof ? prof->id : "none for this game", gp.sav);

	ra_start_mode(false, true); /* (casual only) */
	ra_game_start(&emu, rom);
	if (ra_loading()) {
		/* (a big set is parsed on this thread: behind a screen, not a second into play) */
		ui_notice("Loading achievements...", tr("A few seconds"));
		Uint32 w0 = SDL_GetTicks();
		while (ra_loading() && SDL_GetTicks() - w0 < 12000) {
			ui_events();
			ra_idle();
			SDL_Delay(20);
		}
	}
	ui_on_background(on_background);
	ui_on_foreground(on_foreground);

	frameNo = 0, sinceReset = 0;
	menuOpen = achOpen = false;
	barOpen = false, barShown = 0;
	singleShowsMap = false;
	memset(&shown, 0, sizeof(shown));
	aheadReady = aheadInFlight = aheadCounted = raStale = false;
	texAll = redrawSecond = true;
	rewindBox = 0, wasRewinding = false;
	pacedFallback = false;
	logo_playing(emu.crc);
	logo_load();
	overlay_setup(gameCfg, gp.base);
	menu_rows(L.fromLibrary);
	pacing_update();
	rewind_setup();
	buttons_setup();
	hotkeys_setup();
	if (gameCfg->loadState[0]) {
		if (!state_load(gameCfg->loadState)) fprintf(stderr, "could not load %s\n", gameCfg->loadState);
		gameCfg->loadState[0] = 0;
	} else if (gameCfg->autoLoad && file_exists(gp.autoState)) {
		if (state_load(gp.autoState)) {
			if (emu_save_differs(&emu)) {
				fprintf(stderr, "the battery save is newer than the resume point: started from the save\n");
				emu_save_keep(&emu);
				sinceReset = 0;
				picDue.age = -1;
				screen2_reset(s2);
				ra_reset();
				ui_osd("Newer save found: started from it.");
			} else {
				ui_osd("Resumed. Tap or HOME for the menu");
			}
		}
	} else {
		ui_osd("Tap the screen or press HOME for the menu");
	}
	startedOver = sinceReset < 1u << 30 && file_exists(gp.autoState);
	recording_start();
	if (gameCfg->barPinned) barOpen = true, barSince = SDL_GetTicks();
	L.sound = sound_open(gameCfg->audioLatency);

	L.modBtn = hkMod;
	L.modIsGame = L.modBtn == B_SELECT || L.modBtn == B_START;
	L.comboHold = -1;
	L.noPace = getenv("SNESDS_NOPACE") != NULL;
	L.exitTo = GAME_QUIT_APP;
	L.ffRate = 1.5;
	L.next = L.fpsT0 = now_s();
	fprintf(stderr, "game loaded in %.0f ms\n", (L.next - t0) * 1000);
	health_start();
	return true;
}

/* the core back from its thread, the window's events, the buttons. false: the app closes */
static bool loop_begin(void) {
	L.top = now_s();
	if (logoGen != logo_generation()) logo_load(); /* (its logo has just been made) */
	ahead_sync(); /* the core is the loop's again */
	L.synced = now_s();
	{
		/* back from sleep, or the renderer reset: the GPU's pictures may be gone */
		Uint32 t = SDL_GetTicks();
		bool reset = ui_render_reset();
		if (reset || (L.lastLoop && t - L.lastLoop > 2000)) {
			fprintf(stderr, "frame %llu: %s, pictures rebuilt\n", (unsigned long long) frameNo, reset ? "renderer reset" : "back after a pause");
			rebuild_textures();
			L.next = now_s();
		}
		L.lastLoop = SDL_GetTicks();
	}
	ui_stick_dpad(gameCfg->leftStickDpad || menuOpen || barShown > 0);
	menu_layout_sync();
	if (!ui_events()) return false;
	ui_tick();
	ui_read_buttons();
	/* the press that started the game isn't one in it, until it's let go */
	if (L.loops < 10 && ++L.loops) suppress_held();
	const char* ld = ui_script_load();
	if (ld && !state_load(ld)) fprintf(stderr, "could not load %s\n", ld);
	return true;
}

/* touches. false: the session ends */
static bool loop_touch(void) {
	Pointer p;
	bool done = false;
	while (!done && ui_next_pointer(&p)) {
		if (p.kind == 1) hint_dismiss();
		if (!menuOpen) done = play_touch(&p);
		else done = menu_touch(&p, &L.exitTo);
	}
	return !done;
}

/* the menu combo (menu_combo = select+start): the first of the two is
 * held back from the game for a few frames; if the other doesn't follow,
 * it goes to the game after all */
static void loop_menu_combo(void) {
	L.comboOpened = false;
	if (!menuOpen && !strcmp(gameCfg->menuCombo, "select+start")) {
		if (L.comboHold < 0) {
			if (btn_pressed(B_SELECT) && !btnNow[B_START]) L.comboHold = B_SELECT, L.comboFrames = 0;
			else if (btn_pressed(B_START)) L.comboHold = B_START, L.comboFrames = 0;
		}
		if (L.comboHold >= 0) {
			int other = L.comboHold == B_SELECT ? B_START : B_SELECT;
			if (btnNow[L.comboHold] && btnNow[other]) {
				open_menu();
				L.comboOpened = L.comboUsed = true;
				L.comboHold = -1;
			} else if (!btnNow[L.comboHold]) {
				L.comboPulse[L.comboHold == B_START] = 4; /* a quick tap: to the game now */
				L.comboHold = -1;
			} else if (++L.comboFrames > 5) {
				L.comboHold = -1;
			}
		}
	} else {
		L.comboHold = -1;
	}
}

/* HOME (or the hotkey button) alone toggles the menu; with a button it's a hotkey. false: the session ends */
static bool loop_hotkeys(void) {
	bool done = false;
	bool mod = btnNow[L.modBtn];
	const bool canRewind = gameCfg->rewind, canFF = gameCfg->fastForward;
	if (!canFF) L.ffOn = false;
	if (!canRewind) L.rewindOn = false;
	L.rewindHeld = canRewind && hkHold[HOLD_REWIND] >= 0 && btnNow[hkHold[HOLD_REWIND]] && !(mod && hk_is_action(hkHold[HOLD_REWIND]));
	L.ffHeld = canFF && hkHold[HOLD_FF] >= 0 && btnNow[hkHold[HOLD_FF]] && !(mod && hk_is_action(hkHold[HOLD_FF]));
	L.ffMod = mod && !menuOpen && (L.rewindHeld || L.ffHeld);
	if (L.ffMod) L.comboUsed = L.ffModUsed = true;
	if (mod && !menuOpen && !L.ffMod) {
		for (int i = 0; i < HK_COUNT; ++i) {
			if (hkBtn[i] < 0 || !btn_pressed(hkBtn[i])) continue;
			if (i == HK_TOGGLE) continue; /* (nothing for it here) */
			L.comboUsed = true;
			switch (i) {
			case HK_QUIT: L.exitTo = GAME_QUIT_APP, done = true; break;
			case HK_GAME: L.exitTo = L.fromLibrary ? GAME_TO_LIBRARY : GAME_QUIT_APP, done = true; break;
			case HK_SAVE: quick_save(); break;
			case HK_LOAD: quick_load(); break;
			case HK_BAR: bar_toggle(); break;
			case HK_SWAP: swap_screens(); break;
			case HK_REWIND_TOGGLE:
				if (!canRewind) ui_osd("Rewind is off in the settings.");
				else L.rewindOn = !L.rewindOn, L.ffOn = false;
				break;
			case HK_FF_TOGGLE:
				if (!canFF) ui_osd("Fast forward is off in the settings.");
				else L.ffOn = !L.ffOn, L.rewindOn = false;
				break;
			case HK_SHADER:
				health_report(true);
				set_shader(gameCfg->shader != SH_SHARP ? SH_SHARP : gameCfg->shaderLast > SH_SHARP && gameCfg->shaderLast < SH_COUNT ? gameCfg->shaderLast : SH_GRID);
				{
					char name[60];
					config_setting_text(gameCfg, config_setting("shader"), name, sizeof(name));
					ui_osd("%s: %s", tr("Shader"), tr(name));
				}
				break;
			}
		}
	}
	if (btn_released(B_HOME) && !(L.modBtn == B_HOME && L.comboUsed)) {
		if (menuOpen) menuOpen = false;
		else open_menu();
	}
	if (btn_released(L.modBtn)) {
		if (L.comboUsed && !L.ffModUsed) suppress_held();
		else if (!menuOpen && L.modIsGame) L.modPulse = 4; /* tapped alone: the game gets it */
		else if (!menuOpen && L.modBtn == B_L3) bar_toggle();
		L.comboUsed = L.ffModUsed = false;
	}
	return !done;
}

/* the pause menu opened, closed or up. true: it's up, and drawn: nothing else to do */
static bool loop_menu(void) {
	if (menuOpen && !L.wasMenu) {
		record_text("# paused");
		record_flush();
		health_report(true); /* (what's changed in the menu, a shader say, gets lines of its own) */
		sound_pause(true);
		if (!gameCfg->languageAsked) {
			library_language_ask(gameCfg); /* (started straight into a game on a first install) */
			suppress_held();
		}
	}
	if (L.wasMenu && !menuOpen) {
		menu_cost(-1);
		close_ach();
		statepage_close();
		reportpage_close();
		suppress_held();
		if (gameCfg->barPinned) barOpen = true, barSince = SDL_GetTicks();
		sound_pause(false);
		L.next = L.fpsT0 = now_s();
		L.fpsFrames = 0;
		pacedMisses = pacedMissSecs = 0;
		redrawSecond = true;
		L.lastTop = 0;
		health_start();
	}
	L.wasMenu = menuOpen;
	menu_layout_sync();
	if (!menuOpen) return false;
	ra_idle();
	if (texAll && shown.have) upload();
	const double d0 = now_s();
	ui_clear();
	draw_menu();
	menu_cost(now_s() - d0);
	ui_present();
	SDL_Delay(16);
	L.next = now_s();
	return true;
}

/* what the buttons are to the game */
static void loop_keys(void) {
	for (int b = 0; b < B_COUNT; ++b)
		if (!btnNow[b]) suppress[b] = false; /* released: counts again */
	for (int i = 0; i < HOLD_COUNT; ++i)
		if (hkHold[i] >= 0 && btnNow[hkHold[i]] && !(btnNow[L.modBtn] && hk_is_action(hkHold[i]))) suppress[hkHold[i]] = true;
	if (L.modIsGame && btnNow[L.modBtn]) {
		for (int i = 0; i < HK_COUNT; ++i)
			if (hkBtn[i] >= 0 && btnNow[hkBtn[i]]) suppress[hkBtn[i]] = true;
	}
	L.keys = build_keys(L.modBtn, L.modIsGame, L.ffMod, L.comboHold);
	if (L.modPulse > 0) L.keys |= L.modBtn == B_START ? PAD_START : PAD_SELECT, --L.modPulse;
	if (L.comboPulse[0] > 0) L.keys |= PAD_SELECT, --L.comboPulse[0];
	if (L.comboPulse[1] > 0) L.keys |= PAD_START, --L.comboPulse[1];
}

/* back one state of the buffer and one frame run to draw it; silent.
 * At the buffer's start the picture stays. */
static void run_back(void) {
	if (!raStale) achievements_catch_up(); /* (a frame that was played; told of the rewind once, at its end) */
	aheadReady = false;
	if (!wasRewinding) record_last();
	if (emu_rewind_step(&emu)) {
		run_frame(0, false);
		raStale = true;
		++L.rewound;
		rewindBox = 1;
	} else {
		rewindBox = 2;
	}
	if (!wasRewinding) sound_pause(true);
	rewindTick = 0;
	wasRewinding = true;
}

/* a frame, or as many as fast forward fits in, with the sound */
static void run_on(void) {
	/* Max (ff_speed 0): as many frames as fit in about 70% of a display
	 * frame. The sound keeps its pace, sped up as much as the game. */
	const bool ffMax = L.ff && gameCfg->ffSpeed <= 0;
	int runs = ffMax ? FF_MAX_RUNS : L.ff ? gameCfg->ffSpeed : 1;
	static int16_t samples[1000 * 2];
	if (wasRewinding) {
		wasRewinding = false;
		rewindBox = 0;
		if (L.rewound) record_jump(REC_REWOUND);
		L.rewound = 0;
		screen2_reset(s2); /* the map, as of where the rewind stopped */
		sound_pause(false);
	}
	if (raStale) ra_rewound(), raStale = false;
	if (L.ff) {
		double t = now_s();
		if (L.ffAt > 0 && t > L.ffAt) L.ffRate += (SDL_clamp(L.ffRan * frameSec / (t - L.ffAt), 0.5, FF_MAX_RUNS) - L.ffRate) / 8;
		L.ffAt = t;
	} else {
		L.ffAt = 0;
	}
	/* (and by up to a quarter more or less, to keep the sound's queue at its length) */
	double over = L.sound && L.ff ? SDL_clamp(sound_queue_ms() / gameCfg->audioLatency - 1.25, -1.0, 1.0) : 0;
	double speedUp = L.ff ? L.ffRate * (1 + over / 4) : 1;
	for (int i = 0; i < runs; ++i) {
		if (ffMax && i > 0 && now_s() - L.emu0 > frameSec * 0.7) break;
		const bool counted = i == 0 && aheadReady && aheadCounted;
		if (i == 0 && aheadReady) aheadReady = false; /* emulated while the last frame was shown */
		else run_frame(L.keys, true);
		++L.ran;
		if (!counted) ra_frame();
		int n = core_audio(emu.core, samples, 1000);
		bool mute = (L.ff && gameCfg->ffMute) || (prof && sinceReset < (uint32_t) prof->bootMuteFrames);
		if (L.sound) sound_push(samples, n, soundSpeed * speedUp, mute ? 0 : ui_volume());
		if (sinceReset < 1u << 30) ++sinceReset;
	}
	L.ffRan = L.ran;
	if (gameCfg->rewind && (rewindTick += L.ran) >= REWIND_EVERY) {
		emu_rewind_append(&emu);
		rewindTick = 0;
	}
}

static void loop_emulate(void) {
	L.rewinding = L.rewindHeld || L.rewindOn;
	L.ff = (L.ffHeld || L.ffOn) && !L.rewinding;
	ffBox = L.ff;
	L.ran = 0;
	L.emu0 = now_s();
	if (L.rewinding) run_back();
	else run_on();
	emu_save_tick(&emu);
	static unsigned saves;
	if (emu.saves != saves && (saves = emu.saves) && record_on()) record_event(REC_SAVED, rom_crc32(emu.sram, emu.sramSize));
	{
		Screen2Cost c;
		screen2_cost(s2, &c);
		hl.second += c.ms, hl.ask += c.askMs, hl.asks += c.asks;
		hl.secondMax = SDL_max(hl.secondMax, c.worst), hl.askMax = SDL_max(hl.askMax, c.askWorst);
		double ms, worst;
		record_cost(&ms, &worst);
		hl.rec += ms, hl.recMax = SDL_max(hl.recMax, worst);
	}
	++frameNo;
	L.emu1 = now_s();
	take_pictures();
	pic_due_tick();
	const double copied = (now_s() - L.emu1) * 1000;
	hl.copy += copied, hl.copyMax = SDL_max(hl.copyMax, copied);
	/* frame buffer: the next frame starts now; this one is drawn from its copy */
	if (gameCfg->frameBuffer && !L.ff && !L.rewinding && ahead_start(L.keys)) aheadInFlight = true, aheadCounted = false;
}

static void loop_draw(void) {
	L.draw0 = now_s(), L.draw1 = L.draw0, L.shown1 = L.draw0;
	if (!ui_script_quiet()) {
		upload();
		int gs = game_screen(), other = nScreens > 1 && nViews > 1 ? 1 - gs : -1;
		ui_sync_view(gameCfg->vsync || pacedHz > 0 ? screens[gs].view : -1);
		/* the second screen is left as it is while nothing on it changes */
		const char* osd = ui_osd_text();
		static bool overlayWas;
		bool overlay = osd || barOpen || barShown > 0 || rewindBox || ffBox || rewind_showing() || ra_showing() || hint_showing() || shotPending || reportPending;
		bool hold = other >= 0 && !shown.secondNew && !redrawSecond && !overlay && !overlayWas;
		/* (two frames drawn after a change: both of the window's buffers) */
		static int settle;
		if (hold && settle > 0) --settle, hold = false;
		else if (!hold) settle = 2;
		overlayWas = overlay;
		ui_hold_view(hold ? screens[other].view : -1);
		ui_clear();
		draw_game();
		hl.secondDraws += secondDrawn > 0, hl.secondDraw += secondDrawn, hl.secondDrawMax = SDL_max(hl.secondDrawMax, secondDrawn);
		if (shotPending) {
			shotPending = false;
			take_screenshot();
		}
		if (reportPending) {
			reportPending = false;
			make_report();
		}
		if (!hold || other < 0) {
			ra_draw(nScreens > 1 ? 1 - gs : 0); /* after the screenshot: not in it */
			if (barOpen && !gameCfg->barPinned && barGesture == G_NONE && SDL_GetTicks() - barSince > 5000) bar_close();
			draw_rewind();
			draw_hint();
			draw_bar();
			shown.secondNew = redrawSecond = false;
		}
		L.draw1 = now_s();
		ui_present();
		L.shown1 = now_s();
	}
}

/* how it runs, for the log */
static void loop_measure(void) {
	hl.frames += SDL_max(L.ran, 1);
	++hl.shown;
	if (L.ff) hl.ff += L.ran;
	double em = (L.emu1 - L.emu0 + L.synced - L.top) * 1000, dr = (L.draw1 - L.draw0) * 1000, pr = (L.shown1 - L.draw1) * 1000;
	hl.emu += em, hl.draw += dr, hl.present += pr;
	hl.emuMax = SDL_max(hl.emuMax, em), hl.drawMax = SDL_max(hl.drawMax, dr), hl.presentMax = SDL_max(hl.presentMax, pr);
	bool late = L.lastTop > 0 && !L.ff && !L.rewinding && L.top - L.lastTop > frameSec * 1.5;
	if (late) ++hl.late, ++pacedMisses;
	L.lastTop = L.top;
	health_report(false);
}

/* the wait for the next frame's time */
static void loop_pace(void) {
	double t = now_s();
	L.fpsFrames += SDL_max(L.ran, 1);
	if (t - L.fpsT0 >= 1.0) {
		fps = L.fpsFrames / (t - L.fpsT0);
		speedPct = fps / gameFps * 100.0;
		L.fpsFrames = 0;
		L.fpsT0 = t;
		if (pacedHz > 0) {
			pacedMissSecs = pacedMisses >= 3 ? pacedMissSecs + 1 : 0;
			if (pacedMissSecs >= 3) {
				pacedFallback = true;
				pacing_update();
				L.next = t;
			}
		}
		pacedMisses = 0;
	}
	/* Matched to the display, showing in step with it sets the pace; the
	 * clock runs a little faster, as a limit for when the display doesn't
	 * make us wait. */
	L.next += pacedHz > 0 ? frameSec / 1.005 : frameSec;
	if (L.next < t - 4 * frameSec || L.noPace) L.next = t;
	double wait = L.next - t;
	if (wait > 0) {
		struct timespec ts = { 0, (long) (wait * 1e9) };
		nanosleep(&ts, NULL);
	}
}

static void session_close(void) {
	ahead_stop(); /* before anything else touches the core */
	health_report(true);
	fprintf(stderr, "leaving the game after %llu frames\n", (unsigned long long) frameNo);
	ui_on_background(NULL);
	ui_on_foreground(NULL);
	ui_hold_view(-1);
	ui_sync_view(-1);
	close_ach();
	menuOpen = false;
	sound_close();
	auto_save();
	ra_game_end();
	screen2_free(s2);
	s2 = NULL;
	emu_rewind_free();
	record_last();
	emu_close(&emu); /* writes the battery save */
	record_stop(); /* (after it: a slow card is waited for) */
	free_textures();
	overlay_setup(gameCfg, NULL);
	logo_drop();
	logo_playing(0);
}

static enum GameExit game_run_inner(const char* rom, bool fromLibrary) {
	if (!session_open(rom, fromLibrary)) return fromLibrary ? GAME_TO_LIBRARY : GAME_QUIT_APP;
	while (loop_begin() && loop_touch()) {
		loop_menu_combo();
		if (!loop_hotkeys()) break;
		if (menuOpen && menu_buttons(L.comboOpened, &L.exitTo)) break;
		if (loop_menu()) continue;
		if (btn_pressed(B_L3) && L.modBtn != B_L3 && hkHold[HOLD_REWIND] != B_L3 && hkHold[HOLD_FF] != B_L3) bar_toggle();

		loop_keys();
		loop_emulate();
		loop_draw();
		loop_measure();
		loop_pace();
	}
	session_close();
	return L.exitTo;
}

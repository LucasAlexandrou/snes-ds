/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
#include "ra_int.h"
#include "ra_progress.h"

/* RetroAchievements (see ra.h). */

extern char** environ;

rc_client_t* client;
static const Config* raCfg;
char userAgent[160];
char cacheDir[1100]; /* <state_dir>/ra: login token, badges */

/* ra_host: https anywhere, plain http (also a bare host:port, which rcheevos
 * reads as http) only for this device itself, so a password or token never
 * travels unencrypted off the device. (Android's network security config allows
 * plain http only to 127.0.0.1 and localhost, so [::1] isn't offered there.) */
static bool ra_host_allowed(const char* host) {
	const char* rest = host;
	const char* sep = strstr(host, "://");
	if (sep) {
		size_t scheme = (size_t) (sep - host);
		if (scheme == 5 && !strncasecmp(host, "https", 5)) return true;
		if (scheme != 4 || strncasecmp(host, "http", 4)) return false;
		rest = sep + 3;
	}
	size_t len = strcspn(rest, "/?#");
	if (memchr(rest, '@', len)) return false;
	size_t nameLen = len;
	if (*rest == '[') {
		const char* close = memchr(rest, ']', len);
		if (!close) return false;
		nameLen = (size_t) (close - rest) + 1;
		if (nameLen < len && rest[nameLen] != ':') return false; /* only a port may follow the address */
	} else {
		const char* colon = memchr(rest, ':', len);
		if (colon) nameLen = (size_t) (colon - rest);
	}
	static const char* const local[] = { "localhost", "127.0.0.1", "[::1]" };
	for (size_t i = 0; i < sizeof(local) / sizeof(local[0]); ++i)
		if (nameLen == strlen(local[i]) && !strncasecmp(rest, local[i], nameLen)) return true;
	return false;
}

static bool ra_override_read(char* out, size_t n) {
	(void) out, (void) n;
	return false;
}

static char activeHost[256];
static bool overrideActive;

/* The server RetroAchievements requests go to: the override the Android app's
 * broadcast receiver keeps in its private folder (http on this device only, and
 * only while the player allows it in Settings), else ra_host, else NULL (retroachievements.org). Read again each time, so a
 * change shows at the next game start or sign-in. */
const char* ra_host(void) {
	static bool cfgRejectedLogged;
	if (!raCfg) return NULL;
	char want[256] = "";
	overrideActive = ra_override_read(want, sizeof(want));
	if (!overrideActive && raCfg->raHost[0]) {
		if (ra_host_allowed(raCfg->raHost)) {
			snprintf(want, sizeof(want), "%s", raCfg->raHost);
		} else if (!cfgRejectedLogged) {
			cfgRejectedLogged = true;
			fprintf(stderr, "ra: ra_host = %s ignored: http is only allowed for 127.0.0.1, localhost and [::1] (use https for another server)\n", raCfg->raHost);
		}
	}
	static bool hostLogged;
	if (!hostLogged || strcmp(want, activeHost)) {
		hostLogged = true;
		snprintf(activeHost, sizeof(activeHost), "%s", want);
		if (want[0]) fprintf(stderr, "ra: using the server %s (%s)\n", want, overrideActive ? "set by the proxy app" : "ra_host");
		else fprintf(stderr, "ra: using retroachievements.org\n");
	}
	return want[0] ? activeHost : NULL;
}

bool ra_host_override_active(void) {
	ra_host();
	return overrideActive;
}

static void apply_host(void) {
	const char* host = ra_host();
	rc_client_set_host(client, host ? host : "");
}

/* ------------------------------------------------------------ the client */

static Emu* emu;
static char gameHash[33];

/* gameWanted: a game is running and should be loaded once signed in; loadFailed: this
 * game's achievements won't load (ra_loading is over) */
static char pendingProgress[1100]; /* a state loaded before the game was, and no frame since */

/* the last jump, for the log: an unlock right after one is worth a look (ra_progress.h) */
static const char* jumpKind = "the start";
static unsigned long long framesSince;
#define SETTLED 120 /* frames after one: what comes up sooner was there already */

static void jumped(const char* kind, const char* how) {
	jumpKind = kind;
	framesSince = 0;
	fprintf(stderr, "ra: after %s the achievements' progress %s\n", kind, how);
}

static bool loginRejected; /* the server said no to every credential (don't retry) */
static int loginStep;
static bool loginInteractive; /* signing in from the Settings screen: its status shows there, no popups */
static bool raOff;            /* retroachievements = 0 */
static char raUser[128], raPass[256], sysToken[256], savedUser[128], savedToken[256], lastError[256];

/* RetroAchievements' memory map for a SNES (rcheevos' consoleinfo.c): the
 * 128 KB of work RAM, then the cartridge's from 0x20000. Always the game
 * being played, never the hidden copy that opens the map. */
static uint32_t read_memory(uint32_t addr, uint8_t* buf, uint32_t n, rc_client_t* c) {
	(void) c;
	if (!emu || !emu->core) return 0;
	const uint8_t* wram = core_wram(emu->core);
	uint32_t sramSize = 0;
	const uint8_t* sram = core_sram_live(emu->core, &sramSize);
	uint32_t got = 0;
	for (; got < n; ++got) {
		uint32_t a = addr + got;
		if (a < 0x20000) buf[got] = wram[a];
		else if (a < 0xA0000) buf[got] = a - 0x20000 < sramSize ? sram[a - 0x20000] : 0;
		else break;
	}
	return got;
}

static void log_message(const char* msg, const rc_client_t* c) {
	(void) c;
	/* (rcheevos ends some lines with its reason, which can be empty: "Login
	 * failed: " when no answer came; said so rather than left blank) */
	size_t n = strlen(msg);
	if (n >= 2 && !strcmp(msg + n - 2, ": ")) fprintf(stderr, "ra: %.*s (no reason given)\n", (int) (n - 2), msg);
	else fprintf(stderr, "ra: %s\n", msg);
}

static void next_login(void);

static void login_done(int result, const char* error, rc_client_t* c, void* ud) {
	(void) c, (void) ud;
	if (result == RC_OK) {
		const rc_client_user_t* u = rc_client_get_user_info(client);
		loginState = LOGIN_OK;
		loginInteractive = false;
		lastError[0] = 0;
		fprintf(stderr, "ra: signed in\n");
		memset(raPass, 0, sizeof(raPass)); /* the token does from here on */
		if (u && u->username && u->token) pending_replay(u->username, u->token); /* (the game loads after them) */
		if (gameWanted && !replayBusy) begin_load();
		return;
	}
	snprintf(lastError, sizeof(lastError), "%s", error && *error ? error : rc_error_str(result));
	fprintf(stderr, "ra: sign-in failed (%s)\n", lastError);
	if (result == RC_INVALID_CREDENTIALS || result == RC_EXPIRED_TOKEN || result == RC_ACCESS_DENIED) {
		loginRejected = true;
		next_login(); /* the next credential, if any */
		return;
	}
	loginRejected = false; /* offline or the server is down: try again with the next game */
	loginState = LOGIN_FAILED;
	if (gameWanted) loadFailed = true;
	if (gameWanted) note("Couldn't connect", "Playing without achievements this time");
}

/* Saved token, then ROCKNIX's token, then the password. */
static void next_login(void) {
	loginState = LOGIN_BUSY;
	while (loginStep < 3) {
		int step = loginStep++;
		if (step == 0 && savedToken[0]) {
			rc_client_begin_login_with_token(client, raUser, savedToken, login_done, NULL);
			return;
		}
		if (step == 1 && sysToken[0] && strcmp(sysToken, savedToken)) {
			rc_client_begin_login_with_token(client, raUser, sysToken, login_done, NULL);
			return;
		}
		if (step == 2 && raPass[0]) {
			rc_client_begin_login_with_password(client, raUser, raPass, login_done, NULL);
			return;
		}
	}
	loginState = LOGIN_FAILED;
	memset(raPass, 0, sizeof(raPass));
	if (loginInteractive) {
		loginInteractive = false; /* the Settings screen shows lastError */
		return;
	}
	note("Sign-in failed", raCfg->raUser[0] ? "Check ra_username and ra_password in snes-ds.cfg" : "Check the account in the system's settings");
}

static void start_login(void) {
	loginStep = 0;
	loginRejected = false;
	next_login();
}

static void apply_progress(const char* statePath) {
	jumped("a loaded state", ra_progress_word(ra_progress_load(client, statePath)));
}

/* The banner at the top of the second screen: the game, its progress and the mode
 * (as a game starts, and again when the player switches hardcore on or off). */
static void game_banner(void) {
	fprintf(stderr, "ra: banner: %s\n", ra_hardcore() ? "hardcore" : "casual");
	const rc_client_game_t* g = rc_client_get_game_info(client);
	rc_client_user_game_summary_t sum;
	rc_client_get_user_game_summary(client, &sum);
	char desc[200];
	if (!sum.num_core_achievements) {
		snprintf(desc, sizeof(desc), tr("This game has no achievements yet"));
	} else if (sum.num_unlocked_achievements == sum.num_core_achievements) {
		snprintf(desc, sizeof(desc), tr("All %u achievements unlocked"), sum.num_core_achievements);
	} else {
		snprintf(desc, sizeof(desc), tr("%u of %u achievements unlocked"), sum.num_unlocked_achievements, sum.num_core_achievements);
	}
	popup_add(POP_GAME, ra_hardcore() ? tr("RETROACHIEVEMENTS \xC2\xB7 HARDCORE") : tr("RETROACHIEVEMENTS \xC2\xB7 CASUAL"), g ? g->title : "", desc, 0, g ? g->badge_url : NULL);
}

static void load_done(int result, const char* error, rc_client_t* c, void* ud) {
	(void) c, (void) ud;
	if (!gameWanted) return; /* ended meanwhile */
	if (result != RC_OK) {
		loadFailed = true;
		fprintf(stderr, "ra: game not loaded (%s)\n", error && *error ? error : rc_error_str(result));
		if (result == RC_NO_GAME_LOADED) {
			char desc[120];
			snprintf(desc, sizeof(desc), tr("No achievements for this ROM (MD5 %s)"), gameHash);
			note("Unknown version of this game", desc);
		} else {
			note("Couldn't load the achievements", error && *error ? error : rc_error_str(result));
		}
		return;
	}
	gameLoaded = true;
	if (pendingProgress[0]) {
		apply_progress(pendingProgress);
		pendingProgress[0] = 0;
	} else {
		/* (the game may have been running for a while: nothing counts that came before) */
		ra_progress_clean(client);
		jumped(framesSince ? "the set came late" : "the start", "started clean");
	}
	const rc_client_game_t* g = rc_client_get_game_info(client);
	rc_client_user_game_summary_t sum;
	rc_client_get_user_game_summary(client, &sum);
	fprintf(stderr, "ra: %s (game %u): %u of %u achievements, %u of %u points\n", g ? g->title : "?", g ? g->id : 0,
	        sum.num_unlocked_achievements, sum.num_core_achievements, sum.points_unlocked, sum.points_core);
	game_banner();
	/* the badges, so popups have them right away */
	rc_client_achievement_list_t* list =
	    rc_client_create_achievement_list(client, RC_CLIENT_ACHIEVEMENT_CATEGORY_CORE, RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_LOCK_STATE);
	if (list) {
		for (uint32_t i = 0; i < list->num_buckets; ++i) {
			for (uint32_t j = 0; j < list->buckets[i].num_achievements; ++j) {
				const rc_client_achievement_t* a = list->buckets[i].achievements[j];
				if (a->id >= WARNING_ID) continue;
				/* the list shows each in its current state; popups need the unlocked one */
				if (!a->unlocked) fetch_badge(a->badge_locked_url, false);
				fetch_badge(a->badge_url, false);
			}
		}
		rc_client_destroy_achievement_list(list);
	}
}

void begin_load(void) {
	if (!gameHash[0]) return;
	rc_client_begin_load_game(client, gameHash, load_done, NULL);
}

static void on_event(const rc_client_event_t* ev, rc_client_t* c) {
	(void) c;
	switch (ev->type) {
	case RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED: {
		const rc_client_achievement_t* a = ev->achievement;
		if (a->id >= WARNING_ID) {
			fprintf(stderr, "ra: server warning: %s (%s)\n", a->title, a->description ? a->description : "");
			break;
		}
		fprintf(stderr, "ra: unlocked \"%s\" (%u points), %llu frame(s) after %s\n", a->title, a->points, framesSince, jumpKind);
		ra_progress_log(client, a->id);
		popup_add(POP_UNLOCK, tr("ACHIEVEMENT UNLOCKED"), a->title, a->description, (int) a->points, a->badge_url);
		break;
	}
	case RC_CLIENT_EVENT_GAME_COMPLETED: {
		const rc_client_game_t* g = rc_client_get_game_info(client);
		rc_client_user_game_summary_t sum;
		rc_client_get_user_game_summary(client, &sum);
		char desc[120];
		snprintf(desc, sizeof(desc), tr("All %u achievements unlocked"), sum.num_core_achievements);
		popup_add(POP_DONE, tr("GAME COMPLETED"), g ? g->title : "", desc, 0, g ? g->badge_url : NULL);
		break;
	}
	case RC_CLIENT_EVENT_ACHIEVEMENT_CHALLENGE_INDICATOR_SHOW:
		if (ev->achievement->id < WARNING_ID) challenge_show(ev->achievement, framesSince > SETTLED);
		break;
	case RC_CLIENT_EVENT_ACHIEVEMENT_CHALLENGE_INDICATOR_HIDE:
		challenge_hide(ev->achievement->id);
		break;
	case RC_CLIENT_EVENT_ACHIEVEMENT_PROGRESS_INDICATOR_SHOW:
	case RC_CLIENT_EVENT_ACHIEVEMENT_PROGRESS_INDICATOR_UPDATE:
		if (ev->achievement->id < WARNING_ID) progress_show(ev->achievement, framesSince > SETTLED);
		break;
	case RC_CLIENT_EVENT_ACHIEVEMENT_PROGRESS_INDICATOR_HIDE:
		progressOn = false;
		break;
	case RC_CLIENT_EVENT_LEADERBOARD_STARTED:
		fprintf(stderr, "ra: leaderboard attempt started: %s\n", ev->leaderboard->title);
		popup_add(POP_NOTE, tr("LEADERBOARD ATTEMPT STARTED"), ev->leaderboard->title, ev->leaderboard->description, 0, NULL);
		break;
	case RC_CLIENT_EVENT_LEADERBOARD_FAILED:
		popup_add(POP_NOTE, tr("LEADERBOARD ATTEMPT FAILED"), ev->leaderboard->title, ev->leaderboard->description, 0, NULL);
		break;
	case RC_CLIENT_EVENT_LEADERBOARD_SUBMITTED: {
		fprintf(stderr, "ra: leaderboard entry submitted: %s (%s)\n", ev->leaderboard->title, ev->leaderboard->tracker_value ? ev->leaderboard->tracker_value : "");
		char desc[120];
		snprintf(desc, sizeof(desc), tr("Score: %s"), ev->leaderboard->tracker_value ? ev->leaderboard->tracker_value : "");
		popup_add(POP_NOTE, tr("LEADERBOARD SUBMITTED"), ev->leaderboard->title, desc, 0, NULL);
		break;
	}
	case RC_CLIENT_EVENT_LEADERBOARD_SCOREBOARD: {
		const rc_client_leaderboard_scoreboard_t* sb = ev->leaderboard_scoreboard;
		const rc_client_leaderboard_t* lb = rc_client_get_leaderboard_info(client, sb->leaderboard_id);
		char desc[160];
		snprintf(desc, sizeof(desc), tr("Rank %u of %u \xC2\xB7 your score %s \xC2\xB7 best %s"), sb->new_rank, sb->num_entries,
		         sb->submitted_score, sb->best_score);
		popup_add(POP_NOTE, tr("LEADERBOARD RANK"), lb ? lb->title : "", desc, 0, NULL);
		break;
	}
	case RC_CLIENT_EVENT_LEADERBOARD_TRACKER_SHOW:
	case RC_CLIENT_EVENT_LEADERBOARD_TRACKER_UPDATE:
		tracker_set(ev->leaderboard_tracker->id, ev->leaderboard_tracker->display);
		break;
	case RC_CLIENT_EVENT_LEADERBOARD_TRACKER_HIDE:
		tracker_hide(ev->leaderboard_tracker->id);
		break;
	case RC_CLIENT_EVENT_RESET:
		/* (hardcore switched on with a game loaded: it starts over) */
		resetWanted = true;
		break;
	case RC_CLIENT_EVENT_SERVER_ERROR:
		fprintf(stderr, "ra: server error (%s): %s\n", ev->server_error->api ? ev->server_error->api : "?",
		        ev->server_error->error_message ? ev->server_error->error_message : "?");
		break;
	case RC_CLIENT_EVENT_DISCONNECTED:
		note("Offline", "Unlocks will be sent when the connection is back");
		break;
	case RC_CLIENT_EVENT_RECONNECTED:
		note("Back online", "Unlocks sent");
		break;
	default:
		break;
	}
}

/* key=value from ROCKNIX's system.cfg */
static bool sys_setting(const char* key, char* out, size_t n) {
	FILE* f = fopen(raCfg->raSystemCfg, "r");
	if (!f) return false;
	char line[1024];
	size_t kl = strlen(key);
	bool found = false;
	while (fgets(line, sizeof(line), f)) {
		if (strncmp(line, key, kl) || line[kl] != '=') continue;
		char* v = line + kl + 1;
		v[strcspn(v, "\r\n")] = 0;
		size_t vl = strlen(v);
		if (vl >= 2 && (v[0] == '"' || v[0] == '\'') && v[vl - 1] == v[0]) v[vl - 1] = 0, ++v;
		snprintf(out, n, "%s", v);
		found = true; /* the last one wins */
	}
	fclose(f);
	return found;
}

/* the leading numbers of a version ("1.5.8-dev+x" -> "1.5.8", "0.11.0-gitabc" -> "0.11.0") */
static void numeric_version(const char* v, char* out, size_t n) {
	size_t k = 0;
	while (v && (isdigit((unsigned char) *v) || (*v == '.' && k && isdigit((unsigned char) v[1]))) && k + 1 < n) out[k++] = *v++;
	if (!k) out[k++] = '0';
	out[k] = 0;
}

static bool client_setup(void) {
	if (client) return true;
	char badges[1200];
	snprintf(badges, sizeof(badges), "%s/badges", cacheDir);
	mkdirs(badges);
	client = rc_client_create(read_memory, server_call);
	if (!client) return false;
	rc_client_enable_logging(client, getenv("SNESDS_DEBUG") ? RC_CLIENT_LOG_LEVEL_VERBOSE : RC_CLIENT_LOG_LEVEL_WARN, log_message);
	rc_client_set_event_handler(client, on_event);
	rc_client_set_hardcore_enabled(client, 0); /* on from ra_start_mode, before a game starts */
	apply_host();
	/* who we are, honestly: our own name and version, then rc_client's clause */
	char clause[64] = "", ver[32];
	rc_client_get_user_agent_clause(client, clause, sizeof(clause));
	numeric_version(SNESDS_VERSION, ver, sizeof(ver));
	snprintf(userAgent, sizeof(userAgent), "SNESDS/%s (Linux) %s", ver, clause);
	fprintf(stderr, "ra: user agent %s\n", userAgent);
	return true;
}

void ra_init(const Config* c) {
	raCfg = c;
	snprintf(cacheDir, sizeof(cacheDir), "%s/ra", raCfg->stateDir);
	if (!strcmp(raCfg->raMode, "0") || !strcasecmp(raCfg->raMode, "off")) {
		raOff = true;
		return;
	}
	if (raCfg->raUser[0]) {
		snprintf(raUser, sizeof(raUser), "%s", raCfg->raUser);
		snprintf(raPass, sizeof(raPass), "%s", raCfg->raPassword);
	} else if (platform_account(raUser, sizeof(raUser), raPass, sizeof(raPass))) {
		fprintf(stderr, "ra: using the account BananaOS is signed in with\n");
	} else {
		char enabled[16] = "";
		raUser[0] = 0;
		sys_setting("global.retroachievements", enabled, sizeof(enabled));
		sys_setting("global.retroachievements.username", raUser, sizeof(raUser));
		sys_setting("global.retroachievements.password", raPass, sizeof(raPass));
		sys_setting("global.retroachievements.token", sysToken, sizeof(sysToken));
		if (strcmp(enabled, "1") && strcmp(raCfg->raMode, "1")) {
			if (raUser[0]) fprintf(stderr, "ra: off (RetroAchievements is switched off in EmulationStation)\n");
			raUser[0] = 0;
			return;
		}
	}
	if (!raUser[0]) {
		if (!strcmp(raCfg->raMode, "1")) fprintf(stderr, "ra: no account (set ra_username / ra_password)\n");
		return;
	}
	if (!client_setup()) return;
	fprintf(stderr, "ra: signing in\n");
	start_login();
}

int ra_account(char* user, size_t userSize, char* msg, size_t msgSize) {
	snprintf(user, userSize, "%s", raUser);
	snprintf(msg, msgSize, "%s", lastError);
	if (raOff) return RA_ACCOUNT_OFF;
	switch (loginState) {
	case LOGIN_BUSY: return RA_ACCOUNT_BUSY;
	case LOGIN_OK: return RA_ACCOUNT_OK;
	case LOGIN_FAILED: return RA_ACCOUNT_FAILED;
	default: return RA_ACCOUNT_NONE;
	}
}

void ra_sign_in(const char* user, const char* password) {
	if (raOff || !raCfg || loginState == LOGIN_BUSY) return;
	lastError[0] = 0;
	if (!client_setup()) {
		snprintf(lastError, sizeof(lastError), tr("RetroAchievements couldn't start"));
		loginState = LOGIN_FAILED;
		return;
	}
	apply_host();
	if (loginState == LOGIN_OK) rc_client_logout(client);
	snprintf(raUser, sizeof(raUser), "%s", user);
	snprintf(raPass, sizeof(raPass), "%s", password);
	sysToken[0] = savedToken[0] = 0;
	loginInteractive = true;
	fprintf(stderr, "ra: signing in (from Settings)\n");
	loginStep = 2; /* the password */
	loginRejected = false;
	next_login();
}

void ra_secrets(const char** out, int room) {
	const rc_client_user_t* u = client ? rc_client_get_user_info(client) : NULL;
	const char* const all[] = { raUser, raPass, sysToken, savedToken, savedUser, u ? u->username : NULL, u ? u->display_name : NULL, u ? u->token : NULL, raCfg ? raCfg->raUser : NULL, raCfg ? raCfg->raPassword : NULL };
	int n = 0;
	for (size_t i = 0; i < sizeof(all) / sizeof(*all) && n < room - 1; ++i)
		if (all[i] && all[i][0]) out[n++] = all[i];
	out[n] = NULL;
}

void ra_sign_out(void) {
	if (!raCfg || loginState == LOGIN_BUSY) return;
	if (client && loginState == LOGIN_OK) rc_client_logout(client);
	fprintf(stderr, "ra: signed out\n");
	loginState = LOGIN_OFF;
	raUser[0] = savedUser[0] = savedToken[0] = lastError[0] = 0;
	memset(raPass, 0, sizeof(raPass));
}

void ra_shutdown(void) {
	if (!client) return;
	pump();
	rc_client_destroy(client);
	client = NULL;
	if (workerUp) {
		/* let unlocks that are still on their way finish (a few seconds at most) */
		pthread_mutex_lock(&qLock);
		workerQuit = true;
		pthread_cond_broadcast(&qCond);
		struct timespec until;
		clock_gettime(CLOCK_REALTIME, &until);
		until.tv_sec += 5;
		while ((calls || !workerIdle) && pthread_cond_timedwait(&qCond, &qLock, &until) == 0) {}
		pthread_mutex_unlock(&qLock);
		pthread_detach(worker);
	}
}

/* ------------------------------------------------------------ hardcore
 *
 * Hardcore (RetroAchievements' compliance page, B): while it's on, game.c
 * refuses state loads, rewind and cheats. It applies while a game's
 * achievements are loaded or loading: an unrecognised game, a patched one
 * or one started offline has none, and plays as it always did. */
bool ra_hardcore(void) {
	return client && gameWanted && !loadFailed && rc_client_get_hardcore_enabled(client);
}

/* Before ra_game_start: the mode this game starts in. casualOnly: it starts
 * from a saved state (resuming, a patch change, --load-state), which has to
 * be casual; the player's choice stays for the next game. */
void ra_start_mode(bool hardcore, bool casualOnly) {
	if (!client) return;
	if (hardcore && ra_host_override_active()) {
		fprintf(stderr, "ra: starting in casual mode (the proxy app's server is in use)\n");
		hardcore = false;
	}
	rc_client_set_hardcore_enabled(client, hardcore && !casualOnly);
	resetWanted = false; /* (nothing loaded yet: no reset to ask for) */
	if (hardcore && casualOnly) fprintf(stderr, "ra: starting in casual mode (the game starts from a saved state or an input script)\n");
}

/* The menu's Hardcore switch. Switching on with a game loaded starts it over
 * (rc_client asks for the reset: ra_reset_wanted); off carries on as it is. */
void ra_set_hardcore(bool on) {
	if (!client) return;
	if (on && ra_host_override_active()) on = false;
	fprintf(stderr, "ra: %s mode\n", on ? "hardcore" : "casual");
	rc_client_set_hardcore_enabled(client, on);
}

void ra_show_banner(void) {
	if (client && gameLoaded) game_banner();
}

bool ra_reset_wanted(void) {
	bool r = resetWanted;
	resetWanted = false;
	return r;
}

static void game_off(const char* title, const char* desc, const char* why);

void ra_game_start(Emu* e, const char* romPath) {
	if (!client) return;
	apply_host();
	emu = e;
	gameLoaded = false;
	loadFailed = false;
	gameWanted = true;
	pendingProgress[0] = 0;
	jumpKind = "the start";
	framesSince = 0;
	nPopups = 0;
	overlays_clear();
	snprintf(listStatus, sizeof(listStatus), tr("Loading the achievements..."));
	/* the RetroAchievements hash of a SNES game: MD5 of the ROM without a
	 * copier's 512-byte header */
	size_t skip = e->romSize % 0x2000 == 512 ? 512 : 0;
	md5_state_t st;
	md5_byte_t digest[16];
	md5_init(&st);
	md5_append(&st, e->rom + skip, (int) (e->romSize - skip));
	md5_finish(&st, digest);
	rc_format_md5(gameHash, digest);
	fprintf(stderr, "ra: game hash %s\n", gameHash);
	if (loginState == LOGIN_OK) {
		if (!replayBusy) begin_load();
	} else if (loginState == LOGIN_FAILED && !loginRejected) {
		start_login();
	}
}

/* The game's achievements are still being fetched and set up (the server's
 * answers are parsed on the main thread: seconds of CPU on the device, which
 * froze a game a second into play; game.c waits for it behind a screen). */
bool ra_loading(void) {
	return client && gameWanted && !gameLoaded && !loadFailed && (loginState == LOGIN_OK || loginState == LOGIN_BUSY);
}

/* No achievements for this game: said once as it starts */
static void game_off(const char* title, const char* desc, const char* why) {
	emu = NULL;
	gameLoaded = gameWanted = false;
	nPopups = 0;
	overlays_clear();
	gameHash[0] = 0;
	note(title, desc);
	fprintf(stderr, "ra: off, %s\n", why);
}

void ra_game_patched(void) {
	if (!client) return;
	game_off(N_("Off while a patch is on"), N_("RetroAchievements doesn't allow patched games"), "the game is patched");
}

void ra_game_end(void) {
	if (!client) return;
	ra_list_close();
	pump();
	if (gameLoaded || rc_client_is_game_loaded(client)) rc_client_unload_game(client);
	gameWanted = gameLoaded = false;
	emu = NULL;
	for (int i = 0; i < nPopups; ++i) ui_free_image(popups[i].tex);
	nPopups = 0;
	overlays_clear();
}

void ra_frame(void) {
	if (!client) return;
	pendingProgress[0] = 0; /* (a set that comes now is too late for it: the game has gone on) */
	++framesSince;
	pump();
	rc_client_do_frame(client);
}

void ra_idle(void) {
	if (!client) return;
	pump();
	rc_client_idle(client);
}

void ra_reset(void) {
	if (!client) return;
	pendingProgress[0] = 0; /* (that place was left) */
	if (!gameLoaded) return;
	rc_client_reset(client);
	ra_progress_clean(client);
	jumped("a restart", "started clean");
}

void ra_rewound(void) {
	if (!client || !gameLoaded) return;
	ra_progress_clean(client);
	jumped("a rewind", "started clean");
}

void ra_state_saved(const char* statePath) {
	/* (no set loaded: none is left beside it, least of all an older state's) */
	if (client) ra_progress_save(client, statePath);
}

void ra_state_loaded(const char* statePath) {
	if (!client) return;
	if (gameLoaded) apply_progress(statePath);
	else if (gameWanted) snprintf(pendingProgress, sizeof(pendingProgress), "%s", statePath);
}

/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* Achievements across jumps (src/ra_progress.h), with a made-up game of a few bytes and a made-up set that looks at
 * it in every way a real one can: nothing the player didn't do may unlock, and what they did must.
 *   test_ra DIR   (DIR: an empty folder it may write in) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ra_progress.h"
#include "rc_consoles.h"

/* the game: 0 the mode (0 title, 1 in a stage, 2 stage cleared), 1 the stage, 2 the boss's health, 3 coins,
 * 4 a counter that runs, 5 the player moves, 6 the stages cleared */
static uint8_t mem[0x20000];
enum { MODE, STAGE, BOSS, COINS, CLOCK, MOVING, CLEARED };

static const struct { int id; const char* name; const char* def; } set[] = {
	{ 1, "delta: the count of cleared stages goes up", "d0xH0006=0_0xH0006=1_0xH0000=2" },
	{ 2, "prior: the stage was another one, in play and moving", "p0xH0001=0_0xH0001=1_0xH0000=1_0xH0005=1" },
	{ 3, "a hit kept: the stage came up, then the player moves", "d0xH0001<0xH0001.1._0xH0005=1" },
	{ 4, "prior: the boss had health and has none", "p0xH0002>0_0xH0002=0_0xH0000=1_0xH0005=1" },
	{ 5, "AndNext with a hit, reset on the title screen", "N:d0xH0000=0_0xH0000=1.1._R:0xH0000=0.9._0xH0005=1" },
	{ 6, "a sum: coins collected, a hit each", "C:d0xH0003<0xH0003_0=1.3." },
	{ 7, "delta: the boss is beaten", "d0xH0002>0_0xH0002=0_0xH0000=1" },
	{ 8, "a made value: the coins and the stage together go up", "A:d0xH0003_d0xH0001=0_A:0xH0003_0xH0001>1_0xH0005=1.1." },
};
#define N_SET ((int) (sizeof(set) / sizeof(*set)))

static bool got[16];
static uint32_t peek(uint32_t at, uint8_t* out, uint32_t n, rc_client_t* c) {
	(void) c;
	if (at + n > sizeof(mem)) return 0;
	memcpy(out, mem + at, n);
	return n;
}
static void server(const rc_api_request_t* rq, rc_client_server_callback_t cb, void* ud, rc_client_t* c) {
	(void) c;
	static char b[20000];
	if (strstr(rq->post_data, "r=login")) {
		strcpy(b, "{\"Success\":true,\"User\":\"t\",\"Token\":\"t\",\"Score\":0,\"SoftcoreScore\":0,\"Messages\":0}");
	} else if (strstr(rq->post_data, "r=achievementsets")) {
		int n = sprintf(b, "{\"Success\":true,\"GameId\":7,\"Title\":\"T\",\"ConsoleId\":3,\"ImageIconUrl\":\"\",\"RichPresenceGameId\":7,\"RichPresencePatch\":\"\",\"Sets\":[{\"AchievementSetId\":9,\"GameId\":7,\"Title\":null,\"Type\":\"core\",\"ImageIconUrl\":\"\",\"Leaderboards\":[],\"Achievements\":[");
		for (int i = 0; i < N_SET; ++i)
			n += sprintf(b + n, "%s{\"ID\":%d,\"Title\":\"a\",\"Description\":\"a\",\"Points\":1,\"MemAddr\":\"%s\",\"BadgeName\":\"1\",\"Flags\":3,\"Author\":\"a\",\"Created\":1,\"Modified\":1}", i ? "," : "", set[i].id, set[i].def);
		strcpy(b + n, "]}]}");
	} else if (strstr(rq->post_data, "r=startsession")) {
		strcpy(b, "{\"Success\":true,\"Unlocks\":[],\"HardcoreUnlocks\":[],\"ServerNow\":1}");
	} else {
		strcpy(b, "{\"Success\":true,\"Score\":0,\"SoftcoreScore\":0,\"AchievementID\":1,\"AchievementsRemaining\":1}");
	}
	rc_api_server_response_t r = { b, strlen(b), 200 };
	cb(&r, ud);
}
static void event(const rc_client_event_t* e, rc_client_t* c) {
	(void) c;
	if (e->type == RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED && e->achievement->id < 16) got[e->achievement->id] = true;
}
static void nothing(int r, const char* m, rc_client_t* c, void* ud) {
	(void) c, (void) ud;
	if (r != RC_OK) fprintf(stderr, "the made-up server: %s\n", m), exit(2);
}

static rc_client_t* c;
/* SNES DS starts: the game at power-on, the set loaded (or not yet) */
static void launch(bool withSet) {
	if (c) rc_client_destroy(c);
	memset(mem, 0, sizeof(mem));
	memset(got, 0, sizeof(got));
	c = rc_client_create(peek, server);
	rc_client_set_event_handler(c, event);
	rc_client_set_hardcore_enabled(c, 0);
	rc_client_begin_login_with_token(c, "t", "t", nothing, NULL);
	if (withSet) rc_client_begin_load_game(c, "0123456789abcdef0123456789abcdef", nothing, NULL), ra_progress_clean(c);
}
static void set_comes(void) { rc_client_begin_load_game(c, "0123456789abcdef0123456789abcdef", nothing, NULL); }
static void run(int frames) {
	while (frames--) ++mem[CLOCK], rc_client_do_frame(c);
}

static char statePath[600], otherPath[600];
static uint8_t kept[64];
static void state_write(const char* path, const uint8_t* from) {
	FILE* f = fopen(path, "wb");
	if (!f || fwrite(from, 1, 64, f) != 64 || fclose(f)) perror(path), exit(2);
}
static void state_save(const char* path) { state_write(path, mem), memcpy(kept, mem, 64), ra_progress_save(c, path); }
static void no_progress(const char* path) {
	char ra[620];
	snprintf(ra, sizeof(ra), "%s.ra", path);
	remove(ra);
}

static int failed;
/* what's allowed: a string of ids */
static void expect(const char* what, const char* ids) {
	for (int i = 0; i < N_SET; ++i) {
		const bool want = strchr(ids, '0' + set[i].id) != NULL;
		if (got[set[i].id] == want) continue;
		++failed;
		printf("FAIL  %s: %s (\"%s\")\n", what, want ? "not unlocked, and it was earned" : "unlocked, and it wasn't earned", set[i].name);
	}
	printf("%s: looked at\n", what);
}
static void expect_result(const char* what, int r, int want) {
	if (r != want) ++failed, printf("FAIL  %s: \"%s\", not \"%s\"\n", what, ra_progress_word(r), ra_progress_word(want));
}

/* in the middle of stage 1 (the second one), its boss not met yet */
static void mid_stage(void) { mem[MODE] = 1, mem[STAGE] = 1, mem[COINS] = 5, mem[CLEARED] = 1; }
static void play_on(void) {
	run(60);
	mem[MOVING] = 1, run(120);
	mem[MOVING] = 0, run(60);
}
/* what was done before the state was saved, with the set there: nothing that counts for the tests below */
static void session_before(void) {
	launch(true);
	mid_stage();
	ra_progress_clean(c);
	run(200);
	state_save(statePath);
}
static void resume(void) { memcpy(mem, kept, 64); }

int main(int argc, char** argv) {
	if (argc != 2) return fprintf(stderr, "test_ra DIR\n"), 2;
	snprintf(statePath, sizeof(statePath), "%s/a.state", argv[1]);
	snprintf(otherPath, sizeof(otherPath), "%s/b.state", argv[1]);

	session_before();
	expect("the session before", "");

	launch(true), resume();
	expect_result("resumed with its progress", ra_progress_load(c, statePath), PROGRESS_OK);
	play_on();
	expect("resumed with its progress", "");

	no_progress(statePath);
	launch(true), resume();
	expect_result("resumed, no progress saved", ra_progress_load(c, statePath), PROGRESS_NONE);
	play_on();
	expect("resumed, no progress saved", "");

	/* saved before 0.3.1: rcheevos' part alone, and here from another time, when the boss lived */
	launch(true);
	mem[MODE] = 1, mem[BOSS] = 9, ra_progress_clean(c), run(10);
	{
		size_t n = rc_client_progress_size(c);
		uint8_t* d = malloc(n);
		rc_client_serialize_progress_sized(c, d, n);
		char ra[620];
		snprintf(ra, sizeof(ra), "%s.ra", statePath);
		FILE* f = fopen(ra, "wb");
		fwrite(d, 1, n, f), fclose(f), free(d);
	}
	launch(true), resume();
	expect_result("an older version's progress", ra_progress_load(c, statePath), PROGRESS_NO_ID);
	play_on();
	expect("an older version's progress, from another time", "");

	/* the state was written, the app stopped before its progress was: the one from before lies there */
	launch(true);
	mem[MODE] = 1, mem[BOSS] = 9, ra_progress_clean(c), run(10);
	state_save(statePath);
	mid_stage(), mem[BOSS] = 0, state_write(statePath, mem), memcpy(kept, mem, 64);
	launch(true), resume();
	expect_result("an older place's progress", ra_progress_load(c, statePath), PROGRESS_OTHER);
	play_on();
	expect("an older place's progress", "");

	/* damaged */
	session_before();
	{
		char ra[620];
		snprintf(ra, sizeof(ra), "%s.ra", statePath);
		FILE* f = fopen(ra, "r+b");
		fseek(f, 40, SEEK_SET), fputc(0xA5, f), fputc(0x5A, f), fclose(f);
	}
	launch(true), resume();
	expect_result("damaged progress", ra_progress_load(c, statePath), PROGRESS_BAD);
	play_on();
	expect("damaged progress", "");

	/* the set comes once the game is going on from a state */
	launch(false), mid_stage();
	for (int i = 0; i < 50; ++i) ++mem[CLOCK], rc_client_do_frame(c);
	set_comes(), ra_progress_clean(c);
	play_on();
	expect("the set came late", "");

	/* a rewind, over the boss's end and a stage's */
	launch(true), mid_stage(), mem[STAGE] = 0, ra_progress_clean(c), run(30);
	memcpy(kept, mem, 64);
	mem[STAGE] = 2, mem[BOSS] = 7, run(30);
	memset(got, 0, sizeof(got));
	resume(), ra_progress_clean(c);
	play_on();
	expect("a rewind", "");

	/* a restart out of a stage, straight through the title screen into the first */
	launch(true), mid_stage(), mem[BOSS] = 9, ra_progress_clean(c), run(30);
	memset(got, 0, sizeof(got));
	memset(mem, 0, sizeof(mem)), ra_progress_clean(c);
	run(30);
	expect("a restart", "");

	/* and what is earned still comes: right after a state without progress ... */
	session_before(), no_progress(statePath);
	launch(true), resume(), ra_progress_load(c, statePath);
	run(1);
	mem[BOSS] = 9, run(20);
	mem[BOSS] = 0, run(1);
	expect("the boss beaten after a clean start", "7");
	mem[MOVING] = 1, run(1);
	expect("and then moving", "47");

	/* ... and what began before a state goes on after it: two coins, saved, one more */
	session_before();
	++mem[COINS], run(2), ++mem[COINS], run(2);
	state_save(statePath), state_save(otherPath);
	launch(true), resume();
	expect_result("counting on", ra_progress_load(c, statePath), PROGRESS_OK);
	run(5), ++mem[COINS], run(2);
	expect("three coins, a state between them", "6");

	printf(failed ? "%d FAILED\n" : "achievements across jumps: ok\n", failed);
	return failed != 0;
}

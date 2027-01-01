/* The move from roms/ports/snes-dual to snes-ds (src/oldfolder.h), cut short at every single step it takes, out of room at
 * every write, and over another program's files: nothing of the player's may be missing, changed or mixed up.
 * test_oldfolder ROOT (a folder for it, emptied). */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <unistd.h>

static int steps, cutAt, fullAt; /* the step at which it's killed; at which the card is full, and from then on */
static void step(void) {
	if (++steps == cutAt) _exit(77);
}
static int full(void) { return fullAt && steps >= fullAt ? (errno = ENOSPC, 1) : 0; }
static int t_rename(const char* a, const char* b) { return step(), rename(a, b); }
static int t_mkdir(const char* a, mode_t m) { return step(), full() ? -1 : mkdir(a, m); }
static int t_remove(const char* a) { return step(), remove(a); }
static int t_rmdir(const char* a) { return step(), rmdir(a); }
static size_t t_fwrite(const void* p, size_t s, size_t n, FILE* f) {
	step();
	if (full()) return 0;
	/* (half of it is on the card when the power goes) */
	if (steps + 1 == cutAt) fwrite(p, 1, s * n / 2, f), fflush(f), _exit(77);
	return fwrite(p, s, n, f);
}
#define rename t_rename
#define mkdir t_mkdir
#define remove t_remove
#define rmdir t_rmdir
#define fwrite t_fwrite
#include "../src/fileutil.c"
#include "../src/paths.c"
#undef P_MAX
#define is_dir of_is_dir
#include "../src/oldfolder.c"
#undef is_dir
#undef rename
#undef mkdir
#undef remove
#undef rmdir
#undef fwrite
const char* tr(const char* s) { return s; }

static char root[600], app[700], old[700];
static int bad;
#include <stdarg.h>
static void CHECK(bool c, const char* fmt, ...) {
	if (c) return;
	va_list a;
	++bad;
	printf("FAIL  ");
	va_start(a, fmt), vprintf(fmt, a), va_end(a);
	printf("\n");
}

static void put(const char* dir, const char* rel, const char* text, int age) {
	char p[1500], d[1500];
	snprintf(p, sizeof(p), "%s/%s", dir, rel);
	snprintf(d, sizeof(d), "%s", p);
	*strrchr(d, '/') = 0;
	mkdirs(d);
	FILE* f = fopen(p, "wb");
	fputs(text, f);
	if (strstr(rel, ".state") && !strstr(rel, "state0")) /* (a real size) */
		for (int i = 0; i < 300000; ++i) fputc((i * 7 + rel[0] + i / 251) & 255, f);
	fclose(f);
	struct utimbuf t = { 1700000000 - age, 1700000000 - age };
	utime(p, &t);
}
static char* get(const char* dir, const char* rel, size_t* n) {
	char p[1500];
	snprintf(p, sizeof(p), "%s/%s", dir, rel);
	struct stat st;
	FILE* f = stat(p, &st) == 0 && S_ISREG(st.st_mode) ? fopen(p, "rb") : NULL;
	if (!f) return NULL;
	char* b = calloc(1, (size_t) st.st_size + 1);
	*n = fread(b, 1, (size_t) st.st_size, f);
	fclose(f);
	return b;
}
static bool there_(const char* dir, const char* rel) {
	char p[1500];
	snprintf(p, sizeof(p), "%s/%s", dir, rel);
	return file_exists(p);
}
static const char* const mine[] = { "states/Zelda (USA).auto.state", "states/Zelda (USA).quick.state", "states/Zelda (USA).quick.state.png", "states/Zelda (USA).slot3.state", "states/Zelda (USA).before.state",
	"states/Zelda (USA).game.bmp", "states/Zelda (USA).cfg", "states/prefs.cfg", "states/library.cfg", "states/hotkeys.cfg", "states/keys.txt", "states/controllers.txt", "states/ra_token.txt", "states/last_game.txt",
	"states/save-backups/Zelda (USA).srm", "states/logos/ABC-0.png", "overlays/mine.png", "overlays/My pack/a.png", "logos/Zelda (USA).png", "screenshots/1.png", "cheats/Zelda.cht", "it's 100% \xc3\xa9.txt", NULL };
static const char* const notMine[] = { "snes-dual", "launch.sh", "banana-pick.sh", "banana-play.sh", "snes-dual.log", "snes-dual.old3.log", "README.txt", "overlays/README.txt", "recordings/x.snrec", "reports/r.zip", "states/codes.cache", "licenses/a.txt", NULL };

enum { OTHER = 1, BOTH = 2, NO_OLD = 4 };
static void make(int what) {
	if (chdir(root) || system("rm -rf ports")) exit(2);
	mkdirs(app);
	put(app, "snes-ds", "the new program", 0), put(app, "launch.sh", "new", 0), put(app, "overlays/README.txt", "new", 0), put(app, "banana-pick.sh", "new", 0);
	if (!(what & NO_OLD)) {
		for (int i = 0; mine[i]; ++i) {
			char t[200];
			snprintf(t, sizeof(t), "SNESDUAL %s", mine[i]);
			put(old, mine[i], t, 1000 + i);
		}
		for (int i = 0; notMine[i]; ++i) put(old, notMine[i], "program", 0);
		char cfg[3000];
		snprintf(cfg, sizeof(cfg), "# mine\nsave_dir = %s/saves\nrom_dir=/data/roms/snes:%s/more\nx = /elsewhere/snes-dual/y\nlook = colors\n", old, old);
		put(old, "snes-dual.cfg", cfg, 50);
		put(old, "saves/Zelda.srm", "battery", 60);
		put(old, "more/.keep", "", 60);
		put(root, "ports/SNES DS Dual.sh", "old entry", 0);
	}
	if (what & OTHER) {
		put(app, "states/Zelda (USA).state0", "theirs", 0), put(app, "states/library.cache", "theirs", 0), put(app, "saves/Zelda (USA).srm", "their battery", 0);
		put(app, "snes-ds.cfg", "# snes-ds settings (also changed from the menu)\naspect=4:3\n", 0), put(app, "VERSION", "1.1.2", 0), put(app, "screens.sh", "x", 0), put(app, "harness", "x", 0);
	}
	if (what & BOTH) put(app, "states/prefs.cfg", "newer", 0), put(app, "states/keys.txt", "older", 100000);
}
static int start(int cut, int fullStep, char* home) {
	fflush(stdout);
	int p[2];
	if (pipe(p)) exit(2);
	pid_t c = fork();
	if (!c) {
		if (!freopen("/dev/null", "w", stderr)) _exit(3);
		steps = 0, cutAt = cut, fullAt = fullStep;
		char h[1000] = "";
		old_folder_move(app, h, sizeof(h));
		int mb, news = old_folder_news(app, &mb);
		if (write(p[1], h, sizeof(h)) < 0) _exit(3);
		_exit(news);
	}
	int st;
	close(p[1]);
	home[0] = 0;
	while (read(p[0], home, 1000) > 0) { }
	close(p[0]);
	waitpid(c, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
static void check_old(const char* when) {
	for (int i = 0; mine[i]; ++i) {
		size_t n;
		char t[200], *b = get(old, mine[i], &n);
		snprintf(t, sizeof(t), "SNESDUAL %s", mine[i]);
		CHECK(b && !strncmp(b, t, strlen(t)) && (!strstr(mine[i], ".state") || strstr(mine[i], ".png") || n == 300000 + strlen(t)), "%s: %s changed in the old folder", when, mine[i]);
		free(b);
	}
}
static void check_new(const char* when, int what) {
	for (int i = 0; mine[i]; ++i) {
		if ((what & BOTH) && !strcmp(mine[i], "states/prefs.cfg")) continue;
		size_t a = 0, b = 1;
		char *x = get(old, mine[i], &a), *y = get(app, mine[i], &b);
		CHECK(x && y && a == b && !memcmp(x, y, a), "%s: %s isn't the same in the new folder", when, mine[i]);
		free(x), free(y);
	}
	size_t n;
	char want[3000], *c = get(app, "snes-ds.cfg", &n);
	snprintf(want, sizeof(want), "# mine\nsave_dir = %s/saves\nrom_dir=/data/roms/snes:%s/more\nx = /elsewhere/snes-dual/y\nlook = colors\n", app, app);
	CHECK(c && !strcmp(c, want), "%s: snes-ds.cfg is\n%s", when, c ? c : "(none)");
	free(c);
	c = get(app, "launch.sh", &n), CHECK(c && !strcmp(c, "new"), "%s: the program was written over", when), free(c);
	c = get(old, "launch.sh", &n), CHECK(c && strstr(c, "exec bash"), "%s: the old launch.sh doesn't pass on", when), free(c);
	CHECK(there_(app, "saves/Zelda.srm") && !there_(app, COPIES) && !there_(app, "recordings") && !there_(app, "states/codes.cache") && !there_(app, "snes-dual") && !there_(app, "snes-dual.log"), "%s: left over, or missing", when);
	CHECK(!there_(root, "ports/SNES DS Dual.sh") && there_(old, "SNES DS Dual.sh"), "%s: the old entry", when);
	CHECK(there_(app, KEPT_DIR) == !!(what & BOTH), "%s: " KEPT_DIR, when);
	if (what & BOTH) {
		c = get(app, "states/prefs.cfg", &n), CHECK(c && !strcmp(c, "newer"), "%s: a newer file was written over", when), free(c);
		c = get(app, KEPT_DIR "/states/prefs.cfg", &n), CHECK(c && strstr(c, "SNESDUAL"), "%s: the older one isn't kept", when), free(c);
		c = get(app, KEPT_DIR "/states/keys.txt", &n), CHECK(c && !strcmp(c, "older"), "%s: the replaced one isn't kept", when), free(c);
	}
}
static void check_other(const char* when) {
	static const char* const f[][2] = { { "states/Zelda (USA).state0", "theirs" }, { "states/library.cache", "theirs" }, { "saves/Zelda (USA).srm", "their battery" }, { "VERSION", "1.1.2" } };
	for (int i = 0; i < 4; ++i) {
		char p[300];
		size_t n;
		snprintf(p, sizeof(p), OTHER_DIR "/%s", f[i][0]);
		char* b = get(app, p, &n);
		CHECK(b && !strcmp(b, f[i][1]) && !there_(app, f[i][0]), "%s: the other program's %s", when, f[i][0]);
		free(b);
	}
	CHECK(there_(app, OTHER_DIR "/snes-ds.cfg"), "%s: the other program's settings", when);
}

int main(int argc, char** argv) {
	if (argc < 2 || !realpath(argv[1], root)) return 2;
	snprintf(app, sizeof(app), "%s/ports/snes-ds", root), snprintf(old, sizeof(old), "%s/ports/snes-dual", root);
	char home[1000], when[200];
	static const int what[] = { 0, OTHER, BOTH };
	static const int news[] = { OLD_TELL_MOVED, OLD_TELL_BOTH, OLD_TELL_MOVED };
	int cuts = 0, fulls = 0;
	for (int w = 0; w < 3; ++w) {
		/* cut at every step, then started again */
		for (int n = 0;; ++n) {
			make(what[w]);
			int r = start(n, 0, home);
			snprintf(when, sizeof(when), "case %d, cut at step %d", w, n);
			if (n && r != 77) break; /* (past the last one) */
			if (n) check_old(when), r = start(0, 0, home), ++cuts;
			CHECK(r == news[w] && !strcmp(home, app), "%s: told %d, uses %s", when, r, home);
			check_old(when), check_new(when, what[w]);
			if (what[w] & OTHER) check_other(when);
			/* and once more: nothing to do */
			put(app, "states/after.cfg", "played on", 0);
			CHECK(start(1, 0, home) != 77, "%s: a later start does something", when);
			CHECK(n < 2000, "%s: no end to it", when);
			if (bad > 20 || n >= 2000) return 1;
		}
		/* the card full from a step on: the old folder is used and whole, and with room again all goes well */
		for (int n = 1;; ++n) {
			make(what[w]);
			int r = start(0, n, home);
			snprintf(when, sizeof(when), "case %d, full at step %d", w, n);
			if (!strcmp(home, app)) { /* (copied before that) */
				CHECK(r != OLD_TELL_NO_ROOM && r != OLD_TELL_FAILED && !there_(app, COPIES), "%s: uses the new folder, but told %d", when, r);
				if (!there_(app, COPIES) && there_(old, "MOVED.txt")) break;
			} else {
				CHECK(!strcmp(home, old) && (r == OLD_TELL_NO_ROOM || r == OLD_TELL_FAILED), "%s: told %d, uses %s", when, r, home);
				CHECK(there_(root, "ports/SNES DS Dual.sh"), "%s: the old entry is gone", when);
			}
			check_old(when);
			++fulls;
			r = start(0, 0, home);
			CHECK(!strcmp(home, app), "%s, then room: uses %s", when, home);
			check_old(when), check_new(when, what[w]);
			if (what[w] & OTHER) check_other(when);
			CHECK(n < 2000, "%s: no end to it, uses %s, told %d", when, home, r);
			if (bad > 20 || n >= 2000) return 1;
		}
	}
	/* nothing to bring over: a first install, the other program alone, and our own folder renamed by hand */
	make(NO_OLD), CHECK(start(0, 0, home) == OLD_TELL_NOTHING && !strcmp(home, app) && !there_(app, OTHER_DIR), "a first install");
	make(NO_OLD | OTHER), CHECK(start(0, 0, home) == OLD_TELL_OTHER && !strcmp(home, app), "the other program alone"), check_other("the other program alone");
	make(NO_OLD), put(app, "states/Zelda (USA).quick.state", "SNESDUAL", 0), put(app, "snes-dual.cfg", "look = colors\n", 0);
	CHECK(start(0, 0, home) == OLD_TELL_NOTHING && there_(app, "states/Zelda (USA).quick.state") && there_(app, "snes-ds.cfg") && !there_(app, OTHER_DIR), "renamed by hand");
	printf("old folder: %s (cut short %d times, full %d times)\n", bad ? "FAILED" : "ok", cuts, fulls);
	return bad != 0;
}

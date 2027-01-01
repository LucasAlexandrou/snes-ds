/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
#include "library.h"
#include "logo.h"
#include "trace.h"
#include "paths.h"
#include "profiles.h"
#include "i18n.h"
#include "look.h"
#include "overlay.h"
#include "ui.h"
#include "emu.h"
#include "esinteg.h"
#include "hotkeys.h"
#include "fileutil.h"
#include "romfile.h"
#include "mapper.h"
#include "ra.h"
#include "report.h"
#include "clocks.h"
#include "game.h"


#include <ctype.h>
#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <math.h>
#include <sys/resource.h>
#include <sys/syscall.h>

typedef struct {
	char path[1024];
	char name[160];
	char code[9]; /* the ROM's CRC32 in hex, or "--------": no profile's game (emu.h) */
	bool supported;
	bool fav;            /* a favorite: listed first, whatever the sort */
	long long played;    /* when it was last started (seconds), 0: never */
} GameEntry;

static GameEntry* games;
static int nGames, capGames;

/* An array grown to hold n + 1 elements (doubling from `first`): the array,
 * or NULL (the old one, still there, left as it was) when there's no memory. */
static void* grow(void* p, int* cap, int n, size_t elem, int first) {
	if (n < *cap) return p;
	int c = *cap ? *cap * 2 : first;
	void* q = realloc(p, elem * (size_t) c);
	if (q) *cap = c;
	return q;
}

/* Favorites and when each game was last played, kept by ROM path in
 * <state_dir>/favorites.txt (one path a line) and played.txt ("seconds path"
 * a line). They stay when a game isn't listed for a while (Supported / All,
 * a folder that's away). The list's order: favorites first, then A to Z or
 * the most recently played first (the ones never played after them, A to Z),
 * by library_sort. */
typedef struct {
	char path[1024];
	bool fav;
	long long played;
} Mark;
static Mark* marks;
static int nMarks, capMarks;
static bool marksLoaded;
static int sortMode; /* 0: A to Z, 1: recently played */

static Mark* mark_find(const char* path, bool create) {
	for (int i = 0; i < nMarks; ++i)
		if (!strcmp(marks[i].path, path)) return &marks[i];
	if (!create) return NULL;
	Mark* grown = grow(marks, &capMarks, nMarks, sizeof(*marks), 64);
	if (!grown) {
		static Mark spare; /* (no memory: the mark isn't kept) */
		memset(&spare, 0, sizeof(spare));
		return &spare;
	}
	marks = grown;
	Mark* m = &marks[nMarks++];
	memset(m, 0, sizeof(*m));
	snprintf(m->path, sizeof(m->path), "%s", path);
	return m;
}

static void marks_load(const Config* cfg) {
	if (marksLoaded) return;
	marksLoaded = true;
	char file[1100], line[1100];
	snprintf(file, sizeof(file), "%s/favorites.txt", cfg->stateDir);
	FILE* f = fopen(file, "r");
	if (f) {
		while (fgets(line, sizeof(line), f)) {
			line[strcspn(line, "\r\n")] = 0;
			if (line[0]) mark_find(line, true)->fav = true;
		}
		fclose(f);
	}
	snprintf(file, sizeof(file), "%s/played.txt", cfg->stateDir);
	f = fopen(file, "r");
	if (f) {
		while (fgets(line, sizeof(line), f)) {
			line[strcspn(line, "\r\n")] = 0;
			char* sp = strchr(line, ' ');
			if (!sp || !sp[1]) continue;
			*sp = 0;
			mark_find(sp + 1, true)->played = atoll(line);
		}
		fclose(f);
	}
}

static void marks_save(const Config* cfg) {
	char file[1100];
	snprintf(file, sizeof(file), "%s/favorites.txt", cfg->stateDir);
	FILE* f = atomic_open(file);
	if (f) {
		for (int i = 0; i < nMarks; ++i)
			if (marks[i].fav) fprintf(f, "%s\n", marks[i].path);
		atomic_close(f, file, true);
	}
	snprintf(file, sizeof(file), "%s/played.txt", cfg->stateDir);
	f = atomic_open(file);
	if (f) {
		for (int i = 0; i < nMarks; ++i)
			if (marks[i].played > 0) fprintf(f, "%lld %s\n", marks[i].played, marks[i].path);
		atomic_close(f, file, true);
	}
}

static int cmp_games(const void* a, const void* b) {
	const GameEntry *x = a, *y = b;
	if (x->fav != y->fav) return x->fav ? -1 : 1;
	if (sortMode == 1 && x->played != y->played) return x->played > y->played ? -1 : 1;
	int c = strcasecmp(x->name, y->name);
	return c ? c : strcmp(x->path, y->path);
}

static void sort_games(const Config* cfg) {
	marks_load(cfg);
	for (int i = 0; i < nGames; ++i) {
		const Mark* m = mark_find(games[i].path, false);
		games[i].fav = m && m->fav;
		games[i].played = m ? m->played : 0;
	}
	qsort(games, nGames, sizeof(*games), cmp_games);
}

/* The ROMs' profile codes (emu.h), remembered by path, size and date, in
 * <state_dir>/codes.cache: the app's version (another one may have more
 * profiles, so it looks again), then lines "size mtime code path". */
typedef struct {
	long long size, mtime;
	char code[9];
	char path[1024];
	bool used;
} CodeCache;
static CodeCache* codeCache;
static int nCodeCache, capCodeCache;
static bool codeCacheDirty;
static int* codeIndex; /* open addressing over codeCache by path: -1 empty */
static int nCodeIndex;  /* (a power of two, at least twice nCodeCache) */

static unsigned path_hash(const char* s) {
	unsigned h = 2166136261u;
	while (*s) h = (h ^ (unsigned char) *s++) * 16777619u;
	return h;
}

static void code_index_put(int i) {
	unsigned m = (unsigned) nCodeIndex - 1, k = path_hash(codeCache[i].path) & m;
	while (codeIndex[k] >= 0) k = (k + 1) & m;
	codeIndex[k] = i;
}

/* (no memory for it: not remembered, read again next time) */
static void code_cache_add(const CodeCache* c) {
	CodeCache* grown = grow(codeCache, &capCodeCache, nCodeCache, sizeof(*codeCache), 256);
	if (!grown) return;
	codeCache = grown;
	if ((nCodeCache + 1) * 2 > nCodeIndex) {
		/* (the index made again, twice as big, before anything is let go) */
		int n = nCodeIndex ? nCodeIndex * 2 : 512;
		while ((nCodeCache + 1) * 2 > n) n *= 2;
		int* index = malloc(sizeof(*index) * (size_t) n);
		if (!index) return;
		free(codeIndex);
		codeIndex = index, nCodeIndex = n;
		codeCache[nCodeCache++] = *c;
		for (int i = 0; i < nCodeIndex; ++i) codeIndex[i] = -1;
		for (int i = 0; i < nCodeCache; ++i) code_index_put(i);
	} else {
		codeCache[nCodeCache++] = *c;
		code_index_put(nCodeCache - 1);
	}
}

static CodeCache* code_cache_find(const char* path) {
	if (!nCodeIndex) return NULL;
	unsigned m = (unsigned) nCodeIndex - 1;
	for (unsigned k = path_hash(path) & m; codeIndex[k] >= 0; k = (k + 1) & m) {
		if (!strcmp(codeCache[codeIndex[k]].path, path)) return &codeCache[codeIndex[k]];
	}
	return NULL;
}

#define CACHE_HEAD "# snes-dual " SNESDUAL_VERSION "\n"
static bool code_cache_read(const char* path) {
	FILE* f = fopen(path, "r");
	if (!f) return false;
	char line[1200];
	if (!fgets(line, sizeof(line), f) || strcmp(line, CACHE_HEAD)) {
		fclose(f);
		return false;
	}
	while (fgets(line, sizeof(line), f)) {
		CodeCache c = { 0 };
		int off = 0;
		if (sscanf(line, "%lld %lld %8s %n", &c.size, &c.mtime, c.code, &off) < 3 || !off) continue;
		line[strcspn(line, "\n")] = 0;
		snprintf(c.path, sizeof(c.path), "%s", line + off);
		if (!code_cache_find(c.path)) code_cache_add(&c);
	}
	fclose(f);
	return true;
}

static void code_cache_load(const Config* cfg) {
	free(codeCache);
	free(codeIndex);
	codeCache = NULL;
	codeIndex = NULL;
	nCodeCache = capCodeCache = nCodeIndex = 0;
	codeCacheDirty = false;
	char path[1100];
	snprintf(path, sizeof(path), "%s/codes.cache", cfg->stateDir);
	code_cache_read(path);
}

static void code_cache_save(const Config* cfg) {
	bool unused = false;
	for (int i = 0; i < nCodeCache; ++i) unused |= !codeCache[i].used;
	if (!codeCacheDirty && !unused) return;
	char path[1100];
	snprintf(path, sizeof(path), "%s/codes.cache", cfg->stateDir);
	FILE* f = fopen(path, "w");
	if (!f) return;
	fputs(CACHE_HEAD, f);
	for (int i = 0; i < nCodeCache; ++i) {
		if (codeCache[i].used) fprintf(f, "%lld %lld %s %s\n", codeCache[i].size, codeCache[i].mtime, codeCache[i].code, codeCache[i].path);
	}
	fclose(f);
}

static bool game_code(const char* path, const struct stat* st, char code[9]) {
	CodeCache* c = code_cache_find(path);
	if (c && c->size == (long long) st->st_size && c->mtime == (long long) st->st_mtime) {
		c->used = true;
		memcpy(code, c->code, sizeof(c->code));
		return true;
	}
	if (!emu_rom_file_code(path, code)) {
		fprintf(stderr, "library: no SNES ROM in %s\n", path);
		return false;
	}
	if (c) { /* (the file changed) */
		c->size = st->st_size, c->mtime = st->st_mtime, c->used = true;
		memcpy(c->code, code, sizeof(c->code));
	} else {
		CodeCache n = { st->st_size, st->st_mtime, "", "", true };
		memcpy(n.code, code, sizeof(n.code));
		snprintf(n.path, sizeof(n.path), "%s", path);
		code_cache_add(&n);
	}
	codeCacheDirty = true;
	return true;
}

static const Profile* game_profile(const char* code) {
	return strcmp(code, NO_CODE) ? profile_find_crc((uint32_t) strtoul(code, NULL, 16)) : NULL;
}

/* Folders read in this scan, by identity: the same folder can be listed
 * twice under different names (Android's shared storage ignores case, so
 * ROMs/gba is ROMs/GBA; a symlink; a repeated rom_dir entry). With their
 * times, and the rom_dir folders that couldn't be read: back from a game,
 * the list is kept as it is when none of them changed. */
#define SCANNED_MAX 256
static struct {
	dev_t dev;
	ino_t ino;
	long long mtime, mtimeNs; /* (-1: wasn't there) */
	char path[1024];
} seenDirs[SCANNED_MAX];
static int nSeenDirs;
static bool seenOverflow; /* (more folders than that: always scanned again) */

static void dir_time(const struct stat* st, long long* s, long long* ns) {
	*s = (long long) st->st_mtime;
#if defined(__linux__)
	*ns = (long long) st->st_mtim.tv_nsec;
#else
	*ns = 0;
#endif
}

static void dir_note(const char* d, const struct stat* st) {
	if (nSeenDirs >= SCANNED_MAX) {
		seenOverflow = true;
		return;
	}
	seenDirs[nSeenDirs].dev = st ? st->st_dev : 0;
	seenDirs[nSeenDirs].ino = st ? st->st_ino : 0;
	if (st) dir_time(st, &seenDirs[nSeenDirs].mtime, &seenDirs[nSeenDirs].mtimeNs);
	else seenDirs[nSeenDirs].mtime = seenDirs[nSeenDirs].mtimeNs = -1;
	snprintf(seenDirs[nSeenDirs].path, sizeof(seenDirs[0].path), "%s", d);
	++nSeenDirs;
}

static bool dir_seen(const char* d, const struct stat* st) {
	for (int i = 0; i < nSeenDirs; ++i) {
		if (seenDirs[i].mtime < 0) continue;
		/* (a system that gives folders no inode numbers, as the 3DS's SD card: by name) */
		if (!st->st_ino ? !strcmp(seenDirs[i].path, d) : seenDirs[i].dev == st->st_dev && seenDirs[i].ino == st->st_ino) return true;
	}
	return false;
}

/* What the last full scan listed with (anything else: scan again) */
static bool scanned;
static char scannedRomDir[sizeof(((Config*) 0)->romDir)];
static bool scannedShowAll, scannedNameTags;

/* Has anything the list was made from changed since the last scan? */
static bool library_changed(const Config* cfg) {
	if (!scanned || seenOverflow || strcmp(scannedRomDir, cfg->romDir) || scannedShowAll != cfg->showAll ||
	    scannedNameTags != cfg->nameTags)
		return true;
	for (int i = 0; i < nSeenDirs; ++i) {
		struct stat st;
		bool there = stat(seenDirs[i].path, &st) == 0 && S_ISDIR(st.st_mode);
		if (!there || seenDirs[i].mtime < 0) {
			if (there != (seenDirs[i].mtime >= 0)) return true;
			continue;
		}
		long long t, ns;
		dir_time(&st, &t, &ns);
		if (st.st_dev != seenDirs[i].dev || st.st_ino != seenDirs[i].ino || t != seenDirs[i].mtime || ns != seenDirs[i].mtimeNs)
			return true;
	}
	return false;
}

/* A slow scan (a big library, a slow card) shows that it's under way
 * instead of a black screen: from 0.3 s in, ten times a second. */
static Uint32 scanStart, scanDrawn;
static int scanFiles;
static void scan_progress(void);

/* Drops the tags from a file name, "(USA)", "(En,Fr,De)", "[!]" and the
 * like (name_tags = 1 keeps them): the flag tells regional copies apart.
 * A name that is nothing but tags is left as it is. */
static void strip_tags(char* name) {
	char out[sizeof(((GameEntry*) 0)->name)];
	size_t n = 0;
	int depth = 0;
	for (const char* p = name; *p && n + 1 < sizeof(out); ++p) {
		if (*p == '(' || *p == '[') ++depth;
		else if ((*p == ')' || *p == ']') && depth) --depth;
		else if (!depth) out[n++] = *p;
	}
	out[n] = 0;
	/* collapse the spaces the tags leave behind */
	char* o = out;
	for (char* q = out; *q; ++q) {
		if (*q == ' ' && (o == out || o[-1] == ' ')) continue;
		*o++ = *q;
	}
	while (o > out && (o[-1] == ' ' || o[-1] == '-')) --o;
	*o = 0;
	if (out[0]) strcpy(name, out);
}



static void scan_dir(Config* cfg, const char* d, int depth) {
	struct stat ds;
	if (stat(d, &ds) != 0 || !S_ISDIR(ds.st_mode)) {
		if (depth == 0) {
			fprintf(stderr, "library: cannot open %s\n", d);
			dir_note(d, NULL); /* (listed if it turns up) */
		}
		return;
	}
	if (dir_seen(d, &ds)) {
		fprintf(stderr, "library: %s already listed\n", d);
		return;
	}
	DIR* dir = opendir(d);
	if (!dir) {
		if (depth == 0) fprintf(stderr, "library: cannot open %s\n", d);
		dir_note(d, NULL);
		return;
	}
	dir_note(d, &ds);
	struct dirent* de;
	while ((de = readdir(dir))) {
		if (de->d_name[0] == '.') continue;
		++scanFiles;
		scan_progress();
		char full[1024];
		snprintf(full, sizeof(full), "%s/%s", d, de->d_name);
#ifdef DT_REG
		/* (a file that isn't a ROM, a save or a picture: no need to look at it) */
		if (de->d_type == DT_REG && !romfile_is_name(de->d_name)) continue;
#endif
		struct stat st;
		if (stat(full, &st) != 0) continue;
		if (S_ISDIR(st.st_mode)) {
			if (depth < 3 && strcasecmp(de->d_name, "images") && strcasecmp(de->d_name, "videos") &&
			    strcasecmp(de->d_name, "manuals")) {
				scan_dir(cfg, full, depth + 1);
			}
			continue;
		}
		if (!romfile_is_name(de->d_name)) continue;
		const char* ext = strrchr(de->d_name, '.');
		GameEntry g;
		memset(&g, 0, sizeof(g));
		snprintf(g.path, sizeof(g.path), "%s", full);
		if (!game_code(g.path, &st, g.code)) continue;
		g.supported = game_profile(g.code) != NULL;
		if (!g.supported && !cfg->showAll) continue;
		int n = (int) (ext - de->d_name);
		if (n >= (int) sizeof(g.name)) n = sizeof(g.name) - 1;
		memcpy(g.name, de->d_name, n);
		for (char* c = g.name; *c; ++c) {
			if (*c == '_') *c = ' ';
		}
		if (!cfg->nameTags) strip_tags(g.name);
		GameEntry* grown = grow(games, &capGames, nGames, sizeof(*games), 64);
		if (!grown) continue; /* (no memory: not listed) */
		games = grown;
		games[nGames++] = g;
	}
	closedir(dir);
}


static void scan_progress(void) {
	if (getenv("SNESDUAL_SYNC") && atoi(getenv("SNESDUAL_SYNC"))) return; /* (tests: exact frames) */
	Uint32 now = SDL_GetTicks();
	if (now - scanStart < 300 || now - scanDrawn < 100) return;
	scanDrawn = now;
	ui_events(); /* (keeps the system from thinking the app has hung) */
	ui_clear();
	char line[96], files[80], games[80]; /* (two counts, each with its own plural; the language's own joiner puts them together) */
	snprintf(files, sizeof(files), trn("%d file checked", "%d files checked", scanFiles), scanFiles);
	snprintf(games, sizeof(games), trn("%d game found", "%d games found", nGames), nGames);
	snprintf(line, sizeof(line), tr("%s, %s"), files, games);
	for (int scr = 0; scr < nScreens; ++scr) look_notice(scr, "Loading games...", line);
	ui_present();
}


static void scan(Config* cfg) {
	free(games);
	games = NULL;
	nGames = capGames = 0;
	char dirs[1024];
	snprintf(dirs, sizeof(dirs), "%s", cfg->romDir);
	char* save;
	nSeenDirs = 0;
	seenOverflow = false;
	scanStart = SDL_GetTicks();
	scanDrawn = 0;
	scanFiles = 0;
	code_cache_load(cfg);
	for (char* d = strtok_r(dirs, ":", &save); d; d = strtok_r(NULL, ":", &save)) {
		scan_dir(cfg, d, 0);
	}
	code_cache_save(cfg);
	sort_games(cfg);
	scanned = true;
	snprintf(scannedRomDir, sizeof(scannedRomDir), "%s", cfg->romDir);
	scannedShowAll = cfg->showAll;
	scannedNameTags = cfg->nameTags;
	fprintf(stderr, "library: %d game(s), %d file(s) in %d folder(s), %llu ms\n", nGames, scanFiles, nSeenDirs,
	        (unsigned long long) (SDL_GetTicks() - scanStart));
}

/* -------------------------------------------------------------- the top screen */

static SDL_Texture* thumbTex[2]; /* the picture kept when it was last played, per view */
static int thumbW = SNES_W, thumbH = SNES_H;
static int thumbFor = -2;
static SDL_Texture* logoTex[2];
static int logoW, logoH;
static bool factState, factSave; /* the game has a resume point; a battery save */

static void free_thumbs(void) {
	ui_free_image(logoTex);
	ui_free_image(thumbTex);
}

static void load_thumbs(Config* cfg, int idx) {
	if (idx == thumbFor) return;
	thumbFor = idx;
	free_thumbs();
	if (idx < 0 || idx >= nGames) return;
	GamePaths gp;
	game_paths(cfg, games[idx].path, &gp);
	factState = file_exists(gp.autoState), factSave = file_exists(gp.sav);
	SDL_Surface* s = SDL_LoadBMP(gp.thumb);
	if (s) {
		thumbW = s->w, thumbH = s->h;
		for (int v = 0; v < nViews; ++v) {
			thumbTex[v] = SDL_CreateTextureFromSurface(views[v].ren, s);
			if (thumbTex[v]) SDL_SetTextureScaleMode(thumbTex[v], SDL_ScaleModeLinear);
		}
		SDL_FreeSurface(s);
	} else {
		ui_load_logo(cfg, games[idx].path, games[idx].code, logoTex, &logoW, &logoH);
	}
}

/* Settings > Games > Show ROM path: a game's full path and file name on a dark
 * band at the bottom of the top screen (the game list's, the pause menu's), up
 * to three lines, broken after a '/' where one is close enough. */
#define PATH_LINES 3
static float path_size(const Config* cfg) {
	static const float size[5] = { 0, 15, 18, 22, 26 };
	return size[SDL_clamp(cfg->romPath, 0, 4)];
}
/* the lines of path at this size on this screen (worked out when one of them changes) */
static int path_lines(int scr, const char* path, float size, char out[PATH_LINES][400]) {
	static char kept[1024], lines[PATH_LINES][400];
	static float keptSize, keptW;
	static int n;
	float w = look_w(scr) - 52;
	if (strcmp(kept, path) || keptSize != size || keptW != w) {
		snprintf(kept, sizeof(kept), "%s", path);
		keptSize = size, keptW = w, n = 0;
		const char* s = path;
		while (*s && n < PATH_LINES) {
			char buf[400];
			size_t len = SDL_min(strlen(s), sizeof(buf) - 8), k = 0, slash = 0;
			bool all = false;
			for (size_t e = 1; e <= len; ++e) {
				if (e < len && ((unsigned char) s[e] & 0xC0) == 0x80) continue; /* (inside a character) */
				snprintf(buf, sizeof(buf), "%.*s", (int) e, s);
				if (k && look_text_w(scr, TF_BODY, size, buf) > w) break;
				k = e;
				if (s[e - 1] == '/' || s[e - 1] == ' ') slash = e;
				all = !s[e];
			}
			if (!all && slash > k / 2 && n < PATH_LINES - 1) k = slash;
			snprintf(lines[n], sizeof(lines[n]), "%.*s", (int) k, s);
			s += k, ++n;
		}
		if (*s && n) /* (more than fits: the last line's end goes) */
			for (size_t l = strlen(lines[n - 1]);;) {
				while (l > 0 && ((unsigned char) lines[n - 1][l] & 0xC0) == 0x80) --l;
				snprintf(lines[n - 1] + l, sizeof(lines[0]) - l, "...");
				if (!l || look_text_w(scr, TF_BODY, size, lines[n - 1]) <= w) break;
				--l;
			}
	}
	memcpy(out, lines, sizeof(lines));
	return n;
}
float library_rom_path_band(const Config* cfg, int scr, const char* path, float y) {
	float size = path_size(cfg);
	if (size <= 0 || !path || !path[0]) return y;
	char line[PATH_LINES][400];
	int n = path_lines(scr, path, size, line);
	float lead = size * 1.25f, top = y - n * lead - 14;
	ui_fill(scr, look_rect(scr, 0, top, look_w(scr), y - top), look_pal()->bar);
	for (int i = 0; i < n; ++i) look_text_raw(scr, TF_BODY, 26, top + 7 + lead * (i + 0.5f), size, line[i], look_pal()->barText, -1, 0);
	return top;
}

/* what the selected game's second screen has, in a few words */
static const char* brief_of(const Profile* p) {
	return !p ? N_("Not for this game") : p->brief ? p->brief : N_("Yes");
}
static const char* about_of(const Profile* p) {
	return p ? p->about[!strcmp(i18n_code(), "es") ? LANG_ES : LANG_EN] : N_("This game plays on one screen, as on a SNES.");
}
static const char* save_of(const Config* cfg) {
	return factState && cfg->autoLoad ? N_("Continues your game") : factSave ? N_("The game's own save") : N_("None yet");
}

static void draw_preview(Config* cfg, int scr, int sel) {
	const LookPal* p = look_pal();
	float w = look_w(scr), h = look_h(scr);
	const GameEntry* g = sel >= 0 && sel < nGames ? &games[sel] : NULL;
	const Profile* prof = g ? game_profile(g->code) : NULL;
	const char* title = !g ? "SNES DS" : prof ? prof->title : g->name;
	if (g) load_thumbs(cfg, sel);
	if (ui_list_strip()) { /* (one display: a strip over the list) */
		look_body(scr);
		look_text_raw(scr, TF_BOLD, 60, h * 0.32f, 150, title, p->text, -1, w - 120);
		if (g) look_text(scr, TF_BODY, 60, h * 0.72f, 100, about_of(prof), p->dim, -1, w - 120);
		return;
	}
	float base = h - (look_colors() ? 24 : 26); /* where the picture's part ends */
	if (look_colors()) {
		ui_fill(scr, (SDL_Rect) { 0, 0, screens[scr].rect.w, screens[scr].rect.h }, p->header);
		ui_fill_round(scr, look_rect(scr, 12, 12, w - 24, h - 24), p->body, look_px(scr, 14));
		look_text_raw(scr, TF_BOLD, 36, 54, 34, title, p->text, -1, w - 72);
	} else {
		look_body(scr);
		ui_fill(scr, look_rect(scr, 0, base, w, 27), p->sel);
		look_header(scr, NULL, NULL);
		look_text_raw(scr, TF_BOLD, 26, LOOK_HEAD / 2, 24, title, p->headerText, -1, w - 52);
	}
	if (!g) {
		look_text(scr, TF_BOLD, w / 2, h / 2 - 18, 30, "No games found", p->text, 0, w - 80);
		look_text_raw(scr, TF_BODY, w / 2, h / 2 + 24, 22, cfg->romDir, p->dim, 0, w - 80);
		return;
	}
	float bottom = library_rom_path_band(cfg, scr, g->path, look_colors() ? h : base);
	bool pic = thumbTex[0] || thumbTex[1], logo = logoTex[0] || logoTex[1];
	const char* facts[3][2] = {
		{ N_("Second screen"), brief_of(prof) }, { N_("Save"), save_of(cfg) }, { N_("Achievements"), ra_enabled() ? N_("On") : N_("Off") }
	};
	if (pic || logo) {
		float x = look_colors() ? 30 : 20, fx = w - 160, fw = SDL_min(436, fx - x - 24), k = SDL_min(fw / 436, (SDL_min(bottom, h - 26) - 92 - 10) / 330);
		fw = 436 * k;
		float fh = 330 * k, y = 92;
		ui_fill_round(scr, look_rect(scr, x, y, fw, fh), p->bar, look_colors() ? look_px(scr, 8) : 0);
		SDL_Rect a = look_rect(scr, x + 6, y + 6, fw - 12, fh - 12);
		if (pic) {
			ui_image(scr, thumbTex, thumbW, thumbH, "stretch", &a);
		} else {
			int lw = a.w * 8 / 10, lh = logoH * lw / SDL_max(1, logoW);
			if (lh > a.h * 8 / 10) lh = a.h * 8 / 10, lw = logoW * lh / SDL_max(1, logoH);
			SDL_Rect b = { a.x + (a.w - lw) / 2, a.y + (a.h - lh) / 2, lw, lh };
			ui_image(scr, logoTex, logoW, logoH, "stretch", &b);
		}
		float room = w - fx - (look_colors() ? 24 : 14), fy = 96, step = SDL_min(116, (bottom - 96) / 3);
		for (int i = 0; i < 3; ++i, fy += step) {
			look_text(scr, TF_SEMI, fx, fy + 11, 19, facts[i][0], p->dim, -1, room);
			/* (as large as its three lines and longest word allow) */
			float size = 23;
			while (size > 15 && look_wrap(scr, TF_BOLD, 0, 0, room, size, facts[i][1], p->text, false) > SDL_min(94, step - 24)) size -= 1;
			look_wrap(scr, TF_BOLD, fx, fy + 21, room, size, facts[i][1], p->text, true);
		}
		return;
	}
	/* never played: what there is to know, in words */
	float x = look_colors() ? 36 : 26, y = 92;
	y = look_wrap(scr, TF_BODY, x, y, w - x * 2, 24, about_of(prof), p->text, true) + 24;
	for (int i = 0; i < 3 && y < bottom - 40; ++i, y += 46) {
		look_text(scr, TF_SEMI, x, y + 16, 22, facts[i][0], p->dim, -1, 190);
		look_text(scr, TF_BOLD, x + 206, y + 16, 24, facts[i][1], p->text, -1, w - x * 2 - 206);
	}
	if (y < bottom - 40) look_text(scr, TF_BODY, x, y + 16, 22, N_("Not played yet: its picture comes here after the first time."), p->dim, -1, w - x * 2);
}

/* -------------------------------------------------------------- the list
 * Names, or a grid of logos two or three columns wide (Settings > Games >
 * Game list: library_view in <state_dir>/library.cfg). */
static int viewCols = 1; /* 1: the names; 2 or 3: that many columns of logos */
static LookList gameList;
static int gridTop;      /* the grid's first row on screen */

static int grid_rows(void) { return viewCols == 3 ? 4 : 3; }
static bool tile_rect(int scr, int i, SDL_Rect* r) {
	int row = i / viewCols - gridTop, col = i % viewCols, rows = grid_rows();
	if (row < 0 || row >= rows) return false;
	float w = (look_w(scr) - 24 - 10 * (viewCols - 1)) / viewCols, h = (look_h(scr) - LOOK_HEAD - LOOK_BAR - 10 * (rows + 1)) / rows;
	*r = look_rect(scr, 12 + col * (w + 10), LOOK_HEAD + 10 + row * (h + 10), w, h);
	return true;
}
static int grid_most(void) { return SDL_max(0, (nGames + viewCols - 1) / viewCols - grid_rows()); }

static void list_keep(int scr) {
	if (gameList.sel < 0) return;
	look_keep(scr, &gameList);
	int row = gameList.sel / viewCols;
	gridTop = SDL_clamp(gridTop, row - grid_rows() + 1, row);
	gridTop = SDL_clamp(gridTop, 0, grid_most());
}
static void list_reset(int scr, int sel) {
	memset(&gameList, 0, sizeof(gameList));
	gameList.n = nGames, gameList.sel = sel;
	gridTop = 0;
	list_keep(scr);
}

/* The grids' logos, loaded on first sight and reloaded when a new one is extracted: a slot per game,
 * game i in slot i % TILE_SLOTS, so a big library (show_all) keeps no more than that many loaded. A
 * screen shows a dozen tiles at most, so the games on it never share a slot. */
#define TILE_SLOTS 256
static SDL_Texture* tileLogo[TILE_SLOTS][2];
static int tileLogoW[TILE_SLOTS], tileLogoH[TILE_SLOTS];
static bool tileTried[TILE_SLOTS];
static int tileGame[TILE_SLOTS];        /* the game whose logo the slot holds (when tileTried) */

static void free_tiles(void) {
	for (int i = 0; i < TILE_SLOTS; ++i) {
		ui_free_image(tileLogo[i]);
		tileTried[i] = false;
	}
}

/* game i's slot, emptied first if it held another game's logo */
static int tile_slot(int i) {
	int s = i % TILE_SLOTS;
	if (tileTried[s] && tileGame[s] != i) {
		ui_free_image(tileLogo[s]);
		tileTried[s] = false;
	}
	return s;
}

static void set_view(const Config* cfg) {
	viewCols = !strcmp(cfg->libraryView, "grid3") ? 3 : !strcmp(cfg->libraryView, "grid") ? 2 : 1;
}

/* library.cfg: the game list's own settings. */
static void save_library_cfg(const Config* cfg) {
	char file[1100];
	snprintf(file, sizeof(file), "%s/library.cfg", cfg->stateDir);
	FILE* f = atomic_open(file);
	if (!f) return;
	fprintf(f, "# written by the game list\nlibrary_view = %s\nlibrary_sort = %s\n", cfg->libraryView, sortMode == 1 ? "recent" : "alpha");
	fprintf(f, "show_rom_path = %d\n", SDL_clamp(cfg->romPath, 0, 4));
	atomic_close(f, file, true);
}

/* The list made again in its new order, the selection staying on its game. */
static int resort(const Config* cfg, int sel) {
	char keep[1024] = "";
	if (sel >= 0 && sel < nGames) snprintf(keep, sizeof(keep), "%s", games[sel].path);
	sort_games(cfg);
	free_tiles();
	thumbFor = -2;
	for (int i = 0; i < nGames; ++i)
		if (!strcmp(games[i].path, keep)) return i;
	return nGames ? 0 : -1;
}

static int set_sort(Config* cfg, int mode, int sel) {
	sortMode = mode;
	snprintf(cfg->librarySort, sizeof(cfg->librarySort), "%s", mode == 1 ? "recent" : "alpha");
	save_library_cfg(cfg);
	return resort(cfg, sel);
}

static int toggle_fav(const Config* cfg, int sel) {
	Mark* m = mark_find(games[sel].path, true);
	m->fav = !m->fav;
	marks_save(cfg);
	return resort(cfg, sel);
}

/* Can SNES DS write where it keeps its files (states, screenshots)?
 * Checked once a run; when it can't, the game list's header says so
 * instead of everything failing quietly. */
static char storageMsg[256];
static void storage_check(const Config* cfg) {
	static bool checked;
	if (checked) return;
	checked = true;
	char path[1100];
	mkdirs(cfg->stateDir);
	snprintf(path, sizeof(path), "%s/.write-test", cfg->stateDir);
	FILE* f = fopen(path, "w");
	bool ok = f && fputs("ok\n", f) >= 0;
	if (f && fclose(f) != 0) ok = false;
	remove(path);
	/* the data folder couldn't be reached or moved to (paths.c) */
	if (ok && data_dir_note()[0]) snprintf(storageMsg, sizeof(storageMsg), "%s", data_dir_note());
	if (ok) return;
	fprintf(stderr, "storage: can't write in %s\n", cfg->stateDir);
	snprintf(storageMsg, sizeof(storageMsg), tr("Can't save files here: no states or screenshots"));
}

static void draw_tile(Config* cfg, int scr, int i, SDL_Rect t) {
	const LookPal* p = look_pal();
	bool on = i == gameList.sel;
	look_box(scr, t, on ? p->sel : p->header);
	SDL_Color ink = on ? p->selText : p->headerText;
	int s = tile_slot(i), pad = look_px(scr, 12);
	if (!tileTried[s]) {
		tileTried[s] = true;
		tileGame[s] = i;
		ui_load_logo(cfg, games[i].path, games[i].code, tileLogo[s], &tileLogoW[s], &tileLogoH[s]);
	}
	SDL_Rect in = { t.x + pad, t.y + pad, t.w - pad * 2, t.h - pad * 2 };
	if (tileLogo[s][0] || tileLogo[s][1]) {
		/* the logo, as large as fits, keeping its shape */
		int w = in.w, h = tileLogoH[s] * in.w / SDL_max(1, tileLogoW[s]);
		if (h > in.h) h = in.h, w = tileLogoW[s] * in.h / SDL_max(1, tileLogoH[s]);
		SDL_Rect a = { in.x + (in.w - w) / 2, in.y + (in.h - h) / 2, w, h };
		ui_image(scr, tileLogo[s], tileLogoW[s], tileLogoH[s], "stretch", &a);
	} else {
		ui_title_block(scr, in, games[i].name, look_px(scr, 17), ink);
	}
	if (games[i].fav) {
		int d = look_px(scr, 20), m = look_px(scr, 6);
		ui_shape(scr, SHAPE_STAR, (SDL_Rect) { t.x + t.w - d - m, t.y + m, d, d }, ink, 0);
	}
}

static void draw_list(Config* cfg, int scr) {
	const LookPal* p = look_pal();
	look_body(scr);
	/* (a message from the game just left, such as "Couldn't load the game", or the start looked ignored) */
	const char* msg = look_message_now() ? look_message_now() : ui_osd_text();
	static const char* const sorts[2] = { N_("A to Z"), N_("Recently played") };
	look_header(scr, storageMsg[0] ? storageMsg : "SNES DS", nGames ? sorts[sortMode] : NULL);
	if (!nGames) {
		float w = look_w(scr), y = LOOK_HEAD + (look_h(scr) - LOOK_HEAD - LOOK_BAR) / 2;
		look_text(scr, TF_BOLD, w / 2, y - 60, 28, cfg->showAll ? "No SNES games in" : "No supported games in", p->text, 0, w - 52);
		look_text_raw(scr, TF_BODY, w / 2, y - 16, 24, cfg->romDir, p->text, 0, w - 52);
		if (!cfg->showAll) {
			look_text(scr, TF_BODY, w / 2, y + 40, 22, "Only games with a second screen are listed.", p->dim, 0, w - 52);
			look_text(scr, TF_BODY, w / 2, y + 72, 22, N_("Settings > Games > Games shown lists them all."), p->dim, 0, w - 52);
		}
		static const LookHint h[] = { { LG_START, "Settings" }, { LG_B, N_("Exit") } };
		look_bar(scr, h, 2, msg);
		return;
	}
	if (viewCols == 1) {
		for (int i = gameList.top; i < nGames && i < gameList.top + look_vis(scr); ++i)
			look_row(scr, &gameList, i, &(LookRow) { .label = games[i].name, .raw = true, .action = "Play", .star = games[i].fav });
		look_scrollbar(scr, &gameList);
		static const LookHint h[] = { { LG_X, N_("Favorite") }, { LG_Y, N_("Sort") }, { LG_B, N_("Exit") }, { LG_START, "Settings" } };
		look_bar(scr, h, 4, msg);
	} else {
		SDL_Rect t;
		for (int i = gridTop * viewCols; i < nGames && tile_rect(scr, i, &t); ++i) draw_tile(cfg, scr, i, t);
		if (grid_most()) {
			float h = look_h(scr) - LOOK_HEAD - LOOK_BAR - 8, rows = (nGames + viewCols - 1) / viewCols, bh = SDL_max(28, h * grid_rows() / rows);
			ui_fill(scr, look_rect(scr, look_w(scr) - 9, LOOK_HEAD + 4 + (h - bh) * gridTop / grid_most(), 6, bh), p->dim);
		}
		static const LookHint h[] = { { LG_A, "Play" }, { LG_X, N_("Favorite") }, { LG_Y, N_("Sort") }, { LG_B, N_("Exit") }, { LG_START, "Settings" } };
		look_bar(scr, h, 5, msg);
	}
}

/* ------------------------------------------------------------ settings
 * A page of categories, each a page of rows. Most rows are config.c's
 * settings, in the pause menu's order; a change is kept in states/prefs.cfg,
 * for all games (a game's own values are for the pause menu). The others
 * (their ids start with '@') are below. */
enum { SP_HOME = -1, SP_GAMES, SP_DISPLAY, SP_CONTROLS, SP_SPEED, SP_SYSTEM, SP_ABOUT, SP_COUNT };
static const struct {
	const char* name;
	const char* note;
} setPages[SP_COUNT] = {
	{ N_("Games"), N_("Which games are listed and how, and what happens when one starts and ends.") },
	{ N_("Display"), N_("The menus' look, the size of the pictures, shaders, the two screens and the map.") },
	{ N_("Controls"), N_("What each button does, the hotkeys and the left stick.") },
	{ N_("Speed and sound"), N_("Fast forward, rewind, and what keeps the picture and the sound smooth.") },
	{ N_("System"), N_("The language, BananaOS's game list, and starting over.") },
	{ N_("About SNES DS"), N_("The version, and whose work it is made from.") },
};
static const struct {
	const char *id, *label, *note;
} ownRows[] = {
	{ "@rompath", N_("Show ROM path"), N_("The game's folder and file name at the bottom of the top screen, on the game list and in the pause menu, in four sizes.") },
	{ "@map", N_("Map buttons"), N_("Sets which of this device's buttons does what.") },
	{ "@hotkeys", N_("Hotkeys"), N_("Sets the shortcuts: the hotkey button held with another.") },
	{ "@banana", N_("Start from BananaOS's list"), N_("Games with a second screen start in SNES DS when picked in BananaOS's own Super Nintendo list. "
	                                                   "All others keep starting in its usual emulator. Restart BananaOS after switching this.") },
	{ "@report", N_("Bug report"), N_("Makes one file with the last logs, the settings, the version and the device, on the SD card in snes-dual/reports. Nothing is sent. To add pictures of a game, make it from that game's pause menu.") },
	{ "@reset", N_("Reset settings"), N_("Puts every setting back to how it started. The games' own settings, saves and states stay.") },
	{ "@delete", N_("Delete games' own settings"), N_("What was changed for one game only is forgotten, for every game. Saves and states stay.") },
	{ "@version", N_("Version"), N_("A SNES emulator for handhelds with two screens. Free software under the GNU GPL, version 3: the source code is free to use, study, share and change.") },
	{ "@gbads", N_("Made from"), N_("SNES DS is made from GBA DS by kyannon and contributors: its settings, achievements, BananaOS support and much more. Licence: GPL-3.0.") },
	{ "@snesds", N_("Second screens"), N_("The way a game's map and HUD get to the second screen, and most games' support, come from SNES-DS by lunasvalle02-design, a project of its own. Licence: GPL-3.0 or later.") },
	{ "@core", N_("SNES core"), N_("The SNES itself is emulated by LakeSnes, by angelo_wf and contributors. Licence: MIT.") },
	{ "@ra", N_("Achievements"), N_("By rcheevos, from the RetroAchievements team. Licence: MIT.") },
	{ "@shader", N_("Scaling"), N_("Sharp-Shimmerless by Woohyun Kang. Licence: CC0.") },
	{ "@font", N_("Lettering"), N_("Barlow by Jeremy Tribby, Jost by indestructible type and Noto by Google. Licence: SIL Open Font License.") },
};
#define OWN_ROWS ((int) (sizeof(ownRows) / sizeof(*ownRows)))
static int own_row(const char* id) {
	for (int i = 0; i < OWN_ROWS; ++i)
		if (!strcmp(ownRows[i].id, id)) return i;
	return 0;
}

#define SET_ROWS 24
static int setPage = SP_HOME;
static LookList setList, setHomeList;
static const char* setIds[SET_ROWS];
static int setArmed = -1;  /* the row that asked "are you sure?" */
static bool setRescan;     /* the games shown changed: list them again */

static void page_add(const char* id) {
	const char* k = id;
	if (!strcmp(k, "performance") && !clocks_available()) return;
	if ((!strcmp(k, "single_layout") || !strcmp(k, "single_size")) && !ui_one_display()) return;
	if (!strcmp(k, "screen_match") && !ui_screens_differ()) return;
	if (setPage == SP_SPEED && (!strcmp(k, "save_on_quit") || !strcmp(k, "auto_load"))) return; /* (under Games) */
	if (setList.n < SET_ROWS) setIds[setList.n++] = id;
}
static void page_open(int page) {
	static const char* const gamesPage[] = { "show_all", "library_view", "name_tags", "save_on_quit", "auto_load", "quick_bar_hint", "@rompath", NULL };
	static const char* const aboutPage[] = { "@version", "@gbads", "@snesds", "@core", "@ra", "@shader", "@font", NULL };
	setPage = page;
	setArmed = -1;
	look_message("");
	memset(&setList, 0, sizeof(setList));
	if (page == SP_HOME) {
		setHomeList.n = SP_COUNT;
		return;
	}
	if (page == SP_CONTROLS) page_add("@map"), page_add("@hotkeys");
	if (page == SP_SYSTEM) {
		page_add("language");
		if (banana_present()) page_add("@banana");
#ifdef SNESDUAL_RECORDER
		page_add("record_play");
#endif
		page_add("@report"), page_add("@reset"), page_add("@delete");
		return;
	}
	const char* const* keys = page == SP_GAMES ? gamesPage : page == SP_ABOUT ? aboutPage
	                          : config_page(page == SP_DISPLAY ? CP_DISPLAY : page == SP_CONTROLS ? CP_CONTROLS : CP_SPEED);
	for (; *keys; ++keys) page_add(*keys);
	if (page == SP_DISPLAY) page_add("one_screen");
}

static bool row_acts(const char* id) { return !strcmp(id, "@map") || !strcmp(id, "@hotkeys") || !strcmp(id, "@report") || !strcmp(id, "@reset") || !strcmp(id, "@delete"); }

static void draw_settings(const Config* cfg, int scr) {
	look_body(scr);
	const char* msg = look_message_now();
	if (setPage == SP_HOME) {
		look_header(scr, "Settings", NULL);
		for (int i = 0; i < SP_COUNT; ++i) look_row(scr, &setHomeList, i, &(LookRow) { .label = setPages[i].name, .action = N_("Open") });
		look_scrollbar(scr, &setHomeList);
		static const LookHint h[] = { { LG_PAD, N_("Move") }, { LG_A, N_("Open") }, { LG_B, "Back" } };
		look_bar(scr, h, 3, msg);
		return;
	}
	look_header(scr, setPages[setPage].name, NULL);
	if (setList.sel != setArmed) setArmed = -1; /* (moved off the row: no longer asked) */
	for (int i = 0; i < setList.n; ++i) {
		const char* id = setIds[i];
		char val[80] = "";
		LookRow r = { .value = val };
		bool armed = setArmed == i;
		if (id[0] != '@') {
			const Setting* st = config_setting(id);
			config_setting_text(cfg, st, val, sizeof(val));
			r.label = st->label, r.arrows = true;
		} else {
			r.label = ownRows[own_row(id)].label;
			if (!strcmp(id, "@rompath")) {
				r.arrows = true;
				if (cfg->romPath) snprintf(val, sizeof(val), tr("Size %d"), cfg->romPath);
				else r.value = "Off";
			} else if (!strcmp(id, "@banana")) {
				r.value = banana_integration_on() ? "On" : "Off", r.arrows = true;
			} else if (!strcmp(id, "@reset") || !strcmp(id, "@delete")) {
				r.action = armed ? N_("Yes") : !strcmp(id, "@reset") ? "Reset" : N_("Delete");
				if (armed) r.value = N_("Are you sure?");
			} else if (row_acts(id)) {
				r.action = !strcmp(id, "@report") ? N_("Make") : N_("Open");
			} else {
				r.value = !strcmp(id, "@version") ? SNESDUAL_VERSION : !strcmp(id, "@gbads") ? "GBA DS" : !strcmp(id, "@snesds") ? "SNES-DS" : !strcmp(id, "@core") ? "LakeSnes"
				          : !strcmp(id, "@ra") ? "rcheevos" : !strcmp(id, "@shader") ? "Sharp-Shimmerless" : "Barlow";
			}
		}
		look_row(scr, &setList, i, &r);
	}
	look_scrollbar(scr, &setList);
	if (setPage == SP_ABOUT) {
		static const LookHint h[] = { { LG_PAD, N_("Move") }, { LG_B, "Back" } };
		look_bar(scr, h, 2, msg);
	} else if (row_acts(setIds[setList.sel])) {
		LookHint h[] = { { LG_PAD, N_("Move") }, { LG_A, N_("Choose") }, { LG_B, setArmed >= 0 ? "Cancel" : "Back" } };
		look_bar(scr, h, 3, msg);
	} else {
		static const LookHint h[] = { { LG_PAD, N_("Move and change") }, { LG_B, "Back" } };
		look_bar(scr, h, 2, msg);
	}
}

/* the top screen meanwhile: the row in full, and what it does */
static void draw_settings_top(const Config* cfg, int scr) {
	const LookPal* p = look_pal();
	float w = look_w(scr), h = look_h(scr);
	const char *title, *note;
	if (setPage == SP_HOME) {
		title = setPages[setHomeList.sel].name, note = setPages[setHomeList.sel].note;
	} else if (setIds[setList.sel][0] == '@') {
		title = ownRows[own_row(setIds[setList.sel])].label, note = ownRows[own_row(setIds[setList.sel])].note;
	} else {
		const Setting* st = config_setting(setIds[setList.sel]);
		title = st->label, note = st->note;
		if (!strcmp(st->key, "lcd_strength")) note = N_("How dark the grid, scanlines, LCD and CRT patterns are. The other shaders have no pattern.");
	}
	if (setPage == SP_DISPLAY && !strncmp(setIds[setList.sel], "overlay", 7)) {
		/* as a game would have it, the words where its picture goes */
		SDL_Rect a = ui_image_rect(scr, SNES_W, SNES_H, cfg->scale);
		if (strcmp(cfg->overlay, "off") && !overlay_room(scr, SNES_W, SNES_H, cfg->scale) && !overlay_own_file(scr, cfg->scale))
			note = N_("The picture fills this screen, so there is no room for an overlay. Choose Square pixels or Whole number as the Picture size.");
		ui_fill(scr, (SDL_Rect) { 0, 0, screens[scr].rect.w, screens[scr].rect.h }, (SDL_Color) { 0, 0, 0, 255 });
		ui_fill(scr, a, p->bar);
		overlay_draw(scr, SNES_W, SNES_H, cfg->scale);
		float u = look_u(scr), x = a.x / u + 26, tw = a.w / u - 52;
		look_text(scr, TF_BOLD, x, 116, 34, title, p->barText, -1, tw);
		look_wrap(scr, TF_BODY, x, 150, tw, 26, note, p->barText, true);
		return;
	}
	look_body(scr);
	look_header(scr, "SNES DS", "Settings");
	if (!look_colors()) ui_fill(scr, look_rect(scr, 0, h - 26, w, 27), p->sel);
	look_text(scr, TF_BOLD, 26, 116, 34, title, p->text, -1, w - 52);
	if (note) look_wrap(scr, TF_BODY, 26, 150, w - 52, 26, note, p->text, true);
}

/* a setting changed in the menu: kept in prefs.cfg (for all games) and put to use */
static void setting_changed(Config* cfg, const Setting* st) {
	char lines[2][2][SETTING_TEXT];
	const char* kv[2][2];
	int n = config_setting_lines(cfg, st, lines);
	for (int i = 0; i < n; ++i) kv[i][0] = lines[i][0], kv[i][1] = lines[i][1];
	fprintf(stderr, "setting: %s = %s (all games)\n", lines[0][0], lines[0][1]);
	if (!strcmp(st->key, "library_view")) { /* (library.cfg's) */
		set_view(cfg);
		save_library_cfg(cfg);
		return;
	}
	char path[1100];
	mkdirs(cfg->stateDir);
	snprintf(path, sizeof(path), "%s/prefs.cfg", cfg->stateDir);
	config_kv_update(path, "# written by snes-dual's menus; overrides snes-dual.cfg", n, kv);
	if (!strcmp(st->key, "performance")) clocks_set(cfg->perfMax);
	if (!strcmp(st->key, "language")) i18n_set(cfg->language), ui_language_changed();
	if (!strcmp(st->key, "look")) look_set(cfg->look);
	if (!strcmp(st->key, "overlay")) overlay_forget();
	if (!strncmp(st->key, "brightness_", 11)) ui_brightness(cfg->brightTop, cfg->brightBottom);
	if (!strcmp(st->key, "show_all") || !strcmp(st->key, "name_tags")) setRescan = true;
	if (!strcmp(st->key, "screen_match") || !strcmp(st->key, "screen_placement")) ui_layout_pictures();
	if (!strcmp(st->key, "single_layout") || !strcmp(st->key, "single_size")) ui_layout();
}

static int reset_settings(Config* cfg) {
	Config def;
	config_defaults(&def);
	const char* keys[200];
	char names[200][40];
	int n = 0;
	for (int i = 0; i < config_setting_count() && n < 200; ++i) {
		const Setting* st = config_setting_at(i);
		config_setting_copy(cfg, &def, st);
		snprintf(names[n], sizeof(names[n]), "%s", st->key);
		keys[n] = names[n];
		++n;
	}
	char path[1100];
	snprintf(path, sizeof(path), "%s/prefs.cfg", cfg->stateDir);
	config_kv_remove(path, n, keys);
	look_set(cfg->look);
	set_view(cfg);
	save_library_cfg(cfg);
	i18n_set(cfg->language);
	ui_language_changed();
	ui_brightness(cfg->brightTop, cfg->brightBottom);
	clocks_set(cfg->perfMax);
	ui_layout_pictures();
	setRescan = true;
	return n;
}

static int delete_game_settings(const Config* cfg) {
	static const char* const keep[] = { "prefs.cfg", "library.cfg", "hotkeys.cfg" };
	DIR* d = opendir(cfg->stateDir);
	if (!d) return 0;
	int n = 0;
	struct dirent* e;
	while ((e = readdir(d))) {
		size_t len = strlen(e->d_name);
		if (len < 5 || strcmp(e->d_name + len - 4, ".cfg")) continue;
		bool kept = false;
		for (size_t i = 0; i < sizeof(keep) / sizeof(*keep); ++i) kept |= !strcmp(e->d_name, keep[i]);
		if (kept) continue;
		char path[1400];
		snprintf(path, sizeof(path), "%s/%s", cfg->stateDir, e->d_name);
		if (remove(path) == 0) ++n;
	}
	closedir(d);
	return n;
}

/* row i of the page chosen (dir 0: A or a tap) or stepped left or right */
static void settings_press(Config* cfg, int i, int dir) {
	if (setPage == SP_HOME) {
		if (!dir) page_open(i);
		return;
	}
	const char* id = setIds[i];
	if (id[0] != '@') {
		const Setting* st = config_setting(id);
		if (config_setting_step(cfg, st, dir ? dir : 1)) setting_changed(cfg, st);
		return;
	}
	look_message("");
	if (!strcmp(id, "@rompath")) {
		cfg->romPath = (SDL_clamp(cfg->romPath, 0, 4) + (dir < 0 ? 4 : 1)) % 5;
		save_library_cfg(cfg);
		fprintf(stderr, "library: ROM path %d\n", cfg->romPath);
	} else if (!strcmp(id, "@banana")) {
		char msg[240] = "";
		banana_integration_set(!banana_integration_on(), msg, sizeof(msg));
		if (msg[0]) look_message(msg);
	} else if (dir) {
		return; /* (the others are chosen with A) */
	} else if (!strcmp(id, "@map")) {
		mapper_run(cfg);
	} else if (!strcmp(id, "@hotkeys")) {
		hotkeys_run(cfg);
	} else if (!strcmp(id, "@report")) {
		char out[200], msg[300];
		if (report_make(cfg, NULL, NULL, NULL, 0, out, sizeof(out))) snprintf(msg, sizeof(msg), tr("Report made: %s"), out);
		else snprintf(msg, sizeof(msg), "%s", tr("The report couldn't be written."));
		look_message(msg);
	} else if (!strcmp(id, "@reset") || !strcmp(id, "@delete")) {
		if (setArmed != i) {
			setArmed = i;
			return;
		}
		setArmed = -1;
		if (!strcmp(id, "@reset")) {
			int n = reset_settings(cfg);
			look_message(tr("Settings are back to their defaults."));
			fprintf(stderr, "settings: reset to defaults (%d settings)\n", n);
		} else {
			int n = delete_game_settings(cfg);
			char msg[200];
			snprintf(msg, sizeof(msg), n == 0 ? tr("No game has settings of its own."): n == 1 ? tr("Deleted the settings of 1 game."): tr("Deleted the settings of %d games."), n);
			look_message(msg);
			fprintf(stderr, "settings: deleted %d per-game settings files\n", n);
		}
	}
}

/* HOME held as the list opened (the close-game hotkey, HOME + B): letting go of it isn't a press
 * here, or it would quit SNES DS (or back out of a screen) the moment a game closed. */
static bool homeCarried;
static bool home_released(void) {
	return btn_released(B_HOME) && !homeCarried;
}

/* a held direction repeats: true on the frame it goes down, then every 4th once held for 20 */
static bool key_repeat(int b) {
	static int frames[B_COUNT];
	frames[b] = btnNow[b] ? frames[b] + 1 : 0;
	return frames[b] == 1 || (frames[b] > 20 && frames[b] % 4 == 0);
}

/* one frame of input for Settings; false when it should close */
static bool settings_input(Config* cfg, int scr) {
	LookList* l = setPage == SP_HOME ? &setHomeList : &setList;
	if (key_repeat(B_DOWN)) look_move(scr, l, 1);
	if (key_repeat(B_UP)) look_move(scr, l, -1);
	bool left = key_repeat(B_LEFT), right = key_repeat(B_RIGHT);
	if (left || right) settings_press(cfg, l->sel, left ? -1 : 1);
	else if (btn_pressed(B_A)) settings_press(cfg, l->sel, 0);
	else if (btn_pressed(B_START) || btn_pressed(B_SELECT)) return false;
	else if (btn_pressed(B_B) || home_released()) {
		if (setPage == SP_HOME) return false;
		if (setArmed >= 0) setArmed = -1;
		else page_open(SP_HOME);
	}
	Pointer pt;
	while (ui_next_pointer(&pt)) {
		if (pt.screen != scr || look_bar_touch(&pt)) continue;
		int side, i = look_list_touch(setPage == SP_HOME ? &setHomeList : &setList, &pt, &side);
		if (i < 0) continue;
		/* what a tap changes is selected first */
		if (setPage != SP_HOME && !setList.onSelected && strcmp(setIds[i], "@map") && strcmp(setIds[i], "@hotkeys")) continue;
		settings_press(cfg, i, side);
	}
	return true;
}

/* ---- the first-run language question ----
 * A first install asks which language the menus are in before the game list
 * (or, launched straight into a game, before the first pause menu): a
 * system can report a language its player doesn't read (the RG DS Plus's
 * stock OS says Chinese), and then the Language row is in that language too.
 * The top screen says "Language" in every language; the touch screen lists
 * Automatic (with the system's language), English and every catalogue by its
 * own name. language_asked = 1 in prefs.cfg once one is chosen.
 * SNESDUAL_LANG_ASK=0 / 1 in the environment decides it for a test. */
bool library_language_ask_built(void) {
	const char* env = getenv("SNESDUAL_LANG_ASK");
	return !(env && env[0] == '0');
}

#define LA_MAX 24
typedef struct {
	const char* code[LA_MAX]; /* Automatic, English, then the catalogues */
	int lang[LA_MAX];         /* index into i18nLangs (-1: Automatic, English) */
	LookList list;
} LangAsk;

/* "Language" in every language, a line at a time across the screen */
static void la_draw_top(int scr) {
	const LookPal* p = look_pal();
	float w = look_w(scr), h = look_h(scr);
	const char* words[LA_MAX];
	int nw = 0;
	words[nw++] = "Language";
	for (int i = 0; i < i18nLangCount && nw < LA_MAX; ++i) {
		if (i18nLangs[i].status == I18N_TEST) continue;
		const char* t = i18n_tr_in(i18nLangs[i].code, "Language");
		bool dup = false;
		for (int k = 0; k < nw; ++k) dup |= !strcmp(words[k], t);
		if (!dup) words[nw++] = t;
	}
	look_body(scr);
	look_header(scr, "SNES DS", NULL);
	if (!look_colors()) ui_fill(scr, look_rect(scr, 0, h - 26, w, 27), p->sel);
	const char* here = tr("Language");
	float y = 116, size = 34, gap = 30, cap = size * 0.7f;
	(void) cap;
	for (int k = 0; k < nw;) {
		int end = k;
		float lw = 0;
		while (end < nw) {
			float ww = look_text_w(scr, TF_BOLD, size, words[end]) + (end > k ? gap : 0);
			if (end > k && lw + ww > w - 52) break;
			lw += ww, ++end;
		}
		float x = 26;
		for (; k < end; ++k) {
			bool on = !strcmp(words[k], here);
			look_text_raw(scr, TF_BOLD, x, y, size, words[k], on ? p->text : p->dim, -1, 0);
			x += look_text_w(scr, TF_BOLD, size, words[k]) + gap;
		}
		y += size * 1.5f;
	}
	y += 14;
	y = look_wrap(scr, TF_BODY, 26, y, w - 52, 26, N_("Choose the language for SNES DS's menus."), p->text, true);
	look_wrap(scr, TF_BODY, 26, y, w - 52, 22, N_("You can change it later in Settings > System."), p->dim, true);
}

static void la_draw_list(int scr, const LangAsk* a) {
	look_body(scr);
	look_header(scr, "Language", NULL);
	for (int i = 0; i < a->list.n; ++i) {
		char sys[120];
		const I18nLang* L = a->lang[i] >= 0 ? &i18nLangs[a->lang[i]] : NULL;
		LookRow r = { .label = L ? L->autonym : i ? "English" : tr("Automatic"), .raw = true, .action = N_("Choose") };
		if (i == 0) {
			int s = i18n_system_index();
			snprintf(sys, sizeof(sys), tr("System: %s"), s >= 0 ? i18nLangs[s].autonym : "English");
			r.value = sys;
		}
		look_row(scr, &a->list, i, &r);
	}
	look_scrollbar(scr, &a->list);
	static const LookHint h[] = { { LG_PAD, N_("Move") }, { LG_A, N_("Choose") } };
	look_bar(scr, h, 2, NULL);
}

/* Asks, until the player chooses (prefs.cfg: language, language_asked = 1). */
void library_language_ask(Config* cfg) {
	LangAsk a;
	memset(&a, 0, sizeof(a));
	int n = 0;
	a.code[n] = "auto", a.lang[n++] = -1;
	a.code[n] = "en", a.lang[n++] = -1;
	for (int i = 0; i < i18nLangCount && n < LA_MAX - 1; ++i) {
		if (i18nLangs[i].status == I18N_TEST) continue;
		a.code[n] = i18nLangs[i].code, a.lang[n++] = i;
	}
	a.list.n = n;
	for (int i = 0; i < n; ++i)
		if (!strcmp(a.code[i], cfg->language)) a.list.sel = i;
	fprintf(stderr, "language: asking (first run), now %s (%s)\n", cfg->language, i18n_code());

	int chosen = -1;
	bool waitRelease = true;
	Uint32 releasedAt = 0;
	enum UiFace faceWas = ui_face_now();
	ui_face(UI_FACE_MENU); /* (a menu, over the whole of one display) */
	look_keep(ui_touch_screen(), &a.list);
	while (chosen < 0) {
		if (!ui_events()) break;
		ui_tick();
		ui_read_buttons();
		Uint32 now = SDL_GetTicks();
		int scr = ui_touch_screen(), top = ui_other_screen();
		Pointer pt;
		while (ui_next_pointer(&pt)) {
			if (pt.screen != scr || look_bar_touch(&pt)) continue;
			int side, i = look_list_touch(&a.list, &pt, &side);
			if (i >= 0) chosen = i;
		}
		if (waitRelease) {
			bool any = false;
			for (int b = 0; b < B_COUNT; ++b) any |= btnNow[b];
			if (any) releasedAt = 0;
			else if (!releasedAt) releasedAt = now;
			if (releasedAt && now - releasedAt > 150) waitRelease = false;
		} else {
			if (key_repeat(B_UP)) look_move(scr, &a.list, -1);
			if (key_repeat(B_DOWN)) look_move(scr, &a.list, 1);
			if (btn_pressed(B_A) || btn_pressed(B_START)) chosen = a.list.sel;
		}
		ui_clear();
		if (top != scr) la_draw_top(top);
		la_draw_list(scr, &a);
		ui_present();
		SDL_Delay(15);
	}
	ui_face(faceWas);
	if (chosen < 0) return; /* (the app closed: asked again next time) */
	snprintf(cfg->language, sizeof(cfg->language), "%s", a.code[chosen]);
	cfg->languageAsked = true;
	i18n_set(cfg->language);
	ui_language_changed();
	char path[1100];
	mkdirs(cfg->stateDir);
	snprintf(path, sizeof(path), "%s/prefs.cfg", cfg->stateDir);
	const char* kv[2][2] = { { "language", cfg->language }, { "language_asked", "1" } };
	config_kv_update(path, "# written by snes-dual's menus; overrides snes-dual.cfg", 2, kv);
	fprintf(stderr, "language: kept %s (%s)\n", cfg->language, i18n_code());
	/* the press that kept it shouldn't do anything after */
	ui_read_buttons();
	ui_read_buttons();
}


/* the games listed again (another folder, or which ones are shown) */
static void list_again(Config* cfg) {
	setRescan = false;
	free_thumbs();
	free_tiles();
	scan(cfg);
	thumbFor = -2;
}

bool library_run(Config* cfg, char* outPath, size_t outSize) {
	overlay_setup(cfg, NULL);
	double tLib = trace_ms();
	trace("library: opening the game list");
	if (!cfg->languageAsked) library_language_ask(cfg); /* (a first install) */
	storage_check(cfg);
	sortMode = !strcmp(cfg->librarySort, "recent") ? 1 : 0;

	/* the last game played (reselected) */
	char lastFile[1100], last[1024] = "";
	snprintf(lastFile, sizeof(lastFile), "%s/last_game.txt", cfg->stateDir);
	FILE* f = fopen(lastFile, "r");
	if (f) {
		if (fgets(last, sizeof(last), f)) last[strcspn(last, "\n")] = 0;
		fclose(f);
	}

	/* The library is read at start, and again when a ROM folder has changed */
	if (library_changed(cfg)) {
		trace("library: scanning the ROM folders");
		scan(cfg);
		trace_since("library: scan done", tLib);
	} else {
		fprintf(stderr, "library: %d game(s), folders unchanged\n", nGames);
		sort_games(cfg); /* (a game just played comes first in Recently played) */
		free_tiles();
		trace_since("library: list kept (folders unchanged)", tLib);
	}
	thumbFor = -2;
	/* the logos not made yet, one after the other while the list is up */
	uint32_t logoGen = logo_generation();
	for (int i = 0; i < nGames; ++i) {
		if (games[i].supported) SDL_FreeSurface(ui_made_logo(cfg, games[i].path, games[i].code));
	}

	int sel = nGames ? 0 : -1;
	for (int i = 0; i < nGames; ++i) {
		if (!strcmp(games[i].path, last)) sel = i;
	}
	set_view(cfg);
	ui_face(UI_FACE_LIST); /* (back from a game, as when the app started) */
	int ls = ui_touch_screen();
	list_reset(ls, sel);
	int chosen = -1;
	bool quit = false, settingsOpen = false, firstListFrame = true;
	/* the grid under a finger: the tile pressed, where, and the row then */
	int press = -1, pressY = 0, pressTop = 0;
	bool pressedSel = false, dragged = false;
	look_message("");
	homeCarried = btnNow[B_HOME];
	while (!quit && chosen < 0) {
		if (!ui_events()) {
			quit = true;
			break;
		}
		ui_tick();
		ui_read_buttons();
		if (btn_pressed(B_HOME)) homeCarried = false;
		ra_idle(); /* sign-in answers (at start-up, or from Settings) */
		if (logoGen != logo_generation()) {
			logoGen = logo_generation();
			free_tiles();
			thumbFor = -2;
		}
		{
			/* on one display, Settings and its screens take the whole of
			 * it; the list and the preview come back when they close */
			int was = nScreens;
			SDL_Rect wasR = screens[ui_touch_screen()].rect;
			ui_face(settingsOpen ? UI_FACE_MENU : UI_FACE_LIST);
			SDL_Rect nowR = screens[ui_touch_screen()].rect;
			if (nScreens != was || !SDL_RectEquals(&wasR, &nowR)) {
				thumbFor = -2; /* (the preview's size) */
				list_keep(ui_touch_screen());
			}
		}
		ls = ui_touch_screen();

		if (settingsOpen) {
			if (!settings_input(cfg, ls)) {
				settingsOpen = false;
				look_message("");
				if (setRescan) {
					list_again(cfg);
					list_reset(ls, nGames ? 0 : -1);
				}
				list_keep(ls);
				continue;
			}
			ui_clear();
			draw_settings(cfg, ls);
			if (nScreens > 1) draw_settings_top(cfg, ui_other_screen());
			ui_present();
			SDL_Delay(15);
			continue;
		}
		if (btn_pressed(B_START) || btn_pressed(B_SELECT)) {
			settingsOpen = true;
			memset(&setHomeList, 0, sizeof(setHomeList));
			page_open(SP_HOME);
			continue;
		}
		if (nGames) {
			int n = gameList.sel, page = viewCols == 1 ? look_vis(ls) : grid_rows() * viewCols;
			if (btn_pressed(B_X)) n = toggle_fav(cfg, n), gameList.sel = n;
			if (btn_pressed(B_Y)) n = set_sort(cfg, !sortMode, n), gameList.sel = n;
			int dir = key_repeat(B_DOWN) ? viewCols : 0;
			if (key_repeat(B_UP)) dir = -viewCols;
			if (viewCols > 1 && key_repeat(B_RIGHT)) dir = 1;
			if (viewCols > 1 && key_repeat(B_LEFT)) dir = -1;
			if (viewCols == 1 && dir) {
				n = (n + dir + nGames) % nGames; /* (round at the ends) */
			} else {
				if (key_repeat(B_R)) dir = page;
				if (key_repeat(B_L)) dir = -page;
				n = SDL_clamp(n + dir, 0, nGames - 1);
			}
			if (n != gameList.sel || btn_pressed(B_X) || btn_pressed(B_Y)) gameList.sel = n, list_keep(ls);
			if (btn_pressed(B_A)) chosen = gameList.sel;
		}
		if (btn_pressed(B_B) || home_released()) quit = true;

		Pointer p;
		while (ui_next_pointer(&p)) {
			if (p.screen != ls || look_bar_touch(&p) || !nGames) continue;
			if (viewCols == 1) {
				/* a tap selects a game; on the selected one, it plays */
				int side, i = look_list_touch(&gameList, &p, &side);
				if (i >= 0 && gameList.onSelected) chosen = i;
				continue;
			}
			int hit = -1;
			SDL_Point pt = { p.x, p.y };
			SDL_Rect t;
			for (int i = gridTop * viewCols; i < nGames && tile_rect(ls, i, &t); ++i)
				if (SDL_PointInRect(&pt, &t)) hit = i;
			if (p.kind == 1) {
				press = hit, pressY = p.y, pressTop = gridTop, dragged = false;
				pressedSel = hit >= 0 && hit == gameList.sel;
				if (hit >= 0) gameList.sel = hit;
			} else if (p.kind == 3 && press >= 0 && tile_rect(ls, gridTop * viewCols, &t)) {
				if (abs(pressY - p.y) > t.h / 3) dragged = true;
				if (dragged) gridTop = SDL_clamp(pressTop + (int) lroundf((float) (pressY - p.y) / t.h), 0, grid_most());
			} else if (p.kind == 2) {
				if (press >= 0 && !dragged && hit == press && pressedSel) chosen = hit;
				press = -1;
			}
		}

		ui_clear();
		draw_list(cfg, ls);
		if (nScreens > 1) draw_preview(cfg, ui_other_screen(), gameList.sel);
		ui_present();
		if (firstListFrame) {
			firstListFrame = false;
			trace_since("library: first list frame shown", tLib);
		}
		SDL_Delay(15);
	}
	trace("library: leaving the list (%s)", chosen >= 0 ? games[chosen].path : "quit");
	free_thumbs();
	free_tiles();
	if (chosen < 0) return false;
	snprintf(outPath, outSize, "%s", games[chosen].path);
	/* (Recently played) */
	mark_find(outPath, true)->played = (long long) time(NULL);
	marks_save(cfg);
	f = atomic_open(lastFile);
	if (f) {
		fprintf(f, "%s\n", outPath);
		atomic_close(f, lastFile, true);
	}
	return true;
}

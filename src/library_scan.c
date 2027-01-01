/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
/* The game list (see library.h): finding the games, favorites, and what is known of each. */
#include "library_int.h"

GameEntry* libGames;
int nGames, capGames;

/* An array grown to hold n + 1 elements (doubling from `first`): the array,
 * or NULL (the old one, still there, left as it was) when there's no memory. */
static void* grow(void* p, int* cap, int n, size_t elem, int first) {
	if (n < *cap) return p;
	int c = *cap ? *cap * 2 : first;
	void* q = realloc(p, elem * (size_t) c);
	if (q) *cap = c;
	return q;
}

static Mark* marks;
static int nMarks, capMarks;
static bool marksLoaded;
int sortMode; /* 0: A to Z, 1: recently played */

Mark* mark_find(const char* path, bool create) {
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

void marks_save(const Config* cfg) {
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

void sort_games(const Config* cfg) {
	marks_load(cfg);
	for (int i = 0; i < nGames; ++i) {
		const Mark* m = mark_find(libGames[i].path, false);
		libGames[i].fav = m && m->fav;
		libGames[i].played = m ? m->played : 0;
	}
	qsort(libGames, nGames, sizeof(*libGames), cmp_games);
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

const Profile* game_profile(const char* code) {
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
bool library_changed(const Config* cfg) {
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
		GameEntry* grown = grow(libGames, &capGames, nGames, sizeof(*libGames), 64);
		if (!grown) continue; /* (no memory: not listed) */
		libGames = grown;
		libGames[nGames++] = g;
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
	char line[96], files[80], libGames[80]; /* (two counts, each with its own plural; the language's own joiner puts them together) */
	snprintf(files, sizeof(files), trn("%d file checked", "%d files checked", scanFiles), scanFiles);
	snprintf(libGames, sizeof(libGames), trn("%d game found", "%d games found", nGames), nGames);
	snprintf(line, sizeof(line), tr("%s, %s"), files, libGames);
	for (int scr = 0; scr < nScreens; ++scr) look_notice(scr, "Loading games...", line);
	ui_present();
}

void scan(Config* cfg) {
	free(libGames);
	libGames = NULL;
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

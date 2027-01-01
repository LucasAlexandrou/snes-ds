/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
#include "oldfolder.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <utime.h>

#include "fileutil.h"
#include "paths.h"

#define OLD_NAME "snes-dual"
#define NEW_NAME "snes-ds"
#define NOTES "folder.txt"
#define COPIES ".copying-from-snes-dual"
#define P_MAX 2048
#define DEEP 16 /* (a folder linked into itself) */

static int failure; /* OLD_TELL_NO_ROOM or OLD_TELL_FAILED, this start */
static int roomMb;
static void no_room(int mb) { failure = OLD_TELL_NO_ROOM, roomMb = mb; }

static bool is_dir(const char* p) {
	struct stat st;
	return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}
static bool join(char* out, const char* a, const char* b) { return snprintf(out, P_MAX, "%s/%s", a, b) < P_MAX; }
static bool starts(const char* s, const char* with) { return !strncmp(s, with, strlen(with)); }
static bool one_of(const char* s, const char* const* list) {
	for (; *list; ++list)
		if (!strcasecmp(s, *list)) return true;
	return false;
}

/* everything written so far is on the card */
static void on_card(const char* dir) {
	int fd = open(dir, O_RDONLY);
	if (fd < 0) return;
	syncfs(fd);
	close(fd);
}

static void step_get(const char* app, const char* key, char* out, size_t n) {
	char p[P_MAX];
	out[0] = 0;
	if (join(p, app, NOTES)) kv_get(p, key, out, n);
}
static bool steps_set(const char* app, const char* step, const char* tell) {
	char p[P_MAX], text[400];
	int n = snprintf(text, sizeof(text), "# Written by SNES DS: it has looked for the files of older versions (snes-dual). Leave this file here.\nstep = %s\ntell = %s\n", step, tell);
	return join(p, app, NOTES) && file_write_atomic(p, text, (size_t) n);
}

/* ------------------------------------------------ 1: the other SNES-DS's files */

/* states/ was made by this program (any version): its settings, its list's cache, or a save state of its own */
static bool our_states(const char* dir) {
	DIR* d = opendir(dir);
	struct dirent* e;
	bool ours = false;
	while (d && !ours && (e = readdir(d))) {
		const size_t n = strlen(e->d_name);
		const bool state = n > 6 && !strcmp(e->d_name + n - 6, ".state");
		if (!state && strcmp(e->d_name, "prefs.cfg") && strcmp(e->d_name, "codes.cache") && strcmp(e->d_name, "save-backups")) continue;
		if (!state) {
			ours = true;
			break;
		}
		char p[P_MAX], head[8] = "";
		FILE* f = join(p, dir, e->d_name) ? fopen(p, "rb") : NULL;
		ours = f && fread(head, 1, 8, f) == 8 && !memcmp(head, "SNESDUAL", 8);
		if (f) fclose(f);
	}
	if (d) closedir(d);
	return ours;
}
static bool empty_dir(const char* dir) {
	DIR* d = opendir(dir);
	struct dirent* e;
	bool empty = true;
	while (d && empty && (e = readdir(d))) empty = !strcmp(e->d_name, ".") || !strcmp(e->d_name, "..");
	if (d) closedir(d);
	return empty;
}
static bool first_line(const char* path, const char* with) {
	char line[200] = "";
	FILE* f = fopen(path, "r");
	if (!f) return false;
	bool yes = fgets(line, sizeof(line), f) && starts(line, with);
	fclose(f);
	return yes;
}

/* true: some were there, and are in OTHER_DIR now. ok false: one couldn't be moved */
static bool other_aside(const char* app, bool* ok) {
	/* what only its zip and its runs leave (the files with our names, ours has replaced) */
	static const char* const theirs[] = { "VERSION", "LICENSE", "README_ES.txt", "TEST.txt", "assets", "bench", "bench.sh", "bench.log", "harness", "screens.sh", "out", "saves", "snes-ds-previous.log", NULL };
	char from[P_MAX], dir[P_MAX], to[P_MAX], names[40][64];
	int n = 0;
	*ok = true;
	for (int i = 0; theirs[i]; ++i)
		if (join(from, app, theirs[i]) && file_exists(from)) snprintf(names[n++], sizeof(names[0]), "%s", theirs[i]);
	if (join(from, app, NEW_NAME ".cfg") && first_line(from, "# snes-ds settings")) strcpy(names[n++], NEW_NAME ".cfg");
	if (join(from, app, "states") && is_dir(from) && !empty_dir(from) && !our_states(from)) strcpy(names[n++], "states");
	if (!join(dir, app, OTHER_DIR)) return false;
	if (!n) return is_dir(dir); /* (or moved by a start that was cut short) */
	mkdir(dir, 0755);
	for (int i = 0; i < n; ++i) {
		if (!join(from, app, names[i]) || !join(to, dir, names[i])) continue;
		for (int k = 2; file_exists(to) && k < 100; ++k) snprintf(to, sizeof(to), "%s/%s.%d", dir, names[i], k);
		const bool moved = !file_exists(to) && rename(from, to) == 0;
		fprintf(stderr, "another program's (SNES-DS): %s %s\n", names[i], moved ? "moved into " OTHER_DIR : "couldn't be moved");
		*ok &= moved;
	}
	/* its speed test in Ports: what it starts isn't there any more */
	char ports[P_MAX];
	snprintf(ports, sizeof(ports), "%s", app);
	char* s = strrchr(ports, '/');
	if (s) {
		*s = 0;
		if (join(from, ports, "SNES DS speed test.sh") && join(to, dir, "SNES DS speed test.sh") && !file_exists(to)) rename(from, to);
	}
	return true;
}

/* ------------------------------------------------ 2: copies of the old folder's files */

/* what stays behind: the program, its logs, and what is made again. rel: the path inside the old folder */
static bool left_behind(const char* rel) {
	static const char* const program[] = { OLD_NAME, "README.txt", "launch.sh", "runnable.sh", "banana-pick.sh", "banana-play.sh", "gamecontrollerdb.txt", "licenses", "recordings", "reports",
	                                       "overlays/README.txt", "overlays/templates", "states/cache", "states/codes.cache", "SNES DS Dual.sh", "MOVED.txt", "launch.log", NULL };
	const size_t n = strlen(rel);
	return one_of(rel, program) || (starts(rel, OLD_NAME ".") && n > 4 && !strcmp(rel + n - 4, ".log")) || (n > 4 && !strcmp(rel + n - 4, ".tmp"));
}

typedef struct {
	const char *old, *copies;
	unsigned long long bytes;
	int files;
} Move;

/* each of the folder's entries: false stops */
static bool each(const char* dir, bool (*fn)(void*, const char* name), void* arg) {
	DIR* d = opendir(dir);
	if (!d) return false;
	bool ok = true;
	struct dirent* e;
	errno = 0;
	while (ok && (e = readdir(d))) {
		if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) ok = fn(arg, e->d_name);
		errno = 0;
	}
	if (errno) ok = false; /* (a card that can't be read to its end) */
	closedir(d);
	return ok;
}

typedef struct {
	Move* m;
	const char* rel;
	int deep;
	bool (*file)(Move*, const char* rel, const struct stat*);
	bool (*folder)(Move*, const char* rel);
} Walk;
static bool walk(const Walk* w);
static bool walk_one(void* arg, const char* name) {
	const Walk* w = arg;
	char rel[P_MAX], p[P_MAX];
	if (snprintf(rel, sizeof(rel), "%s%s%s", w->rel, w->rel[0] ? "/" : "", name) >= P_MAX) return false;
	if (left_behind(rel)) return true;
	struct stat st;
	if (!join(p, w->m->old, rel)) return false;
	if (stat(p, &st) != 0) return errno == ENOENT; /* (a link to nothing) */
	if (S_ISREG(st.st_mode)) return w->file(w->m, rel, &st);
	if (!S_ISDIR(st.st_mode)) return true;
	if (w->deep >= DEEP) return false;
	Walk in = *w;
	in.rel = rel, ++in.deep;
	return (!w->folder || w->folder(w->m, rel)) && walk(&in);
}
static bool walk(const Walk* w) {
	char p[P_MAX];
	if (snprintf(p, sizeof(p), "%s%s%s", w->m->old, w->rel[0] ? "/" : "", w->rel) >= P_MAX) return false;
	return each(p, walk_one, (void*) w);
}

static bool count_file(Move* m, const char* rel, const struct stat* st) {
	(void) rel;
	m->bytes += ((unsigned long long) st->st_size + 65535) / 65536 * 65536; /* (a card's blocks are large) */
	++m->files;
	return true;
}

/* A settings file's text with the old folder's paths as the new one's: save_dir = <ports>/snes-dual/saves. A new
 * string, or NULL (nothing to change). Only paths into that very folder. */
static char* new_paths(const char* text, size_t size, const char* old, size_t* outSize) {
	const size_t cut = strlen(OLD_NAME) - strlen(NEW_NAME);
	char* out = malloc(size + 1);
	size_t o = 0;
	bool any = false;
	if (!out) return NULL;
	for (size_t i = 0; i < size;) {
		const char* p = text + i;
		const size_t n = strlen("/" OLD_NAME);
		if (size - i >= n && !memcmp(p, "/" OLD_NAME, n) && (size - i == n || strchr("/:\"\r\n \t", p[n]))) {
			/* the path up to here, from its first slash */
			size_t a = i;
			while (a > 0 && !strchr(":=\"\r\n", text[a - 1])) --a;
			while (a < i && text[a] != '/') ++a;
			char path[P_MAX];
			struct stat sa, sb;
			snprintf(path, sizeof(path), "%.*s", (int) (i + n - a), text + a);
			if (stat(path, &sa) == 0 && stat(old, &sb) == 0 && sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino) {
				memcpy(out + o, "/" NEW_NAME, n - cut);
				o += n - cut, i += n, any = true;
				continue;
			}
		}
		out[o++] = text[i++];
	}
	if (!any) {
		free(out);
		return NULL;
	}
	*outSize = o;
	return out;
}

static char* read_all(const char* path, size_t size) {
	FILE* f = fopen(path, "rb");
	char* b = f ? malloc(size + 1) : NULL;
	if (b && fread(b, 1, size, f) != size) free(b), b = NULL;
	if (f) fclose(f);
	return b;
}
static bool settings_file(const char* rel, const struct stat* st) {
	const size_t n = strlen(rel);
	return st->st_size > 0 && st->st_size < 1 << 20 && ((n > 4 && !strcmp(rel + n - 4, ".cfg")) || !strcmp(rel, "states/last_game.txt"));
}
/* the name a file gets */
static const char* new_rel(const char* rel) { return strcmp(rel, OLD_NAME ".cfg") ? rel : NEW_NAME ".cfg"; }

static bool copy_folder(Move* m, const char* rel) {
	char p[P_MAX];
	const bool ok = join(p, m->copies, rel) && (mkdir(p, 0755) == 0 || errno == EEXIST);
	if (!ok && errno == ENOSPC) no_room(16);
	return ok;
}
static bool copy_one(Move* m, const char* rel, const struct stat* st) {
	char from[P_MAX], to[P_MAX];
	if (!join(from, m->old, rel) || !join(to, m->copies, new_rel(rel))) return false;
	FILE* out = fopen(to, "wb");
	if (!out) {
		if (errno == ENOSPC) no_room(16);
		return false;
	}
	bool ok = true;
	char *text = settings_file(rel, st) ? read_all(from, (size_t) st->st_size) : NULL, *changed = NULL;
	size_t size = 0;
	if (text) changed = new_paths(text, (size_t) st->st_size, m->old, &size);
	if (changed) {
		ok = fwrite(changed, 1, size, out) == size;
	} else {
		FILE* in = fopen(from, "rb");
		static char buf[1 << 17];
		size_t n;
		ok = in != NULL;
		while (ok && (n = fread(buf, 1, sizeof(buf), in)) > 0) ok = fwrite(buf, 1, n, out) == n;
		if (in && ferror(in)) ok = false;
		if (in) fclose(in);
	}
	free(text);
	free(changed);
	if (fclose(out) != 0) ok = false;
	if (!ok && errno == ENOSPC) no_room(16);
	struct utimbuf t = { st->st_atime, st->st_mtime };
	utime(to, &t);
	if (!ok) fprintf(stderr, "old folder: couldn't copy %s: %s\n", rel, strerror(errno));
	return ok;
}
/* the copy, read from the card and not from memory, is what the old folder has */
static bool check_one(Move* m, const char* rel, const struct stat* st) {
	char from[P_MAX], to[P_MAX];
	if (!join(from, m->old, rel) || !join(to, m->copies, new_rel(rel))) return false;
	struct stat sc;
	bool same = stat(to, &sc) == 0;
	char* text = same && settings_file(rel, st) ? read_all(from, (size_t) st->st_size) : NULL;
	size_t size = 0;
	char* changed = text ? new_paths(text, (size_t) st->st_size, m->old, &size) : NULL;
	FILE *a = changed ? NULL : fopen(from, "rb"), *b = fopen(to, "rb");
	if (b) posix_fadvise(fileno(b), 0, 0, POSIX_FADV_DONTNEED);
	if (changed) {
		char* now = (size_t) sc.st_size == size ? read_all(to, size) : NULL;
		same = now && !memcmp(now, changed, size);
		free(now);
	} else {
		static char ba[1 << 16], bb[1 << 16];
		same = same && a && b;
		while (same) {
			const size_t na = fread(ba, 1, sizeof(ba), a), nb = fread(bb, 1, sizeof(bb), b);
			if (na != nb || memcmp(ba, bb, na)) same = false;
			if (na < sizeof(ba)) break;
		}
		if (same && (ferror(a) || ferror(b))) same = false;
	}
	if (a) fclose(a);
	if (b) fclose(b);
	free(text);
	free(changed);
	if (!same) fprintf(stderr, "old folder: the copy of %s isn't the same\n", rel);
	return same;
}

/* only ever what this program copied itself */
static void remove_copies(const char* p) {
	struct stat st;
	if (lstat(p, &st) != 0) return;
	if (!S_ISDIR(st.st_mode)) {
		remove(p);
		return;
	}
	DIR* d = opendir(p);
	struct dirent* e;
	while (d && (e = readdir(d))) {
		char c[P_MAX];
		if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..") && join(c, p, e->d_name)) remove_copies(c);
	}
	if (d) closedir(d);
	rmdir(p);
}

static bool make_copies(const char* app, const char* old, int* files) {
	char copies[P_MAX];
	if (!join(copies, app, COPIES)) return false;
	remove_copies(copies); /* (of a start that was cut short) */
	Move m = { .old = old, .copies = copies };
	Walk w = { .m = &m, .rel = "", .file = count_file };
	if (!walk(&w)) {
		fprintf(stderr, "old folder: %s can't be read whole\n", old);
		return false;
	}
	struct statvfs v;
	const unsigned long long need = m.bytes + (8ull << 20);
	if (statvfs(app, &v) == 0 && (unsigned long long) v.f_bavail * v.f_frsize < need) {
		no_room((int) ((need - (unsigned long long) v.f_bavail * v.f_frsize) >> 20) + 1);
		fprintf(stderr, "old folder: no room to copy it: %llu MB needed, %d MB more\n", need >> 20, roomMb);
		return false;
	}
	w.file = copy_one, w.folder = copy_folder;
	bool ok = (mkdir(copies, 0755) == 0 || errno == EEXIST) && walk(&w);
	if (ok) {
		on_card(copies);
		w.file = check_one, w.folder = NULL;
		ok = walk(&w);
	}
	if (!ok) remove_copies(copies);
	*files = m.files;
	if (ok) fprintf(stderr, "old folder: %d file(s), %llu KB copied from %s and checked\n", m.files, m.bytes >> 10, old);
	return ok;
}

/* ------------------------------------------------ 3: into place */

static bool same_data(const char* a, const char* b) {
	FILE *fa = fopen(a, "rb"), *fb = fopen(b, "rb");
	bool same = fa && fb;
	char ba[8192], bb[8192];
	while (same) {
		const size_t na = fread(ba, 1, sizeof(ba), fa), nb = fread(bb, 1, sizeof(bb), fb);
		if (na != nb || memcmp(ba, bb, na)) same = false;
		if (!na) break;
	}
	if (fa) fclose(fa);
	if (fb) fclose(fb);
	return same;
}
typedef struct { const char *copies, *app, *rel; } Place;
static bool place(void* arg, const char* name) {
	const Place* in = arg;
	char rel[P_MAX], from[P_MAX], to[P_MAX], kept[P_MAX], dir[P_MAX];
	if (snprintf(rel, sizeof(rel), "%s%s%s", in->rel, in->rel[0] ? "/" : "", name) >= P_MAX || !join(from, in->copies, rel) || !join(to, in->app, rel)) return false;
	struct stat sf, st;
	if (stat(from, &sf) != 0) return false;
	if (lstat(to, &st) != 0) return rename(from, to) == 0;
	if (S_ISDIR(sf.st_mode) && is_dir(to)) {
		const Place sub = { in->copies, in->app, rel };
		if (!each(from, place, (void*) &sub)) return false;
		rmdir(from);
		return true;
	}
	if (S_ISREG(sf.st_mode) && same_data(from, to)) return remove(from) == 0;
	/* both: the newer one is used, the other kept */
	const bool oldNewer = sf.st_mtime > st.st_mtime;
	if (snprintf(kept, sizeof(kept), "%s/" KEPT_DIR "/%s", in->app, rel) >= P_MAX) return false;
	for (int k = 2; file_exists(kept) && k < 100; ++k) snprintf(kept, sizeof(kept), "%s/" KEPT_DIR "/%s.%d", in->app, rel, k);
	snprintf(dir, sizeof(dir), "%s", kept);
	*strrchr(dir, '/') = 0;
	mkdirs(dir);
	fprintf(stderr, "old folder: %s is in both: the %s one is used, the other is in " KEPT_DIR "\n", rel, oldNewer ? "old folder's" : "new folder's");
	return oldNewer ? rename(to, kept) == 0 && rename(from, to) == 0 : rename(from, kept) == 0;
}

/* ------------------------------------------------ 4: the old folder points here */

static bool forward(const char* old, const char* name, const char* otherwise) {
	char p[P_MAX], text[600];
	if (!join(p, old, name) || !file_exists(p)) return true;
	int n = snprintf(text, sizeof(text), "#!/bin/bash\n# SNES DS is in the folder " NEW_NAME " now: this only passes on to it.\n"
	                 "N=\"$(cd \"$(dirname \"$0\")/..\" && pwd)/" NEW_NAME "/%s\"\n[ -f \"$N\" ] && exec bash \"$N\" \"$@\"\n%s", name, otherwise);
	const bool ok = file_write_atomic(p, text, (size_t) n);
	if (!ok) fprintf(stderr, "old folder: couldn't change %s\n", p);
	return ok;
}
static bool leave_old(const char* old, const char* ports) {
	bool ok = forward(old, "launch.sh", "exit 1\n");
	ok &= forward(old, "banana-pick.sh", "exit 1\n");
	ok &= forward(old, "banana-play.sh", "exec /usr/libexec/banana/run-retroarch snes9x \"$1\"\n");
	char from[P_MAX], to[P_MAX];
	if (join(from, ports, "SNES DS Dual.sh") && join(to, old, "SNES DS Dual.sh") && file_exists(from)) {
		if (rename(from, to) != 0) fprintf(stderr, "old folder: couldn't move SNES DS Dual.sh out of Ports: %s\n", strerror(errno)), ok = false;
	}
	static const char text[] = "SNES DS is in the folder snes-ds now. Your files were copied there from here, and checked.\n"
	                           "Nothing uses this folder any more: you can delete it, or keep it as a backup.\n";
	if (join(to, old, "MOVED.txt")) file_write_atomic(to, text, sizeof(text) - 1);
	return ok;
}

/* ------------------------------------------------ */

bool old_folder_move(const char* app, char* home, size_t n) {
	char step[40], tell[40], ports[P_MAX], old[P_MAX], copies[P_MAX];
	snprintf(home, n, "%s", app);
	step_get(app, "step", step, sizeof(step));
	if (!strcmp(step, "done")) return true;
	step_get(app, "tell", tell, sizeof(tell));
	/* (beside this folder by its full path: app may be "." or a link) */
	char real[PATH_MAX];
	if (!realpath(app, real) || snprintf(ports, sizeof(ports), "%s", real) >= P_MAX) return true;
	char* s = strrchr(ports, '/');
	if (!s || s == ports || !join(old, (*s = 0, ports), OLD_NAME) || !join(copies, app, COPIES)) return true;
	struct stat so, sa;
	const bool have = is_dir(old) && stat(old, &so) == 0 && stat(app, &sa) == 0 && (so.st_dev != sa.st_dev || so.st_ino != sa.st_ino);

	if (!step[0]) {
		bool ok;
		const bool other = other_aside(app, &ok);
		if (!ok || !steps_set(app, "looked", other ? "other" : "no")) {
			if (have && ok && errno == ENOSPC) no_room(16);
			else if (have || !ok) failure = OLD_TELL_FAILED;
			/* (their files aren't ours to use: states/ isn't read unless it is) */
			if (have) snprintf(home, n, "%s", old);
			return !have;
		}
		on_card(app);
		strcpy(step, "looked"), strcpy(tell, other ? "other" : "no");
	}
	if (!have && strcmp(step, "copied")) {
		/* a folder renamed by hand, with its settings file */
		char a[P_MAX], b[P_MAX];
		if (join(a, app, OLD_NAME ".cfg") && join(b, app, NEW_NAME ".cfg") && file_exists(a) && !file_exists(b)) rename(a, b);
		steps_set(app, "done", tell);
		return true;
	}
	if (!strcmp(step, "looked")) {
		int files = 0;
		if (make_copies(app, old, &files)) {
			if (files) strcpy(tell, !strcmp(tell, "other") ? "both" : "moved");
			on_card(app);
			if (steps_set(app, "copied", tell)) strcpy(step, "copied");
		}
		if (strcmp(step, "copied")) {
			if (!failure) failure = OLD_TELL_FAILED;
			fprintf(stderr, "old folder: using %s for now\n", old);
			snprintf(home, n, "%s", old);
			return false;
		}
	}
	if (!strcmp(step, "copied")) {
		const Place all = { copies, app, "" };
		if (is_dir(copies) && !each(copies, place, (void*) &all)) {
			/* the old folder goes on being used, so the next start copies it again */
			fprintf(stderr, "old folder: couldn't put every copy in its place: %s\n", strerror(errno));
			failure = OLD_TELL_FAILED;
			if (!have) return true; /* (gone meanwhile: what is in place is all there is, the next start goes on) */
			steps_set(app, "looked", !strcmp(tell, "both") || !strcmp(tell, "other") ? "other" : "no");
			snprintf(home, n, "%s", old);
			return false;
		}
		rmdir(copies);
		on_card(app);
		/* (not done until it points here, or a game started by the old scripts would save there: tried again each start) */
		if (!have || leave_old(old, ports)) steps_set(app, "done", tell);
		on_card(app);
		fprintf(stderr, "old folder: done, " OLD_NAME " isn't used any more\n");
	}
	return true;
}

const char* old_folder_cfg(const char* app, const char* home) { return strcmp(app, home) ? OLD_NAME ".cfg" : NEW_NAME ".cfg"; }

int old_folder_news(const char* app, int* mb) {
	char tell[40];
	*mb = roomMb;
	if (failure) return failure;
	step_get(app, "tell", tell, sizeof(tell));
	return !strcmp(tell, "moved") ? OLD_TELL_MOVED : !strcmp(tell, "other") ? OLD_TELL_OTHER : !strcmp(tell, "both") ? OLD_TELL_BOTH : OLD_TELL_NOTHING;
}
void old_folder_told(const char* app) {
	char step[40];
	step_get(app, "step", step, sizeof(step));
	if (!failure && step[0]) steps_set(app, step, "no");
}

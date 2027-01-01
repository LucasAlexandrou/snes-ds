/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
#include "report.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#include "platform.h"
#include "paths.h"
#include "ra.h"
#include "zip.h"

#define HIDDEN "***"
#define LOG_MAX (1 << 20) /* of a longer log, its end */

/* ------------------------------------------------------------ cleaning */

typedef struct {
	char* s;
	size_t n, room;
} Text;
static void put(Text* t, const char* s, size_t n) {
	if (t->n + n + 1 > t->room) {
		const size_t room = (t->n + n + 1) * 2;
		char* more = realloc(t->s, room);
		if (!more) return;
		t->s = more, t->room = room;
	}
	memcpy(t->s + t->n, s, n);
	t->s[t->n += n] = 0;
}

/* a line that sets an account: "ra_username = ...", "global.retroachievements.token=..." */
static bool about_account(const char* line, size_t n) {
	static const char* const keys[] = { "username", "password", "token", "passwd", "secret", "apikey", "api_key" };
	size_t k = 0;
	while (k < n && line[k] != '=') k++;
	if (k == n) return false;
	while (k && isspace((unsigned char) line[k - 1])) k--;
	for (size_t i = 0; i < sizeof(keys) / sizeof(*keys); i++) {
		const size_t m = strlen(keys[i]);
		if (k >= m && !strncasecmp(line + k - m, keys[i], m)) return true;
	}
	return false;
}

/* a folder whose next part is a user's: how much of s it is, or 0 */
static size_t users_folder(const char* s) {
	static const char* const at[] = { "/home/", "/Users/", "\\Users\\", "/run/media/", "/media/" };
	for (size_t i = 0; i < sizeof(at) / sizeof(*at); i++)
		if (!strncasecmp(s, at[i], strlen(at[i]))) return strlen(at[i]);
	return 0;
}
static bool mail_char(char c) { return isalnum((unsigned char) c) || strchr("._%+-", c); }

char* report_clean(const char* text, const char* const* secrets) {
	Text t = { calloc(1, 1), 0, 1 };
	if (!t.s) return NULL;
	for (const char* line = text; *line;) {
		const char* end = strchr(line, '\n');
		end = end ? end + 1 : line + strlen(line);
		if (about_account(line, (size_t) (end - line))) {
			line = end;
			continue;
		}
		const size_t start = t.n;
		for (const char* s = line; s < end;) {
			size_t hit = 0;
			for (int i = 0; secrets && secrets[i]; i++) {
				const size_t m = strlen(secrets[i]);
				if (m >= 2 && m > hit && !strncasecmp(s, secrets[i], m)) hit = m;
			}
			if (hit) {
				put(&t, HIDDEN, 3);
				s += hit;
				continue;
			}
			const size_t folder = users_folder(s);
			if (folder) {
				put(&t, s, folder);
				s += folder;
				const size_t name = strcspn(s, "/\\\r\n\"':;");
				if (name) put(&t, HIDDEN, 3);
				s += name;
				continue;
			}
			if (*s == '@' && s > line && mail_char(s[-1]) && isalnum((unsigned char) s[1])) {
				const char* after = s + 1;
				while (after < end && mail_char(*after)) after++;
				if (memchr(s, '.', (size_t) (after - s - 1))) { /* name@host.tld */
					while (t.n > start && mail_char(t.s[t.n - 1])) t.n--;
					put(&t, HIDDEN, 3);
					s = after;
					continue;
				}
			}
			put(&t, s++, 1);
		}
		line = end;
	}
	return t.s;
}

/* ------------------------------------------------------------ the file */

static char* read_end(const char* path, size_t most, size_t* n) {
	FILE* f = fopen(path, "rb");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	long all = ftell(f), from = most && all > (long) most ? all - (long) most : 0;
	fseek(f, from, SEEK_SET);
	char* b = all >= 0 ? malloc((size_t) (all - from) + 1) : NULL;
	if (b) b[*n = fread(b, 1, (size_t) (all - from), f)] = 0;
	fclose(f);
	return b;
}

static bool add(struct zip_t* z, const char* name, const void* data, size_t n) {
	if (zip_entry_open(z, name)) return false;
	const bool ok = !zip_entry_write(z, data, n);
	return !zip_entry_close(z) && ok;
}
/* false: it couldn't be written (a file that isn't there is left out) */
static bool add_file(struct zip_t* z, const ReportFile* f, const char* const* secrets) {
	size_t n = 0;
	char* b = read_end(f->path, f->text ? LOG_MAX : 0, &n);
	if (!b) return true;
	bool ok;
	if (f->text) {
		for (size_t i = 0; i < n; i++)
			if (!b[i]) b[i] = ' ';
		char* clean = report_clean(b, secrets);
		ok = clean && add(z, f->name, clean, strlen(clean));
		free(clean);
	} else ok = add(z, f->name, b, n);
	free(b);
	return ok;
}

bool report_make(const Config* cfg, const char* game, const char* about, const ReportFile* files, int n, char* out, size_t size) {
	char stamp[32], base[120], path[1400], tmp[1420], device[300];
	const time_t now = time(NULL);
	struct tm tm;
	strftime(stamp, sizeof(stamp), "%Y-%m-%d_%H-%M-%S", localtime_r(&now, &tm));
	snprintf(base, sizeof(base), "%.100s", game ? game : "settings");
	for (char* c = base; *c; c++)
		if (!isalnum((unsigned char) *c) && *c != '-') *c = '_';
	snprintf(path, sizeof(path), "%s/reports", cfg->assetDir);
	mkdirs(path);
	snprintf(path, sizeof(path), "%s/reports/%s-%s.zip", cfg->assetDir, base, stamp);
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	snprintf(out, size, "reports/%s-%s.zip", base, stamp);

	const char* secrets[12];
	ra_secrets(secrets, 12);
	struct zip_t* z = zip_open(tmp, ZIP_DEFAULT_COMPRESSION_LEVEL, 'w');
	if (!z) {
		fprintf(stderr, "report: can't write %s\n", tmp);
		return false;
	}
	platform_device(device, sizeof(device));
	char text[2400];
	snprintf(text, sizeof(text), "SNES DS %s\ndevice: %s\nmade: %s\n%s%s%s%s", SNESDUAL_VERSION, device, stamp, game ? "game: " : "", game ? game : "", game ? "\n" : "", about ? about : "");
	char* clean = report_clean(text, secrets);
	bool ok = clean && add(z, "about.txt", clean, strlen(clean));
	free(clean);
	static const char* const own[][2] = { { "logs/snes-dual.log", "snes-dual.log" }, { "logs/snes-dual.old.log", "snes-dual.old.log" }, { "logs/snes-dual.old2.log", "snes-dual.old2.log" }, { "settings/snes-dual.cfg", "snes-dual.cfg" } };
	for (int i = 0; i < 4 && ok; i++) {
		char from[1400];
		snprintf(from, sizeof(from), "%s/%s", cfg->appDir, own[i][1]);
		ok = add_file(z, &(ReportFile) { own[i][0], from, true }, secrets);
	}
	static const char* const states[] = { "prefs.cfg", "library.cfg", "hotkeys.cfg" };
	for (int i = 0; i < 3 && ok; i++) {
		char from[1400], name[60];
		snprintf(from, sizeof(from), "%s/%s", cfg->stateDir, states[i]);
		snprintf(name, sizeof(name), "settings/%s", states[i]);
		ok = add_file(z, &(ReportFile) { name, from, true }, secrets);
	}
	for (int i = 0; i < n && ok; i++) ok = add_file(z, &files[i], secrets);
	zip_close(z);
	if (ok) {
		FILE* f = fopen(tmp, "rb+"); /* (on the card before it has its name) */
		if (f) fsync(fileno(f)), fclose(f);
		ok = f && !rename(tmp, path);
	}
	if (!ok) remove(tmp);
	fprintf(stderr, ok ? "report: made %s\n" : "report: couldn't be written: %s\n", out);
	return ok;
}

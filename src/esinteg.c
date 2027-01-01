/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
#include "esinteg.h"

#include "fileutil.h"
#include "i18n.h"
#include "profiles.h"
#include "romfile.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define SYSTEM_CONF "/etc/banana/systems.conf"
#define CARD_CONF "/data/banana/systems.conf"
#define BLOCK_START "# snes-ds: "
#define BLOCK_END "# snes-ds: end"
#define WAS "# snes-ds was: "
#define ADDED "# snes-ds made this section\n"
#define MADE "# snes-ds made this file\n"

/* (tests: a folder standing in for the root) */
static const char* in_root(const char* path, char* buf, size_t n) {
	const char* root = getenv("SNESDS_BANANA_ROOT");
	snprintf(buf, n, "%s%s", root ? root : "", path);
	return buf;
}

static char* read_text(const char* path) {
	char full[700];
	FILE* f = fopen(in_root(path, full, sizeof(full)), "rb");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	char* b = n >= 0 && n < 1 << 20 ? malloc((size_t) n + 1) : NULL;
	if (b && fread(b, 1, (size_t) n, f) == (size_t) n) b[n] = 0;
	else free(b), b = NULL;
	fclose(f);
	return b;
}

/* The card's list, with the marks of 0.2.0 and before ("# snes-dual: ") as they are now. */
static char* read_card(bool* renamed) {
	static const char was[] = "# snes-dual", now[] = "# snes-ds";
	char* t = read_text(CARD_CONF);
	if (renamed) *renamed = false;
	if (!t) return NULL;
	char* out = t;
	for (const char* p = t; *p;) {
		const char* nl = strchr(p, '\n');
		size_t n = nl ? (size_t) (nl + 1 - p) : strlen(p);
		if (!strncmp(p, was, sizeof(was) - 1) && (p[sizeof(was) - 1] == ':' || p[sizeof(was) - 1] == ' ')) {
			memcpy(out, now, sizeof(now) - 1), out += sizeof(now) - 1;
			p += sizeof(was) - 1, n -= sizeof(was) - 1;
			if (renamed) *renamed = true;
		}
		memmove(out, p, n);
		out += n, p += n;
	}
	*out = 0;
	return t;
}

static bool write_text(const char* path, const char* text) {
	char full[700];
	return file_write_atomic(in_root(path, full, sizeof(full)), text, strlen(text));
}

/* This program's own folder. */
static bool app_dir(char* out, size_t n) {
	const char* home = getenv("SNESDS_HOME"); /* (run from a copy: launch.sh) */
	if (home && home[0]) {
		snprintf(out, n, "%s", home);
		return true;
	}
	char exe[PATH_MAX];
	ssize_t len = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
	if (len <= 0) return false;
	exe[len] = 0;
	char* slash = strrchr(exe, '/');
	if (!slash) return false;
	*slash = 0;
	snprintf(out, n, "%s", exe);
	return true;
}

/* s as one word to a shell */
static void shell_quote(const char* s, char* out, size_t n) {
	size_t o = 0;
	if (n < 3) return;
	out[o++] = '\'';
	for (; *s && o + 6 < n; ++s) {
		if (*s == '\'') memcpy(out + o, "'\\''", 4), o += 4;
		else out[o++] = *s;
	}
	out[o++] = '\'';
	out[o] = 0;
}

static const char* line_end(const char* p) {
	const char* nl = strchr(p, '\n');
	return nl ? nl + 1 : p + strlen(p);
}

/* the [snes] section's lines: from after its heading to the next heading */
static bool snes_section(const char* t, const char** from, const char** to) {
	for (const char* p = t; *p; p = line_end(p)) {
		if (strncmp(p, "[snes]", 6)) continue;
		*from = line_end(p);
		const char* e = *from;
		while (*e && *e != '[') e = line_end(e);
		*to = e;
		return true;
	}
	return false;
}

/* a key's line in there; the last one with it, as the system reads it */
static bool key_line(const char* from, const char* to, const char* key, const char** at) {
	bool found = false;
	size_t k = strlen(key);
	for (const char* p = from; p < to; p = line_end(p)) {
		const char* q = p + strspn(p, " \t");
		if (strncmp(q, key, k)) continue;
		q += k + strspn(q + k, " \t");
		if (*q == '=') *at = p, found = true;
	}
	return found;
}

bool banana_present(void) {
	char full[700];
	struct stat st;
	return stat(in_root(SYSTEM_CONF, full, sizeof(full)), &st) == 0;
}

bool banana_integration_on(void) {
	char* t = read_card(NULL);
	bool on = t && strstr(t, BLOCK_END) != NULL;
	free(t);
	return on;
}

/* t without the block, and the lines it had put aside back: a new string */
static char* without_block(const char* t) {
	char* out = malloc(strlen(t) + 1);
	if (!out) return NULL;
	size_t o = 0;
	bool in = false, added = false;
	for (const char* p = t; *p; p = line_end(p)) {
		size_t n = (size_t) (line_end(p) - p);
		if (!in && !strncmp(p, BLOCK_START, strlen(BLOCK_START)) && strncmp(p, BLOCK_END, strlen(BLOCK_END)) && strstr(p, BLOCK_END)) {
			in = true;
			continue;
		}
		if (in) {
			if (!strncmp(p, BLOCK_END, strlen(BLOCK_END))) in = false;
			if (!strncmp(p, ADDED, strlen(ADDED))) added = true;
			continue;
		}
		if (!strncmp(p, WAS, strlen(WAS))) p += strlen(WAS), n -= strlen(WAS);
		memcpy(out + o, p, n);
		o += n;
		p += n ? n - 1 : 0; /* (line_end goes on from inside this line) */
		if (*p == 0) break;
	}
	/* a section we added, with nothing else in it since */
	if (added && o >= 7 && !memcmp(out + o - 7, "[snes]\n", 7)) o -= 7;
	out[o] = 0;
	return out;
}

/* what the block's line is on this system */
static bool block_text(const char* sys, const char* card, char* out, size_t n) {
	char dir[600], play[700], q[1400];
	if (!app_dir(dir, sizeof(dir))) return false;
	bool pick = strstr(sys, "#   pick ") != NULL; /* (its own help names the key) */
	snprintf(play, sizeof(play), "%s/%s", dir, pick ? "banana-pick.sh" : "banana-play.sh");
	shell_quote(play, q, sizeof(q));
	if (pick) {
		snprintf(out, n, BLOCK_START "games with a second screen start in SNES DS (its Settings > System switches this off)\n"
		                 "pick = if [ -f %s ]; then bash %s %%ROM%%; fi\n" BLOCK_END "\n", q, q);
		return true;
	}
	/* the run line the list has now, for the other games */
	const char *from, *to, *at;
	if (!(card && snes_section(card, &from, &to) && key_line(from, to, "run", &at)) &&
	    !(snes_section(sys, &from, &to) && key_line(from, to, "run", &at)))
		return false;
	const char* v = strchr(at, '=') + 1;
	v += strspn(v, " \t");
	int vn = (int) strcspn(v, "\r\n");
	/* (that menu keeps one panel for itself when a line names run-retroarch:
	 * run''-retroarch is the same to the shell) */
	char other[1200];
	size_t o = 0;
	for (int i = 0; i < vn && o + 8 < sizeof(other); ++i) {
		if (!strncmp(v + i, "run-", 4) && i + 4 <= vn) memcpy(other + o, "run''-", 6), o += 6, i += 3;
		else other[o++] = v[i];
	}
	other[o] = 0;
	snprintf(out, n, BLOCK_START "games with a second screen start in SNES DS (its Settings > System switches this off)\n"
	                 "# snes-ds orig: %.*s\n"
	                 "run = if [ -f %s ]; then bash %s %%ROM%%; else %s; fi\n" BLOCK_END "\n", vn, v, q, q, other);
	return true;
}

static bool turn_on(char* msg, size_t msgSize) {
	char* sys = read_text(SYSTEM_CONF);
	bool renamed;
	char* was = read_card(&renamed);
	char* card = was ? without_block(was) : NULL;
	char full[700];
	struct stat st;
	bool ok = false;
	char* out = NULL;
	static char block[8000];
	if (!sys || (!was && stat(in_root(CARD_CONF, full, sizeof(full)), &st) == 0 && st.st_size > 0) || (was && !card) || !block_text(sys, card, block, sizeof(block))) {
		snprintf(msg, msgSize, "%s", tr("BananaOS's list of systems couldn't be read."));
		goto done;
	}
	if (!card) {
		/* a system that merges the card's file needs only our section in it;
		 * an older one reads it instead of its own, so it's a whole copy */
		bool merges = strstr(sys, "systems-merge") != NULL;
		card = malloc(strlen(sys) + sizeof(MADE));
		if (!card) goto done;
		strcpy(card, MADE);
		if (!merges) strcat(card, sys);
	}
	bool pick = strstr(block, "\npick = ") != NULL;
	const char *from, *to, *at;
	size_t cap = strlen(card) + strlen(block) + 256;
	out = malloc(cap);
	if (!out) goto done;
	if (!snes_section(card, &from, &to)) {
		size_t n = strlen(card);
		const char* end = strstr(block, BLOCK_END);
		snprintf(out, cap, "%s%s[snes]\n%.*s" ADDED "%s", card, n && card[n - 1] != '\n' ? "\n" : "", (int) (end - block), block, end);
	} else {
		/* the block first in the section, the player's own line for its key put aside */
		size_t o = (size_t) snprintf(out, cap, "%.*s%s%s", (int) (from - card), card, from > card && from[-1] != '\n' ? "\n" : "", block);
		const char* rest = from;
		while (key_line(rest, to, pick ? "pick" : "run", &at)) {
			/* (the last such line each time: this loop needs them in order) */
			const char* first = at;
			for (const char* p = rest; p < at; p = line_end(p)) {
				const char* q;
				if (key_line(p, line_end(p), pick ? "pick" : "run", &q)) {
					first = p;
					break;
				}
			}
			const char* e = line_end(first);
			char* grown = realloc(out, cap += sizeof(WAS));
			if (!grown) goto done;
			out = grown;
			o += (size_t) snprintf(out + o, cap - o, "%.*s" WAS "%.*s", (int) (first - rest), rest, (int) (e - first), first);
			rest = e;
		}
		snprintf(out + o, cap - o, "%s", rest);
	}
	if (was && !renamed && !strcmp(was, out)) {
		ok = true;
	} else {
		ok = write_text(CARD_CONF, out);
		fprintf(stderr, "banana: %s %s (%s)\n", ok ? "SNES DS is in" : "couldn't write", CARD_CONF, pick ? "pick" : "run");
	}
	if (ok) snprintf(msg, msgSize, "%s", tr("On. Restart BananaOS (Settings > System) for its menu to use it."));
	else snprintf(msg, msgSize, tr("Couldn't write %s."), CARD_CONF);
done:
	free(sys);
	free(was);
	free(card);
	free(out);
	return ok;
}

static bool turn_off(char* msg, size_t msgSize) {
	char* t = read_card(NULL);
	bool ok = true;
	if (t && strstr(t, BLOCK_END)) {
		char* out = without_block(t);
		ok = out != NULL;
		if (ok && !strncmp(out, MADE, sizeof(MADE) - 1)) {
			/* ours, and nothing added to it since: gone */
			char* sys = read_text(SYSTEM_CONF);
			const char* body = out + sizeof(MADE) - 1;
			if (!*body || (sys && !strcmp(body, sys))) {
				char full[700];
				ok = unlink(in_root(CARD_CONF, full, sizeof(full))) == 0 || errno == ENOENT;
			} else {
				ok = write_text(CARD_CONF, body);
			}
			free(sys);
		} else if (ok) {
			ok = write_text(CARD_CONF, out);
		}
		free(out);
		fprintf(stderr, "banana: %s\n", ok ? "SNES DS is out of the list" : "couldn't change " CARD_CONF);
	}
	free(t);
	if (ok) snprintf(msg, msgSize, "%s", tr("Off. Restart BananaOS (Settings > System) for its menu to use it."));
	else snprintf(msg, msgSize, tr("Couldn't change %s."), CARD_CONF);
	return ok;
}

bool banana_integration_set(bool on, char* msg, size_t msgSize) {
	return on ? turn_on(msg, msgSize) : turn_off(msg, msgSize);
}

void banana_integration_refresh(void) {
	char msg[200];
	if (banana_present() && banana_integration_on()) turn_on(msg, sizeof(msg));
}

int banana_pick(const char* rom) {
	uint32_t crc;
	char dir[600], q1[1400], q2[4200], launch[700];
	if (romfile_profile_crc(rom, &crc) != 2 || !profile_find_crc(crc) || !app_dir(dir, sizeof(dir))) return 1;
	snprintf(launch, sizeof(launch), "%s/launch.sh", dir);
	shell_quote(launch, q1, sizeof(q1));
	shell_quote(rom, q2, sizeof(q2));
	printf("bash %s %s\n", q1, q2);
	return 0;
}

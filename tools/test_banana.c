/* BananaOS's SNES list switched on and off, over every kind of systems.conf: off must give back exactly what was there.
 * test_banana ROOT (an empty folder), run with SNESDS_BANANA_ROOT=ROOT and SNESDS_HOME=/x/it's here */
#include "../src/esinteg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
static char root[500], msg[300];
static void put(const char* p, const char* t) {
	char f[700];
	snprintf(f, sizeof(f), "%s%s", root, p);
	if (!t) { unlink(f); return; }
	FILE* h = fopen(f, "wb");
	fputs(t, h);
	fclose(h);
}
/* t as 0.2.0 wrote it: its marks, its folder */
static char* as_020(const char* t) {
	char* o = calloc(1, strlen(t) * 2 + 1);
	while (*t) {
		if (!strncmp(t, "# snes-ds", 9)) strcat(o, "# snes-dual"), t += 9;
		else if (!strncmp(t, "it'\\''s here", 12)) strcat(o, "snes-dual"), t += 12;
		else strncat(o, t++, 1);
	}
	return o;
}
static char* get(const char* p) {
	static char b[1 << 16];
	char f[700];
	snprintf(f, sizeof(f), "%s%s", root, p);
	FILE* h = fopen(f, "rb");
	if (!h) return NULL;
	b[fread(b, 1, sizeof(b) - 1, h)] = 0;
	fclose(h);
	return b;
}
#define SYS "/etc/banana/systems.conf"
#define CARD "/data/banana/systems.conf"
#define TAIL "[nes]\nname = NES\nrun = x nes %ROM%\n[snes]\nname = SNES\nrun = /usr/libexec/banana/run-retroarch snes9x %ROM%\n[gba]\nrun = y %ROM%\n"
int main(int argc, char** argv) {
	int bad = 0;
	if (argc < 2) return 2;
	snprintf(root, sizeof(root), "%s", argv[1]);
	const char* dirs[] = { "/etc", "/etc/banana", "/data", "/data/banana" };
	for (int i = 0; i < 4; ++i) { char d[700]; snprintf(d, sizeof(d), "%s%s", root, dirs[i]); mkdir(d, 0755); }
	const char* sys[] = { TAIL, "# systems-merge\n#   pick    a command\n" TAIL };
	const char* card[] = { NULL, "", "[gba]\nrun = mine\n", "[gba]\npick = g\n\n[snes]\n", "[snes]\nrun = my %ROM%\n perf = low\npick = p1\nrun=last %ROM%\n[x]\ny = 1\n",
	                       "[gba]\nrun = no newline", "[snes]\nrun = r %ROM%", "[snes]\r\nrun = crlf %ROM%\r\npick = c\r\n[z]\r\n" };
	for (int s = 0; s < 2; ++s) for (int c = 0; c < 8; ++c) {
		put(SYS, sys[s]);
		put(CARD, card[c]);
		bool on = banana_integration_set(true, msg, sizeof(msg)) && banana_integration_on();
		char* a = get(CARD);
		char* first = strdup(a ? a : "");
		banana_integration_refresh();
		bool same = !strcmp(first, get(CARD) ? get(CARD) : "");
		if (argc > 2) printf("---- system %d, card %d\n%s", s, c, first);
		/* switched on by 0.2.0, in its folder: taken over as it would be written now; switched off from there too */
		char* was = as_020(first);
		put(CARD, was);
		bool over = banana_integration_on();
		banana_integration_refresh();
		over &= strcmp(was, first) && !strcmp(first, get(CARD) ? get(CARD) : "");
		if (c & 1) put(CARD, was);
		free(was);
		bool off = banana_integration_set(false, msg, sizeof(msg)) && !banana_integration_on();
		char* z = get(CARD);
		bool back = card[c] ? z && !strncmp(z, card[c], strlen(card[c])) && (!z[strlen(card[c])] || !strcmp(z + strlen(card[c]), "\n")) : !z; /* (a last line's missing end may have come) */
		if (!on || !same || !over || !off || !back) {
			++bad;
			printf("system %d, card %d: on %d, refresh same %d, 0.2.0's taken over %d, off %d, given back %d\n--\n%s--\n", s, c, on, same, over, off, back, z ? z : "(none)\n");
		}
		free(first);
	}
	printf("banana list: %s\n", bad ? "FAILED" : "ok");
	return bad != 0;
}

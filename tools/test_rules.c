/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* The rules of the profiles (src/profiles.h): what the macros mean, and that every game's are in order
 * (profiles_check: a map without a picture sign fails). Needs no ROM. */
#include <stdio.h>

#include "profiles.h"

static int bad;
static void is(Core* c, const char* what, bool want, const MemProbe* p) {
	if (probes_match(c, p) == want) return;
	printf("FAIL  %s should %s\n", what, want ? "hold" : "not hold");
	++bad;
}
static void say(const char* id, const char* what) { printf("      %s: %s\n", id, what); }

#define A 0x7E0010
#define B 0x7E0011
#define IS(want, ...) is(c, #__VA_ARGS__, want, (const MemProbe[PROBES]) { __VA_ARGS__ })

int main(void) {
	Core* c = core_new();
	core_wram(c)[0x10] = 7, core_wram(c)[0x11] = 0x81;
	IS(true, { 0 });
	IS(true, PROBE(A, 7));
	IS(false, PROBE(A, 8));
	IS(true, PROBE(A, 7), PROBE(B, 0x81));
	IS(false, PROBE(A, 7), PROBE(B, 0x80));
	IS(true, PROBE_IN(A, 1, 2, 3, 4, 5, 6, 8, 7));
	IS(false, PROBE_IN(A, 1, 2, 3));
	IS(false, PROBE_IN(A, 1, 2, 3, 4)); /* (the places left are not zeros to match) */
	IS(true, PROBE_NOT(A, 0));
	IS(false, PROBE_NOT(A, 0, 7));
	IS(true, PROBE_RANGE(A, 7, 9));
	IS(true, PROBE_RANGE(A, 0, 7));
	IS(false, PROBE_RANGE(A, 8, 9));
	IS(false, PROBE_OUTSIDE(A, 7, 9));
	IS(true, PROBE_OUTSIDE(A, 8, 0xFF));
	IS(true, PROBE_BITS(B, 0x80, 0x80));
	IS(false, PROBE_BITS(B, 0x02, 0x02));
	IS(true, PROBE_BITS(B, 0x02, 0));
	IS(true, PROBE(A, 1), OR, PROBE(B, 0x81));
	IS(true, PROBE(A, 7), OR, PROBE(B, 1));
	IS(false, PROBE(A, 1), PROBE(B, 0x81), OR, PROBE(A, 7), PROBE(B, 1));
	IS(true, PROBE(A, 1), OR, PROBE(A, 2), OR, PROBE(A, 7), PROBE(B, 0x81));
	IS(false, PROBE(A, 1), OR, PROBE(A, 2), OR, PROBE(A, 7), PROBE(B, 1));
	core_wram(c)[0x10] = 0;
	IS(false, PROBE_IN(A, 1, 2));
	IS(false, PROBE_RANGE(A, 1, 2));
	core_free(c);
	const int wrong = profiles_check(say);
	printf("rules: %s\n", bad + wrong ? "NOT ok" : "ok");
	return bad + wrong > 0;
}

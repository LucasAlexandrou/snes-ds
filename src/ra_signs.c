/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
#include "ra_signs.h"

#include <string.h>

/* (a set has up to a few hundred achievements, few of them with a sign; with no room left the one used longest ago goes) */
#define MAX_SEEN 64

typedef struct {
	uint32_t id;
	bool used, underWay, shown;
	uint32_t last;   /* challenge: last known under way; counter: last went on */
	uint32_t shownAt;
	int tenth;       /* counter: the furthest tenth a sign was up for */
} Seen;
static Seen challenges[MAX_SEEN], counters[MAX_SEEN];

void signs_clear(void) {
	memset(challenges, 0, sizeof(challenges));
	memset(counters, 0, sizeof(counters));
}

static Seen* seen(Seen* all, uint32_t id, uint32_t now, bool* isNew) {
	Seen* at = &all[0];
	for (int i = 0; i < MAX_SEEN; ++i) {
		if (all[i].used && all[i].id == id) return *isNew = false, &all[i];
		if (!all[i].used) {
			if (at->used) at = &all[i];
		} else if (at->used && now - all[i].last > now - at->last) {
			at = &all[i];
		}
	}
	*at = (Seen) { .id = id, .used = true, .last = now };
	*isNew = true;
	return at;
}

bool signs_challenge_begins(uint32_t id, uint32_t now, bool settled) {
	bool isNew;
	Seen* s = seen(challenges, id, now, &isNew);
	bool rested = isNew || (!s->underWay && now - s->last >= CHALLENGE_REST_MS);
	s->underWay = true;
	s->last = now;
	return settled && rested;
}

void signs_challenge_ends(uint32_t id, uint32_t now) {
	for (int i = 0; i < MAX_SEEN; ++i) {
		if (challenges[i].used && challenges[i].id == id && challenges[i].underWay) challenges[i].underWay = false, challenges[i].last = now;
	}
}

bool signs_counter(uint32_t id, float percent, uint32_t now, bool settled) {
	bool isNew;
	Seen* s = seen(counters, id, now, &isNew);
	bool stood = isNew || now - s->last >= COUNTER_REST_MS;
	s->last = now;
	int tenth = (int) (percent / 10);
	bool rested = !s->shown || now - s->shownAt >= SIGN_MS + COUNTER_REST_MS;
	if (!settled) {
		if (tenth > s->tenth) s->tenth = tenth;
		return false;
	}
	if (!stood && !(rested && tenth > s->tenth)) return false;
	s->shown = true;
	s->shownAt = now;
	s->tenth = stood ? tenth : tenth > s->tenth ? tenth : s->tenth;
	return true;
}

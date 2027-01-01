/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from SNES-DS (github.com/lunasvalle02-design/SNES-DS). */
/* The profile engine: finding a game's profile and evaluating it. No game's
 * data lives here; profiles are in games/<id>/profile.c. */
#include "profiles.h"

#include <stddef.h>
#include <string.h>

/* games/games.c */
extern const Profile* const games[];

uint32_t rom_crc32(const uint8_t* rom, size_t size) {
	/* a 512-byte copier header doesn't count */
	if (size % 0x8000 == 512) {
		rom += 512;
		size -= 512;
	}
	static uint32_t table[256];
	if (!table[1]) {
		for (int i = 255; i >= 0; i--) { /* (table[1] last: it says the table is whole) */
			uint32_t c = (uint32_t)i;
			for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320 & -(c & 1));
			table[i] = c;
		}
	}
	uint32_t crc = 0xFFFFFFFF;
	for (size_t i = 0; i < size; i++) crc = table[(crc ^ rom[i]) & 0xFF] ^ (crc >> 8);
	return ~crc;
}

const Profile* profile_find(const uint8_t* rom, size_t size) { return profile_find_crc(rom_crc32(rom, size)); }

const Profile* profile_find_crc(uint32_t crc) {
	for (int i = 0; games[i]; i++) {
		for (int j = 0; j < 4 && games[i]->crc32[j]; j++) {
			if (games[i]->crc32[j] == crc) return games[i];
		}
	}
	return NULL;
}

bool profile_has_header(const char* title) {
	for (int i = 0; games[i]; i++) {
		if (games[i]->header && !strcmp(games[i]->header, title)) return true;
	}
	return false;
}

bool probes_match(Core* c, const MemProbe* p) {
	bool all = true;
	for (int i = 0; i < PROBES && p[i].addr; i++) {
		if (p[i].addr == OR_ADDR) {
			if (all) return true;
			all = true;
			continue;
		}
		if (!all) continue;
		const uint8_t b = core_probe(c, p[i].addr) & p[i].mask;
		bool is = p[i].range && b >= p[i].v[0] && b <= p[i].v[1];
		for (int k = 0; k < p[i].n && k < 8; k++) is = is || b == p[i].v[k];
		all = is != p[i].not;
	}
	return all;
}

bool tiles_match(Core* c, const TileSign* t) {
	if (!t->bg) return true;
	for (int y = t->y0; y <= t->y1; y++) {
		for (int x = 0; x + t->n <= 32; x++) {
			const uint16_t first = core_tile(c, t->bg, x, y);
			int k = 1;
			while (k < t->n && core_tile(c, t->bg, x + k, y) == (uint16_t) (first + t->from[k])) k++;
			if (k == t->n) return true;
		}
	}
	return false;
}
/* too short, or the same tile over and over, as an empty row has */
static bool word_wrong(const TileSign* t) {
	int other = 0;
	for (int k = 1; k < t->n && k < 8; k++) other += t->from[k] != t->from[k - 1];
	return t->bg && (t->bg > 4 || t->y1 > 31 || t->y0 > t->y1 || t->n < 4 || t->n > 8 || t->from[0] || other < 3);
}

static int rule_wrong(const MemProbe* p) {
	if (p[PROBES - 1].addr == OR_ADDR) return 1; /* nothing after it */
	for (int i = 0; i < PROBES && p[i].addr; i++) {
		if (p[i].addr == OR_ADDR) {
			if (!i || p[i - 1].addr == OR_ADDR || !p[i + 1].addr) return 1;
			continue;
		}
		if (p[i].addr > AT_VRAM(0xFFFF) || !p[i].mask || p[i].n > 8 || (!p[i].n && !p[i].range) || (p[i].range && p[i].v[0] > p[i].v[1])) return 1;
		for (int k = 0; k < p[i].n; k++)
			if (p[i].v[k] & ~p[i].mask) return 1; /* (never) */
	}
	return 0;
}
/* does any of its alternatives rest on a single byte? */
static bool rule_thin(const MemProbe* p) {
	int n = 0;
	for (int i = 0; i < PROBES && p[i].addr; i++) {
		if (p[i].addr != OR_ADDR) { n++; continue; }
		if (n < 2) return true;
		n = 0;
	}
	return n < 2;
}

static int wrong(void (*say)(const char*, const char*), const Profile* p, const char* what) {
	say(p->id, what);
	return 1;
}
int profiles_check(void (*say)(const char* id, const char* what)) {
	int bad = 0;
	for (int i = 0; games[i]; i++) {
		const Profile* p = games[i];
		for (int k = 0; k < SPLITS && p->split[k].layers; k++) {
			if (rule_wrong(p->split[k].when)) bad += wrong(say, p, "a split rule that can't be right");
			if (word_wrong(&p->split[k].word)) bad += wrong(say, p, "a word in the tilemap that can't be right");
			if (p->split[k].mapOf > 4 || (p->split[k].mapOf && !(p->split[k].layers & 1 << (p->split[k].mapOf - 1)))) bad += wrong(say, p, "a tilemap of a background that the rule doesn't take");
			if (rule_thin(p->split[k].when) && !p->split[k].word.bg && !p->thinRule) bad += wrong(say, p, "a split rule on a single byte: add another condition, or say why not (thinRule)");
		}
		if (rule_wrong(p->home)) bad += wrong(say, p, "home can't be right");
		int depth = 0;
		for (const MapSpec* m = p->map.enabled ? &p->map : NULL; m; m = m->orElse) {
			if (++depth > 4) {
				bad += wrong(say, p, "orElse goes round in circles");
				break;
			}
			if (rule_wrong(m->live) || rule_wrong(m->shown) || rule_wrong(m->open2If)) bad += wrong(say, p, "a rule of the map that can't be right");
			if (!m->live[0].addr || !m->shown[0].addr) bad += wrong(say, p, "a map without `live` or `shown`");
			if (!m->sign[0].w && !m->noSign) bad += wrong(say, p, "a map without a picture sign: add one (the harness's `sign`), or say why not (noSign)");
			for (int k = 0; k < SIGNS && m->sign[k].w; k++) {
				const PictureSign* s = &m->sign[k];
				if (s->x < 0 || s->y < 0 || s->h < 1 || s->x + s->w > CORE_W || s->y + s->h > CORE_H || !s->is) bad += wrong(say, p, "a picture sign outside the picture, or without its checksum");
			}
			if (m->noSign) say(p->id, m->noSign);
		}
		if (p->thinRule) say(p->id, p->thinRule);
	}
	return bad;
}

const SplitRule* profile_split(const Profile* p, Core* c) {
	if (!p) return NULL;
	for (int i = 0; i < SPLITS && p->split[i].layers; i++) {
		if (probes_match(c, p->split[i].when) && tiles_match(c, &p->split[i].word)) return &p->split[i];
	}
	return NULL;
}

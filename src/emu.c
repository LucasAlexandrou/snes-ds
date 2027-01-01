/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
#include "emu.h"

#include "fileutil.h"
#include "profiles.h"
#include "romfile.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* ------------------------------------------------------------ battery save */

static uint8_t* read_file(const char* path, size_t* size) {
	FILE* f = fopen(path, "rb");
	*size = 0;
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	uint8_t* d = n > 0 && n < 64 << 20 ? malloc((size_t) n) : NULL;
	if (d && fread(d, 1, (size_t) n, f) != (size_t) n) free(d), d = NULL;
	fclose(f);
	if (d) *size = (size_t) n;
	return d;
}

static void sram_open(Emu* e) {
	e->sramQuiet = -1;
	e->sramSize = core_sram(e->core, NULL);
	if (!e->sramSize) return;
	e->sram = malloc(e->sramSize);
	e->sramNow = malloc(e->sramSize);
	size_t n;
	uint8_t* d = read_file(e->sav, &n);
	struct stat st;
	if (d) {
		/* another emulator's file can be longer (padded, or with a clock's bytes after it) */
		if (n < e->sramSize || !core_load_sram(e->core, d, e->sramSize)) {
			fprintf(stderr, "save: %s is %zu bytes, this game's are %zu: left alone, and not written over\n", e->sav, n, e->sramSize);
			e->saveBroken = true;
		} else {
			e->savFound = true;
		}
		free(d);
	} else if (stat(e->sav, &st) == 0 && st.st_size > 0) {
		fprintf(stderr, "save: can't read %s: not written over\n", e->sav);
		e->saveBroken = true;
	}
	core_sram(e->core, e->sram);
}

bool emu_save_flush(Emu* e) {
	if (!e->sramSize || e->sramQuiet < 0) return true;
	e->sramQuiet = -1;
	if (e->saveBroken) return false;
	core_sram(e->core, e->sramNow);
	struct stat st;
	if (e->backup[0] && stat(e->backup, &st) != 0 && stat(e->sav, &st) == 0) {
		size_t n;
		uint8_t* old = read_file(e->sav, &n);
		bool ok = old && file_write_atomic(e->backup, old, n);
		free(old);
		if (!ok) {
			fprintf(stderr, "save: couldn't back up %s: not written\n", e->sav);
			e->sramQuiet = 0; /* (tried again) */
			return false;
		}
		fprintf(stderr, "save: %s backed up to %s\n", e->sav, e->backup);
	}
	/* (a longer file's extra bytes are kept) */
	size_t n;
	uint8_t* old = read_file(e->sav, &n);
	bool ok;
	if (old && n > e->sramSize) {
		memcpy(old, e->sramNow, e->sramSize);
		ok = file_write_atomic(e->sav, old, n);
	} else {
		ok = file_write_atomic(e->sav, e->sramNow, e->sramSize);
	}
	free(old);
	if (!ok) {
		fprintf(stderr, "save: couldn't write %s\n", e->sav);
		e->sramQuiet = 0;
		return false;
	}
	memcpy(e->sram, e->sramNow, e->sramSize);
	++e->saves;
	return true;
}

bool emu_save_differs(Emu* e) {
	if (!e->sramSize || !e->savFound) return false;
	core_sram(e->core, e->sramNow);
	return memcmp(e->sram, e->sramNow, e->sramSize) != 0;
}

void emu_save_keep(Emu* e) {
	core_load_rom(e->core, e->rom, e->romSize);
	core_load_sram(e->core, e->sram, e->sramSize);
	e->sramQuiet = -1;
}

void emu_save_tick(Emu* e) {
	if (!e->sramSize || core_frame_count(e->core) % 20) return;
	core_sram(e->core, e->sramNow);
	if (memcmp(e->sram, e->sramNow, e->sramSize)) {
		memcpy(e->sram, e->sramNow, e->sramSize);
		e->sramQuiet = 0;
	} else if (e->sramQuiet >= 0 && ++e->sramQuiet >= 3) {
		emu_save_flush(e);
	}
}

/* ------------------------------------------------------------ the game */

bool emu_open(Emu* e, const char* rom, const char* sav, const char* backup) {
	memset(e, 0, sizeof(*e));
	e->rom = romfile_read(rom, &e->romSize);
	e->core = e->rom ? core_new() : NULL;
	if (!e->core || !core_load_rom(e->core, e->rom, e->romSize)) {
		fprintf(stderr, "can't load %s\n", rom);
		core_free(e->core);
		free(e->rom);
		memset(e, 0, sizeof(*e));
		return false;
	}
	e->crc = rom_crc32(e->rom, e->romSize);
	snprintf(e->code, sizeof(e->code), "%08X", e->crc);
	snprintf(e->sav, sizeof(e->sav), "%s", sav);
	snprintf(e->backup, sizeof(e->backup), "%s", backup ? backup : "");
	sram_open(e);
	return true;
}

void emu_close(Emu* e) {
	if (!e->core) return;
	if (e->sramSize) {
		core_sram(e->core, e->sramNow);
		if (memcmp(e->sram, e->sramNow, e->sramSize)) e->sramQuiet = 0;
		emu_save_flush(e);
	}
	core_free(e->core);
	free(e->rom);
	free(e->sram);
	free(e->sramNow);
	memset(e, 0, sizeof(*e));
}

void emu_reset(Emu* e) {
	uint8_t* keep = e->sramSize ? malloc(e->sramSize) : NULL;
	if (keep) core_sram(e->core, keep);
	core_load_rom(e->core, e->rom, e->romSize);
	if (keep) core_load_sram(e->core, keep, e->sramSize);
	free(keep);
}

/* ------------------------------------------------------------ states */

/* the file: "SNESDUAL", the version, the ROM's CRC32, the core state's size, the state */
#define STATE_MAGIC "SNESDUAL"
#define STATE_HEAD 20

bool emu_state_save(Emu* e, const char* path) {
	size_t n = core_state_size(e->core);
	uint8_t* b = malloc(STATE_HEAD + n);
	if (!b) return false;
	uint32_t v[3] = { 1, e->crc, (uint32_t) n };
	memcpy(b, STATE_MAGIC, 8);
	memcpy(b + 8, v, sizeof(v));
	core_save_state(e->core, b + STATE_HEAD);
	bool ok = file_write_atomic(path, b, STATE_HEAD + n);
	free(b);
	return ok;
}

int emu_state_load(Emu* e, const char* path) {
	size_t n;
	uint8_t* b = read_file(path, &n);
	if (!b) return STATE_NONE;
	uint32_t v[3];
	int r = STATE_OK;
	if (n < STATE_HEAD || memcmp(b, STATE_MAGIC, 8)) {
		r = STATE_BAD;
	} else {
		memcpy(v, b + 8, sizeof(v));
		if (v[1] != e->crc) r = STATE_OTHER_GAME;
		else if (n != STATE_HEAD + (size_t) v[2]) r = STATE_BAD;
		else if (v[0] != 1 || v[2] != core_state_size(e->core) || !core_load_state(e->core, b + STATE_HEAD, v[2])) r = STATE_OLD;
	}
	free(b);
	return r;
}

/* ------------------------------------------------------------ rewind */

/* The newest state is kept whole. Each entry before it is what to XOR into the
 * one after to get it: runs of (equal words to skip, words that differ). */
static struct {
	uint32_t *cur, *next, *pack; /* whole states, in words; scratch */
	size_t words, stateSize;
	uint32_t** diff;
	uint32_t* diffWords;
	int cap, head, count;
	size_t bytes, maxBytes;
	bool have;
} rw;

void emu_rewind_clear(void) {
	for (int i = 0; i < rw.cap; ++i) {
		free(rw.diff[i]);
		rw.diff[i] = NULL;
	}
	rw.head = rw.count = 0;
	rw.bytes = 0;
	rw.have = false;
}

void emu_rewind_free(void) {
	emu_rewind_clear();
	free(rw.cur);
	free(rw.next);
	free(rw.pack);
	free(rw.diff);
	free(rw.diffWords);
	memset(&rw, 0, sizeof(rw));
}

bool emu_rewind_init(Emu* e, int entries, size_t maxBytes) {
	emu_rewind_free();
	if (entries < 1) return false;
	rw.stateSize = core_state_size(e->core);
	rw.words = (rw.stateSize + 3) / 4;
	rw.cur = calloc(rw.words, 4);
	rw.next = calloc(rw.words, 4);
	rw.pack = malloc(rw.words * 8 + 16);
	rw.diff = calloc((size_t) entries, sizeof(*rw.diff));
	rw.diffWords = calloc((size_t) entries, sizeof(*rw.diffWords));
	if (!rw.cur || !rw.next || !rw.pack || !rw.diff || !rw.diffWords) {
		rw.cap = 0;
		emu_rewind_free();
		return false;
	}
	rw.cap = entries;
	rw.maxBytes = maxBytes;
	return true;
}

static void drop_oldest(void) {
	int i = (rw.head - rw.count + rw.cap) % rw.cap;
	rw.bytes -= rw.diffWords[i] * 4;
	free(rw.diff[i]);
	rw.diff[i] = NULL;
	--rw.count;
}

void emu_rewind_append(Emu* e) {
	if (!rw.cap) return;
	core_save_state(e->core, (uint8_t*) rw.next);
	if (rw.have) {
		size_t n = 0, i = 0;
		while (i < rw.words) {
			size_t from = i;
			while (i < rw.words && rw.cur[i] == rw.next[i]) ++i;
			if (i == rw.words) break;
			size_t at = n;
			n += 2;
			rw.pack[at] = (uint32_t) (i - from);
			/* (a lone equal word inside a change costs less in the run than a new one) */
			size_t s = i;
			while (i < rw.words && (rw.cur[i] != rw.next[i] || (i + 1 < rw.words && rw.cur[i + 1] != rw.next[i + 1]))) {
				rw.pack[n++] = rw.cur[i] ^ rw.next[i];
				++i;
			}
			rw.pack[at + 1] = (uint32_t) (i - s);
		}
		uint32_t* d = malloc(n * 4 + 4);
		if (!d) {
			emu_rewind_clear();
			return;
		}
		memcpy(d, rw.pack, n * 4);
		if (rw.count == rw.cap) drop_oldest();
		rw.diff[rw.head] = d;
		rw.diffWords[rw.head] = (uint32_t) n;
		rw.head = (rw.head + 1) % rw.cap;
		++rw.count;
		rw.bytes += n * 4;
		while (rw.count > 1 && rw.bytes > rw.maxBytes) drop_oldest();
	}
	uint32_t* t = rw.cur;
	rw.cur = rw.next, rw.next = t;
	rw.have = true;
}

bool emu_rewind_step(Emu* e) {
	if (!rw.cap || !rw.have || !rw.count) return false;
	int i = rw.head = (rw.head - 1 + rw.cap) % rw.cap;
	const uint32_t* d = rw.diff[i];
	size_t at = 0;
	for (size_t k = 0; k < rw.diffWords[i];) {
		at += d[k++];
		for (uint32_t n = d[k++]; n; --n) rw.cur[at++] ^= d[k++];
	}
	rw.bytes -= rw.diffWords[i] * 4;
	free(rw.diff[i]);
	rw.diff[i] = NULL;
	--rw.count;
	return core_load_state(e->core, (const uint8_t*) rw.cur, rw.stateSize);
}

/* ------------------------------------------------------------ the game list */

bool emu_rom_file_code(const char* path, char code[9]) {
	uint32_t crc;
	switch (romfile_profile_crc(path, &crc)) {
	case 0: return false;
	case 1: strcpy(code, NO_CODE); return true;
	default: snprintf(code, 9, "%08X", crc); return true;
	}
}

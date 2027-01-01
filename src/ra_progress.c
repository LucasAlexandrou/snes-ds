/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
#include "ra_progress.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "fileutil.h"
#include "rc_client_internal.h"
#include "rcheevos/rc_internal.h"
#include "rhash/md5.h"

/* The file: rcheevos' progress, then this and the MD5 of the state's file. (0.3.0 and before read only the first
 * part: going back to them works.) */
#define ID_TAG "SNESDS-STATE-ID1"
#define ID_TAG_N 16
#define ID_N (ID_TAG_N + 16)

const char* ra_progress_word(int result) {
	static const char* const words[] = { "goes on", "started clean: none was saved with it", "started clean: saved before 0.3.1, which didn't note the state",
		"started clean: it's another state's", "started clean: it can't be read", "started clean: it isn't what the game's memory holds" };
	return words[result];
}

static uint8_t* read_whole(const char* path, size_t* n) {
	FILE* f = fopen(path, "rb");
	*n = 0;
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	long size = ftell(f);
	rewind(f);
	uint8_t* d = size > 0 && size < 64 << 20 ? malloc((size_t) size) : NULL;
	if (d && fread(d, 1, (size_t) size, f) != (size_t) size) free(d), d = NULL;
	fclose(f);
	if (d) *n = (size_t) size;
	return d;
}

static bool state_id(const char* statePath, uint8_t id[16]) {
	size_t n;
	uint8_t* d = read_whole(statePath, &n);
	if (!d) return false;
	md5_state_t m;
	md5_init(&m);
	md5_append(&m, d, (int) n);
	md5_finish(&m, id);
	free(d);
	return true;
}

/* every watched address: now, the frame before and the last other value all as the memory is */
static void remember_now(rc_client_t* c) {
	rc_memrefs_t* all = c->game->runtime.memrefs;
	if (!all) return;
	for (rc_memref_list_t* l = &all->memrefs; l; l = l->next) {
		for (rc_memref_t* m = l->items; m < l->items + l->count; ++m) {
			if (m->value.type == RC_VALUE_TYPE_NONE) continue;
			m->value.value = m->value.prior = rc_peek_value(m->address, m->value.size, c->state.legacy_peek, c);
			m->value.changed = 0;
		}
	}
	/* (made from those, each after the ones it's made from) */
	for (rc_modified_memref_list_t* l = &all->modified_memrefs; l; l = l->next) {
		for (rc_modified_memref_t* m = l->items; m < l->items + l->count; ++m) {
			m->memref.value.value = m->memref.value.prior = rc_get_modified_memref_value(m, c->state.legacy_peek, c);
			m->memref.value.changed = 0;
		}
	}
}

static bool memory_matches(rc_client_t* c) {
	rc_memrefs_t* all = c->game->runtime.memrefs;
	if (!all) return true;
	for (rc_memref_list_t* l = &all->memrefs; l; l = l->next)
		for (rc_memref_t* m = l->items; m < l->items + l->count; ++m)
			if (m->value.type != RC_VALUE_TYPE_NONE && m->value.value != rc_peek_value(m->address, m->value.size, c->state.legacy_peek, c)) return false;
	return true;
}

static void remember_locked(rc_client_t* c) {
	rc_mutex_lock(&c->state.mutex);
	remember_now(c);
	rc_mutex_unlock(&c->state.mutex);
}

void ra_progress_clean(rc_client_t* c) {
	if (!rc_client_is_game_loaded(c)) return;
	rc_client_deserialize_progress_sized(c, NULL, 0);
	remember_locked(c);
}

int ra_progress_load(rc_client_t* c, const char* statePath) {
	if (!rc_client_is_game_loaded(c)) return PROGRESS_NONE;
	char path[1200];
	snprintf(path, sizeof(path), "%s.ra", statePath);
	size_t n;
	uint8_t* d = read_whole(path, &n);
	uint8_t id[16];
	int r = PROGRESS_OK;
	if (!d) r = PROGRESS_NONE;
	else if (n <= ID_N || memcmp(d + n - ID_N, ID_TAG, ID_TAG_N)) r = PROGRESS_NO_ID;
	else if (!state_id(statePath, id) || memcmp(d + n - 16, id, 16)) r = PROGRESS_OTHER;
	if (r == PROGRESS_OK) {
		/* (an address that's new in the set since isn't in the file: it starts as it is now) */
		remember_locked(c);
		if (rc_client_deserialize_progress_sized(c, d, n - ID_N) != RC_OK) r = PROGRESS_BAD;
		else if (!memory_matches(c)) r = PROGRESS_MEMORY;
	}
	free(d);
	if (r != PROGRESS_OK) ra_progress_clean(c);
	return r;
}

bool ra_progress_save(rc_client_t* c, const char* statePath) {
	char path[1200];
	snprintf(path, sizeof(path), "%s.ra", statePath);
	size_t n = rc_client_is_game_loaded(c) ? rc_client_progress_size(c) : 0;
	uint8_t* d = n ? malloc(n + ID_N) : NULL;
	bool ok = d && rc_client_serialize_progress_sized(c, d, n) == RC_OK && state_id(statePath, d + n + ID_TAG_N);
	if (ok) {
		memcpy(d + n, ID_TAG, ID_TAG_N);
		ok = file_write_atomic(path, d, n + ID_N);
	}
	free(d);
	if (!ok) unlink(path); /* (an older state's wouldn't be used, but it's no use either) */
	return ok;
}

/* ------------------------------------------------------------ what unlocked it */

static void log_operand(const rc_operand_t* o) {
	if (!rc_operand_is_memref(o)) {
		fprintf(stderr, "%u", o->value.num);
		return;
	}
	const rc_memref_t* m = o->value.memref;
	const rc_memref_value_t* v = &m->value;
	if (v->memref_type == RC_MEMREF_TYPE_MODIFIED_MEMREF) fputs("(made)", stderr);
	else fprintf(stderr, "%s%05x/%u", o->type == RC_OPERAND_DELTA ? "before " : o->type == RC_OPERAND_PRIOR ? "last other " : "", m->address, v->size);
	fprintf(stderr, "[%u%s, last other %u]", v->value, v->changed ? " new" : "", v->prior);
}

static void log_conditions(const char* name, const rc_condset_t* s) {
	if (!s) return;
	fprintf(stderr, "ra:   %s:", name);
	for (const rc_condition_t* k = s->conditions; k; k = k->next) {
		fprintf(stderr, " {%u ", k->type);
		log_operand(&k->operand1);
		fprintf(stderr, " op%u ", k->oper);
		log_operand(&k->operand2);
		if (k->required_hits) fprintf(stderr, " hits %u/%u", k->current_hits, k->required_hits);
		fputc('}', stderr);
	}
	fputc('\n', stderr);
}

void ra_progress_log(rc_client_t* c, uint32_t id) {
	if (!c->game) return;
	for (const rc_client_subset_info_t* s = c->game->subsets; s; s = s->next) {
		for (uint32_t i = 0; i < s->public_.num_achievements; ++i) {
			const rc_client_achievement_info_t* a = &s->achievements[i];
			if (a->public_.id != id || !a->trigger) continue;
			log_conditions("all of", a->trigger->requirement);
			for (const rc_condset_t* alt = a->trigger->alternative; alt; alt = alt->next) log_conditions("or", alt);
		}
	}
}

/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
#include "statepic.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "emu.h"
#include "fileutil.h"
#include "profiles.h"

SDL_Surface* image_load(const char* path); /* image.c */

unsigned char* stbi_write_png_to_mem(const unsigned char* pixels, int stride, int w, int h, int n, int* size); /* (png_write.c) */

#define MARK "SNDSPIC1" /* and the state file's CRC32 */
enum { MARK_SIZE = 12 };

static struct {
	pthread_t thread;
	bool running, missing;
	char state[1024];
	uint32_t px[SNES_W * SNES_H * 2];
} job;

static void name_of(const char* state, char* out, size_t n) { snprintf(out, n, "%s.png", state); }

static uint8_t* whole(const char* path, size_t* size) {
	FILE* f = fopen(path, "rb");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	const long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	uint8_t* b = n > 0 ? malloc((size_t) n) : NULL;
	if (b && fread(b, 1, (size_t) n, f) != (size_t) n) free(b), b = NULL;
	fclose(f);
	*size = (size_t) n;
	return b;
}
static bool crc_of(const char* path, uint32_t* crc) {
	size_t n;
	uint8_t* b = whole(path, &n);
	if (b) *crc = rom_crc32(b, n);
	free(b);
	return b != NULL;
}
/* the picture's mark is this state's */
static bool is_of(const char* state, uint32_t crc) {
	char path[1040];
	uint8_t mark[MARK_SIZE];
	name_of(state, path, sizeof(path));
	FILE* f = fopen(path, "rb");
	if (!f) return false;
	const bool got = !fseek(f, -MARK_SIZE, SEEK_END) && fread(mark, 1, sizeof(mark), f) == sizeof(mark);
	fclose(f);
	return got && !memcmp(mark, MARK, 8) && !memcmp(mark + 8, &crc, 4);
}

static void* worker(void* arg) {
	(void) arg;
	uint32_t crc;
	if (!crc_of(job.state, &crc) || (job.missing && is_of(job.state, crc))) return NULL;
	int size = 0;
	unsigned char* png = stbi_write_png_to_mem((const unsigned char*) job.px, SNES_W * 4, SNES_W, SNES_H * 2, 4, &size);
	uint8_t* b = png ? malloc((size_t) size + MARK_SIZE) : NULL;
	if (b) {
		char path[1040];
		name_of(job.state, path, sizeof(path));
		memcpy(b, png, (size_t) size);
		memcpy(b + size, MARK, 8);
		memcpy(b + size + 8, &crc, 4);
		if (!file_write_atomic(path, b, (size_t) size + MARK_SIZE)) fprintf(stderr, "couldn't write %s\n", path);
	}
	free(b);
	free(png);
	return NULL;
}

void statepic_finish(void) {
	if (job.running) pthread_join(job.thread, NULL);
	job.running = false;
}

void statepic_write(const char* state, const uint32_t* game, int y0, int y1, const uint32_t* second, bool missing) {
	statepic_finish();
	snprintf(job.state, sizeof(job.state), "%s", state);
	job.missing = missing;
	for (int i = 0; i < SNES_W * SNES_H; i++) job.px[i] = 0xFF000000u;
	if (y0 >= 0 && y1 <= SNES_H && y1 > y0) memcpy(job.px + y0 * SNES_W, game, (size_t) (y1 - y0) * SNES_W * 4);
	memcpy(job.px + SNES_W * SNES_H, second, SNES_W * SNES_H * 4);
	for (int i = 0; i < SNES_W * SNES_H * 2; i++) job.px[i] |= 0xFF000000u;
	job.running = !pthread_create(&job.thread, NULL, worker, NULL);
	if (!job.running) worker(NULL);
}

SDL_Surface* statepic_load(const char* state) {
	uint32_t crc;
	char path[1040];
	name_of(state, path, sizeof(path));
	FILE* f = fopen(path, "rb");
	if (!f) return NULL;
	fclose(f);
	if (!crc_of(state, &crc) || !is_of(state, crc)) return NULL;
	SDL_Surface* s = image_load(path);
	if (s && (s->w != SNES_W || s->h != SNES_H * 2)) SDL_FreeSurface(s), s = NULL;
	return s;
}

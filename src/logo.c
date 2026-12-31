/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * The idea and the queue are from GBA DS's logo.c (github.com/kyannon/gba-ds, by kyannon and contributors). */
#include "logo.h"

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/resource.h>
#include <sys/syscall.h>
#endif

#include "core.h"
#include "romfile.h"

int stbi_write_png(char const* filename, int w, int h, int comp, const void* data, int stride_in_bytes); /* (png_write.c) */

static void nap(int ms) {
	struct timespec ts = { 0, ms * 1000000L };
	nanosleep(&ts, NULL);
}

uint8_t* logo_make(const uint8_t* rom, size_t romSize, const Profile* p, int* w, int* h, const volatile bool* stop, const volatile int* napMs) {
	const LogoSpec* L = &p->logo;
	Core* c = core_new();
	uint8_t* rgba = NULL;
	if (!c || !core_load_rom(c, rom, romSize)) goto out;
	core_set_render(c, false);
	for (int i = 0; i < LOGO_STEPS && L->steps[i].frames; i++) {
		core_set_pad(c, 0, L->steps[i].buttons);
		for (int f = 0; f < L->steps[i].frames; f++) {
			if (stop && *stop) goto out;
			core_run_frame(c);
			if (napMs && *napMs) nap(*napMs);
		}
	}
	int x0 = L->x0, y0 = L->y0, x1 = L->x1 ? L->x1 : CORE_W, y1 = L->y1 ? L->y1 : CORE_H;
	core_set_render(c, true);
	core_split_layers(c, L->layers, 0, CORE_H);
	core_run_frame(c);
	const uint32_t* f = core_split_frame(c);
#define DRAWN(v) ((v) >> 24 && (!L->dark || ((v) >> 16 & 255) > L->dark || ((v) >> 8 & 255) > L->dark || ((v) & 255) > L->dark))
	/* the box of what's drawn */
	int bx0 = x1, by0 = y1, bx1 = -1, by1 = -1, count = 0;
	for (int y = y0; y < y1; y++) {
		for (int x = x0; x < x1; x++) {
			if (!DRAWN(f[y * CORE_W + x])) continue;
			count++;
			if (x < bx0) bx0 = x;
			if (x > bx1) bx1 = x;
			if (y < by0) by0 = y;
			by1 = y;
		}
	}
	if (count < 400) goto out;
	*w = bx1 - bx0 + 1;
	*h = by1 - by0 + 1;
	rgba = calloc((size_t)*w * *h, 4);
	for (int y = 0; rgba && y < *h; y++) {
		for (int x = 0; x < *w; x++) {
			uint32_t v = f[(by0 + y) * CORE_W + bx0 + x];
			uint8_t* o = &rgba[(y * *w + x) * 4];
			if (!DRAWN(v)) continue;
			o[0] = v >> 16, o[1] = v >> 8, o[2] = v, o[3] = 255;
		}
	}
out:
	if (c) core_free(c);
	return rgba;
}

uint8_t* logo_scale(const uint8_t* src, int sw, int sh, int w, int h) {
	uint8_t* out = malloc((size_t)w * h * 4);
	if (!out) return NULL;
	double kx = (double)sw / w, ky = (double)sh / h;
	for (int y = 0; y < h; y++) {
		double ya = y * ky, yb = ya + ky;
		/* all within the source's row the line above was: the same again */
		if (y && (int)(ya - ky + 1e-9) == (int)(yb - 1e-9)) {
			memcpy(out + (size_t)y * w * 4, out + (size_t)(y - 1) * w * 4, (size_t)w * 4);
			continue;
		}
		for (int x = 0; x < w; x++) {
			double xa = x * kx, xb = xa + kx, sum[3] = { 0 }, a = 0;
			for (int j = (int)(ya + 1e-9); j < sh && j < yb - 1e-9; j++) {
				double hy = fmin(yb, j + 1) - fmax(ya, j);
				for (int i = (int)(xa + 1e-9); i < sw && i < xb - 1e-9; i++) {
					double part = hy * (fmin(xb, i + 1) - fmax(xa, i));
					const uint8_t* p = &src[((size_t)j * sw + i) * 4];
					if (part <= 0 || !p[3]) continue;
					part *= p[3];
					a += part;
					for (int k = 0; k < 3; k++) sum[k] += part * p[k];
				}
			}
			uint8_t* o = &out[((size_t)y * w + x) * 4];
			for (int k = 0; k < 3; k++) o[k] = a > 0 ? (uint8_t)(sum[k] / a + 0.5) : 0;
			o[3] = (uint8_t)fmin(255, a / (kx * ky) + 0.5);
		}
	}
	return out;
}

/* ------------------------------------------------------------ the queue */

typedef struct Job {
	char rom[1024], out[1100];
	uint32_t crc;
	struct Job* next;
} Job;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
static Job* queue;
static bool running, quit;
static pthread_t thread;
static uint32_t playing;       /* the CRC32 of the game being played, 0: none */
static uint32_t current;       /* that of the logo being made */
static volatile bool callOff;  /* that one is to stop */
static volatile int napMs;
static uint32_t generation;
/* asked for before in this run: one that failed isn't tried over and over */
static uint32_t* asked;
static int nAsked;

static bool there(const char* path) { return access(path, F_OK) == 0; }

static void make(const Job* j) {
	const Profile* p = profile_find_crc(j->crc);
	size_t size = 0;
	uint8_t* rom = romfile_read(j->rom, &size);
	int w = 0, h = 0;
	uint8_t* px = NULL;
	struct timespec t0, t1;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	if (p && rom && rom_crc32(rom, size) == j->crc) px = logo_make(rom, size, p, &w, &h, &callOff, &napMs);
	free(rom);
	if (!px) {
		if (!callOff) fprintf(stderr, "logo: none made for %s\n", p ? p->id : j->rom);
		return;
	}
	char tmp[1200];
	snprintf(tmp, sizeof(tmp), "%s.%ld.tmp", j->out, (long)getpid());
	bool ok = stbi_write_png(tmp, w, h, 4, px, w * 4) && rename(tmp, j->out) == 0;
	if (!ok) remove(tmp);
	free(px);
	clock_gettime(CLOCK_MONOTONIC, &t1);
	fprintf(stderr, "logo: %s %dx%d in %.1f s%s\n", p->id, w, h, (t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9,
	        ok ? "" : ", but it can't be written");
	if (ok) __atomic_add_fetch(&generation, 1, __ATOMIC_SEQ_CST);
}

static void* worker(void* arg) {
	(void)arg;
#ifdef __linux__
	/* the game, its sound and the silent copy that makes the map come first */
	setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 19);
#endif
	pthread_mutex_lock(&lock);
	while (!quit) {
		Job** at = &queue;
		while (*at && playing && (*at)->crc != playing) at = &(*at)->next;
		Job* j = *at;
		if (!j) {
			pthread_cond_wait(&cond, &lock);
			continue;
		}
		*at = j->next;
		j->next = NULL;
		current = j->crc;
		callOff = false;
		pthread_mutex_unlock(&lock);
		make(j);
		pthread_mutex_lock(&lock);
		current = 0;
		if (callOff && !quit) { /* later */
			Job** end = &queue;
			while (*end) end = &(*end)->next;
			*end = j;
		} else free(j);
	}
	pthread_mutex_unlock(&lock);
	return NULL;
}

void logo_request(const char* romPath, uint32_t crc, const char* outPng) {
	const Profile* p = profile_find_crc(crc);
	if (!p || !p->logo.layers || there(outPng)) return;
	pthread_mutex_lock(&lock);
	for (int i = 0; i < nAsked; i++) {
		if (asked[i] == crc) goto out;
	}
	uint32_t* more = realloc(asked, (nAsked + 1) * sizeof(*asked));
	Job* j = calloc(1, sizeof(Job));
	if (more) asked = more;
	if (!more || !j) {
		free(j);
		goto out;
	}
	asked[nAsked++] = crc;
	snprintf(j->rom, sizeof(j->rom), "%s", romPath);
	snprintf(j->out, sizeof(j->out), "%s", outPng);
	j->crc = crc;
	Job** end = &queue;
	while (*end) end = &(*end)->next;
	*end = j;
	if (!running) running = pthread_create(&thread, NULL, worker, NULL) == 0;
	pthread_cond_signal(&cond);
out:
	pthread_mutex_unlock(&lock);
}

void logo_playing(uint32_t crc) {
	pthread_mutex_lock(&lock);
	playing = crc;
	napMs = crc ? 2 : 0;
	if (crc && current && current != crc) callOff = true;
	pthread_cond_signal(&cond);
	pthread_mutex_unlock(&lock);
}

uint32_t logo_generation(void) { return __atomic_load_n(&generation, __ATOMIC_SEQ_CST); }

void logo_shutdown(void) {
	pthread_mutex_lock(&lock);
	quit = callOff = true;
	while (queue) {
		Job* j = queue;
		queue = j->next;
		free(j);
	}
	pthread_cond_signal(&cond);
	pthread_mutex_unlock(&lock);
	if (running) pthread_join(thread, NULL);
	running = false;
}

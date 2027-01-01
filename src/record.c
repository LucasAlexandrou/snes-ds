/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. After GBA DS 2.0's record.c (github.com/kyannon/gba-ds). */
#include "record.h"

#ifdef SNESDUAL_RECORDER
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

#include "paths.h"
#include "profiles.h"
#include "trace.h"

#define MINIZ_HEADER_FILE_ONLY
#include "miniz.h"

#define FOLDER_MAX_KB (256u << 10) /* the folder: the oldest recordings go as a new one starts */
#define FILE_MAX (64u << 20)       /* one recording; then it ends */
#define FREE_MIN (100ull << 20)    /* left on the card for saves: under it nothing is recorded */
#define QUEUE_MAX (8u << 20)       /* waiting to be written: past this the card can't keep up, and the recording ends */
#define FLUSH_MS 4000              /* what's in memory goes to the writer this often, */
#define SYNC_MS 3000               /* and from there onto the card itself */
#define STOP_MS 3000               /* the end of a game waits this long for a slow card at most */
#define RUNS 400
#define EVENTS 400

typedef struct Job {
	struct Job* next;
	char tag[4];
	bool state; /* data: RecState, then the state to compress */
	size_t n;
	uint8_t data[];
} Job;

static struct {
	bool on;
	Core* core;
	char name[400];
	uint64_t frame; /* the next one */
	double t0, flushed;
	uint64_t keysFrom;
	uint16_t run[RUNS][3];
	int runs;
	RecEvent ev[EVENTS];
	int evs;
	uint32_t why; /* a state is due, with these reasons */
	uint64_t lastState;
	size_t stateSize;
	double cost, worst;
	/* the writer's */
	pthread_t thread;
	pthread_mutex_t lock;
	pthread_cond_t cond, idle; /* something to write; nothing left */
	Job *first, **last;
	size_t queued;
	bool quit, busy, filed; /* filed: the folder's entry for it is on the card */
	atomic_bool failed;
	FILE* f;
	char dir[1100];
	size_t written;
} rec = { .lock = PTHREAD_MUTEX_INITIALIZER, .cond = PTHREAD_COND_INITIALIZER, .idle = PTHREAD_COND_INITIALIZER };

static double ms_now(void) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

/* ------------------------------------------------------------ the writer */

static void fail_as(const char* why) {
	if (!rec.failed) fprintf(stderr, "recording: %s: stopped\n", why);
	rec.failed = true;
}

static bool room_left(const char* dir) {
	struct statvfs v;
	const char* min = getenv("SNESDUAL_RECORD_FREE_MB"); /* (tests) */
	return statvfs(dir, &v) != 0 || (unsigned long long) v.f_bavail * v.f_frsize >= (min ? strtoull(min, NULL, 10) << 20 : FREE_MIN);
}

/* tests: a card this slow, in KB a second */
static void slow_card(size_t n) {
	static int kbs = -1;
	if (kbs < 0) kbs = getenv("SNESDUAL_RECORD_SLOW") ? atoi(getenv("SNESDUAL_RECORD_SLOW")) : 0;
	if (kbs > 0) usleep((useconds_t) (n * 1000 / (size_t) kbs));
}

static void write_chunk(const char* tag, const void* data, size_t n) {
	uint32_t head[2] = { (uint32_t) n, rom_crc32(data, n) };
	if (fwrite(tag, 1, 4, rec.f) != 4 || fwrite(head, 1, 8, rec.f) != 8 || fwrite(data, 1, n, rec.f) != n) fail_as("the card can't be written to (full?)");
	slow_card(n + 12);
	rec.written += n + 12;
}

static void write_job(const Job* j) {
	if (!j->state) {
		write_chunk(j->tag, j->data, j->n);
		return;
	}
	if (rec.written > FILE_MAX) fail_as("it's long enough");
	else if (!room_left(rec.dir)) fail_as("the card is nearly full");
	if (rec.failed) return;
	size_t n = j->n - sizeof(RecState);
	mz_ulong zn = mz_compressBound((mz_ulong) n);
	uint8_t* z = malloc(sizeof(RecState) + zn);
	if (z && mz_compress2(z + sizeof(RecState), &zn, j->data + sizeof(RecState), (mz_ulong) n, 1) == MZ_OK) {
		memcpy(z, j->data, sizeof(RecState));
		write_chunk(j->tag, z, sizeof(RecState) + zn);
	} else {
		fail_as("no memory"); /* (what follows needs this state) */
	}
	free(z);
}

static void* writer(void* arg) {
	(void) arg;
	trace_thread("snes-record");
	setpriority(PRIO_PROCESS, 0, 10); /* (this thread only, on Linux) */
	double synced = ms_now();
	pthread_mutex_lock(&rec.lock);
	for (;;) {
		while (!rec.first && !rec.quit) pthread_cond_wait(&rec.cond, &rec.lock);
		Job* j = rec.first;
		if (!j) break;
		rec.first = j->next;
		if (!rec.first) rec.last = &rec.first;
		rec.queued -= j->n;
		rec.busy = true;
		bool more = rec.first != NULL;
		pthread_mutex_unlock(&rec.lock);
		if (!rec.failed) write_job(j);
		free(j);
		if (!rec.failed && !more) {
			if (fflush(rec.f) != 0) fail_as("the card can't be written to (full?)");
			else if (ms_now() - synced >= SYNC_MS) {
				fsync(fileno(rec.f));
				int fd = rec.filed ? -1 : open(rec.dir, O_RDONLY);
				if (fd >= 0) fsync(fd), close(fd);
				rec.filed = true;
				synced = ms_now();
			}
		}
		pthread_mutex_lock(&rec.lock);
		rec.busy = false;
		if (!rec.first) pthread_cond_broadcast(&rec.idle);
	}
	pthread_mutex_unlock(&rec.lock);
	return NULL;
}

static void drop_queue(void) { /* (locked) */
	while (rec.first) {
		Job* j = rec.first;
		rec.first = j->next;
		free(j);
	}
	rec.last = &rec.first;
	rec.queued = 0;
}

static Job* job(const char* tag, size_t n) {
	Job* j = malloc(sizeof(Job) + n);
	if (!j) return NULL;
	j->next = NULL;
	memcpy(j->tag, tag, 4);
	j->state = false;
	j->n = n;
	return j;
}
static void put(Job* j) {
	pthread_mutex_lock(&rec.lock);
	if (!j) fail_as("no memory");
	else if (!rec.failed && rec.queued + j->n > QUEUE_MAX) fail_as("the card can't keep up");
	if (rec.failed) {
		/* (nothing after a gap is of use) */
		free(j);
		drop_queue();
	} else {
		*rec.last = j;
		rec.last = &j->next;
		rec.queued += j->n;
		pthread_cond_signal(&rec.cond);
	}
	pthread_mutex_unlock(&rec.lock);
}

/* ------------------------------------------------------------ the game's side */

static void flush(void) {
	if (rec.runs) {
		Job* j = job("KEYS", 8 + (size_t) rec.runs * 6);
		if (j) memcpy(j->data, &rec.keysFrom, 8), memcpy(j->data + 8, rec.run, (size_t) rec.runs * 6);
		put(j);
	}
	rec.runs = 0;
	rec.keysFrom = rec.frame;
	if (rec.evs) {
		Job* j = job("EVNT", (size_t) rec.evs * sizeof(RecEvent));
		if (j) memcpy(j->data, rec.ev, (size_t) rec.evs * sizeof(RecEvent));
		put(j);
	}
	rec.evs = 0;
	rec.flushed = ms_now();
}

static void add_event(uint64_t frame, uint32_t what, uint32_t a, uint32_t b) {
	if (rec.evs == EVENTS) flush();
	rec.ev[rec.evs++] = (RecEvent) { frame, what, a, b, 0 };
}

bool record_on(void) { return rec.on && !rec.failed; }

void record_event(uint32_t what, uint32_t a) {
	if (record_on()) add_event(what >= REC_ASKED && rec.frame ? rec.frame - 1 : rec.frame, what, a, 0);
}

void record_jump(uint32_t why) {
	/* (before the first frame, a state loaded is where the session starts) */
	if (record_on() && rec.frame) rec.why |= why;
}

void record_text(const char* fmt, ...) {
	if (!record_on()) return;
	char b[300];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(b, sizeof(b), fmt, ap);
	va_end(ap);
	flush(); /* (in the file's order) */
	Job* j = job("TEXT", 8 + strlen(b));
	if (j) memcpy(j->data, &rec.frame, 8), memcpy(j->data + 8, b, strlen(b));
	put(j);
}

void record_flush(void) {
	if (record_on()) flush();
}

static void checksum(uint32_t what) {
	const uint64_t h = core_memory_hash(rec.core);
	add_event(rec.frame, what, (uint32_t) h, (uint32_t) (h >> 32));
	add_event(rec.frame, REC_TIME, (uint32_t) (ms_now() - rec.t0), 0);
}

void record_last(void) {
	if (record_on() && rec.frame && !rec.why) checksum(REC_LAST); /* (rec.why: one came just before) */
}

void record_frame(uint16_t pad1, uint16_t pad2) {
	if (!record_on()) return;
	const double t = ms_now();
	if (!rec.why && rec.frame - rec.lastState >= REC_STATE_EVERY) rec.why = REC_TIMED;
	if (rec.why) {
		flush();
		Job* j = job("STAT", sizeof(RecState) + rec.stateSize);
		if (j) {
			RecState h = { rec.frame, rec.why, (uint32_t) rec.stateSize };
			j->state = true;
			memcpy(j->data, &h, sizeof(h));
			core_save_state(rec.core, j->data + sizeof(h));
		}
		put(j);
		rec.why = 0;
		rec.lastState = rec.frame;
	}
	if (rec.frame % REC_CHECK_EVERY == 0) checksum(REC_CHECK);
	uint16_t* r = rec.runs ? rec.run[rec.runs - 1] : NULL;
	if (r && r[0] == pad1 && r[1] == pad2 && r[2] < 0xFFFF) {
		++r[2];
	} else {
		if (rec.runs == RUNS) flush();
		r = rec.run[rec.runs++];
		r[0] = pad1, r[1] = pad2, r[2] = 1;
	}
	++rec.frame;
	if (t - rec.flushed >= FLUSH_MS) flush();
	const double ms = ms_now() - t;
	rec.cost += ms;
	if (ms > rec.worst) rec.worst = ms;
}

void record_cost(double* ms, double* worst) {
	*ms = rec.cost, *worst = rec.worst;
	rec.cost = rec.worst = 0;
}

static unsigned folder_max_kb(void) {
	const char* e = getenv("SNESDUAL_RECORD_MAX_KB"); /* (tests) */
	return e ? (unsigned) strtoul(e, NULL, 10) : FOLDER_MAX_KB;
}

/* the oldest recordings go until the folder is within its size */
static void make_room(const char* dir) {
	for (;;) {
		DIR* d = opendir(dir);
		if (!d) return;
		uint64_t total = 0;
		time_t when = 0;
		char oldest[300] = "", p[1500];
		for (struct dirent* e; (e = readdir(d));) {
			size_t n = strlen(e->d_name);
			struct stat st;
			if (n < 7 || n >= sizeof(oldest) || strcmp(e->d_name + n - 6, ".snrec")) continue;
			snprintf(p, sizeof(p), "%s/%s", dir, e->d_name);
			if (stat(p, &st) != 0 || !S_ISREG(st.st_mode)) continue;
			total += (uint64_t) st.st_size;
			if (!oldest[0] || st.st_mtime < when) when = st.st_mtime, strcpy(oldest, e->d_name);
		}
		closedir(d);
		if (total <= (uint64_t) folder_max_kb() * 1024 || !oldest[0]) return;
		snprintf(p, sizeof(p), "%s/%s", dir, oldest);
		if (remove(p) != 0) return;
		fprintf(stderr, "recording: %s removed (the folder is kept under %u MB)\n", oldest, folder_max_kb() >> 10);
	}
}

bool record_start(Core* core, const char* dir, const char* base, const char* info) {
	record_stop();
	mkdirs(dir);
	make_room(dir);
	if (!room_left(dir)) {
		fprintf(stderr, "recording: the card is nearly full: none\n");
		return false;
	}
	time_t now = time(NULL);
	struct tm tm;
	localtime_r(&now, &tm);
	char stamp[32], path[1600];
	strftime(stamp, sizeof(stamp), "%Y-%m-%d_%H-%M-%S", &tm);
	rec.f = NULL;
	for (int i = 1; i < 100 && !rec.f; ++i) {
		char more[8] = "";
		if (i > 1) snprintf(more, sizeof(more), "-%d", i);
		snprintf(rec.name, sizeof(rec.name), "%.200s-%s%s.snrec", base, stamp, more);
		for (char* c = rec.name; *c; ++c)
			if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '-' || *c == '.')) *c = '_';
		snprintf(path, sizeof(path), "%s/%s", dir, rec.name);
		rec.f = fopen(path, "wbx"); /* (never over another) */
		if (!rec.f && errno != EEXIST) break;
	}
	if (!rec.f || fwrite(REC_MAGIC, 1, REC_MAGIC_N, rec.f) != REC_MAGIC_N) {
		fprintf(stderr, "recording: can't write in the recordings folder\n");
		if (rec.f) fclose(rec.f);
		rec.f = NULL;
		return false;
	}
	snprintf(rec.dir, sizeof(rec.dir), "%s", dir);
	rec.core = core;
	rec.stateSize = core_state_size(core);
	rec.frame = rec.keysFrom = rec.lastState = 0;
	rec.runs = rec.evs = 0;
	rec.why = REC_START;
	rec.t0 = rec.flushed = ms_now();
	rec.cost = rec.worst = 0;
	rec.first = NULL;
	rec.last = &rec.first;
	rec.queued = 0;
	rec.written = REC_MAGIC_N;
	rec.quit = rec.busy = rec.filed = false;
	rec.failed = false;
	if (pthread_create(&rec.thread, NULL, writer, NULL) != 0) {
		fclose(rec.f);
		rec.f = NULL;
		return false;
	}
	rec.on = true;
	Job* j = job("INFO", strlen(info));
	if (j) memcpy(j->data, info, strlen(info));
	put(j);
	fprintf(stderr, "recording: this session's buttons go to recordings/%s (Settings > System > Record play)\n", rec.name);
	return true;
}

const char* record_file(void) {
	static char path[1600];
	if (!record_on()) return NULL;
	record_last();
	flush();
	struct timespec until;
	clock_gettime(CLOCK_REALTIME, &until);
	until.tv_sec += STOP_MS / 1000;
	pthread_mutex_lock(&rec.lock);
	while ((rec.first || rec.busy) && pthread_cond_timedwait(&rec.idle, &rec.lock, &until) == 0) {}
	pthread_mutex_unlock(&rec.lock);
	snprintf(path, sizeof(path), "%s/%s", rec.dir, rec.name);
	return path;
}
void record_stop(void) {
	if (!rec.on) return;
	if (!rec.failed) {
		flush();
		Job* j = job("ENDS", 8);
		if (j) memcpy(j->data, &rec.frame, 8);
		put(j);
	}
	struct timespec until;
	clock_gettime(CLOCK_REALTIME, &until);
	until.tv_sec += STOP_MS / 1000;
	pthread_mutex_lock(&rec.lock);
	while ((rec.first || rec.busy) && pthread_cond_timedwait(&rec.idle, &rec.lock, &until) == 0) {}
	if (rec.first) fail_as("the card is too slow");
	drop_queue();
	rec.quit = true;
	pthread_cond_signal(&rec.cond);
	pthread_mutex_unlock(&rec.lock);
	pthread_join(rec.thread, NULL);
	fclose(rec.f);
	rec.f = NULL;
	rec.on = false;
	fprintf(stderr, "recording: %llu frames, %zu KB%s\n", (unsigned long long) rec.frame, rec.written >> 10, rec.failed ? " (cut short)" : "");
}
#endif

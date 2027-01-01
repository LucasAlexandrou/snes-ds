/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
/* RetroAchievements (see ra.h): the requests to the server, and unlocks it has not got yet. */
#include "ra_int.h"

/* ------------------------------------------------------------ HTTP (curl; Android: Java's HttpURLConnection) */

pthread_mutex_t qLock = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t qCond = PTHREAD_COND_INITIALIZER;
Job *calls, *downloads, *done; /* calls go before downloads */
bool workerUp, workerQuit, workerIdle = true;
pthread_t worker;

static char* dupstr(const char* s) {
	return s ? strdup(s) : NULL;
}

static void job_free(Job* j) {
	free(j->url);
	free(j->post);
	free(j->ctype);
	free(j->outPath);
	free(j->body);
	free(j);
}

static void push(Job** list, Job* j, bool front) {
	j->next = NULL;
	if (front || !*list) {
		j->next = *list;
		*list = j;
		return;
	}
	Job* t = *list;
	while (t->next) t = t->next;
	t->next = j;
}

/* Runs curl with argv; its output goes to *out (malloc'd), stdin gets
 * `in` (may be NULL). Returns curl's exit status (-1: couldn't run it). */
static int run_curl(char* const* argv, const char* in, char** out, size_t* outLen) {
	int po[2], pi[2] = { -1, -1 };
	if (pipe(po)) return -1;
	if (in && pipe(pi)) {
		close(po[0]), close(po[1]);
		return -1;
	}
	posix_spawn_file_actions_t fa;
	posix_spawn_file_actions_init(&fa);
	posix_spawn_file_actions_adddup2(&fa, po[1], 1);
	posix_spawn_file_actions_addclose(&fa, po[0]);
	posix_spawn_file_actions_addclose(&fa, po[1]);
	if (in) {
		posix_spawn_file_actions_adddup2(&fa, pi[0], 0);
		posix_spawn_file_actions_addclose(&fa, pi[0]);
		posix_spawn_file_actions_addclose(&fa, pi[1]);
	} else {
		posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
	}
	pid_t pid;
	int err = posix_spawnp(&pid, "curl", &fa, NULL, argv, environ);
	posix_spawn_file_actions_destroy(&fa);
	close(po[1]);
	if (in) close(pi[0]);
	if (err) {
		close(po[0]);
		if (in) close(pi[1]);
		fprintf(stderr, "ra: can't run curl: %s\n", strerror(err));
		return -1;
	}
	if (in) {
		/* requests are small (well under a pipe's buffer) */
		size_t n = strlen(in), off = 0;
		while (off < n) {
			ssize_t w = write(pi[1], in + off, n - off);
			if (w <= 0) break;
			off += (size_t) w;
		}
		close(pi[1]);
	}
	size_t cap = 4096, len = 0;
	char* buf = malloc(cap + 1);
	for (;;) {
		if (!buf) { /* (nothing to read into: drained, so curl isn't left blocked on its output) */
			char sink[512];
			ssize_t r = read(po[0], sink, sizeof(sink));
			if (r < 0 && errno == EINTR) continue;
			if (r <= 0) break;
			continue;
		}
		if (len == cap) {
			char* nb = realloc(buf, cap * 2 + 1);
			if (!nb) break;
			buf = nb, cap *= 2;
		}
		ssize_t r = read(po[0], buf + len, cap - len);
		if (r < 0 && errno == EINTR) continue;
		if (r <= 0) break;
		len += (size_t) r;
	}
	close(po[0]);
	if (buf) buf[len] = 0;
	int st = 0;
	while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
	if (out) {
		*out = buf;
		*outLen = len;
	} else {
		free(buf);
	}
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* No curl program (BananaOS ships libcurl without it): the library itself,
 * loaded at run time (SDL_LoadObject), so nothing new to link against. The
 * option and info numbers are libcurl's stable ABI. */
typedef void CURL;
struct curl_slist;
static struct {
	bool tried, ok;
	CURL* (*easy_init)(void);
	int (*easy_setopt)(CURL*, int, ...);
	int (*easy_perform)(CURL*);
	int (*easy_getinfo)(CURL*, int, ...);
	void (*easy_cleanup)(CURL*);
	struct curl_slist* (*slist_append)(struct curl_slist*, const char*);
	void (*slist_free_all)(struct curl_slist*);
	const char* (*easy_strerror)(int);
} lc;
enum {
	LC_WRITEDATA = 10001, LC_URL = 10002, LC_TIMEOUT = 13, LC_POSTFIELDS = 10015, LC_USERAGENT = 10018,
	LC_HTTPHEADER = 10023, LC_FAILONERROR = 45, LC_FOLLOWLOCATION = 52, LC_POSTFIELDSIZE = 60, LC_NOSIGNAL = 99,
	LC_CAINFO = 10065, LC_WRITEFUNCTION = 20011, LC_INFO_RESPONSE_CODE = 0x200002
};

static bool have_curl_program(void) {
	static int found = -1;
	if (found >= 0) return found;
	found = 0;
	const char* path = getenv("PATH");
	char dir[1024];
	while (path && *path && !found) {
		size_t n = strcspn(path, ":");
		snprintf(dir, sizeof(dir), "%.*s/curl", (int) n, path);
		if (access(dir, X_OK) == 0) found = 1;
		path += n + (path[n] == ':');
	}
	return found;
}

static bool libcurl_load(void) {
	if (lc.tried) return lc.ok;
	lc.tried = true;
	void* h = SDL_LoadObject("libcurl.so.4");
	if (!h) h = SDL_LoadObject("libcurl.so");
	if (!h) {
		fprintf(stderr, "ra: no curl program and no libcurl: can't reach the server\n");
		return false;
	}
	*(void**) &lc.easy_init = SDL_LoadFunction(h, "curl_easy_init");
	*(void**) &lc.easy_setopt = SDL_LoadFunction(h, "curl_easy_setopt");
	*(void**) &lc.easy_perform = SDL_LoadFunction(h, "curl_easy_perform");
	*(void**) &lc.easy_getinfo = SDL_LoadFunction(h, "curl_easy_getinfo");
	*(void**) &lc.easy_cleanup = SDL_LoadFunction(h, "curl_easy_cleanup");
	*(void**) &lc.slist_append = SDL_LoadFunction(h, "curl_slist_append");
	*(void**) &lc.slist_free_all = SDL_LoadFunction(h, "curl_slist_free_all");
	*(void**) &lc.easy_strerror = SDL_LoadFunction(h, "curl_easy_strerror");
	void (*global_init)(long) = (void (*)(long)) SDL_LoadFunction(h, "curl_global_init");
	lc.ok = lc.easy_init && lc.easy_setopt && lc.easy_perform && lc.easy_getinfo && lc.easy_cleanup && lc.slist_append &&
	        lc.slist_free_all && lc.easy_strerror && global_init;
	if (lc.ok) global_init(3); /* CURL_GLOBAL_DEFAULT */
	fprintf(stderr, "ra: no curl program: %s\n", lc.ok ? "using libcurl" : "libcurl incomplete, can't reach the server");
	return lc.ok;
}

typedef struct { char* buf; size_t len, cap; FILE* f; } LcSink;

static size_t lc_write(char* p, size_t sz, size_t n, void* ud) {
	LcSink* s = ud;
	size_t k = sz * n;
	if (s->f) return fwrite(p, 1, k, s->f);
	if (s->len + k + 1 > s->cap) {
		size_t cap = (s->len + k + 1) * 2;
		char* nb = realloc(s->buf, cap);
		if (!nb) return 0;
		s->buf = nb, s->cap = cap;
	}
	memcpy(s->buf + s->len, p, k);
	s->len += k;
	s->buf[s->len] = 0;
	return k;
}

static void run_job_libcurl(Job* j) {
	j->status = RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
	if (!libcurl_load()) return;
	CURL* c = lc.easy_init();
	if (!c) return;
	LcSink sink = { 0 };
	char tmp[1200] = "";
	if (j->outPath) {
		snprintf(tmp, sizeof(tmp), "%s.part", j->outPath);
		sink.f = fopen(tmp, "wb");
		if (!sink.f) {
			lc.easy_cleanup(c);
			return;
		}
		lc.easy_setopt(c, LC_FAILONERROR, 1L);
	}
	lc.easy_setopt(c, LC_URL, j->url);
	lc.easy_setopt(c, LC_FOLLOWLOCATION, 1L);
	lc.easy_setopt(c, LC_TIMEOUT, 30L);
	lc.easy_setopt(c, LC_NOSIGNAL, 1L);
	lc.easy_setopt(c, LC_USERAGENT, userAgent);
	if (access("/etc/ssl/certs/ca-certificates.crt", R_OK) == 0) lc.easy_setopt(c, LC_CAINFO, "/etc/ssl/certs/ca-certificates.crt");
	lc.easy_setopt(c, LC_WRITEFUNCTION, lc_write);
	lc.easy_setopt(c, LC_WRITEDATA, &sink);
	struct curl_slist* hdr = NULL;
	char ctype[300];
	if (j->post && !j->outPath) {
		snprintf(ctype, sizeof(ctype), "Content-Type: %s", j->ctype ? j->ctype : "application/x-www-form-urlencoded");
		hdr = lc.slist_append(NULL, ctype);
		lc.easy_setopt(c, LC_HTTPHEADER, hdr);
		lc.easy_setopt(c, LC_POSTFIELDSIZE, (long) strlen(j->post));
		lc.easy_setopt(c, LC_POSTFIELDS, j->post);
	}
	int rc = lc.easy_perform(c);
	long code = 0;
	lc.easy_getinfo(c, LC_INFO_RESPONSE_CODE, &code);
	if (rc) fprintf(stderr, "ra: %s: %s\n", j->outPath ? "download failed" : "request failed", lc.easy_strerror(rc));
	if (hdr) lc.slist_free_all(hdr);
	lc.easy_cleanup(c);
	if (j->outPath) {
		bool written = fclose(sink.f) == 0; /* (a full card: no half badge kept) */
		if (rc == 0 && written) rename(tmp, j->outPath);
		else unlink(tmp);
		free(sink.buf);
		return;
	}
	if (rc == 0 && code > 0) j->status = (int) code;
	j->body = sink.buf;
	j->len = rc == 0 ? sink.len : 0;
}

static void run_job(Job* j) {
	if (!have_curl_program()) {
		run_job_libcurl(j);
		return;
	}
	char* argv[24];
	int n = 0;
	argv[n++] = "curl";
	argv[n++] = "-sS";
	argv[n++] = "-L";
	argv[n++] = "--max-time";
	argv[n++] = "30";
	argv[n++] = "-A";
	argv[n++] = userAgent;
	if (j->outPath) {
		char tmp[1200];
		snprintf(tmp, sizeof(tmp), "%s.part", j->outPath);
		argv[n++] = "-f";
		argv[n++] = "-o";
		argv[n++] = tmp;
		argv[n++] = j->url;
		argv[n] = NULL;
		if (run_curl(argv, NULL, NULL, NULL) == 0) {
			rename(tmp, j->outPath);
		} else {
			unlink(tmp);
			fprintf(stderr, "ra: download failed: %s\n", j->url);
		}
		return;
	}
	char ctype[300];
	argv[n++] = "-w";
	argv[n++] = "\n%{http_code}";
	if (j->post) {
		snprintf(ctype, sizeof(ctype), "Content-Type: %s", j->ctype ? j->ctype : "application/x-www-form-urlencoded");
		argv[n++] = "-H";
		argv[n++] = ctype;
		argv[n++] = "--data-binary";
		argv[n++] = "@-";
	}
	argv[n++] = j->url;
	argv[n] = NULL;
	char* out = NULL;
	size_t len = 0;
	int rc = run_curl(argv, j->post, &out, &len);
	j->status = RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
	if (rc == 0 && out) {
		/* the body, then "\n" and the HTTP status */
		char* nl = strrchr(out, '\n');
		if (nl) {
			int code = atoi(nl + 1);
			*nl = 0;
			len = (size_t) (nl - out);
			if (code > 0) j->status = code;
		}
	} else if (out) {
		len = 0;
		out[0] = 0;
	}
	j->body = out;
	j->len = len;
}

static void* worker_main(void* arg) {
	(void) arg;
	trace_thread("snes-ra");
	/* A request's body goes to curl through a pipe: if curl is gone before it has read it, the write
	 * fails (EPIPE) rather than SIGPIPE ending the app. */
	sigset_t pipeSet;
	sigemptyset(&pipeSet);
	sigaddset(&pipeSet, SIGPIPE);
	pthread_sigmask(SIG_BLOCK, &pipeSet, NULL);
	pthread_mutex_lock(&qLock);
	for (;;) {
		while (!calls && !downloads && !workerQuit) {
			workerIdle = true;
			pthread_cond_broadcast(&qCond);
			pthread_cond_wait(&qCond, &qLock);
		}
		if (!calls && (!downloads || workerQuit)) break; /* quitting: finish the calls, skip the downloads */
		Job* j = calls ? calls : downloads;
		if (j == calls) calls = j->next;
		else downloads = j->next;
		workerIdle = false;
		pthread_mutex_unlock(&qLock);
		run_job(j);
		pthread_mutex_lock(&qLock);
		if (j->outPath) job_free(j);
		else push(&done, j, false);
	}
	workerIdle = true;
	pthread_cond_broadcast(&qCond);
	pthread_mutex_unlock(&qLock);
	return NULL;
}

static void submit(Job* j, bool download, bool front) {
	pthread_mutex_lock(&qLock);
	if (!workerUp) {
		workerUp = pthread_create(&worker, NULL, worker_main, NULL) == 0;
	}
	push(download ? &downloads : &calls, j, front);
	pthread_cond_broadcast(&qCond);
	pthread_mutex_unlock(&qLock);
}

/* ------------------------------------------------------------ unlocks the server hasn't got yet */

/* An achievement unlock or a leaderboard entry is kept in <state_dir>/ra/pending.txt
 * from the moment rc_client sends it until the server has answered, so one earned
 * while the connection is down (rc_client retries those, but only while the app
 * runs) is still sent after the app is closed: at the next sign-in, before the
 * game's achievements load, so it isn't earned twice. The token isn't kept (the
 * request is built again with the current one, and the time since it was earned
 * brought up to date). The file is the player's own (mode 0600), one line each:
 *   A|L queued-time user id hardcore|score game-hash seconds-since */
typedef struct Pending {
	struct Pending* next;
	char key[96];
	bool leaderboard, sending;
	char user[64], hash[33];
	uint32_t id, hardcore, since;
	int32_t score;
	time_t queued;
} Pending;

#define PENDING_MAX 300
#define PENDING_DAYS 60

static Pending* pendingList;
static bool pendingRead;
int replayBusy; /* kept unlocks on their way (the game's achievements load after them) */

static void pending_path(char* out, size_t n) {
	snprintf(out, n, "%s/pending.txt", cacheDir);
}

static int pending_count(void) {
	int n = 0;
	for (Pending* p = pendingList; p; p = p->next) ++n;
	return n;
}

static void pending_save(void) {
	char path[1200], tmp[1210];
	pending_path(path, sizeof(path));
	if (!pendingList) {
		unlink(path);
		return;
	}
	snprintf(tmp, sizeof(tmp), "%s.part", path);
	int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0600);
	FILE* f = fd < 0 ? NULL : fdopen(fd, "w");
	if (!f) {
		if (fd >= 0) close(fd);
		return;
	}
	for (Pending* p = pendingList; p; p = p->next) {
		fprintf(f, "%c %lld %s %u %d %s %u\n", p->leaderboard ? 'L' : 'A', (long long) p->queued, p->user, p->id,
		        p->leaderboard ? (int) p->score : (int) p->hardcore, p->hash[0] ? p->hash : "-", p->since);
	}
	bool ok = !ferror(f);
	if (fclose(f)) ok = false;
	if (ok) rename(tmp, path); /* (a full card: the file from before is kept) */
	else unlink(tmp);
}

static void pending_key(Pending* p) {
	snprintf(p->key, sizeof(p->key), "%c%u:%d:", p->leaderboard ? 'L' : 'A', p->id, p->leaderboard ? (int) p->score : (int) p->hardcore);
	size_t n = strlen(p->key);
	for (const char* u = p->user; *u && n + 1 < sizeof(p->key); ++u) p->key[n++] = (char) tolower((unsigned char) *u);
	p->key[n] = 0;
}

static Pending* pending_find(const char* key) {
	for (Pending* p = pendingList; p; p = p->next) {
		if (!strcmp(p->key, key)) return p;
	}
	return NULL;
}

/* the file, once (entries older than PENDING_DAYS are let go) */
static void pending_read(void) {
	if (pendingRead) return;
	pendingRead = true;
	char path[1200];
	pending_path(path, sizeof(path));
	FILE* f = fopen(path, "r");
	if (!f) return;
	time_t now = time(NULL);
	Pending** tail = &pendingList;
	char line[256];
	bool dropped = false;
	while (fgets(line, sizeof(line), f)) {
		Pending* p = calloc(1, sizeof(*p));
		char kind = 0, hash[40] = "";
		long long queued = 0;
		int v = 0;
		if (!p || sscanf(line, "%c %lld %63s %u %d %39s %u", &kind, &queued, p->user, &p->id, &v, hash, &p->since) != 7 ||
		    (kind != 'A' && kind != 'L') || now - (time_t) queued > PENDING_DAYS * 86400 || pending_count() >= PENDING_MAX) {
			free(p);
			dropped = true;
			continue;
		}
		p->leaderboard = kind == 'L';
		p->queued = (time_t) queued;
		if (p->leaderboard) p->score = v;
		else p->hardcore = (uint32_t) v;
		snprintf(p->hash, sizeof(p->hash), "%.32s", strcmp(hash, "-") ? hash : "");
		pending_key(p);
		*tail = p;
		tail = &p->next;
	}
	fclose(f);
	if (dropped) pending_save();
}

/* a parameter of a urlencoded request ("r=awardachievement&u=...") */
static bool post_param(const char* post, const char* name, char* out, size_t n) {
	size_t nl = strlen(name);
	for (const char* q = post; q && *q;) {
		if (!strncmp(q, name, nl) && q[nl] == '=') {
			size_t len = strcspn(q + nl + 1, "&");
			if (len >= n) return false;
			memcpy(out, q + nl + 1, len);
			out[len] = 0;
			return true;
		}
		q = strchr(q, '&');
		if (q) ++q;
	}
	return false;
}

/* rc_client is sending this request: if it's an unlock or a leaderboard entry,
 * keep it until the server has answered (rc_client's own retries of it come
 * through here again: they find it kept already). */
static void pending_track(Job* j, const char* post) {
	char r[32], u[64], a[24], h[8], s[24], m[40], o[24];
	if (!post || !post_param(post, "r", r, sizeof(r)) || !post_param(post, "u", u, sizeof(u)) || strchr(u, '%') || strchr(u, '+')) return;
	bool lb = !strcmp(r, "submitlbentry");
	if (!lb && strcmp(r, "awardachievement")) return;
	if (!post_param(post, lb ? "i" : "a", a, sizeof(a))) return;
	Pending probe = { 0 };
	probe.leaderboard = lb;
	probe.id = (uint32_t) strtoul(a, NULL, 10);
	if (lb) probe.score = post_param(post, "s", s, sizeof(s)) ? (int32_t) strtol(s, NULL, 10) : 0;
	else probe.hardcore = post_param(post, "h", h, sizeof(h)) ? (uint32_t) strtoul(h, NULL, 10) : 0;
	snprintf(probe.user, sizeof(probe.user), "%s", u);
	pending_key(&probe);
	pending_read();
	snprintf(j->qkey, sizeof(j->qkey), "%s", probe.key);
	if (pending_find(probe.key) || pending_count() >= PENDING_MAX) return;
	Pending* p = calloc(1, sizeof(*p));
	if (!p) return;
	*p = probe;
	if (post_param(post, "m", m, sizeof(m))) snprintf(p->hash, sizeof(p->hash), "%.32s", m);
	if (post_param(post, "o", o, sizeof(o))) p->since = (uint32_t) strtoul(o, NULL, 10);
	p->queued = time(NULL);
	Pending** t = &pendingList;
	while (*t) t = &(*t)->next;
	*t = p;
	pending_save();
}

/* The server's answer: it has it (or won't ever take it), or it should be tried again. */
static void pending_answer(const char* key, int status) {
	Pending* p = pending_find(key);
	if (!p) return;
	bool retry = status <= 0 || status >= 500 || status == 401 || status == 403 || status == 408 || status == 429;
	if (retry) {
		p->sending = false;
		return;
	}
	for (Pending** t = &pendingList; *t; t = &(*t)->next) {
		if (*t == p) {
			*t = p->next;
			break;
		}
	}
	free(p);
	pending_save();
}

bool gameWanted, gameLoaded, loadFailed;
bool resetWanted; /* RC_CLIENT_EVENT_RESET: hardcore switched on (ra_reset_wanted) */
int loginState;

static void replay_done(const rc_api_server_response_t* resp, void* ud) {
	(void) resp, (void) ud;
	if (replayBusy > 0 && --replayBusy == 0) {
		fprintf(stderr, "ra: the unlocks kept from earlier are done\n");
		if (gameWanted && !gameLoaded && !loadFailed && loginState == LOGIN_OK) begin_load();
	}
}

/* Signed in: send what's kept for this account (the request built again, with
 * this session's token and the time it has been waiting added). */
void pending_replay(const char* user, const char* token) {
	pending_read();
	rc_api_host_t host = { ra_host(), NULL };
	time_t now = time(NULL);
	for (Pending* p = pendingList; p; p = p->next) {
		if (p->sending || strcasecmp(p->user, user)) continue;
		uint32_t since = p->since + (now > p->queued ? (uint32_t) (now - p->queued) : 0);
		rc_api_request_t rq;
		int rc;
		if (p->leaderboard) {
			rc_api_submit_lboard_entry_request_t a = { user, token, p->id, p->score, p->hash[0] ? p->hash : NULL, since };
			rc = rc_api_init_submit_lboard_entry_request_hosted(&rq, &a, &host);
		} else {
			rc_api_award_achievement_request_t a = { user, token, p->id, p->hardcore, p->hash[0] ? p->hash : NULL, since };
			rc = rc_api_init_award_achievement_request_hosted(&rq, &a, &host);
		}
		if (rc != RC_OK) continue;
		Job* j = calloc(1, sizeof(*j));
		if (!j) {
			rc_api_destroy_request(&rq);
			continue; /* (kept: sent at the next sign-in) */
		}
		j->url = dupstr(rq.url);
		j->post = dupstr(rq.post_data);
		j->ctype = dupstr(rq.content_type);
		j->cb = replay_done;
		snprintf(j->qkey, sizeof(j->qkey), "%s", p->key);
		rc_api_destroy_request(&rq);
		p->sending = true;
		++replayBusy;
		fprintf(stderr, "ra: sending %s kept from earlier (%u)\n", p->leaderboard ? "a leaderboard entry" : "an unlock", p->id);
		submit(j, false, false);
	}
}

/* rc_client's server calls */
void server_call(const rc_api_request_t* req, rc_client_server_callback_t cb, void* cbData, rc_client_t* c) {
	(void) c;
	Job* j = calloc(1, sizeof(*j));
	if (!j) { /* (rc_client is told, as if the connection failed: it tries again) */
		rc_api_server_response_t resp = { "", 0, RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR };
		cb(&resp, cbData);
		return;
	}
	j->url = dupstr(req->url);
	j->post = dupstr(req->post_data);
	j->ctype = dupstr(req->content_type);
	j->cb = cb;
	j->cbData = cbData;
	pending_track(j, req->post_data);
	submit(j, false, false);
}

/* Hands finished server calls back to rc_client (main thread). */
void pump(void) {
	pthread_mutex_lock(&qLock);
	Job* list = done;
	done = NULL;
	pthread_mutex_unlock(&qLock);
	while (list) {
		Job* j = list;
		list = j->next;
		if (j->qkey[0]) pending_answer(j->qkey, j->status);
		rc_api_server_response_t resp = { j->body ? j->body : "", j->body ? j->len : 0, j->status };
		j->cb(&resp, j->cbData);
		job_free(j);
	}
}

/* Badges: <state_dir>/ra/badges/<file name in the URL> */
void badge_path(const char* url, char* out, size_t n) {
	const char* base = url ? strrchr(url, '/') : NULL;
	snprintf(out, n, "%s/badges/%s", cacheDir, base ? base + 1 : "none.png");
}

void fetch_badge(const char* url, bool soon) {
	if (!url || !*url) return;
	char path[1200];
	badge_path(url, path, sizeof(path));
	if (file_exists(path)) return;
	Job* j = calloc(1, sizeof(*j));
	if (!j) return;
	j->url = strdup(url);
	j->outPath = strdup(path);
	if (!j->url || !j->outPath) {
		job_free(j);
		return;
	}
	submit(j, true, soon);
}

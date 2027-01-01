/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. After GBA DS 2.0's record.h (github.com/kyannon/gba-ds). */
/* A play session recorded, in test builds only (a VERSION with -test or -dev: build.py sets SNESDUAL_RECORDER):
 * every frame's buttons, so the session can be played again exactly on a PC (the harness's --replay, tools/replay.c).
 * One file a session, recordings/GAME-DATE.snrec in the data folder.
 *
 * What the buttons can't tell is a jump: a state loaded, a rewind, a restart. The first frame after one is recorded
 * with the whole state it runs from. A state also goes in every five minutes, and a checksum of the game's memory
 * every ten seconds, which a replay is held against. So does what the second screen did and when, map captures
 * (which take as long as they take) included, so a replay's second screen is the player's.
 *
 * The game's thread only adds to memory; a thread of its own compresses and writes. Nothing in a recording says
 * whose it is: no account, no folder. It does hold the game's memory and its battery save. */
#ifndef SNESDUAL_RECORD_H
#define SNESDUAL_RECORD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core.h"

/* The file: REC_MAGIC, then chunks of { char tag[4]; uint32_t n, crc; n bytes }, little-endian, crc the CRC32 of the
 * n bytes. One cut short or damaged (the battery died) ends the file: what's before it is whole.
 *   INFO  text, a "key: value" a line
 *   STAT  RecState and the core's state zlib-compressed: the game (battery save included) before that frame
 *   KEYS  { uint64_t frame; } and { uint16_t pad1, pad2, frames; } runs from there on, with no gaps
 *   EVNT  RecEvent, any number
 *   TEXT  { uint64_t frame; } and text: a setting ("map = 1") or a note ("# paused")
 *   ENDS  { uint64_t frame; } the session's frames */
#define REC_MAGIC "SNDSREC1"
#define REC_MAGIC_N 8
#define REC_CHECK_EVERY 600   /* frames between checksums */
#define REC_STATE_EVERY 18000 /* and between states */

/* why there is a state, any of: */
enum { REC_START = 1, REC_LOADED = 2, REC_REWOUND = 4, REC_RESTARTED = 8, REC_TIMED = 16 };
typedef struct {
	uint64_t frame;
	uint32_t why, size;
} RecState;

/* (recordings of test versions are about: new ones go at the end) */
enum {
	REC_CHECK,   /* a, b: core_memory_hash before the frame */
	REC_TIME,    /* a: ms since the session started, before the frame */
	REC_LAST,    /* a, b: as REC_CHECK, where a jump or the end leaves off */
	REC_SAVED,   /* a: the CRC32 of the battery save, written before the frame */
	/* during the frame, on the second screen: */
	REC_ASKED,   /* a map capture asked for */
	REC_HANDED,  /* one handed over; a: its MapResult */
	REC_SHOWING, /* a: what it shows from now on (Screen2Frame.showing) */
	REC_HUD_GAP, /* the HUD was on the game's screen; a: for so many frames until now */
};
typedef struct {
	uint64_t frame;
	uint32_t what, a, b, zero;
} RecEvent;

#ifdef SNESDUAL_RECORDER
/* A session starts. dir: the recordings folder; base: the game's file name; info: the INFO chunk's lines. */
bool record_start(Core* core, const char* dir, const char* base, const char* info);
/* before each of the game's frames, on the thread that runs it */
void record_frame(uint16_t pad1, uint16_t pad2);
void record_event(uint32_t what, uint32_t a); /* (REC_ASKED and on: the frame record_frame was last told of) */
void record_jump(uint32_t why); /* the next frame doesn't follow from the last one */
void record_text(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void record_last(void);         /* before a jump, or the end: a checksum of what came of the buttons until now */
void record_flush(void);        /* what there is goes to the writer now (the game is paused) */
void record_stop(void);
/* this session's file so far, all of it written; NULL: none */
const char* record_file(void);
/* its cost to the game since the last call: ms in all, the worst frame's */
void record_cost(double* ms, double* worst);
bool record_on(void);
#else
static inline bool record_start(Core* c, const char* d, const char* b, const char* i) { (void) c, (void) d, (void) b, (void) i; return false; }
static inline void record_frame(uint16_t a, uint16_t b) { (void) a, (void) b; }
static inline void record_event(uint32_t w, uint32_t a) { (void) w, (void) a; }
static inline void record_jump(uint32_t w) { (void) w; }
static inline void record_text(const char* f, ...) { (void) f; }
static inline void record_last(void) {}
static inline void record_flush(void) {}
static inline void record_stop(void) {}
static inline const char* record_file(void) { return NULL; }
static inline void record_cost(double* m, double* w) { *m = *w = 0; }
static inline bool record_on(void) { return false; }
#endif

#endif

/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* The game's sound on its way to the speaker: a queue the sound device reads
 * from, filled at a rate that follows it. The game's clock and the device's
 * are never quite the same (60.0988 frames a second against a 60 Hz screen's
 * 60.00 is 0.16%, enough to run a queue dry every half a minute), so the
 * sound is resampled by up to half a percent, too little to hear, to hold the
 * queue at its length. Times the device found it empty are counted there and
 * then, so the log says what could really be heard. */
#ifndef SOUND_H
#define SOUND_H

#include <stdbool.h>
#include <stdint.h>

#define SOUND_RATE 48000

/* latencyMs: how much sound is kept waiting */
bool sound_open(int latencyMs);
void sound_close(void);
void sound_latency(int ms);
/* frames of stereo at SOUND_RATE as the game made them. speed: how much
 * faster than a real console it runs; volume 0-100 */
void sound_push(const int16_t* in, int frames, double speed, int volume);
/* silent and empty until started again */
void sound_pause(bool on);
/* waiting now, in ms */
double sound_queue_ms(void);

typedef struct {
	int gaps;      /* times the queue ran dry while playing */
	double gapMs;  /* how long that lasted, together */
	int dropped;   /* frames of sound thrown away (queue far too long) */
	double loMs, hiMs; /* the queue's shortest and longest */
} SoundStats;
/* since the last call */
void sound_stats(SoundStats* s);

/* (what the device calls; the tests call it themselves) */
void sound_pull(int16_t* out, int frames);
void sound_reset(int latencyMs);

#endif

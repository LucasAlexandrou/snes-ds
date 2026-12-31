/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
#include "sound.h"

#include <SDL.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RING 32768 /* frames, a power of two: 0.68 s */
#define MAX_BEND 0.005

static struct {
	SDL_AudioDeviceID dev;
	int16_t ring[RING][2];
	unsigned rd, wr; /* free running */
	int target;
	double level;    /* the queue's length, smoothed */
	bool playing;    /* false: filling up, at the start and after a gap */
	bool started;    /* it has played since the last pause: running dry is a gap */
	int16_t last[2]; /* the last sample played, faded out from in a gap */
	int fade;
	/* the resampler: the four samples around the next one out, and how far between the middle two it is */
	float h[4][2];
	double at;
	SoundStats st;
	int lo, hi;
} s;

static int queued(void) { return (int) (s.wr - s.rd); }

static void lock(void) { if (s.dev) SDL_LockAudioDevice(s.dev); }
static void unlock(void) { if (s.dev) SDL_UnlockAudioDevice(s.dev); }

static void empty(void) {
	s.rd = s.wr = 0;
	s.playing = s.started = false;
	s.level = s.target;
	s.fade = 0;
	s.lo = 1 << 30, s.hi = -1;
	memset(s.h, 0, sizeof(s.h));
	s.at = 0;
}

void sound_reset(int latencyMs) {
	s.target = SOUND_RATE * SDL_clamp(latencyMs, 16, 250) / 1000;
	memset(&s.st, 0, sizeof(s.st));
	empty();
}

void sound_pull(int16_t* out, int frames) {
	int have = queued();
	if (!s.playing && have >= s.target) s.playing = true;
	if (s.playing) {
		if (have < s.lo) s.lo = have;
		if (have > s.hi) s.hi = have;
	}
	int n = s.playing ? SDL_min(have, frames) : 0;
	for (int i = 0; i < n; ++i, ++s.rd) memcpy(out + i * 2, s.ring[s.rd & (RING - 1)], 4);
	if (n) {
		s.last[0] = out[n * 2 - 2], s.last[1] = out[n * 2 - 1];
		s.fade = 256;
		s.started = true;
	}
	if (n == frames) return;
	if (s.playing) {
		s.playing = false;
		++s.st.gaps;
	}
	if (s.started) s.st.gapMs += (frames - n) * 1000.0 / SOUND_RATE;
	/* down to silence over 5 ms, not at once: that would click */
	for (int i = n; i < frames; ++i) {
		for (int c = 0; c < 2; ++c) out[i * 2 + c] = (int16_t) (s.last[c] * s.fade / 256);
		if (s.fade) --s.fade;
	}
}

static void SDLCALL callback(void* arg, Uint8* out, int bytes) {
	(void) arg;
	sound_pull((int16_t*) out, bytes / 4);
}

bool sound_open(int latencyMs) {
	sound_reset(latencyMs);
	SDL_AudioSpec want = { 0 }, have;
	want.freq = SOUND_RATE;
	want.format = AUDIO_S16SYS;
	want.channels = 2;
	/* (tests: a whole number of ms, which SDL's dummy device needs to keep time) */
	want.samples = getenv("SNESDUAL_AUDIO_SAMPLES") ? (Uint16) atoi(getenv("SNESDUAL_AUDIO_SAMPLES")) : 512;
	want.callback = callback;
	s.dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
	if (!s.dev) {
		/* (the driver SDL picked may not reach the sound server: the others, in turn) */
		fprintf(stderr, "no sound with %s: %s\n", SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "no driver", SDL_GetError());
		static const char* const others[] = { "pipewire", "pulseaudio", "alsa" };
		for (int i = 0; i < 3 && !s.dev; ++i) {
			SDL_AudioQuit();
			if (SDL_AudioInit(others[i]) == 0) s.dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
		}
	}
	if (!s.dev) {
		fprintf(stderr, "no sound: %s\n", SDL_GetError());
		return false;
	}
	fprintf(stderr, "sound: %s, %d Hz, %d samples at a time, %d ms kept waiting\n", SDL_GetCurrentAudioDriver(), have.freq, have.samples, latencyMs);
	SDL_PauseAudioDevice(s.dev, 0);
	return true;
}

void sound_close(void) {
	if (s.dev) SDL_CloseAudioDevice(s.dev);
	s.dev = 0;
}

void sound_latency(int ms) {
	lock();
	s.target = SOUND_RATE * SDL_clamp(ms, 16, 250) / 1000;
	unlock();
}

void sound_pause(bool on) {
	if (!s.dev) return;
	SDL_PauseAudioDevice(s.dev, on);
	lock();
	empty();
	unlock();
}

double sound_queue_ms(void) {
	lock();
	int q = queued();
	unlock();
	return q * 1000.0 / SOUND_RATE;
}

void sound_stats(SoundStats* out) {
	lock();
	*out = s.st;
	out->loMs = s.hi < 0 ? 0 : s.lo * 1000.0 / SOUND_RATE;
	out->hiMs = s.hi < 0 ? 0 : s.hi * 1000.0 / SOUND_RATE;
	memset(&s.st, 0, sizeof(s.st));
	s.lo = 1 << 30, s.hi = -1;
	unlock();
}

/* between b and c, t of the way: a cubic through all four */
static float cubic(float a, float b, float c, float d, float t) {
	return b + 0.5f * t * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a)));
}

void sound_push(const int16_t* in, int frames, double speed, int volume) {
	if (frames <= 0) return;
	lock();
	int q = queued();
	if (q > s.target * 3 || q > RING - 4 * frames) {
		s.st.dropped += frames;
		unlock();
		return;
	}
	/* the length over about half a second: what one frame adds and one read takes isn't drift */
	s.level += (q + frames / 2 - s.level) / 32;
	double bend = SDL_clamp((s.level - s.target) / s.target, -1.0, 1.0) * MAX_BEND;
	double step = speed * (1 + bend);
	float gain = volume >= 100 ? 1.0f : volume * volume / 10000.0f; /* (squared: closer to how loud it sounds) */
	for (int i = 0; i < frames; ++i) {
		memmove(s.h[0], s.h[1], sizeof(s.h[0]) * 3);
		s.h[3][0] = in[i * 2] * gain, s.h[3][1] = in[i * 2 + 1] * gain;
		for (; s.at < 1; s.at += step) {
			int16_t* o = s.ring[s.wr++ & (RING - 1)];
			for (int c = 0; c < 2; ++c) {
				float v = cubic(s.h[0][c], s.h[1][c], s.h[2][c], s.h[3][c], (float) s.at);
				o[c] = (int16_t) lrintf(SDL_clamp(v, -32768.0f, 32767.0f));
			}
		}
		s.at -= 1;
	}
	unlock();
}

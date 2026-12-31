/* sound.c against a sound device and a screen with clocks of their own, an
 * hour in a moment: no gap may be heard. */
#include "../src/sound.h"
#include <stdio.h>
#include <stdlib.h>

/* the game shown at hz; the device's clock off by ppm; true if it never ran dry */
static int run(double hz, double fps, double speed, double ppm, double jitterMs, double hours) {
	static int16_t in[1000 * 2], out[512 * 2];
	sound_reset(64);
	double pull = 512.0 / (SOUND_RATE * (1 + ppm / 1e6)), tPull = 0, end = hours * 3600;
	int perFrame = (int) (SOUND_RATE / fps + 0.5) > 900 ? 960 : 800;
	SoundStats st, sum = { .loMs = 1e9 };
	double settle = 20;
	int cleared = 0;
	for (long f = 0; f / hz < end; ++f) {
		double t = f / hz + (rand() % 1000) / 1000.0 * jitterMs / 1000;
		for (; tPull <= t; tPull += pull) sound_pull(out, 512);
		sound_push(in, perFrame, speed, 100);
		if (!cleared && t > settle) sound_stats(&st), cleared = 1;
	}
	sound_stats(&st);
	(void) sum;
	printf("screen %.4f Hz, device %+.0f ppm, jitter %.0f ms, %.1f h: %d gap(s), %d dropped, queue %.0f to %.0f ms\n", hz, ppm, jitterMs, hours, st.gaps, st.dropped, st.loMs, st.hiMs);
	return st.gaps == 0 && st.dropped == 0;
}

int main(void) {
	int ok = 1;
	const double n = 60.0988, rate = 48000.0 / 800 / n; /* the core's 800 samples a frame are 0.16% short of real time */
	(void) rate;
	ok &= run(60.00, n, 60.00 / 60.0, 0, 3, 1);
	ok &= run(60.00, n, 1, 300, 6, 1);
	ok &= run(60.00, n, 1, -300, 6, 1);
	ok &= run(59.94, n, 59.94 / 60, 0, 6, 1);
	ok &= run(60.0988, n, n / 60, 0, 6, 1);
	ok &= run(60.10, n, 1, 0, 6, 1); /* the speed told wrong by 0.17% */
	ok &= run(50.007, 50.007, 50.007 / 50, 100, 6, 1);
	puts(ok ? "sound: ok" : "sound: FAILED");
	return !ok;
}

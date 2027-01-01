/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
#include "fade.h"

#include <string.h>

enum { LIT, FALLING, DARK, RISING };
#define BLACK 12   /* a peak no higher is a black picture */
#define STILL 20   /* frames without a change: not fading (any more) */
#define EASE 0.1f  /* a frame, from there back to lit */

static int high3(int a, int b, int c) { return a > b ? (a > c ? a : c) : b > c ? b : c; }
static int low3(int a, int b, int c) { return a < b ? (a < c ? a : c) : b < c ? b : c; }
static float toward(float from, float to, float by) { return from < to ? (from + by < to ? from + by : to) : from - by > to ? from - by : to; }

/* one pixel in eight does, a few from everywhere; `over`: what's taken off the picture (alpha 0 where nothing is) */
void fade_look(FadeFrame* f, const uint32_t* picture, const uint32_t* over, int pixels, int light) {
	int peak = 0, low = 255, n = 0;
	uint32_t sum = 0;
	for (int i = 0; i < pixels; i += 8) {
		const int at = i + (i >> 8) * 3 % 8; /* (another few on each line) */
		const uint32_t c = over && over[at] >> 24 ? over[at] : picture[at];
		const int r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
		const int hi = high3(r, g, b), lo = low3(r, g, b);
		if (hi > peak) peak = hi;
		if (lo < low) low = lo;
		sum += (uint32_t) hi;
		++n;
	}
	*f = (FadeFrame) { light, peak, low, n ? (int) (sum / (uint32_t) n) : 0 };
}

void fade_start(Fade* f) {
	memset(f, 0, sizeof(*f));
	f->black = f->k = f->base = 1;
	f->lastLight = 15;
}

/* the screen's brightness: one that stays turned down (a pause) is as good as all of it */
static float by_light(Fade* f, int light) {
	const float now = light / 15.0f;
	f->lightStill = light == f->lastLight ? f->lightStill + 1 : 0;
	f->lastLight = light;
	if (now > f->base) f->base = now;
	else if (light >= 4 && f->lightStill > STILL) f->base = toward(f->base, now, EASE / 2);
	return now / f->base;
}

/* the picture's own colours; peak and mean: as on a screen all lit */
static void by_colours(Fade* f, int peak, int mean) {
	const bool black = peak <= BLACK;
	const int was = f->last, wasMean = f->lastMean;
	f->last = peak, f->lastMean = mean;
	f->still = peak == was ? f->still + 1 : 0;
	f->sinceFell++;
	switch (f->state) {
	case LIT:
		f->k = toward(f->k, 1, EASE);
		if (black) {
			f->state = DARK, f->k = 0;
			break;
		}
		/* the whole picture a little darker each time, several times */
		if (peak < was && mean <= wasMean) {
			if (!f->fell++) f->ref = was, f->refMean = wasMean;
			f->sinceFell = 0;
		} else if (peak > was || f->sinceFell > 8) f->fell = 0;
		if (f->fell >= 3 && mean * f->ref <= peak * f->refMean + f->ref * 12) f->state = FALLING;
		break;
	case FALLING:
		if (black) {
			f->state = DARK, f->k = 0;
			break;
		}
		if (peak < was) f->sinceFell = 0;
		/* it stopped, or it was something else */
		if (peak > was + 8 || f->sinceFell > STILL) {
			f->state = LIT, f->fell = 0;
			break;
		}
		f->k = toward(f->k, (float) peak / f->ref, 0.15f);
		break;
	case DARK:
		f->k = 0;
		if (!black) f->state = RISING, f->ref = f->ref > 160 ? f->ref : 255;
		break;
	case RISING:
		if (black) {
			f->state = DARK, f->k = 0;
			break;
		}
		if ((float) peak / f->ref > f->k) f->k = (float) peak / f->ref;
		if (f->still > 6) f->k = toward(f->k, 1, EASE); /* this is all of it */
		if (f->k >= 1) f->k = 1, f->state = LIT, f->fell = 0;
		break;
	}
}

static void by_white(Fade* f, int low) {
	const int was = f->lastLow;
	f->lastLow = low;
	f->lowStill = low == was ? f->lowStill + 1 : 0;
	f->sinceRose++;
	if (low > was && low - was < 64) f->rose++, f->sinceRose = 0;
	else if (low < was || f->sinceRose > 8) f->rose = 0;
	if (!f->whiting && ((f->rose >= 3 && low >= 24) || (low >= 250 && f->lowStill > 1))) f->whiting = true;
	if (f->whiting && (low < 8 || (low < 230 && f->lowStill > STILL))) f->whiting = false;
	f->white = f->whiting ? toward(f->white, low / 255.0f, 0.2f) : toward(f->white, 0, EASE);
}

void fade_step(Fade* f, const FadeFrame* now) {
	const float light = by_light(f, now->light);
	if (now->light > 2) { /* (too dark to tell its colours, else) */
		const int peak = now->peak * 15 / now->light, low = now->low * 15 / now->light, mean = now->mean * 15 / now->light;
		by_colours(f, peak > 255 ? 255 : peak, mean > 255 ? 255 : mean);
		by_white(f, low > 255 ? 255 : low);
	} else f->white = 0, f->whiting = false, f->rose = 0; /* it came to black */
	const float black = light * f->k;
	/* dark at once, not by and by: a few frames may just be a loading gap */
	f->cut = black > 0.02f ? 0 : f->black > 0.9f && f->cut < 4 ? f->cut + 1 : 4;
	if (f->cut == 0 || f->cut == 4) f->black = black;
	f->colours = f->k < 0.97f;
}

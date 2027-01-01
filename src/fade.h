/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* The game's fades, for the second screen to go along: to black and back,
 * to white and back. Told from the screen's brightness and from the picture
 * (many games fade by their colours instead). */
#ifndef SNESDS_FADE_H
#define SNESDS_FADE_H

#include <stdbool.h>
#include <stdint.h>

/* a frame, as far as fades go */
typedef struct {
	int light; /* the screen's brightness, 0 to 15 */
	int peak;  /* the brightest colour anywhere, 0 to 255 */
	int low;   /* the darkest, 0 to 255: how white all of it is */
	int mean;  /* 0 to 255 */
} FadeFrame;
void fade_look(FadeFrame* f, const uint32_t* picture, const uint32_t* over, int pixels, int light);

typedef struct {
	float black; /* 1: lit, 0: black */
	float white; /* 0: none, 1: white (and then that much of black) */
	bool colours; /* black comes from the picture's colours now, not (only) the brightness */
	/* inside */
	float base;             /* the brightness that counts as all of it */
	int lastLight, lightStill;
	float k;                /* of the colours: 1 lit */
	int state;
	int ref, refMean;       /* peak and mean of the picture before a fade */
	int last, lastMean, fell, sinceFell, still;
	int lastLow, rose, sinceRose, lowStill;
	bool whiting;
	int cut;
} Fade;
void fade_start(Fade* f);
void fade_step(Fade* f, const FadeFrame* now);

#endif

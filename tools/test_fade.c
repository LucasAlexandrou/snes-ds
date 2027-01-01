/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* The game's fades told from its picture (src/fade.h), from made-up pictures. Needs no ROM. */
#include <math.h>
#include <stdio.h>

#include "fade.h"

static int bad;
static Fade f;
static void step(int light, int peak, int low, int mean) { fade_step(&f, &(FadeFrame) { light, peak, low, mean }); }
static void still(int n, int light, int peak, int low, int mean) { while (n--) step(light, peak, low, mean); }
static void want(const char* what, float black, float white) {
	if (fabsf(f.black - black) <= 0.12f && fabsf(f.white - white) <= 0.12f) return;
	printf("FAIL  %s: %.2f, white %.2f; not %.2f, white %.2f\n", what, f.black, f.white, black, white);
	++bad;
}
static void begin(void) { fade_start(&f), still(60, 15, 250, 0, 100); }

int main(void) {
	begin(), want("a lit picture", 1, 0);
	/* by the brightness */
	for (int i = 14; i >= 0; i--) {
		step(i, 250 * i / 15, 0, 100 * i / 15);
		if (i == 7) want("half way down", 0.47f, 0);
	}
	still(10, 0, 0, 0, 0), want("black", 0, 0);
	for (int i = 1; i <= 15; i++) step(i, 250 * i / 15, 0, 100 * i / 15);
	want("up again at once", 1, 0);
	/* by the colours */
	begin();
	for (int i = 30; i >= 0; i--) {
		step(15, 250 * i / 30, 0, 100 * i / 30);
		if (i == 15) want("colours half way down", 0.5f, 0);
	}
	still(10, 15, 0, 0, 0), want("colours black", 0, 0);
	for (int i = 0; i <= 30; i++) step(15, 250 * i / 30, 0, 100 * i / 30);
	still(30, 15, 250, 0, 100), want("colours up again", 1, 0);
	/* up to a dark scene */
	still(10, 15, 0, 0, 0);
	for (int i = 0; i <= 30; i++) step(15, 90 * i / 30, 0, 30 * i / 30);
	still(40, 15, 90, 0, 30), want("a dark scene", 1, 0);
	/* white, then black from there */
	begin();
	for (int i = 0; i <= 30; i++) step(15, 250, 255 * i / 30, 100 + 155 * i / 30);
	still(20, 15, 255, 255, 255), want("white", 1, 1);
	for (int i = 14; i >= 3; i--) step(i, 17 * i, 17 * i, 17 * i);
	want("white going black", 0.2f, 1);
	for (int i = 2; i >= 0; i--) step(i, 17 * i, 17 * i, 17 * i);
	still(10, 0, 0, 0, 0), want("white to black", 0, 0);
	for (int i = 1; i <= 15; i++) step(i, 250 * i / 15, 0, 100 * i / 15);
	want("and the next scene", 1, 0);
	/* no fades */
	begin(), still(3, 0, 0, 0, 0), want("a short gap", 1, 0);
	begin(), still(60, 15, 200, 0, 100), want("something bright is gone", 1, 0);
	begin(), still(60, 15, 255, 90, 180), want("a bright scene", 1, 0);
	begin(), still(200, 8, 133, 0, 53), want("a dimmed pause stays readable", 1, 0);
	printf(bad ? "%d wrong\n" : "fades ok\n", bad);
	return bad != 0;
}

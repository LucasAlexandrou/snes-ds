/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
/* What a bug report's texts lose (src/report.c, report_clean). Everything here is made up. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "report.h"

static int bad;
static void is(const char* in, const char* want) {
	static const char* const secrets[] = { "PlayerOne", "tOk3nAbC", "hunter22", NULL };
	char* got = report_clean(in, secrets);
	if (!got || strcmp(got, want)) printf("FAIL  \"%s\"\n      gave \"%s\"\n      not  \"%s\"\n", in, got ? got : "(nothing)", want), ++bad;
	free(got);
}

int main(void) {
	is("", "");
	is("frame 600: 60.1 fps\n", "frame 600: 60.1 fps\n");
	is("ra_username = PlayerOne\nra_password=x\nscale = 4:3\n", "scale = 4:3\n");
	is("a = 1\n  global.retroachievements.token = q\nb = 2", "a = 1\nb = 2");
	is("ra: hello playerone, tOk3nAbC.\n", "ra: hello ***, ***.\n");
	is("https://x/y?u=PlayerOne&p=hunter22\n", "https://x/y?u=***&p=***\n");
	is("load state: /home/sam/roms/Game.sfc: loaded\n", "load state: /home/***/roms/Game.sfc: loaded\n");
	is("C:\\Users\\Sam Smith\\snes\\x", "C:\\Users\\***\\snes\\x");
	is("/run/media/sam/CARD/x and /data/roms/snes/A.sfc\n", "/run/media/***/CARD/x and /data/roms/snes/A.sfc\n");
	is("mail sam.smith@example.com now @ 3 a@b\n", "mail *** now @ 3 a@b\n");
	printf(bad ? "%d wrong\n" : "report texts ok\n", bad);
	return bad != 0;
}

/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0. */
#include "reportpage.h"

#include <string.h>

#include "i18n.h"
#include "look.h"
#include "textfont.h"

enum { R_RECORDING, R_SAVES, R_MAKE };
static bool open, hasRecording;
static ReportWants wants;
static LookList list;
static int rows[3];

void reportpage_open(bool recorded) {
	open = true, hasRecording = recorded;
	wants = (ReportWants) { false, false }; /* (both hold the player's saved game: asked for each time) */
	memset(&list, 0, sizeof(list));
	rows[list.n++] = R_MAKE;
	if (recorded) rows[list.n++] = R_RECORDING;
	rows[list.n++] = R_SAVES;
	look_message("");
}
void reportpage_close(void) { open = false; }
bool reportpage_now(void) { return open; }

void reportpage_draw(int scr) {
	look_body(scr);
	look_header(scr, N_("Bug report"), NULL);
	for (int i = 0; i < list.n; ++i) {
		LookRow o = { 0 };
		switch (rows[i]) {
		case R_MAKE: o.label = N_("Make the report"), o.action = N_("Make"); break;
		case R_RECORDING: o.label = N_("Add this session's recording"), o.value = wants.recording ? "On" : "Off", o.arrows = true; break;
		case R_SAVES: o.label = N_("Add my saved game"), o.value = wants.saves ? "On" : "Off", o.arrows = true; break;
		}
		look_row(scr, &list, i, &o);
	}
	static const LookHint h[] = { { LG_PAD, N_("Move and change") }, { LG_A, N_("Choose") }, { LG_B, "Back" } };
	look_bar(scr, h, 3, look_message_now());
}

void reportpage_draw_top(int scr) {
	const LookPal* p = look_pal();
	const float w = look_w(scr), x = 26, room = w - x * 2;
	look_body(scr);
	look_header(scr, N_("What's in the file"), NULL);
	const char* lines[6];
	int n = 0;
	lines[n++] = N_("The last logs, your settings, a picture of both screens, the version of SNES DS and the device.");
	if (wants.recording) lines[n++] = N_("The recording: every button you pressed in this session, and the game's memory with your saved game.");
	if (wants.saves) lines[n++] = N_("Your saved game, and a save state of where you are now.");
	lines[n++] = N_("Never in it: the game itself, or your RetroAchievements name and password.");
	lines[n++] = N_("It's kept on the SD card, in snes-dual/reports. Nothing is sent: you decide who gets it.");
	float y = LOOK_HEAD + 22;
	for (int i = 0; i < n; ++i) y = look_wrap(scr, TF_BODY, x, y, room, 22, lines[i], p->text, true) + 13;
}

static bool press(int i, bool step, ReportWants* w) {
	if (i < 0 || i >= list.n) return false;
	if (rows[i] == R_RECORDING) wants.recording = !wants.recording;
	else if (rows[i] == R_SAVES) wants.saves = !wants.saves;
	else if (!step) {
		*w = wants;
		return true;
	}
	return false;
}
bool reportpage_buttons(ReportWants* w) {
	const int scr = ui_touch_screen();
	if (btn_pressed(B_UP)) look_move(scr, &list, -1);
	if (btn_pressed(B_DOWN)) look_move(scr, &list, 1);
	if (btn_pressed(B_LEFT) || btn_pressed(B_RIGHT)) press(list.sel, true, w);
	if (btn_pressed(B_B)) reportpage_close();
	else if (btn_pressed(B_A)) return press(list.sel, false, w);
	return false;
}
bool reportpage_touch(const Pointer* p, ReportWants* w) {
	int side;
	const int i = look_list_touch(&list, p, &side);
	return i >= 0 && list.onSelected && press(i, false, w);
}

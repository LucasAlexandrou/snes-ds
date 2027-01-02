/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
/* RetroAchievements (see ra.h): what is drawn: popups, leaderboards, challenges, the list. */
#include "ra_int.h"
#include "ra_signs.h"

/* ------------------------------------------------------------ popups */

Popup popups[MAX_POPUPS];
int nPopups;

void popup_add(int kind, const char* kicker, const char* title, const char* desc, int points, const char* badgeUrl) {
	if (nPopups == MAX_POPUPS) return;
	Popup* p = &popups[nPopups++];
	memset(p, 0, sizeof(*p));
	p->kind = kind;
	snprintf(p->kicker, sizeof(p->kicker), "%s", kicker);
	snprintf(p->title, sizeof(p->title), "%s", title ? title : "");
	snprintf(p->desc, sizeof(p->desc), "%s", desc ? desc : "");
	p->points = points;
	if (badgeUrl && *badgeUrl) {
		badge_path(badgeUrl, p->badge, sizeof(p->badge));
		fetch_badge(badgeUrl, true);
	}
}

static void popup_pop(void) {
	ui_free_image(popups[0].tex);
	memmove(popups, popups + 1, sizeof(Popup) * (size_t) (nPopups - 1));
	--nPopups;
}

/* why the achievement list is empty, while no game is loaded */
char listStatus[300];

void note(const char* title, const char* desc) {
	title = tr(title), desc = tr(desc); /* (the app's own messages; the game's and the server's words stay as they come) */
	popup_add(POP_NOTE, "RETROACHIEVEMENTS", title, desc, 0, NULL);
	snprintf(listStatus, sizeof(listStatus), "%s. %s", title, desc);
}

/* what a picture that isn't there yet leaves */
#define P_BLANK ((SDL_Color) { 0x8d, 0x8c, 0x94, 255 })

#define POP_IN_MS 250

static void draw_popup(int s) {
	if (!nPopups) return;
	Popup* p = &popups[0];
	Uint32 now = SDL_GetTicks();
	/* the clock only runs while it's on screen (not under the pause menu) */
	if (p->lastMs) p->shownMs += SDL_min(now - p->lastMs, 100u);
	p->lastMs = now;
	Uint32 life = p->kind == POP_UNLOCK ? 5000 : 4500;
	if (p->shownMs >= life) {
		popup_pop();
		return;
	}
	if (!p->texTried && p->badge[0] && file_exists(p->badge)) {
		p->texTried = true;
		ui_load_image(p->badge, p->tex, &p->texW, &p->texH, true);
	}

	/* a dark box along the top edge, sliding down, and back up at the end */
	const LookPal* lp = look_pal();
	float w = look_w(s) - 24, h = 84, x = 12, y = 12;
	Uint32 k = SDL_min(p->shownMs, life - p->shownMs);
	if (k < POP_IN_MS) {
		float e = 1 - (float) k / POP_IN_MS;
		y -= (h + 14) * e * e;
	}
	look_box(s, look_rect(s, x, y, w, h), lp->bar);
	if (!look_colors()) ui_fill(s, look_rect(s, x, y, 8, h), lp->accent);
	float tx = x + 24, right = x + w - 18;
	if (p->kind != POP_NOTE) {
		SDL_Rect a = look_rect(s, x + 18, y + 10, 64, 64);
		if (p->tex[0] || p->tex[1]) ui_image(s, p->tex, p->texW, p->texH, "stretch", &a);
		else ui_fill(s, a, P_BLANK);
		tx = x + 98;
	}
	if (p->kind == POP_UNLOCK) {
		char num[16];
		snprintf(num, sizeof(num), "%d", p->points);
		look_text(s, TF_BOLD, right - 28, y + 32, 34, num, lp->barText, 0, 60);
		look_text(s, TF_BODY, right - 28, y + 63, 16, p->points == 1 ? "point" : "points", lp->barText, 0, 60);
		right -= 70;
	}
	look_text(s, TF_SEMI, tx, y + 17, 15, p->kicker, look_colors() ? (SDL_Color) { 0xf0, 0xb9, 0x2e, 255 } : lp->accent, -1, right - tx);
	look_text(s, TF_BOLD, tx, y + 40, 25, p->title, lp->barText, -1, right - tx);
	look_text(s, TF_BODY, tx, y + 66, 18, p->desc, lp->barText, -1, right - tx);
}

/* ------------------------------------------------------------ leaderboards, challenges, progress */

/* In the corners of the screen the popups use: a leaderboard's running value
 * (bottom right, while it runs), and for a few seconds (ra_signs.h) the badge
 * of an achievement whose challenge began (bottom left) and how far a measured
 * achievement has got (above it). The pause menu's list has the challenges
 * under way. */
#define MAX_TRACKERS 4
#define MAX_INDICATORS 6

typedef struct {
	uint32_t id;
	char badge[1200];
	SDL_Texture* tex[2];
	int w, h;
	bool tried;
	Uint32 until;
} BadgeIcon;

static struct {
	uint32_t id;
	char text[RC_CLIENT_LEADERBOARD_DISPLAY_SIZE];
} trackers[MAX_TRACKERS];
static int nTrackers;
static BadgeIcon challenges[MAX_INDICATORS];
static int nChallenges;
static BadgeIcon progressIcon;
static char progressText[32];
bool progressOn;

static void icon_set(BadgeIcon* ic, const rc_client_achievement_t* a) {
	ui_free_image(ic->tex);
	memset(ic, 0, sizeof(*ic));
	ic->id = a->id;
	if (a->badge_url && *a->badge_url) {
		badge_path(a->badge_url, ic->badge, sizeof(ic->badge));
		fetch_badge(a->badge_url, true);
	}
}

void overlays_clear(void) {
	nTrackers = 0;
	for (int i = 0; i < nChallenges; ++i) ui_free_image(challenges[i].tex);
	nChallenges = 0;
	ui_free_image(progressIcon.tex);
	memset(&progressIcon, 0, sizeof(progressIcon));
	progressOn = false;
	signs_clear();
}

void tracker_set(uint32_t id, const char* text) {
	for (int i = 0; i < nTrackers; ++i) {
		if (trackers[i].id == id) {
			snprintf(trackers[i].text, sizeof(trackers[i].text), "%s", text);
			return;
		}
	}
	if (nTrackers == MAX_TRACKERS) return;
	trackers[nTrackers].id = id;
	snprintf(trackers[nTrackers].text, sizeof(trackers[nTrackers].text), "%s", text);
	++nTrackers;
}

void tracker_hide(uint32_t id) {
	for (int i = 0; i < nTrackers; ++i) {
		if (trackers[i].id == id) {
			memmove(trackers + i, trackers + i + 1, sizeof(trackers[0]) * (size_t) (nTrackers - i - 1));
			--nTrackers;
			return;
		}
	}
}

void challenge_show(const rc_client_achievement_t* a, bool settled) {
	if (!signs_challenge_begins(a->id, SDL_GetTicks(), settled)) return;
	for (int i = 0; i < nChallenges; ++i) {
		if (challenges[i].id == a->id) return;
	}
	if (nChallenges == MAX_INDICATORS) return;
	icon_set(&challenges[nChallenges], a);
	challenges[nChallenges++].until = SDL_GetTicks() + SIGN_MS;
}

static void challenge_remove(uint32_t id) {
	for (int i = 0; i < nChallenges; ++i) {
		if (challenges[i].id == id) {
			ui_free_image(challenges[i].tex);
			memmove(challenges + i, challenges + i + 1, sizeof(challenges[0]) * (size_t) (nChallenges - i - 1));
			--nChallenges;
			return;
		}
	}
}

void challenge_hide(uint32_t id) {
	signs_challenge_ends(id, SDL_GetTicks());
	challenge_remove(id);
}

void progress_show(const rc_client_achievement_t* a, bool settled) {
	const bool comes = signs_counter(a->id, a->measured_percent, SDL_GetTicks(), settled);
	/* (one that's up goes on counting, but no longer for it) */
	if (!comes && (!progressOn || progressIcon.id != a->id)) return;
	if (progressIcon.id != a->id) icon_set(&progressIcon, a);
	snprintf(progressText, sizeof(progressText), "%s", a->measured_progress);
	if (!comes) return;
	progressOn = true;
	progressIcon.until = SDL_GetTicks() + SIGN_MS;
}

static void icon_draw(int s, BadgeIcon* ic, SDL_Rect box) {
	if (!ic->tried && ic->badge[0] && file_exists(ic->badge)) {
		ic->tried = true;
		ui_load_image(ic->badge, ic->tex, &ic->w, &ic->h, true);
	}
	if (ic->tex[0] || ic->tex[1]) ui_image(s, ic->tex, ic->w, ic->h, "stretch", &box);
	else ui_fill(s, box, P_BLANK);
}

static void draw_overlays(int s) {
	const Uint32 now = SDL_GetTicks();
	if (progressOn && SDL_TICKS_PASSED(now, progressIcon.until)) progressOn = false;
	for (int i = nChallenges - 1; i >= 0; --i) {
		if (SDL_TICKS_PASSED(now, challenges[i].until)) challenge_remove(challenges[i].id);
	}
	if (!nTrackers && !nChallenges && !progressOn) return;
	const LookPal* p = look_pal();
	float w = look_w(s), h = look_h(s), y = h - 12;
	/* challenge badges, left to right along the bottom */
	for (int i = 0; i < nChallenges; ++i) {
		look_box(s, look_rect(s, 12 + i * 54, y - 48, 48, 48), p->bar);
		icon_draw(s, &challenges[i], look_rect(s, 16 + i * 54, y - 44, 40, 40));
	}
	if (progressOn) {
		float py = y - (nChallenges ? 54 : 0) - 48, tw = look_text_w(s, TF_BOLD, 24, progressText);
		look_box(s, look_rect(s, 12, py, 48 + 8 + tw + 16, 48), p->bar);
		icon_draw(s, &progressIcon, look_rect(s, 16, py + 4, 40, 40));
		look_text(s, TF_BOLD, 68, py + 24, 24, progressText, p->barText, -1, 0);
	}
	/* a leaderboard's running value, right-aligned along the bottom, newest on top */
	for (int i = 0; i < nTrackers; ++i, y -= 46) {
		float tw = look_text_w(s, TF_BOLD, 24, trackers[i].text) + 28;
		look_box(s, look_rect(s, w - 12 - tw, y - 40, tw, 40), p->bar);
		look_text(s, TF_BOLD, w - 12 - tw / 2, y - 20, 24, trackers[i].text, p->barText, 0, 0);
	}
}

bool ra_showing(void) { return nPopups || nTrackers || nChallenges || progressOn; }

void ra_draw(int s) {
	draw_popup(s);
	draw_overlays(s);
}

void ra_list_close(void);

/* ------------------------------------------------------------ achievement list */

/* The pause menu's Achievements page: rc_client's list grouped by progress
 * (recently unlocked, almost there, locked, unlocked...), each with its
 * badge, description and points. Scrolls by D-pad, L/R or dragging. */
typedef struct {
	const char* heading;                /* a bucket label, or NULL for an achievement */
	const rc_client_achievement_t* ach;
	SDL_Texture* tex[2];
	int texW, texH;
	bool texTried;
	char path[1200];
} ListRow;

static rc_client_achievement_list_t* achList;
static ListRow* rows;
static int nRows;
static int listScroll, listViewH = 1;

bool ra_enabled(void) {
	return client != NULL;
}

void ra_list_close(void) {
	for (int i = 0; i < nRows; ++i) ui_free_image(rows[i].tex);
	free(rows);
	rows = NULL;
	nRows = 0;
	if (achList) rc_client_destroy_achievement_list(achList);
	achList = NULL;
}

void ra_list_open(void) {
	ra_list_close();
	listScroll = 0;
	if (!client || !gameLoaded) return;
	achList = rc_client_create_achievement_list(client, RC_CLIENT_ACHIEVEMENT_CATEGORY_CORE, RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_PROGRESS);
	if (!achList) return;
	int n = 0;
	for (uint32_t b = 0; b < achList->num_buckets; ++b) n += 1 + (int) achList->buckets[b].num_achievements;
	rows = calloc((size_t) n, sizeof(*rows));
	if (!rows) return;
	for (uint32_t b = 0; b < achList->num_buckets; ++b) {
		const rc_client_achievement_bucket_t* bk = &achList->buckets[b];
		if (!bk->num_achievements) continue;
		int head = nRows;
		rows[nRows++].heading = bk->label ? bk->label : "";
		for (uint32_t j = 0; j < bk->num_achievements; ++j) {
			if (bk->achievements[j]->id >= WARNING_ID) continue;
			ListRow* r = &rows[nRows++];
			r->ach = bk->achievements[j];
			const char* url = r->ach->unlocked ? r->ach->badge_url : r->ach->badge_locked_url;
			if (url && *url) {
				badge_path(url, r->path, sizeof(r->path));
				fetch_badge(url, false);
			}
		}
		if (nRows == head + 1) { /* only warnings: no heading either */
			nRows = head;
			memset(&rows[head], 0, sizeof(*rows));
		}
	}
}

/* heights in pixels on that screen: a heading, an achievement */
static int row_h(int scr, const ListRow* r) {
	return look_px(scr, r->heading ? 34 : 87);
}

static int list_total(int scr) {
	int t = 0;
	for (int i = 0; i < nRows; ++i) t += row_h(scr, &rows[i]);
	return t;
}

void ra_list_scroll(int scr, int dy) {
	int maxS = SDL_max(0, list_total(scr) - listViewH);
	listScroll = SDL_clamp(listScroll + dy, 0, maxS);
}

int ra_list_step(int scr) {
	return look_px(scr, 87);
}

int ra_list_scroll_pos(void) {
	return listScroll;
}

void ra_list_set_scroll(int scr, int y) {
	listScroll = 0;
	ra_list_scroll(scr, y);
}

/* the summary first, then each group under its heading, in the area a (as wide as the screen) */
void ra_list_draw(int s, SDL_Rect a) {
	const LookPal* p = look_pal();
	float w = look_w(s), u = look_u(s), y0 = a.y / u;
	SDL_Rect sr = screens[s].rect;
	if (!client || !gameLoaded || !achList) {
		const char* msg = !client ? N_("RetroAchievements is off"): listStatus[0] ? listStatus : N_("Loading the achievements...");
		look_wrap(s, TF_BODY, 28, y0 + 40, w - 56, 26, msg, p->text, true);
		return;
	}
	rc_client_user_game_summary_t sum;
	rc_client_get_user_game_summary(client, &sum);
	char line[400];
	if (!sum.num_core_achievements) {
		snprintf(line, sizeof(line), "%s", tr("This game has no achievements yet"));
	} else {
		snprintf(line, sizeof(line),
		         ra_hardcore() ? tr("%u of %u unlocked \xC2\xB7 %u of %u points \xC2\xB7 hardcore")
		                       : tr("%u of %u unlocked \xC2\xB7 %u of %u points \xC2\xB7 casual"),
		         sum.num_unlocked_achievements, sum.num_core_achievements, sum.points_unlocked, sum.points_core);
	}
	look_text(s, TF_SEMI, 28, y0 + 23, 22, line, p->text, -1, w - 56);
	float top = y0 + 44;
	/* Rich Presence: what the server shows on the player's profile, from the game's own script */
	char rp[160] = "";
	if (rc_client_has_rich_presence(client) && rc_client_get_rich_presence_message(client, rp, sizeof(rp)) > 0) {
		look_text(s, TF_BODY, 28, y0 + 48, 18, rp, p->dim, -1, w - 56);
		top = y0 + 64;
	}
	int topPx = look_px(s, top);
	listViewH = a.y + a.h - topPx;
	ra_list_scroll(s, 0); /* keep in range */

	SDL_Rect clip = { sr.x + a.x, sr.y + topPx, a.w, listViewH };
	ui_clip(s, &clip);
	int yp = topPx - listScroll;
	for (int i = 0; i < nRows; ++i) {
		ListRow* r = &rows[i];
		int hp = row_h(s, r);
		if (yp + hp <= topPx || yp >= topPx + listViewH) {
			yp += hp;
			continue;
		}
		float y = yp / u;
		if (r->heading) {
			ui_fill(s, (SDL_Rect) { 0, yp, sr.w, hp }, p->header);
			look_text(s, TF_BOLD, 28, y + 17, 20, r->heading, p->headerText, -1, w - 56);
			yp += hp;
			continue;
		}
		const rc_client_achievement_t* ach = r->ach;
		ui_fill(s, (SDL_Rect) { 0, yp + hp - SDL_max(1, look_px(s, 1)), sr.w, SDL_max(1, look_px(s, 1)) }, p->sep);
		if (ach->unlocked && !look_colors()) ui_fill(s, (SDL_Rect) { 0, yp, look_px(s, 8), hp }, p->sel);
		if (!r->texTried && r->path[0] && file_exists(r->path)) {
			r->texTried = true;
			ui_load_image(r->path, r->tex, &r->texW, &r->texH, true);
		}
		SDL_Rect ba = look_rect(s, 28, y + 11, 64, 64);
		if (r->tex[0] || r->tex[1]) ui_image(s, r->tex, r->texW, r->texH, "stretch", &ba);
		else ui_fill(s, ba, p->header);
		SDL_Color ink = ach->unlocked ? p->text : p->dim;
		float tx = 108, tw = w - 130 - tx;
		look_text(s, TF_BOLD, tx, y + 24, 24, ach->title, ink, -1, tw);
		bool bar = !ach->unlocked && ach->measured_progress[0] && ach->measured_percent > 0;
		look_text(s, TF_BODY, tx, y + (bar ? 48 : 54), 19, ach->description, ink, -1, tw);
		if (bar) {
			/* how far a measured one has got */
			ui_fill(s, look_rect(s, tx, y + 66, tw, 6), p->header);
			ui_fill(s, look_rect(s, tx, y + 66, tw * SDL_min(ach->measured_percent, 100.0f) / 100.0f, 6), look_colors() ? p->bar : p->sel);
		}
		/* points, then unlocked / progress */
		snprintf(line, sizeof(line), "%u", ach->points);
		look_text(s, TF_BOLD, w - 24, y + 26, 28, line, ink, 1, 90);
		look_text(s, TF_BODY, w - 24, y + 56, 17,
		          ach->unlocked ? N_("Unlocked"): ach->measured_progress[0] ? ach->measured_progress : ach->points == 1 ? N_("point"): N_("points"), ink, 1, 96);
		yp += hp;
	}
	ui_clip(s, NULL);
	int total = list_total(s), maxS = total - listViewH;
	if (maxS > 0) {
		int bh = SDL_max(look_px(s, 28), listViewH * listViewH / total);
		ui_fill(s, (SDL_Rect) { sr.w - look_px(s, 9), topPx + (listViewH - bh) * listScroll / maxS, look_px(s, 6), bh }, p->dim);
	}
}

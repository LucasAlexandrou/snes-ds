/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
/* Windows, physical screens, input and drawing shared by the library and the game. */
#ifndef UI_H
#define UI_H

#include "config.h"
#include "textfont.h"

#include <SDL.h>
#include <stdbool.h>
#include <stdint.h>

typedef struct {
	SDL_Window* win;
	SDL_Renderer* ren;
	/* Android's second screen (win is NULL): drawn at ui_present from
	 * recorded calls (ui.c), with the game screen's renderer into the
	 * second display's window (GPU), or failing that with a software
	 * renderer into surf, which is then copied over. */
	bool offwin;
	SDL_Surface* surf;
	bool retained; /* drawn from recorded calls at ui_present, only when they change (Android) */
} View;

/* A physical screen: a rectangle inside one view's output. */
typedef struct {
	int view;
	SDL_Rect rect;
	/* where the game's pictures go (ui_image_pixels, ui_image_rect): the
	 * whole screen, or with screen_match the part matching the other
	 * screen (local coordinates) */
	SDL_Rect pic;
	/* where in pic a picture that doesn't fill it goes, top to bottom:
	 * 0 centred, 1 against pic's bottom, -1 against its top
	 * (screen_placement = gap: each screen's against the other) */
	int align;
} Screen;

extern View views[2];
extern int nViews;
extern Screen screens[2];
extern int nScreens;

/* Logical buttons (after face-button mapping). */
enum {
	B_A, B_B, B_X, B_Y, B_START, B_SELECT, B_HOME, B_L, B_R, B_L2, B_R2, B_L3,
	B_UP, B_DOWN, B_LEFT, B_RIGHT,
	B_R3, /* (last: the web player's bits for the others stay where they were) */
	B_COUNT
};
extern bool btnNow[B_COUNT], btnPrev[B_COUNT];
static inline bool btn_pressed(int b) {
	return btnNow[b] && !btnPrev[b];
}
static inline bool btn_released(int b) {
	return !btnNow[b] && btnPrev[b];
}

/* Pointer (touch or mouse) event in screen-local pixels. */
typedef struct {
	int kind; /* 0 none, 1 down, 2 up, 3 motion */
	int screen;
	int x, y;
} Pointer;

bool ui_init(Config* cfg, bool wantDual);
void ui_shutdown(void);
/* a renderer reset since the last call (SDL_RENDER_*_RESET) */
bool ui_render_reset(void);
/* ui.c's own textures let go, to be made again (after a wake) */
void ui_textures_reset(void);
void ui_layout(void);
/* Call once per loop iteration: sway fixups, script ticks. */
void ui_tick(void);
uint64_t ui_ticks(void);

/* The two screens' shapes differ (by more than 2%): screen_match can do
 * something. */
bool ui_screens_differ(void);
enum UiFace { UI_FACE_GAME, UI_FACE_LIST, UI_FACE_MENU };
void ui_face(enum UiFace f); /* what is up, for how one display is cut: the game as One display says, a menu over the whole display, the game list as One display says when its part fits (else the list alone); nothing on two displays */
void ui_set_game_alone(bool alone); /* the game has only its logo for the second screen (a small display gives it all of it) */
enum UiFace ui_face_now(void);
#define UI_STRIP_UNITS 76 /* the game list strip's height in its layout units */
bool ui_list_strip(void); /* the game list is a strip (screen 0, the selected game's details) over the list (screen 1) on one display */
bool ui_one_display(void); /* the screens are cut from one display's window (not two displays, or a window over two panels): both screens on it are an option */
/* Works out the screens' picture areas again (screen_match or
 * screen_placement changed). */
void ui_layout_pictures(void);
/* the left stick as the D-pad; on in the menus whatever the setting */
void ui_stick_dpad(bool on);
void ui_left_stick(float* x, float* y); /* (-1 to 1, right and down positive) */
/* The pixels per inch of each screen, if known (0 if not). */
float ui_screen_ppi(int screen);
int ui_touch_screen(void); /* index into screens[] */
int ui_other_screen(void); /* the non-touch screen, or the touch screen if there's only one */

/* Pump SDL events. Returns false when the app should quit. Pointer events are
 * queued for ui_next_pointer(); window changes re-run the layout. */
bool ui_events(void);
/* Called from ui_events when the app is about to be put in the background
 * (Android: Home, the task switcher, the screen turning off...), where it
 * may be killed without notice. NULL: nothing. */
void ui_on_background(void (*fn)(void));
/* Called from ui_events when the app is back in the foreground. NULL: nothing. */
void ui_on_foreground(void (*fn)(void));
bool ui_next_pointer(Pointer* p);
void ui_read_buttons(void);
void ui_tap_button(int b); /* this button counts as pressed in the next read (a touch on a hint) */
void ui_peek_buttons(bool* now); /* (another thread: the buttons now, nothing consumed) */

/* Input script for automated testing (see config_usage). */
void ui_load_script(const char* path);

/* Until the next ui_present, this view (-1: none) keeps the picture it shows:
 * nothing may be drawn on it, and it isn't cleared or presented. For a second
 * screen where nothing changed (not while a scripted screenshot is due). */
void ui_hold_view(int view);
bool ui_view_held(int view);
void ui_clear(void);
void ui_present(void);
void ui_on_shot(void (*fn)(const char* name)); /* tests: told each scripted screenshot's name */
/* Which views the last ui_present drew (bit 0: view 0, bit 1: view 1; on
 * Android a view whose picture didn't change isn't redrawn). */
int ui_last_redraws(void);
/* Time the last ui_present spent drawing / presenting a view (ms). */
double ui_last_present_ms(int view);

/* Android: the view whose presents should follow its display's refresh
 * (the one the game is on: each frame is shown, none dropped when one comes
 * a little late); -1 for none. Elsewhere: nothing. */
void ui_sync_view(int view);
bool ui_script_quiet(void);
/* an input script is running (tests: frame-exact, so nothing may run frames on its own) */
bool ui_scripted(void);
/* The refresh rate (Hz) of the display a view is on; 0 if unknown. */
double ui_display_hz(int view);

/* Android: the next ui_present draws `first` (the game's view) first, and
 * puts off redrawing the other view to the next frame (at most a few in a
 * row) if the frame, started at frameStart (performance counter), has
 * already used budgetMs: an animation step a frame late isn't seen, a late
 * game frame is. first < 0: no ordering. Elsewhere: nothing. */
void ui_present_budget(int first, Uint64 frameStart, double budgetMs);

int ui_texts_made(void); /* texts drawn into a texture since the start: a still menu makes none */
SDL_Renderer* ui_ren(int screen);
/* Draws a texture (one per view, indexed by view) letterboxed into a screen area. */
/* the part r of a texture of the screen's own size, in its place, pixel for pixel */
void ui_image_part(int screen, SDL_Texture* const* texPerView, SDL_Rect r);
void ui_image(int screen, SDL_Texture* const* texPerView, int w, int h, const char* mode, const SDL_Rect* areaLocal);
/* A game's picture on its screen: placed by mode (fill, square, integer,
 * stretch: config.h scale), enlarged as Display > Shader says. */
void ui_image_pixels(int screen, SDL_Texture* const* texPerView, int w, int h, const char* mode);
/* Where ui_image_pixels puts a w x h image on a screen (screen-local coords). */
SDL_Rect ui_image_rect(int screen, int w, int h, const char* mode);
void ui_fill(int screen, SDL_Rect local, SDL_Color c);
/* Clip drawing to a rectangle (renderer coordinates), or NULL for none. */
void ui_clip(int screen, const SDL_Rect* clip);
/* SDL_UpdateTexture, the whole texture (none: nothing) */
void ui_update_texture(SDL_Texture* t, const void* px, int pitch);
/* Filled box with rounded corners (radius in pixels). */
void ui_fill_round(int screen, SDL_Rect local, SDL_Color c, int radius);
/* A small filled shape, its edges smooth: an arrow pointing right, a star; turned by degrees */
enum { SHAPE_ARROW, SHAPE_STAR, SHAPE_COUNT };
void ui_shape(int screen, int shape, SDL_Rect local, SDL_Color c, int degrees);
void ui_brightness(int top, int bottom); /* each screen's brightness, 20..100: dims this app's picture only */
/* Text (textfont.h: TF_BOLD, TF_SEMI for labels, TF_BODY for longer text), any UTF-8 string, capitals capPx tall and centred on cy.
 * align: -1 starts at x, 0 is centred on x, 1 ends at x. */
void ui_font_text(int screen, int font, int x, int cy, int capPx, const char* text, SDL_Color c, int align);
int ui_font_width(int font, int capPx, const char* text);
/* ui_font_text / ui_font_width without translating the text (a language's own name, a line kept in English) */
void ui_font_text_as_is(int screen, int font, int x, int cy, int capPx, const char* text, SDL_Color c, int align);
int ui_font_width_as_is(int font, int capPx, const char* text);
/* the language changed (i18n_set): drop the old text's pictures and widths, set the script's fonts */
void ui_language_changed(void);
/* Word-wrapped to width, starting at the top-left x, y; returns the y below. */
int ui_font_wrap(int screen, int font, int x, int y, int width, int capPx, const char* text, SDL_Color c);
/* the same with the lines lineH apart; draw false: only the y below it */
int ui_font_wrap_lines(int screen, int font, int x, int y, int width, int capPx, int lineH, const char* text, SDL_Color c, bool draw);
/* A title fitted into area (bold, centred, at most capMax tall, on one line
 * or broken in two at a space): a placeholder for a game's logo. */
void ui_title_block(int screen, SDL_Rect area, const char* text, int capMax, SDL_Color c);
/* Labels: bold, centred on cx, cy. */
void ui_dim(int screen, Uint8 alpha);
void ui_text(int screen, int x, int y, int px, const char* s, SDL_Color c);
int ui_text_width(const char* s, int px);
/* Pixel size for text so that it is legible on this screen. */
float ui_px(int screen); /* the layout unit: screen height / 192 (4 at 768), at least 2 */

/* Loads a BMP into one texture per view. Returns false if missing. */
bool ui_load_image(const char* path, SDL_Texture* out[2], int* w, int* h, bool smooth);
/* Textures of a picture made in memory (taken over: freed here). */
bool ui_load_surface(SDL_Surface* s, SDL_Texture* out[2], int* w, int* h, bool smooth);
void ui_free_image(SDL_Texture* tex[2]);
/* A game's logo: <asset_dir>/logos/<its code>.png (.jpg, .webp, .bmp) if the
 * player put one there, else a scraped one in logo_folder named after the ROM
 * file. False: none. */
bool ui_load_logo(const Config* cfg, const char* rom, const char* code, SDL_Texture* tex[2], int* w, int* h);
/* the logo made from the game itself (logo.h), in the game's own pixels
 * (RGBA32): asked for if it isn't there yet (NULL then). NULL too if the
 * player has one of their own for the game */
SDL_Surface* ui_made_logo(const Config* cfg, const char* rom, const char* code);
/* s (freed) at w x h, sharp however it is enlarged */
SDL_Surface* ui_logo_sized(SDL_Surface* s, int w, int h);
void ui_notice(const char* title, const char* line); /* a two-line screen on every screen, shown until the next frame is drawn */
/* An RGBA32 picture resampled to w x h (averaged down; nearest pixel up). */
SDL_Surface* ui_resample(const SDL_Surface* s, int w, int h);

void ui_screenshot(const char* path);
/* An input script's LOAD:file, once (NULL if none is due): the play session
 * loads that state as a quick load would, the second screen kept. */
const char* ui_script_load(void);
/* The screens as currently drawn (call before ui_present), stacked top to
 * bottom in screen order, saved as PNG. */
bool ui_screenshot_stacked(const char* pngPath);
void ui_osd(const char* fmt, ...);
void ui_osd_long(const char* fmt, ...); /* (the same for 5 s: a warning) */
int ui_volume(void); /* SNES DS's own sound volume, 0-100 (100 unless launch.sh asks for one) */
const char* ui_osd_text(void); /* NULL when expired */

/* Raw controller input for the button mapper (mapper.c): queued from
 * ui_events while capturing. kind: 'b' button down, 'h' hat (value: the
 * SDL_HAT_* direction), 'a' axis motion (value), 'k' a key (index: its
 * scancode; which: -1). */
typedef struct {
	int kind;
	SDL_JoystickID which;
	int index, value;
} RawInput;
void ui_raw_capture(bool on);
bool ui_next_raw(RawInput* r);
/* Where the mappings made with the button mapper are kept (loaded at start). */
void ui_mapping_file(char* out, size_t n);
/* Opens controllers that have a mapping now. */
void ui_reopen_pads(void);
/* The controller with this GUID has a mapping made with the button mapper
 * (by position, so Android's label-based A/B swap doesn't apply to it). */
void ui_mapped_by_user(const char* guid);
/* Keyboard keys set with the button mapper, kept in keys.txt:
 * where; the button a mapping name stands for (-1: none a key can be);
 * (re)load them; any key held now. */
void ui_key_file(char* out, size_t n);
int ui_key_button(const char* name);
void ui_load_keys(void);
bool ui_keys_held(void);

extern volatile int uiQuit; /* set by signals */

#endif

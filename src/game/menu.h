#ifndef AOKU_MENU_H
#define AOKU_MENU_H

#include "canvas.h"
#include "loader.h"
#include "player.h"
#include "results.h"
#include "select.h"
#include "spectrum.h"
#include "tween.h"

#include <aoku/beatmap.h>
#include <cirface/cirface.h>

// the main screen: a logo that beats with the song, and the buttons it
// opens. it reads no clock, every call is given the time it happens at, in
// milliseconds that never go back.

typedef struct menu menu;

typedef enum : uint8_t {
  MENU_NONE,
  MENU_PLAY,
  MENU_WATCH,
  MENU_EXIT,
} menu_action;

// what the screen wants heard, a bit each, in the order of the sounds of
// lazer they are.
enum {
  MENU_SOUND_LOGO = 1 << 0,
  MENU_SOUND_HOVER = 1 << 1,
  MENU_SOUND_SELECT = 1 << 2,
  MENU_SOUND_BACK = 1 << 3,
  MENU_SOUND_DEFAULT = 1 << 4,
  MENU_SOUND_DAILY = 1 << 5,
  MENU_SOUND_TOP = 1 << 6,
  MENU_SOUND_SWOOSH = 1 << 7,
  MENU_SOUND_BEAT = 1 << 8,
  MENU_SOUND_DOWNBEAT = 1 << 9,
  MENU_SOUND_BUTTON = 1 << 10,
  MENU_SOUND_TOOL_HOVER = 1 << 11,
  MENU_SOUND_TOOL = 1 << 12,
  MENU_SOUND_BUTTON_HOVER = 1 << 13,
  MENU_SOUND_POP_IN = 1 << 14,
  MENU_SOUND_POP_OUT = 1 << 15,
  // a button of the mouse going down, and up: the same sound, quieter.
  MENU_SOUND_TAP = 1 << 16,
  MENU_SOUND_UNTAP = 1 << 17,
  MENU_SOUND_COUNT = 18,
};

// how the player set the main screen of lazer.
typedef struct {
  // what is behind the song select when its beatmap has no image, lazer's
  // own.
  canvas_spare *fallback;
  // what is behind follows the pointer, by this much of what lazer moves it.
  bool parallax;
  float parallax_scale;
  // a tip is written along the bottom.
  bool tips;
  // the song select blurs what is behind it.
  bool select_blur;
  // how big the pointer is, 1 as it is made.
  float cursor_size;
  // how loud everything is, from 0 to 1, beside the music of the toolbar.
  float volume;
  // who plays, in the toolbar.
  const char *player;
  // their avatar, lazer's guest when nullptr.
  const canvas_image *avatar;
  // the thanks for supporting is written.
  bool supporter;
  // lazer's ToolbarUserButton while they are not signed in for good: a
  // spinner is over their picture, and what is in the way over it, the site
  // not being reached or a code it waits for.
  bool connecting, failing, verifying;
  // the color the lights are of when the skin gives them one, which lazer
  // follows for those it thanks.
  bool has_glow;
  uint32_t glow;
  // how long the back key is held over the logo alone to exit, lazer's
  // UIHoldActivationDelay in milliseconds. 0 asks at once.
  float hold_delay;
} menu_settings;

// a picture of the bottom of the screen, as lazer gets them from its site.
typedef struct {
  // the picture, and the same as a light for when it is lit.
  canvas_image image, light;
  // pixels of the picture for a unit of the screen.
  float density;
  // what a click on it opens.
  const char *url;
  // seconds since 1970 it is shown between, 0 where it has no bound.
  double begins, expires;
} menu_banner;

// a menu drawing on `c`, which must outlive it.
menu *menu_new(canvas *c);
void menu_free(menu *m);
// what `s` points to must outlive the menu.
void menu_set(menu *m, const menu_settings *s);
// the beatmap it names and beats to from `time` on, nullptr when there is
// nothing to play. behind the song select, the backdrop of the canvas comes
// in under the one before, which goes.
void menu_load(menu *m, const aoku_beatmap *b, double time);
// what is behind the main screen from `time` on, which the menu frees: the
// one before fades out over it. see <backgrounds.h> for which it is.
void menu_background(menu *m, canvas_image image, double time);
// shows the screen from `time` on: its logo alone, or its buttons already
// out when `back` from a play.
void menu_open(menu *m, double time, bool back);
// shows it from `time` on as lazer's intro hands it over, its pointer
// coming: what is behind comes out of black over `behind_fade`, the logo
// appears at `logo` over `logo_fade`, and its colors come after it.
void menu_open_intro(menu *m, double time, double logo, double logo_fade,
                     ease logo_ease, double behind_fade);
// what is drawn under the logo, with its middle at `at` and `unit` pixels
// to one of lazer's units there. none when nullptr.
typedef void menu_beneath(void *ctx, double time, aoku_vec2 at, float unit);
void menu_set_beneath(menu *m, menu_beneath *draw, void *ctx);
// lazer's farewell, `length` long when the player leaves: what is behind
// goes black, the logo turns away and everything fades, MENU_EXIT being
// chosen once it is over. 0 leaves at once.
void menu_set_farewell(menu *m, double length);
// when the farewell began, NAN while it has not.
[[gnu::pure]] double menu_farewell_at(const menu *m);
// lazer's game asking its MainMenu to exit, as a window closing does:
// nobody clicked or held for it, so it asks first, or answers the question
// it asked. false while the main screen is not there to be asked.
bool menu_exit(menu *m, double time);
// how loud everything is while the back key is held to exit, from 1 down
// to 0.3, as lazer's HoldToExitGameOverlay quietens it.
[[gnu::pure]] float menu_hold_volume(const menu *m, double time);
// the question to exit, over everything: its sounds are the caller's.
[[gnu::pure]] dialog *menu_dialog(const menu *m);
// whether it is asked, taking every event.
[[gnu::pure]] bool menu_asking(const menu *m);
// a key, a button, the wheel or a move of the pointer.
void menu_event(menu *m, const cirface_event *e, double time);
// the same for its pointer alone, what is over the menu taking the event.
void menu_cursor(menu *m, const cirface_event *e, double time);

// who the wheel is for.
typedef enum : uint8_t {
  // nothing of the screen takes it, the volume is for it.
  MENU_WHEEL_VOLUME,
  // the music of the toolbar: the volume of everything is for it.
  MENU_WHEEL_MASTER,
  // the screen took it.
  MENU_WHEEL_TAKEN,
} menu_wheel;

// the wheel turned where the pointer is.
menu_wheel menu_scroll(menu *m, const cirface_event *e, double time);

// what menu_draw draws over the screens and under the toolbar, lazer's
// floating overlays, at the time it is given. none when nullptr.
typedef void menu_overlay(void *ctx, double time);
void menu_set_overlay(menu *m, menu_overlay *draw, void *ctx);
// what it draws over the toolbar too and under its question to exit,
// lazer's topmost overlays.
void menu_set_topmost(menu *m, menu_overlay *draw, void *ctx);
// what it draws over the loader and under the logo: a play that leaves as
// it starts over.
void menu_set_leaving(menu *m, menu_overlay *draw, void *ctx);
// the player did something at `time`, whatever it was: lazer goes back to
// its logo after six seconds of nothing.
void menu_touch(menu *m, double time);
// adds the screen at `time` to the list of the canvas. `song` is where the
// song is, in milliseconds of the map.
void menu_draw(menu *m, double time, double song);

// what is heard of the song at this frame: its SPECTRUM_NOTES notes and how
// loud it is, from 0 to 1. nullptr when nothing is heard.
void menu_hear(menu *m, const float *notes, float level);
// the song is paused: the screen beats by itself, once a second.
void menu_paused(menu *m, bool paused);
// lazer's "now playing", which the toolbar opens. the menu draws it and
// gives it its events, what it shows and what it asks are the caller's.
[[gnu::pure]] player *menu_player(const menu *m);
// the pictures shown in turn at the bottom, which must outlive the menu.
void menu_banners(menu *m, const menu_banner *banners, uint32_t count);
// what a click on one of them asked to be opened, once, nullptr otherwise.
const char *menu_link(menu *m, double time);

// the song select solo opens, drawn over the screen with the logo in its
// corner. it must outlive the menu. without one solo leaves with MENU_PLAY.
void menu_set_cover(menu *m, song_select *s);
// the song select is over the screen, or under the loader and the play it
// led to.
[[gnu::pure]] bool menu_covered(const menu *m);
// shows the screen from `time` on with the song select already over it,
// back from a play it started.
void menu_open_covered(menu *m, double time);
// the song select went back: the ways to play come out again, and the logo
// comes back beside them.
void menu_uncover(menu *m, double time);
// lazer's PlayerLoader between the song select and a play, drawn over the
// song select. it must outlive the menu.
void menu_set_loader(menu *m, loader *l);
// the window is the one used, which the loader waits for.
void menu_focus(menu *m, bool focused);
// the settings were asked for since the last call, by the toolbar or the
// main screen.
bool menu_wants_settings(menu *m);
// the settings are open from `time` on, their button lit, or closed.
void menu_settings_shown(menu *m, bool open, double time);
// a word to the player along the bottom, as for what aoku has not yet.
void menu_say(menu *m, const char *text, double time);
// lazer's LoginOverlay was asked for since the last call, by the toolbar.
bool menu_wants_login(menu *m);
// it is open from `time` on, its button lit and the screen darker, or
// closed.
void menu_login_shown(menu *m, bool open, double time);
// an overlay of lazer that takes the pointer everywhere is over it from
// `time` on, the screen darker under it, or gone.
void menu_blocked(menu *m, bool blocked, double time);
// its logo about `at` in pixels, its ring `radius` out: without its
// triangles, as lazer's overlays have it, and with `light` of what a press
// leaves on it. it follows the song as the one of the main screen does.
void menu_logo(menu *m, aoku_vec2 at, float radius, float alpha, float light,
               double time);
// where the toolbar ends, in pixels from the top.
[[gnu::pure]] float menu_toolbar(const menu *m, double time);
// the loader comes over the song select from `time` on, or back from the
// play it led to when that play starts over. what `e` points to must
// outlive it.
void menu_load_play(menu *m, const loader_entry *e, double time);
// the loader went back: the song select comes again, its logo in its
// corner.
void menu_unload(menu *m, double time);
// the play starts at `time`, the loader going. one without the loader
// before it, `alone`, has what is behind as a play has it at once.
void menu_play(menu *m, double time, bool alone);
// the loader is over the song select.
[[gnu::pure]] bool menu_loading(const menu *m);
// lazer's results, drawn over what is behind and under the toolbar. it
// must outlive the menu.
void menu_set_results(menu *m, results *r);
// the results come from `time` on, over the play that ended or over the
// song select. nothing of `e` is kept.
void menu_show_results(menu *m, const results_entry *e, double time);
// the results went back: the song select comes again, its logo in its
// corner.
void menu_close_results(menu *m, double time);
// the results are the screen there is.
[[gnu::pure]] bool menu_results(const menu *m);
// what is under a play at `time`, what is behind and the loader leaving,
// lightened while the play is in a break as lazer's LightenDuringBreaks.
// then what is over it: the logo going and the toolbar going up.
void menu_draw_under(menu *m, double time, bool lighten);
void menu_draw_over(menu *m, double time);
// its pointer alone, `alpha` of it there and `scale` times as big, for
// what a play shows over itself.
void menu_draw_pointer(menu *m, double time, float alpha, float scale);
// what was chosen, once the screen is done leaving for it.
[[gnu::pure]] menu_action menu_chosen(const menu *m, double time);
// how much of the screen is there, from 0 to 1, for the song to fade with.
[[gnu::pure]] float menu_presence(const menu *m, double time);
// the MENU_SOUND bits asked since the last call.
uint32_t menu_sounds(menu *m);

// where the logo writes its name, in radii of its ring: rendered `scale`
// times its face for a ring of a pixel, it is drawn `wide` times as wide,
// its top left at `at` from the middle of the ring.
typedef struct {
  float scale, wide;
  aoku_vec2 at;
} menu_name;

// zero when its face is missing.
menu_name menu_name_of(bitmaps *b);
uint8_t *menu_name_render(bitmaps *b, float scale, uint32_t *width,
                          uint32_t *height);

#endif

#ifndef AOKU_PLAYMENU_H
#define AOKU_PLAYMENU_H

#include "canvas.h"
#include "keys.h"

#include <cirface/cirface.h>

// lazer's GameplayMenuOverlay over a play, as its PauseOverlay and its
// FailOverlay, and its OsuResumeOverlay asking for the orange cursor to be
// clicked. it reads no clock, every call is given the time it happens at,
// in milliseconds of the menu.

typedef struct play_menu play_menu;

typedef enum : uint8_t {
  PLAY_MENU_PAUSE,
  PLAY_MENU_FAIL,
} play_menu_kind;

// what the player asked of the play.
typedef enum : uint8_t {
  PLAY_MENU_NONE,
  PLAY_MENU_CONTINUE,
  PLAY_MENU_RETRY,
  PLAY_MENU_QUIT,
  // the failed play is to be kept, lazer's SaveFailedScoreButton.
  PLAY_MENU_SAVE,
  // the replay of the failed play, kept, is to be exported.
  PLAY_MENU_EXPORT,
  // the orange cursor was clicked.
  PLAY_MENU_RESUME,
} play_menu_ask;

// lazer's DownloadState of the failed play.
typedef enum : uint8_t {
  PLAY_MENU_UNSAVED,
  PLAY_MENU_SAVING,
  PLAY_MENU_SAVED,
} play_menu_save;

// what the overlay tells of the play as it shows.
typedef struct {
  uint32_t retries;
  // how far into what can be hit the play is, from 0 to 100.
  int32_t progress;
  double accuracy;
} play_menu_info;

// where it is drawn: `unit` pixels to one of lazer's, and lazer's playfield
// adjustment container the resume overlay is in, its 512 by 384 from `x`
// and `y` in pixels, `k` pixels to one of its units.
typedef struct {
  float unit;
  float x, y, k;
} play_menu_place;

// what it wants heard, a bit each.
enum {
  PLAY_MENU_SOUND_HOVER = 1 << 0,
  PLAY_MENU_SOUND_CLICK = 1 << 1,
  PLAY_MENU_SOUND_COUNT = 2,
};

// the names of the samples of the sounds, in the order of their bits.
extern const char *const PLAY_MENU_SAMPLES[PLAY_MENU_SOUND_COUNT];

play_menu *play_menu_new(canvas *c);
void play_menu_free(play_menu *m);
// a play starts: nothing shows and nothing is kept.
void play_menu_reset(play_menu *m);
// lazer's PopIn of the overlay of `kind`, telling `info`.
void play_menu_show(play_menu *m, play_menu_kind kind,
                    const play_menu_info *info, double time);
// its PopOut.
void play_menu_hide(play_menu *m, double time);
// whether the overlay is shown, taking the input.
[[gnu::pure]] bool play_menu_shown(const play_menu *m);
// an action of the keys, true when the overlay took it.
bool play_menu_action(play_menu *m, keys_action action, double time);
// a move of the pointer or a button of the mouse, true when taken.
bool play_menu_event(play_menu *m, const cirface_event *e,
                     const play_menu_place *at, double time);
// what was asked since the last call.
play_menu_ask play_menu_asked(play_menu *m);
// how far keeping the failed play went.
void play_menu_saved(play_menu *m, play_menu_save state, double time);
// the window is the one used or no longer, which the pause loop follows.
void play_menu_focus(play_menu *m, bool focused, double time);
// how loud lazer's pause loop is at `time`, under 0 once it is to stop.
// `round` counts the times it started, each one from its beginning.
float play_menu_loop(const play_menu *m, double time, uint32_t *round);
// how much of lazer's menu cursor shows over the overlay, and how big it
// is.
float play_menu_pointer(const play_menu *m, double time, float *scale);
// the OsuResumeOverlay from `time` on, its orange cursor at `at` in units
// of the playfield, `size` times as big as the pointer is made.
void play_menu_resume(play_menu *m, aoku_vec2 at, float size, double time);
// it goes, the orange cursor clicked or not.
void play_menu_resume_end(play_menu *m, double time);
[[gnu::pure]] bool play_menu_resuming(const play_menu *m);
// a button of osu! pressed or let go while it waits, which grows its local
// cursor as a press grows the pointer of a play.
void play_menu_resume_button(play_menu *m, bool down, double time);
// a button of osu! pressed while it waits: true when it was over the
// orange cursor, which resumes the play.
bool play_menu_resume_press(play_menu *m, double time);
// adds the resume overlay at `time` to the list of the canvas: its text and
// its orange cursor.
void play_menu_draw_resume(play_menu *m, const play_menu_place *at,
                           double time);
// lazer's local cursor over it, which follows the mouse: where it is on the
// screen, how much of it shows, what a press grew of it and how far it
// turned in radians. false while there is none.
bool play_menu_local_cursor(const play_menu *m, double time, aoku_vec2 *at,
                            float *alpha, float *grown, float *turn);
void play_menu_draw(play_menu *m, const play_menu_place *at, double time);
// the PLAY_MENU_SOUND bits asked since the last call.
uint32_t play_menu_sounds(play_menu *m);

#endif

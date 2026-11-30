#ifndef AOKU_RESULTS_H
#define AOKU_RESULTS_H

#include "canvas.h"
#include "collections.h"
#include "dialog.h"
#include "modselect.h"
#include "tween.h"

#include <aoku/mods.h>
#include <cirface/cirface.h>
#include <library/library.h>

// lazer's SoloResultsScreen: the score of a play or of the leaderboard in
// the middle among the others of its beatmap, its statistics beside it, and
// the buttons of its bottom panel. it is drawn over what is behind the
// screens and under the toolbar. it reads no clock, every call is given the
// time it happens at, in milliseconds.

typedef struct results results;

// a hit of the play, as lazer's HitEvent: how late it was, how fast the song
// went, and what it was judged. a circle or the head of a slider also tells
// where the object was, where it was pressed, and where the object before it
// was, in osu! pixels.
typedef struct {
  float offset, rate;
  uint8_t result;
  bool positioned;
  aoku_vec2 at, pressed, last;
} results_hit;

typedef enum : uint8_t {
  RESULTS_NONE,
  // the play starts over, at once when `quick`.
  RESULTS_RETRY,
  // the replay of the score is watched, which aoku cannot do yet.
  RESULTS_WATCH,
  // the screen went: back to where it came from.
  RESULTS_BACK,
  // the applause stops.
  RESULTS_QUIET,
  // the collections of the library changed.
  RESULTS_COLLECTIONS,
} results_ask;

typedef struct {
  results_ask ask;
  bool quick;
} results_request;

// what the screen wants heard, in the order of RESULTS_SAMPLES.
enum {
  RESULTS_SOUND_POP_IN,
  RESULTS_SOUND_POP_OUT,
  RESULTS_SOUND_BACK,
  RESULTS_SOUND_HOVER,
  RESULTS_SOUND_SELECT,
  RESULTS_SOUND_BUTTON_HOVER,
  RESULTS_SOUND_BUTTON_SELECT,
  RESULTS_SOUND_DISABLED,
  RESULTS_SOUND_FOCUS,
  RESULTS_SOUND_TOP_APPEAR,
  RESULTS_SOUND_TICK,
  RESULTS_SOUND_TICK_LESSER,
  RESULTS_SOUND_SWOOSH,
  RESULTS_SOUND_DINK,
  RESULTS_SOUND_DINK_MAX,
  RESULTS_SOUND_IMPACT_D,
  RESULTS_SOUND_IMPACT_FAIL,
  RESULTS_SOUND_IMPACT_PASS,
  RESULTS_SOUND_IMPACT_SS,
  RESULTS_SOUND_STATISTICS_IN,
  RESULTS_SOUND_STATISTICS_OUT,
  RESULTS_SOUND_APPLAUSE_D,
  RESULTS_SOUND_APPLAUSE_C,
  RESULTS_SOUND_APPLAUSE_B,
  RESULTS_SOUND_APPLAUSE_A,
  RESULTS_SOUND_APPLAUSE_S,
  // the applause of the skin, which lazer looks for first from a B up.
  RESULTS_SOUND_APPLAUSE,
  RESULTS_SOUND_COUNT,
};

// where each but the last is in osu-resources, under its Samples.
static const char *const RESULTS_SAMPLES[RESULTS_SOUND_COUNT - 1] = {
  "UI/overlay-pop-in",
  "UI/overlay-pop-out",
  "UI/screen-back",
  "UI/default-hover",
  "UI/default-select",
  "UI/button-hover",
  "UI/button-select",
  "UI/default-select-disabled",
  "Results/score-panel-focus",
  "Results/score-panel-top-appear",
  "Results/score-tick",
  "Results/score-tick-lesser",
  "Results/swoosh-up",
  "Results/badge-dink",
  "Results/badge-dink-max",
  "Results/rank-impact-fail-d",
  "Results/rank-impact-fail",
  "Results/rank-impact-pass",
  "Results/rank-impact-pass-ss",
  "Results/statistics-panel-pop-in",
  "Results/statistics-panel-pop-out",
  "Results/applause-d",
  "Results/applause-c",
  "Results/applause-b",
  "Results/applause-a",
  "Results/applause-s",
};

// a sound to hear: how loud, how fast and how far aside. `instead` is heard
// when the skin has no `sound`.
typedef struct {
  uint8_t sound, instead;
  float gain, rate, pan;
} results_sound;

// the score shown, and how it is come to.
typedef struct {
  // its beatmap of the library, and its number there.
  const library_map *map;
  uint32_t index;
  // the score, which is copied, and the others of its leaderboard.
  const library_play *score;
  const library_play *const *board;
  uint32_t nboard;
  // its hits, none for a score of the leaderboard.
  const results_hit *hits;
  uint32_t nhits;
  // it is of the play that just ended, played by lazer's autoplay.
  bool played, autoplay;
} results_entry;

// how lazer was set.
typedef struct {
  // Prefer24HourTime, ScoreDisplayMode at Classic, and
  // UIHoldActivationDelay in milliseconds.
  bool clock24, classic;
  double hold_delay;
  // the avatar of a guest.
  const canvas_image *avatar;
} results_settings;

// where it is drawn.
typedef struct {
  // where the toolbar ends, in pixels.
  float top;
  // where the song is among its beats, as select_beat, and how loud it is.
  int32_t beat;
  double since, length;
  float level;
} results_place;

// a screen drawing on `c`, its mods with `icons`, the collections of `l`
// written to `s`. all must outlive it.
results *results_new(canvas *c, mod_select *icons, library *l,
                     const storage *s);
void results_free(results *r);
void results_set(results *r, const results_settings *set);
// the dialogs of the collections it opens, and draws while it is there.
void results_set_dialogs(results *r, collections *manage, dialog *d);
// shows the screen from `time` on. nothing of `e` is kept.
void results_open(results *r, const results_entry *e, double time);
// the screen goes back, as its back button does.
void results_back(results *r, double time);
// a key, a button, the wheel or a move of the pointer. true when it took
// it.
bool results_event(results *r, const cirface_event *e, double time);
// lazer's GlobalAction.Select, and the key of its quick retry held or let
// go.
void results_select(results *r, double time);
void results_retry(results *r, bool down, double time);
void results_draw(results *r, double time, const results_place *p);
// whether anything of it is left to draw, and whether it is there to take
// what is done.
[[gnu::pure]] bool results_shown(const results *r, double time);
[[gnu::pure]] bool results_live(const results *r);
// how lit what is behind is, and how long and how it goes there.
void results_look(const results *r, float *gray, double *length, ease *kind);
// how loud everything is as its hold to retry quietens it.
[[gnu::pure]] float results_volume(const results *r, double time);
bool results_asked(results *r, results_request *out);
// the sounds asked since the last call, at most `max`.
uint32_t results_sounds(results *r, results_sound *out, uint32_t max);

#endif

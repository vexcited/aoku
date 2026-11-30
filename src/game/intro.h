#ifndef AOKU_INTRO_H
#define AOKU_INTRO_H

#include "canvas.h"
#include "tween.h"

#include <aoku/beatmap.h>

// lazer's startup: its Loader, black with a spinner in its corner while
// the intro is made ready, then the intro, which leads to the main screen.
// it reads no clock, every call is given the time, in milliseconds.

// lazer's IntroSequence, in the order of its setting.
typedef enum : uint8_t {
  INTRO_CIRCLES,
  INTRO_WELCOME,
  INTRO_TRIANGLES,
  INTRO_RANDOM,
} intro_kind;

// what goes with an intro, in milliseconds into it.
typedef struct {
  // its song starts, and loops while it is the one heard.
  double song;
  bool loops;
  // the main screen comes. its logo appears from `logo` over `logo_fade`,
  // what is behind it over `behind_fade`.
  double menu, logo, logo_fade, behind_fade;
  ease logo_ease;
  // nothing of it is drawn from then on.
  double ends;
  // the sounds built in that it plays at its start, the voice when the
  // player wants it, and the one heard as the player leaves. nullptr for
  // none.
  const char *voice, *piano, *seeya;
} intro_plan;

typedef struct intro intro;

// starts reading what `kind` needs on a thread of its own, one of the
// others at random for INTRO_RANDOM.
intro *intro_new(canvas *c, intro_kind kind);
void intro_free(intro *i);
[[gnu::pure]] intro_kind intro_kind_of(const intro *i);
// the plan of `kind`, the theme being its song when `themed`, a song of
// the player's otherwise.
[[gnu::const]] intro_plan intro_plan_of(intro_kind kind, bool themed);

// everything was read, and is put on the gpu by the first call saying so.
bool intro_ready(intro *i);
// its beatmap, moved into `out`, and the file of its song from malloc,
// which the caller frees. false when either could not be read.
bool intro_take(intro *i, aoku_beatmap *out, uint8_t **song, size_t *size);

// lazer's LoadingSpinner, shown or hidden from `time` on.
void intro_spinner(intro *i, bool shown, double time);
// lazer's Loader at `time`: the spinner in the corner of a black screen.
void intro_draw_loader(intro *i, double time);
// the intro `at` milliseconds into it. the circles of lazer's logo are
// drawn about `centre`, `unit` pixels to one of lazer's.
void intro_draw(intro *i, double at, aoku_vec2 centre, float unit);
// the light over the whole game the triangles end with.
void intro_flash(intro *i, double at);

#endif

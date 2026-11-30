#ifndef AOKU_HUD_H
#define AOKU_HUD_H

#include "canvas.h"
#include "modselect.h"
#include "skin.h"

#include <aoku/mods.h>
#include <aoku/play.h>

// what lazer shows over a play: the score, accuracy, combo, pp, health,
// progress, keys, hit errors and leaderboard of the skin, and what else
// its layout adds, each where the layout puts it, or where lazer does
// when the skin has none.

typedef struct hud hud;

typedef struct {
  // the surface, in pixels.
  uint32_t width, height;
  // lazer's UIScale.
  float scale;
  // the time of the map, and milliseconds since the frame before.
  double time, elapsed;
  // when the clock of the play started.
  double start;
  // the score as it is to show, and the digits it has at least.
  uint64_t score;
  uint32_t digits;
  // lazer's ScoreDisplayMode is classic.
  bool classic;
  // the keys show: a play that is watched, or lazer's KeyOverlay.
  bool keys;
  // the play is watched, or in a break: lazer's player is not playing.
  bool watching, resting;
  // lazer's GameplayLeaderboard.
  bool board;
  // how fast the song goes, and where the pointer is in pixels.
  double rate;
  aoku_vec2 pointer;
  // lazer's HideCountryFlags.
  bool flagless;
} hud_frame;

// the sounds it asks for, a bit each, and the names of the samples of the
// skin they are, in the order of their bits.
enum {
  HUD_SOUND_RANK_UP = 1 << 0,
  HUD_SOUND_RANK_DOWN = 1 << 1,
  HUD_SOUND_COUNT = 2,
};

extern const char *const HUD_SAMPLES[HUD_SOUND_COUNT];

// a score the leaderboard has before the play starts.
typedef struct {
  const char *user;
  uint64_t total;
  double accuracy;
  uint32_t combo;
  // seconds since 1970.
  int64_t date;
} hud_score;

// a hud drawing on `c`, which must outlive it.
hud *hud_new(canvas *c);
void hud_free(hud *h);
// the skin it draws from now on, which must outlive it.
void hud_set(hud *h, skin *s);
// a play of `played` starts over, the beatmap `original` made playable with
// `mods`. `played` must outlive the play, the others are copied.
void hud_start(hud *h, const aoku_beatmap *original, const aoku_mods *mods,
               const aoku_beatmap *played);
// the scores of the leaderboard, best first, and who plays from which
// country, empty when unknown. `partial` when they are not all of them,
// their places then unknown.
void hud_scores(hud *h, const hud_score *scores, uint32_t count, bool partial,
                const char *player, const char *country);
// what lazer's library knows of the map played, nullptr when it has none
// of it. it must outlive the play.
void hud_details(hud *h, const library_map *m);
// what draws the icons of the mods, which must outlive it.
void hud_mod_icons(hud *h, mod_select *m);
void hud_judged(hud *h, const aoku_play *p, const aoku_judgement *j);
void hud_draw(hud *h, const aoku_play *p, const hud_frame *f);
// the HUD_SOUND bits asked since the last call.
uint32_t hud_sounds(hud *h);

#endif

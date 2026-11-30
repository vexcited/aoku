#ifndef AOKU_PLAY_H
#define AOKU_PLAY_H

#include <aoku/beatmap.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ========================================================================== */
/* a play of a beatmap: the rules. it is given input with the time each       */
/* thing happened, in the time of the map, and judges. it draws nothing and   */
/* reads no clock, so the same input always gives the same score.             */
/* ========================================================================== */

typedef enum : uint8_t {
  AOKU_RESULT_NONE,
  AOKU_RESULT_MISS,
  AOKU_RESULT_MEH,
  AOKU_RESULT_OK,
  AOKU_RESULT_GREAT,
  // a tick or a repeat of a slider, followed or not.
  AOKU_RESULT_TICK_MISS,
  AOKU_RESULT_TICK_HIT,
  // the end of a slider. letting go early loses its points, not the combo.
  AOKU_RESULT_TAIL_MISS,
  AOKU_RESULT_TAIL_HIT,
  // a turn of a spinner, and a turn past what it asked for.
  AOKU_RESULT_SPIN,
  AOKU_RESULT_SPIN_BONUS,
  // the end of a slider with classic's sliders, a small tick.
  AOKU_RESULT_SMALL_TICK_MISS,
  AOKU_RESULT_SMALL_TICK_HIT,
  // a slider itself, when only what it is made of is scored.
  AOKU_RESULT_IGNORE_MISS,
  AOKU_RESULT_IGNORE_HIT,
  AOKU_RESULT_COUNT,
} aoku_result;

// lazer's ScoreRank, as realm keeps it.
typedef enum : int8_t {
  AOKU_RANK_F = -1,
  AOKU_RANK_D,
  AOKU_RANK_C,
  AOKU_RANK_B,
  AOKU_RANK_A,
  AOKU_RANK_S,
  // with hidden or flashlight.
  AOKU_RANK_SH,
  AOKU_RANK_X,
  AOKU_RANK_XH,
} aoku_rank;

// the buttons of osu!, as a play is told of them.
enum {
  AOKU_KEY_LEFT = 1 << 0,
  AOKU_KEY_RIGHT = 1 << 1,
};

// what of an object a judgement is of.
typedef enum : uint8_t {
  AOKU_PART_OBJECT,
  AOKU_PART_HEAD,
  AOKU_PART_TICK,
  AOKU_PART_REPEAT,
  AOKU_PART_TAIL,
} aoku_part;

// something that was judged, for the app to show and to sound.
typedef struct {
  // when, in the time of the map.
  double time;
  // how late a circle or the head of a slider was hit, early when negative.
  double offset;
  // where it shows, in the playfield.
  aoku_vec2 at;
  uint32_t object;
  aoku_result result;
  // the object was clicked too early for its turn and only shakes.
  bool shake;
  // the health once it was judged.
  double health;
  // of a slider itself, not of a part of it.
  bool whole;
  aoku_part part;
  // a repeat: the span of the slider it ends, from 0.
  uint32_t span;
  // a tick, a repeat or a tail: which of the nodes of its slider, from 0.
  // a turn of a spinner: which of its turns, from 0.
  uint32_t node;
  // a circle or the head of a slider: the press nearest to where it was
  // drawn while it showed, from where it is drawn, in the playfield.
  // lazer's CursorPositionAtHit, for its aim error meter.
  aoku_vec2 pressed;
  bool has_pressed;
} aoku_judgement;

// where one object is in the play.
typedef struct {
  // of a circle, of the head of a slider, or of a spinner once it ended.
  aoku_result result;
  // nothing of it is left to judge.
  bool done;
  // a slider is being followed.
  bool tracking;
  // when it last started or stopped being followed.
  double track_time;
  // the next thing a slider is judged on, from its first node.
  uint32_t node;
  // when `result` was given, and when the object was done.
  double result_time, done_time;
  // a spinner: radians turned, full turns counted, and what it asks for.
  double spin;
  float angle;
  bool has_angle;
  uint32_t spins, spins_required, spins_bonus;
  // a spinner made the turns it asks for, and when.
  bool cleared;
  double cleared_time;
  // of a slider, the nodes followed, and whether its tail was judged.
  uint32_t nodes_hit;
  bool tail_judged, tail_hit;
  // where magnetised and repel have moved it, once it shows.
  aoku_vec2 moved;
  bool moving;
  // the press nearest to it while it showed, before it was judged.
  aoku_vec2 press;
  bool pressed;
} aoku_state;

// where an object is drawn and can be hit at a time, as mods move, grow and
// turn it.
typedef struct {
  aoku_vec2 at;
  float scale_x, scale_y;
  // radians, clockwise.
  float rotation;
} aoku_place;

typedef struct {
  const aoku_beatmap *map;
  aoku_state *states;
  // the first object with something left to judge.
  uint32_t first;
  double time;
  aoku_vec2 cursor;
  // the keys held, a bit each.
  uint32_t keys;

  uint32_t combo, highest_combo;
  uint32_t counts[AOKU_RESULT_COUNT];
  // what the score is made of.
  double base, base_max;
  double combo_portion, combo_portion_max;
  double bonus;
  uint32_t judged, judged_max;

  // what the score is multiplied by with the mods of the map.
  double multiplier;
  // from 0 to 1, failing at 0, and what it drains by a millisecond.
  double health, drain;
  // lives easy has left.
  uint32_t lives;
  // judgements stopped counting: a mod or the health failed the play. the
  // mods may ask for it to start over instead of showing it.
  bool failed, restart;
  double failed_time;
  // a press easy's lives or the alternating mods refused, for the cursor to
  // flash.
  double refused_time;

  // lazer's setting for the first object, left easier to see by the mods
  // that hide or move objects. on unless the app says otherwise.
  bool first_visible;

  // the rest is the play's own.
  double drained_to, drain_end, hp_multiplier, base_all;
  uint8_t combo_result;
  uint8_t last_key;
  bool relax_down, relax_left;
  double relax_time, moved_to;
  float *thetas;

  // what was judged since the app last looked. the app empties it.
  aoku_judgement judgements[256];
  uint32_t njudgements;
} aoku_play;

// starts a play of a prepared beatmap, which must outlive it.
void aoku_play_init(aoku_play *p, const aoku_beatmap *b);
void aoku_play_free(aoku_play *p);

// input, each with the time it happened at. times never go back.
void aoku_play_move(aoku_play *p, double time, aoku_vec2 at);
void aoku_play_press(aoku_play *p, double time, uint32_t key);
void aoku_play_release(aoku_play *p, double time, uint32_t key);
// judges what input left alone up to `time`: circles nobody clicked, the
// ticks of sliders, spinners that ended.
void aoku_play_advance(aoku_play *p, double time);

[[gnu::pure]] double aoku_play_accuracy(const aoku_play *p);
// the least and the most it can still end at, lazer's MinimumAccuracy and
// MaximumAccuracy: what is left to judge missed, or all of it perfect.
[[gnu::pure]] double aoku_play_accuracy_least(const aoku_play *p);
[[gnu::pure]] double aoku_play_accuracy_most(const aoku_play *p);
// the score as it is shown and kept, the mods multiplying it.
[[gnu::pure]] uint64_t aoku_play_score(const aoku_play *p);
[[gnu::pure]] uint64_t aoku_play_score_without_mods(const aoku_play *p);
// F once failed, SH and XH with hidden or flashlight.
[[gnu::pure]] aoku_rank aoku_play_rank(const aoku_play *p);
// the rank as lazer writes it, as "XH".
[[gnu::const]] const char *aoku_rank_name(aoku_rank r);
// whether everything was judged.
[[gnu::pure]] bool aoku_play_over(const aoku_play *p);
// where the ball of a slider is at `time`, stacked.
[[gnu::pure]] aoku_vec2 aoku_play_ball(const aoku_play *p, uint32_t object,
                                       double time);
// where an object is drawn, stacked and moved by magnetised and repel.
[[gnu::pure]] aoku_vec2 aoku_play_position(const aoku_play *p, uint32_t object);
// where an object or the head of its slider is at `time`, and its size.
[[gnu::pure]] aoku_place aoku_play_place(const aoku_play *p, uint32_t object,
                                         double time, bool head);
// whether the mods play the buttons or the cursor for the player, whose own
// are then not to be given.
[[gnu::pure]] bool aoku_play_presses(const aoku_play *p);
[[gnu::pure]] bool aoku_play_moves(const aoku_play *p);

/* ========================================================================== */
/* a perfect player, for tests and for watching a map.                        */
/* ========================================================================== */

typedef struct {
  // the next object to start, and the one being held.
  uint32_t next;
  uint32_t held;
  bool holding;
  // where the cursor was left and when, to glide from.
  aoku_vec2 from;
  double from_time;
} aoku_auto;

// plays `p` up to `time` as a player who never misses would.
void aoku_auto_play(aoku_auto *a, aoku_play *p, double time);
// where that player's cursor is at `time`, for autopilot.
[[gnu::pure]] aoku_vec2 aoku_auto_cursor(const aoku_play *p, double time);

#ifdef __cplusplus
}
#endif

#endif

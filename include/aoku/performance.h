#ifndef AOKU_PERFORMANCE_H
#define AOKU_PERFORMANCE_H

#include <aoku/difficulty.h>
#include <aoku/play.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ========================================================================== */
/* what a score is worth, as lazer's OsuPerformanceCalculator rates it.       */
/* ========================================================================== */

// what lazer reads of a ScoreInfo.
typedef struct {
  double accuracy;
  uint32_t max_combo;
  uint32_t great, ok, meh, miss;
  uint32_t slider_tail_hit, large_tick_miss;
  // LegacyTotalScore, the total of a score of the first game. 0 for none,
  // as every play made here.
  uint64_t legacy_total_score;
} aoku_score_state;

// lazer's OsuPerformanceAttributes.
typedef struct {
  double total;
  double aim, speed, accuracy, flashlight, reading;
  double effective_miss_count, combo_based_estimated_miss_count;
  double aim_estimated_slider_breaks, speed_estimated_slider_breaks;
  // NAN when lazer leaves them null.
  double speed_deviation, score_based_estimated_miss_count;
} aoku_performance;

// the score so far of a play, as lazer's ScoreProcessor.PopulateScore.
void aoku_score_of(const aoku_play *p, aoku_score_state *out);

// the end of what `j` of `p` judged as lazer has it, to give aoku_timed_at:
// the time of a circle, of a tick or a repeat, the start of a slider for
// its head, its end for its tail and for itself, and for a spinner its end
// or the time lazer sets each of its turns at.
[[gnu::pure]] double aoku_judgement_end(const aoku_play *p,
                                        const aoku_judgement *j);

// the performance of `score` on `b` with `m`, nullptr for no mods, rated
// with `attributes`. `b` is the beatmap `attributes` are of, prepared or
// not.
//
// lazer's counter: rate the beatmap once with aoku_difficulty_timed, on a
// thread. after each judgement, the last when several come at once, take
// aoku_timed_at of its aoku_judgement_end, aoku_score_of the play with that
// judgement counted, and show `total` rounded half away from zero, as
// round does. until the ratings are there lazer shows no number.
void aoku_performance_of(const aoku_beatmap *b, const aoku_mods *m,
                         const aoku_difficulty_attributes *attributes,
                         const aoku_score_state *score, aoku_performance *out);

#ifdef __cplusplus
}
#endif

#endif

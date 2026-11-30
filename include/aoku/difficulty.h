#ifndef AOKU_DIFFICULTY_H
#define AOKU_DIFFICULTY_H

#include <aoku/beatmap.h>
#include <aoku/mods.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ========================================================================== */
/* how hard a beatmap is with a set of mods, as lazer's osu! difficulty       */
/* calculator rates it: the stars and every attribute it gives.               */
/* ========================================================================== */

// the version of lazer's calculator this is, a rating made by another one
// may differ.
constexpr int32_t AOKU_DIFFICULTY_VERSION = 20260706;

// lazer's OsuDifficultyAttributes, by the names of its json.
typedef struct {
  // star_rating.
  double stars;
  uint32_t max_combo;

  double aim;
  double aim_difficult_slider_count;
  double speed;
  double speed_note_count;
  // NAN without flashlight, which lazer leaves null.
  double flashlight;
  double reading;

  double slider_factor;
  double aim_top_weighted_slider_factor;
  double speed_top_weighted_slider_factor;
  double aim_difficult_strain_count;
  double speed_difficult_strain_count;
  double reading_difficult_note_count;

  double nested_score_per_object;
  double legacy_score_base_multiplier;
  double maximum_legacy_combo_score;

  uint32_t circles, sliders, spinners;
} aoku_difficulty_attributes;

// rates `b` with `m`, nullptr for no mods. `b` is only read and may or may
// not be prepared: the mods are applied to a copy. random and target
// practice are not, they are rated as if off. false for a beatmap of
// another mode, which is not converted. it keeps nothing between calls and
// may run on any thread.
bool aoku_difficulty(const aoku_beatmap *b, const aoku_mods *m,
                     aoku_difficulty_attributes *out);

// what the beatmap is rated up to the end of one of its objects.
typedef struct {
  // the end of the object, in the time of the beatmap.
  double time;
  aoku_difficulty_attributes attributes;
} aoku_timed_attributes;

// lazer's CalculateTimed: the rating up to each object in turn, the last
// being the whole beatmap's. `*out` has `*count` of them, to be freed. it
// gives up, false, once `stop` is set, which may be nullptr. it takes the
// square of the objects, meant for a thread of its own.
bool aoku_difficulty_timed(const aoku_beatmap *b, const aoku_mods *m,
                           const volatile bool *stop,
                           aoku_timed_attributes **out, uint32_t *count);

// the rating lazer's counter takes for something judged whose own end is
// `time`: the one .net's binary search finds at `time`, else the last
// before it, the first when none is. nullptr without any.
[[gnu::pure]] const aoku_timed_attributes *
aoku_timed_at(const aoku_timed_attributes *timed, uint32_t count, double time);

#ifdef __cplusplus
}
#endif

#endif

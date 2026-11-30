#ifndef AOKU_BEATMAP_H
#define AOKU_BEATMAP_H

#include <aoku/mods.h>
#include <cilo/cilo.h>

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ========================================================================== */
/* a beatmap, read from the .osu text format. everything it holds lives in    */
/* one arena: reading allocates by bumping a pointer, and freeing a beatmap   */
/* is dropping that arena.                                                    */
/* ========================================================================== */

// the playfield every position is in, in osu! pixels.
constexpr float AOKU_FIELD_WIDTH = 512;
constexpr float AOKU_FIELD_HEIGHT = 384;
// the radius of an object at scale 1.
constexpr float AOKU_OBJECT_RADIUS = 64;

typedef struct {
  float x, y;
} aoku_vec2;

// bytes of the arena, not terminated unless said.
typedef struct {
  const char *at;
  uint32_t len;
} aoku_str;

typedef enum : uint8_t {
  AOKU_CIRCLE,
  AOKU_SLIDER,
  AOKU_SPINNER,
} aoku_kind;

typedef enum : uint8_t {
  AOKU_PATH_CATMULL,
  AOKU_PATH_BEZIER,
  AOKU_PATH_LINEAR,
  AOKU_PATH_PERFECT,
  // no type: the point continues the segment before it.
  AOKU_PATH_NONE,
} aoku_path_type;

enum {
  AOKU_SOUND_NORMAL = 1 << 0,
  AOKU_SOUND_WHISTLE = 1 << 1,
  AOKU_SOUND_FINISH = 1 << 2,
  AOKU_SOUND_CLAP = 1 << 3,
};

typedef enum : uint8_t {
  AOKU_BANK_NONE,
  AOKU_BANK_NORMAL,
  AOKU_BANK_SOFT,
  AOKU_BANK_DRUM,
} aoku_bank;

// what an object, or one end of a span of a slider, sounds like when hit.
typedef struct {
  // AOKU_SOUND bits.
  uint8_t sounds;
  // as the object has them, 0 where the timing decides: the bank of the
  // normal sound and of the others, and how loud out of 100.
  uint8_t own_bank, own_addition_bank, own_volume;
  // which of the beatmap's own sets of sounds: 0 for the timing's.
  int32_t own_custom;
  // a file played in place of the normal sound.
  aoku_str file;

  // set by aoku_beatmap_prepare: the same once the timing decided. a custom
  // of 0 is the skin's sounds, 1 the beatmap's, 2 and up those the beatmap
  // names with that number.
  uint8_t bank, addition_bank, volume;
  int32_t custom;
  // the normal sound is only there under the others: the object asks for
  // some and not for it. a skin may leave such a one out.
  bool layered;
} aoku_sample;

// a control point of a slider, from its head.
typedef struct {
  aoku_vec2 at;
  // the type of the segment it starts.
  aoku_path_type type;
  // the degree of a b-spline, 0 for a plain bezier.
  uint8_t degree;
} aoku_control;

typedef enum : uint8_t {
  AOKU_NODE_TICK,
  AOKU_NODE_REPEAT,
  AOKU_NODE_TAIL,
} aoku_node_kind;

// what a slider is judged on past its head, in time order.
typedef struct {
  // when it is judged. the tail is judged from a little before the slider
  // ends, until it does.
  double time;
  // where on the path, from 0 to 1.
  float progress;
  aoku_node_kind kind;
  uint32_t span;
} aoku_node;

typedef struct {
  uint32_t controls, ncontrols;
  // the length the map asks for, the path is cut or stretched to it.
  double length;
  // how many times it is run, 1 without repeats.
  uint32_t spans;

  // set by aoku_beatmap_prepare: the path as points with the distance run at
  // each, pixels a millisecond, and what it is judged on.
  uint32_t points, npoints;
  double distance;
  double velocity;
  double span_duration;
  uint32_t nodes, nnodes;

  // its head, each of its repeats and its tail, in that order. the last is
  // the tail's whatever became of the repeats.
  aoku_sample *samples;
  uint32_t nsamples;
} aoku_slider;

typedef struct {
  double time;
  // the same as `time` for a circle.
  double end_time;
  aoku_vec2 at;
  // where a slider ends, its head for the others.
  aoku_vec2 end_at;
  aoku_kind kind;
  bool new_combo;
  // combo colors skipped on top of the one a new combo takes.
  uint8_t combo_skip;
  // AOKU_SOUND bits.
  uint8_t sounds;
  // what it sounds like. a slider's own is what its ticks and the sounds of
  // following it are made from.
  aoku_sample sample;
  // its slider, for a slider.
  uint32_t slider;

  // set by aoku_beatmap_prepare: how deep in a stack, its number in its
  // combo from 1, and which color.
  int32_t stack;
  uint32_t number;
  uint32_t color;
  // the last of its combo, and the combo it is of, counted from 1 without
  // the colors skipped.
  bool last_in_combo;
  uint32_t combo;
  // milliseconds it shows before its time, and fades in for. the beatmap's
  // unless a mod changes them.
  double preempt, fade_in;
} aoku_object;

typedef struct {
  double time;
  // milliseconds a beat. an inherited point keeps the one before it.
  double beat_length;
  // the slider velocity multiplier, 1 on an uninherited point.
  double velocity;
  uint32_t meter;
  uint8_t volume;
  // the bank and the set of sounds for objects that name none.
  aoku_bank bank;
  int32_t custom;
  // a point that sets the tempo started here.
  bool uninherited;
  // its first bar line is left out, and nightcore plays no finish on it.
  bool omit_first_bar;
  bool kiai;
  // sliders starting under it have ticks.
  bool ticks;
} aoku_timing;

typedef struct {
  double start, end;
} aoku_break;

typedef struct {
  cilo_arena arena;
  uint32_t version;
  // the text it was read from, for a copy to be read again.
  aoku_str text;

  // general.
  aoku_str audio;
  double lead_in;
  double preview;
  float stack_leniency;
  // 0 is the only mode played, the others are read.
  uint32_t mode;
  // its mapper warns of colours that flash, lazer's EpilepsyWarning.
  bool flashes;

  // metadata.
  aoku_str title, title_unicode;
  aoku_str artist, artist_unicode;
  aoku_str creator, difficulty_name, source, tags;
  int32_t id, set_id;

  // difficulty.
  float hp, cs, od, ar;
  double slider_multiplier, slider_tick_rate;

  aoku_str background;

  // one for each time the map changes its timing, in order: the tempo, the
  // slider velocity and the rest as they are from there on.
  aoku_timing *timings;
  uint32_t ntimings;
  // what holds before the first of them: its tempo at a velocity of 1.
  aoku_timing lead;
  aoku_break *breaks;
  uint32_t nbreaks;
  // rgb, 0xrrggbb.
  uint32_t colors[8];
  uint32_t ncolors;

  aoku_object *objects;
  uint32_t nobjects;
  aoku_slider *sliders;
  uint32_t nsliders;
  aoku_control *controls;
  uint32_t ncontrols;

  // set by aoku_beatmap_prepare.
  aoku_vec2 *points;
  // the distance run at each point of `points`.
  double *lengths;
  uint32_t npoints;
  aoku_node *nodes;
  uint32_t nnodes;
  // milliseconds an object shows before its time, and fades in for.
  double preempt, fade_in;
  // the radius of every object, and the scale it is from.
  float radius, scale;
  // the most a hit is off for each result, milliseconds.
  double great, ok, meh;
  uint32_t max_combo;
  // the object hidden and traceable leave easier to see, the first that is
  // not a spinner. -1 when target practice made new ones after they chose.
  int32_t first_shown;
  bool prepared;
  // the mods it was prepared with, and what it was set to without them.
  aoku_mods mods;
  aoku_stats original;
} aoku_beatmap;

typedef enum {
  AOKU_OK,
  AOKU_ERROR_IO,
  // no "osu file format" line.
  AOKU_ERROR_FORMAT,
} aoku_error;

// reads a beatmap from `text`. lines that make no sense are skipped, as the
// game does. `text` is not kept.
aoku_error aoku_beatmap_decode(aoku_beatmap *b, const char *text, size_t len);
aoku_error aoku_beatmap_load(aoku_beatmap *b, const char *path);
// computes what play needs from what was read: slider paths, when they are
// judged, stacks, combos and the timings of the difficulty.
void aoku_beatmap_prepare(aoku_beatmap *b);
// the same for a play with `m`, as lazer's GetPlayableBeatmap makes it: the
// stats of the mods, then defaults, the mods on each object, stacks, and the
// mods on the whole, random and target practice among them. a seed left
// empty is 0, aoku_mods_seed chooses one first.
void aoku_beatmap_prepare_mods(aoku_beatmap *b, const aoku_mods *m);
// a beatmap read again from the text of `b` and prepared with `m`, `b` left
// as it is.
aoku_error aoku_beatmap_playable(aoku_beatmap *out, const aoku_beatmap *b,
                                 const aoku_mods *m);
void aoku_beatmap_free(aoku_beatmap *b);

// the timing in effect at `time`, `lead` when before all of them.
[[gnu::pure]] const aoku_timing *aoku_timing_at(const aoku_beatmap *b,
                                                double time);
// the timing whose sounds hold at `time`: the first one before all of them,
// nullptr without any.
[[gnu::pure]] const aoku_timing *aoku_sample_timing_at(const aoku_beatmap *b,
                                                       double time);
// where a slider is at `progress` of its path, from 0 to 1, from its head.
[[gnu::pure]] aoku_vec2 aoku_slider_at(const aoku_beatmap *b,
                                       const aoku_slider *s, double progress);
// how far along its path a slider is at `time`, back and forth over its
// spans.
[[gnu::pure]] double aoku_slider_progress(const aoku_object *o,
                                          const aoku_slider *s, double time);

// how far a stack moves an object, the same on both axes.
[[gnu::pure]] static inline float aoku_stack_offset(const aoku_beatmap *b,
                                                    const aoku_object *o) {
  return (float)o->stack * b->scale * -6.4f;
}

// the value of a difficulty setting from 0 to 10, through its three anchors.
[[gnu::const]] static inline double
aoku_difficulty_range(double d, double low, double mid, double high) {
  if (d > 5) {
    return mid + (high - mid) * (d - 5) / 5;
  }

  if (d < 5) {
    return mid + (mid - low) * (d - 5) / 5;
  }

  return mid;
}

#ifdef __cplusplus
}
#endif

#endif

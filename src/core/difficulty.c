#include <aoku/difficulty.h>

#include <math.h>
#include <stdcountof.h>
#include <stddefer.h>
#include <stdlib.h>
#include <string.h>

// lazer rounds after every operation, a multiply is never fused with the add
// that follows it.
#pragma STDC FP_CONTRACT OFF

// OsuDifficultyHitObject: distances are scaled to a circle of this radius.
static constexpr int NORMALISED_RADIUS = 50;
static constexpr int NORMALISED_DIAMETER = NORMALISED_RADIUS * 2;
static constexpr int MIN_DELTA_TIME = 25;
static constexpr float MAXIMUM_SLIDER_RADIUS = NORMALISED_RADIUS * 2.4f;
static constexpr float ASSUMED_SLIDER_RADIUS = NORMALISED_RADIUS * 1.8f;
// SliderEventGenerator.
static constexpr double TAIL_LENIENCY = -36;
static constexpr double MAX_SLIDER_LENGTH = 100000;
// OsuHitObject and OsuModHidden.
static constexpr double PREEMPT_MIN = 450;
static constexpr double FADE_IN_DURATION_MULTIPLIER = 0.4;
static constexpr double FADE_OUT_DURATION_MULTIPLIER = 0.3;
// VariableLengthStrainSkill and StrainSkill, as the skills here use them.
static constexpr double DECAY_WEIGHT = 0.9;
static constexpr int SECTION_LENGTH = 400;
// OsuPerformanceCalculator.
static constexpr double PERFORMANCE_BASE_MULTIPLIER = 1.12;
static constexpr double PERFORMANCE_NORM_EXPONENT = 1.1;

/* ========================================================================== */
/* the arithmetic of .net: a NAN wins in min and max, a NAN is below every    */
/* number in a comparison, and powers to small whole numbers are products.    */
/* ========================================================================== */

static inline double min(double a, double b) {
  if (a != b) {
    return isnan(a) || a < b ? a : b;
  }

  return signbit(a) ? a : b;
}

static inline double max(double a, double b) {
  if (a != b) {
    return isnan(a) || b < a ? a : b;
  }

  return signbit(b) ? a : b;
}

static inline double clamp(double x, double low, double high) {
  return x < low ? low : x > high ? high : x;
}

static inline int compare(double a, double b) {
  if (a < b) {
    return -1;
  }

  if (a > b) {
    return 1;
  }

  if (a == b) {
    return 0;
  }

  return isnan(a) ? (isnan(b) ? 0 : -1) : 1;
}

static inline double pow2(double x) {
  return x * x;
}

static inline double pow3(double x) {
  return x * x * x;
}

static inline double pow4(double x) {
  return x * x * x * x;
}

static inline double pow5(double x) {
  return x * x * x * x * x;
}

// osu-framework's Interpolation.Lerp.
static inline double lerp(double start, double end, double amount) {
  return start + (end - start) * amount;
}

// .net's double.Lerp, which weighs both ends.
static inline double lerp_weighed(double start, double end, double amount) {
  return start * (1.0 - amount) + end * amount;
}

static inline double radians(double degrees) {
  return degrees * M_PI / 180.0;
}

/* ========================================================================== */
/* DiffUtils.                                                                 */
/* ========================================================================== */

static inline double logistic(double x, double midpoint, double growth,
                              double most) {
  return most / (1 + exp(growth * (midpoint - x)));
}

static inline double logistic_of(double exponent) {
  return 1 / (1 + exp(exponent));
}

static inline double smoothstep(double x, double start, double end) {
  x = clamp((x - start) / (end - start), 0.0, 1.0);
  return x * x * (3.0 - 2.0 * x);
}

static inline double smootherstep(double x, double start, double end) {
  x = clamp((x - start) / (end - start), 0.0, 1.0);
  return x * x * x * (x * (6.0 * x - 15.0) + 10.0);
}

static inline double smoothstep_bell(double x) {
  x = 0.5 - fabs(x - 0.5);
  x = clamp(x * 2.0, 0.0, 1.0);
  return x * x * (3.0 - 2.0 * x);
}

static inline double reverse_lerp(double x, double start, double end) {
  return clamp((x - start) / (end - start), 0.0, 1.0);
}

static inline double ms_to_bpm(double ms, int delimiter) {
  return 60000.0 / (ms * delimiter);
}

static inline double bpm_to_ms(double bpm, int delimiter) {
  return 60000.0 / delimiter / bpm;
}

static double norm(double p, const double *values, size_t n) {
  double sum = 0;

  for (size_t i = 0; i < n; i++) {
    sum += pow(values[i], p);
  }

  return pow(sum, 1.0 / p);
}

#define NORM(p, ...) \
  norm(p, (const double[]){__VA_ARGS__}, countof((const double[]){__VA_ARGS__}))

// IBeatmapDifficultyInfo.DifficultyRange, its steps in lazer's order.
static inline double difficulty_range(double d, double low, double mid,
                                      double high) {
  if (d > 5) {
    return mid + (high - mid) * ((d - 5) / 5);
  }

  if (d < 5) {
    return mid + (mid - low) * ((d - 5) / 5);
  }

  return mid;
}

/* ========================================================================== */
/* osuTK's vectors, all in floats.                                            */
/* ========================================================================== */

static inline aoku_vec2 add(aoku_vec2 a, aoku_vec2 b) {
  return (aoku_vec2){a.x + b.x, a.y + b.y};
}

static inline aoku_vec2 sub(aoku_vec2 a, aoku_vec2 b) {
  return (aoku_vec2){a.x - b.x, a.y - b.y};
}

static inline aoku_vec2 scale(aoku_vec2 a, float s) {
  return (aoku_vec2){a.x * s, a.y * s};
}

static inline float length(aoku_vec2 a) {
  return sqrtf(a.x * a.x + a.y * a.y);
}

/* ========================================================================== */
/* the playable beatmap: a prepared copy with the mods applied, its objects   */
/* where they are once stacked, and what sliders are judged on.               */
/* ========================================================================== */

typedef enum : uint8_t {
  NESTED_HEAD,
  NESTED_TICK,
  NESTED_REPEAT,
  NESTED_TAIL,
} nested_kind;

typedef struct {
  double time;
  // its StackedPosition.
  aoku_vec2 at;
  nested_kind kind;
} nested;

typedef struct {
  aoku_kind kind;
  bool new_combo;
  double time, end_time;
  // StackedPosition and StackedEndPosition.
  aoku_vec2 at, end_at;
  // TimePreempt and TimeFadeIn.
  double preempt, fade_in;

  const aoku_slider *slider;
  uint32_t spans;
  double span_duration;
  // head, ticks, repeats and tail, in time order.
  nested *nested;
  uint32_t nnested, ticks;
} hit;

// SliderPath.PositionAt, the point found by .net's binary search.
static aoku_vec2 path_at(const aoku_beatmap *b, const aoku_slider *s,
                         double progress) {
  const aoku_vec2 *at = b->points + s->points;
  const double *run = b->lengths + s->points;
  int64_t n = s->npoints;
  double d = clamp(progress, 0, 1) * s->distance;
  int64_t lo = 0;
  int64_t hi = n - 1;

  while (lo <= hi) {
    int64_t i = lo + ((hi - lo) >> 1);
    int order = compare(run[i], d);

    if (order == 0) {
      lo = i;
      break;
    }

    if (order < 0) {
      lo = i + 1;
    }
    else {
      hi = i - 1;
    }
  }

  if (n == 0) {
    return (aoku_vec2){};
  }

  if (lo <= 0) {
    return at[0];
  }

  if (lo >= n) {
    return at[n - 1];
  }

  double d0 = run[lo - 1];
  double d1 = run[lo];

  if (fabs(d0 - d1) <= 1e-7) {
    return at[lo - 1];
  }

  double w = (d - d0) / (d1 - d0);

  return add(at[lo - 1], scale(sub(at[lo], at[lo - 1]), (float)w));
}

// what lazer's mods do to the playable beatmap and what the skills check.
typedef struct {
  double rate;
  bool hidden, fading, flashlight, touch, relax, autopilot;
  bool magnetised, deflate, freeze, strict;
  float attraction, start_scale;
} mod_flags;

static mod_flags flags_of(const aoku_mods *m) {
  mod_flags f = {.rate = m ? aoku_mods_rate(m) : 1};

  if (!m) {
    return f;
  }

  uint64_t on = m->on;

  f.hidden = on & AOKU_MOD_BIT(AOKU_MOD_HD);
  f.fading = f.hidden && !m->values[AOKU_MOD_HD][AOKU_HD_ONLY_APPROACH];
  f.flashlight = on & AOKU_MOD_BIT(AOKU_MOD_FL);
  f.touch = on & AOKU_MOD_BIT(AOKU_MOD_TD);
  f.relax = on & AOKU_MOD_BIT(AOKU_MOD_RX);
  f.autopilot = on & AOKU_MOD_BIT(AOKU_MOD_AP);
  f.magnetised = on & AOKU_MOD_BIT(AOKU_MOD_MG);
  f.deflate = on & AOKU_MOD_BIT(AOKU_MOD_DF);
  f.freeze = on & AOKU_MOD_BIT(AOKU_MOD_FR);
  f.strict = on & AOKU_MOD_BIT(AOKU_MOD_ST);
  f.attraction = (float)m->values[AOKU_MOD_MG][AOKU_MG_STRENGTH];
  f.start_scale = (float)m->values[AOKU_MOD_DF][AOKU_DF_SCALE];
  return f;
}

// ModTimeRamp.ApplyToRate at 0, the rate difficulty is computed at. it is
// the initial rate unless objects come before 0.
static double ramp_rate(const aoku_mods *m, const aoku_beatmap *p) {
  aoku_mod mod = m->on & AOKU_MOD_BIT(AOKU_MOD_WU) ? AOKU_MOD_WU : AOKU_MOD_WD;
  double initial = m->values[mod][AOKU_WU_INITIAL];
  double final = m->values[mod][AOKU_WU_FINAL];
  double first = p->nobjects ? p->objects[0].time : 0;
  double last = p->nobjects ? -INFINITY : 0;

  for (uint32_t i = 0; i < p->nobjects; i++) {
    last = max(last, p->objects[i].end_time);
  }

  double begin = first;
  double end = first + (double)0.75f * (last - first);
  double amount = (0 - begin) / max(1, end - begin);
  double ramp = initial + (final - initial) * clamp(amount, 0, 1);

  return 1 * (rint(ramp * 100) / 100);
}

static void reflect(aoku_beatmap *p, bool horizontally, bool vertically) {
  aoku_control *controls = cilo_arena_alloc(
    &p->arena, (p->ncontrols + 1) * sizeof *controls, alignof(aoku_control));

  memcpy(controls, p->controls, p->ncontrols * sizeof *controls);
  p->controls = controls;

  for (uint32_t i = 0; i < p->nobjects; i++) {
    aoku_object *o = &p->objects[i];

    if (horizontally) {
      o->at.x = AOKU_FIELD_WIDTH - o->at.x;
    }

    if (vertically) {
      o->at.y = AOKU_FIELD_HEIGHT - o->at.y;
    }

    o->end_at = o->at;

    if (o->kind != AOKU_SLIDER) {
      continue;
    }

    const aoku_slider *s = &p->sliders[o->slider];

    for (uint32_t k = 0; k < s->ncontrols; k++) {
      aoku_vec2 *at = &controls[s->controls + k].at;

      if (horizontally) {
        at->x = -at->x;
      }

      if (vertically) {
        at->y = -at->y;
      }
    }
  }
}

// copies `b` with what the mods make of it, to prepare it again: the stats
// of hard rock, easy and difficulty adjust, and the flips of hard rock and
// mirror. lazer clamps what it reads of the stats, aoku does not.
static void playable(aoku_beatmap *p, const aoku_beatmap *b,
                     const aoku_mods *m) {
  aoku_stats stats = {
    .cs = (float)clamp(b->cs, 0, 10),
    .ar = (float)clamp(b->ar, 0, 10),
    .od = (float)clamp(b->od, 0, 10),
    .hp = (float)clamp(b->hp, 0, 10),
  };

  *p = *b;
  p->arena = (cilo_arena){};
  p->prepared = false;

  if (m) {
    stats = aoku_mods_stats(m, stats);
  }

  p->cs = stats.cs;
  p->ar = stats.ar;
  p->od = stats.od;
  p->hp = stats.hp;
  p->objects = cilo_arena_alloc(
    &p->arena, (b->nobjects + 1) * sizeof *b->objects, alignof(aoku_object));
  p->sliders = cilo_arena_alloc(
    &p->arena, (b->nsliders + 1) * sizeof *b->sliders, alignof(aoku_slider));
  memcpy(p->objects, b->objects, b->nobjects * sizeof *b->objects);
  memcpy(p->sliders, b->sliders, b->nsliders * sizeof *b->sliders);

  for (uint32_t i = 0; i < p->nobjects; i++) {
    p->objects[i].stack = 0;
  }

  uint64_t on = m ? m->on : 0;
  bool horizontally = false;
  bool vertically = on & AOKU_MOD_BIT(AOKU_MOD_HR);

  if (on & AOKU_MOD_BIT(AOKU_MOD_MR)) {
    double axes = m->values[AOKU_MOD_MR][AOKU_MR_AXES];

    horizontally = axes == 0 || axes == 2;
    vertically = axes == 1 || axes == 2;
  }

  if (horizontally || vertically) {
    reflect(p, horizontally, vertically);
  }

  aoku_beatmap_prepare(p);
}

// what a slider is judged on, as SliderEventGenerator makes it.
static void slider_events(cilo_arena *a, const aoku_beatmap *p,
                          const aoku_object *o, hit *h, aoku_vec2 offset,
                          bool strict) {
  const aoku_slider *s = &p->sliders[o->slider];
  const aoku_timing *timing = aoku_timing_at(p, o->time);
  double velocity = s->velocity;
  double scoring = velocity * timing->beat_length;
  // prior to version 8, the velocity changes how far apart ticks are.
  double multiplier = p->version < 8 ? 1.0f / timing->velocity : 1;
  double tick_distance = timing->ticks || strict
                           ? scoring / p->slider_tick_rate * multiplier
                           : INFINITY;
  double duration = h->end_time - h->time;
  uint32_t spans = s->spans;
  double span_duration = duration / spans;
  double length = min(MAX_SLIDER_LENGTH, s->distance);
  double from_end = velocity * 10;
  uint32_t ticks = 0;

  tick_distance = clamp(tick_distance, 0, length);

  for (double d = tick_distance; tick_distance != 0 && d <= length;
       d += tick_distance) {
    if (d >= length - from_end) {
      break;
    }

    ticks++;
  }

  // the ticks are where they are on every span.
  aoku_vec2 *along = cilo_arena_alloc(a, (ticks + 1) * sizeof *along, 4);
  double *progress = cilo_arena_alloc(a, (ticks + 1) * sizeof *progress, 8);
  uint32_t k = 0;

  for (double d = tick_distance; k < ticks; d += tick_distance) {
    progress[k] = d / length;
    along[k] = add(add(o->at, path_at(p, s, progress[k])), offset);
    k++;
  }

  aoku_vec2 ends[2] = {
    add(add(o->at, path_at(p, s, 0)), offset),
    add(add(o->at, path_at(p, s, 1)), offset),
  };

  h->slider = s;
  h->spans = spans;
  h->span_duration = span_duration;
  h->ticks = ticks * spans;
  h->nnested = 1 + h->ticks + (spans - 1) + 1;
  h->nested = cilo_arena_alloc(a, h->nnested * sizeof *h->nested, 8);
  h->end_at = ends[spans % 2];

  nested *n = h->nested;

  *n++ = (nested){o->time, h->at, NESTED_HEAD};

  for (uint32_t span = 0; span < spans; span++) {
    double span_start = o->time + span * span_duration;
    bool reversed = span % 2 == 1;

    for (uint32_t i = 0; i < ticks; i++) {
      uint32_t j = reversed ? ticks - 1 - i : i;
      double time = reversed ? 1 - progress[j] : progress[j];

      *n++ = (nested){span_start + time * span_duration, along[j], NESTED_TICK};
    }

    if (span < spans - 1) {
      *n++ = (nested){o->time + (span + 1) * span_duration,
                      ends[(span + 1) % 2], NESTED_REPEAT};
    }
  }

  *n = (nested){o->time + spans * span_duration, h->end_at, NESTED_TAIL};
}

// the objects of a prepared playable beatmap as lazer has them once every
// mod is applied.
static hit *hits_of(cilo_arena *a, const aoku_beatmap *b, const aoku_beatmap *p,
                    mod_flags f) {
  hit *hits = cilo_arena_alloc_array(a, p->nobjects + 1, sizeof *hits, 8);
  double preempt = (int)difficulty_range(p->ar, 1800, 1200, 450);
  double fade_in = 400 * min(1, preempt / PREEMPT_MIN);
  uint32_t next_break = 0;
  double combo_time = 0;

  for (uint32_t i = 0; i < p->nobjects; i++) {
    const aoku_object *o = &p->objects[i];
    hit *h = &hits[i];
    bool spinner = o->kind == AOKU_SPINNER;
    float shift = spinner ? 0 : (float)o->stack * p->scale * -6.4f;
    aoku_vec2 offset = {shift, shift};

    *h = (hit){
      .kind = o->kind,
      .new_combo = o->new_combo,
      .time = o->time,
      .end_time = o->end_time,
      .at = add(o->at, offset),
      .end_at = add(o->at, offset),
      .preempt = preempt,
      .fade_in = fade_in,
    };

    // the first object after a break starts a combo.
    while (next_break < b->nbreaks && b->breaks[next_break].end < o->time) {
      h->new_combo = true;
      next_break++;
    }

    if (o->kind == AOKU_SLIDER) {
      slider_events(a, p, o, h, offset, f.strict);
    }
    else if (f.fading) {
      h->fade_in = h->preempt * FADE_IN_DURATION_MULTIPLIER;
    }

    if (f.freeze) {
      if (h->new_combo) {
        combo_time = h->time;
      }

      if (!spinner) {
        h->preempt += h->time - combo_time;
      }
    }
  }

  return hits;
}

/* ========================================================================== */
/* OsuDifficultyHitObject.                                                    */
/* ========================================================================== */

typedef struct {
  const hit *base, *last;
  uint32_t index;
  double delta, start, end;
  double great;
  double adjusted_delta, last_end_delta;
  double jump, lazy_jump, min_jump, min_jump_time;
  double travel, travel_time;
  double lazy_travel, lazy_travel_time;
  aoku_vec2 lazy_end;
  bool has_lazy_end, has_angle;
  double angle, vector_angle;
} object;

typedef struct {
  const aoku_beatmap *p;
  object *objects;
  uint32_t n;
  mod_flags mods;
  // OsuHitObject.Radius, and the great window of what has one.
  double radius;
  double great;
} calc;

static inline const object *prev(const calc *c, const object *o,
                                 uint32_t skip) {
  int64_t i = (int64_t)o->index - (skip + 1);

  return i >= 0 && i < c->n ? &c->objects[i] : nullptr;
}

static inline const object *next(const calc *c, const object *o,
                                 uint32_t skip) {
  int64_t i = (int64_t)o->index + (skip + 1);

  return i >= 0 && i < c->n ? &c->objects[i] : nullptr;
}

static inline aoku_vec2 end_cursor(const object *o) {
  return o->has_lazy_end ? o->lazy_end : o->base->at;
}

static inline double preempt_of(const calc *c, const object *o) {
  return o->base->preempt / c->mods.rate;
}

static inline double small_circle_bonus(const calc *c) {
  return max(1.0, 1.0 + (30 - c->radius) / 70);
}

static inline double overall_difficulty(const object *o) {
  return (79.5 - o->great / 2) / 6;
}

static double opacity_at(const object *o, double time, bool hidden) {
  const hit *h = o->base;

  if (time > h->time) {
    return 0.0;
  }

  double fade_in_start = h->time - h->preempt;
  double fade_in = 400 * min(1, h->preempt / PREEMPT_MIN);

  if (hidden) {
    double fade_out_start = h->time - h->preempt + h->fade_in;
    double fade_out = h->preempt * FADE_OUT_DURATION_MULTIPLIER;

    return min(clamp((time - fade_in_start) / fade_in, 0.0, 1.0),
               1.0 - clamp((time - fade_out_start) / fade_out, 0.0, 1.0));
  }

  return clamp((time - fade_in_start) / fade_in, 0.0, 1.0);
}

// how likely this object and the next are double tapped for a great.
static double double_tap(const object *o, const object *after) {
  if (!after) {
    return 0;
  }

  double delta = max(1, o->delta);
  double next_delta = max(1, after->delta);
  double difference = fabs(next_delta - delta);
  double speed_ratio = delta / max(delta, difference);
  double window_ratio = pow5(min(1, delta / o->great));
  double distance_factor =
    pow2(reverse_lerp(o->lazy_jump, NORMALISED_DIAMETER, NORMALISED_RADIUS));

  return 1.0 - pow(speed_ratio, distance_factor * (1 - window_ratio));
}

// the cursor following a slider as little as it can.
static void slider_cursor(const calc *c, object *o) {
  const hit *h = o->base;

  if (h->kind != AOKU_SLIDER) {
    return;
  }

  double duration = h->end_time - h->time;
  double tracking =
    max(h->time + duration + TAIL_LENIENCY, h->time + duration / 2);
  uint32_t n = h->nnested;
  int64_t last_tick = -1;

  for (uint32_t i = 0; i < n; i++) {
    if (h->nested[i].kind == NESTED_TICK) {
      last_tick = i;
    }
  }

  // a last tick past where tracking ends is moved to the end, which lazer
  // keeps for its ratings to stay the same.
  bool moved = last_tick >= 0 && h->nested[last_tick].time > tracking;

  if (moved) {
    tracking = h->nested[last_tick].time;
  }

  o->lazy_travel_time = tracking - h->time;

  double end_min = o->lazy_travel_time / h->span_duration;

  if (fmod(end_min, 2) >= 1) {
    end_min = 1 - fmod(end_min, 1);
  }
  else {
    end_min = fmod(end_min, 1);
  }

  o->lazy_end = add(h->at, path_at(c->p, h->slider, end_min));
  o->has_lazy_end = true;

  aoku_vec2 cursor = h->at;
  double scaling = NORMALISED_RADIUS / c->radius;

  for (uint32_t i = 1; i < n; i++) {
    uint32_t k = !moved || i < last_tick ? i
                 : i + 1 < n             ? i + 1
                                         : (uint32_t)last_tick;
    const nested *x = &h->nested[k];
    aoku_vec2 movement = sub(x->at, cursor);
    double movement_length = scaling * length(movement);
    double required = ASSUMED_SLIDER_RADIUS;

    if (i == n - 1) {
      // the end may be reached lazily or where it truly is, whichever is
      // nearer.
      aoku_vec2 lazy = sub(o->lazy_end, cursor);

      if (length(lazy) < length(movement)) {
        movement = lazy;
      }

      movement_length = scaling * length(movement);
    }
    else if (x->kind == NESTED_REPEAT) {
      required = NORMALISED_RADIUS;
    }

    if (movement_length > required) {
      cursor =
        add(cursor, scale(movement, (float)((movement_length - required) /
                                            movement_length)));
      movement_length *= (movement_length - required) / movement_length;
      o->lazy_travel += movement_length;
    }

    if (i == n - 1) {
      o->lazy_end = cursor;
    }
  }
}

static double angle_of(aoku_vec2 at, aoku_vec2 last, aoku_vec2 last2) {
  aoku_vec2 v1 = sub(last2, last);
  aoku_vec2 v2 = sub(at, last);
  float dot = v1.x * v2.x + v1.y * v2.y;
  float det = v1.x * v2.y - v1.y * v2.x;

  return fabs(atan2(det, dot));
}

static double slider_angle_of(const object *o, const object *before,
                              aoku_vec2 last2) {
  aoku_vec2 last = end_cursor(before);

  if (before->base->kind == AOKU_SLIDER && before->travel > 0) {
    const hit *s = before->base;

    last2 = s->nested[s->nnested - 2].at;
  }

  return angle_of(o->base->at, last, last2);
}

static void distances(const calc *c, object *o) {
  const hit *h = o->base;
  const hit *last = o->last;

  if (h->kind == AOKU_SLIDER) {
    // repeats are rewarded until each nested object has its own strain.
    o->travel = o->lazy_travel * max(1, pow(h->spans - 1, 0.3));
    o->travel_time = max(o->lazy_travel_time / c->mods.rate, MIN_DELTA_TIME);
  }

  o->min_jump_time = o->adjusted_delta;

  if (h->kind == AOKU_SPINNER || last->kind == AOKU_SPINNER) {
    return;
  }

  float scaling = NORMALISED_RADIUS / (float)c->radius;
  const object *before = prev(c, o, 0);
  const object *before2 = prev(c, o, 1);
  aoku_vec2 cursor = before ? end_cursor(before) : last->at;

  o->jump = length(sub(last->at, h->at)) * scaling;
  o->lazy_jump = length(sub(h->at, cursor)) * scaling;
  o->min_jump = o->lazy_jump;

  if (last->kind == AOKU_SLIDER && before) {
    double last_travel_time =
      max(before->lazy_travel_time / c->mods.rate, MIN_DELTA_TIME);

    o->min_jump_time =
      max(o->adjusted_delta - last_travel_time, MIN_DELTA_TIME);

    // the jump is taken from where the slider is cut short, or from its
    // tail when it is followed through.
    float tail_jump = length(sub(last->end_at, h->at)) * scaling;

    o->min_jump =
      max(0, min(o->lazy_jump - (MAXIMUM_SLIDER_RADIUS - ASSUMED_SLIDER_RADIUS),
                 tail_jump - MAXIMUM_SLIDER_RADIUS));
  }

  if (before2 && before2->base->kind != AOKU_SPINNER) {
    if (before->base->kind == AOKU_SLIDER && before->travel > 0) {
      cursor = before->base->at;
    }

    aoku_vec2 cursor2 = end_cursor(before2);
    double angle = angle_of(h->at, cursor, cursor2);
    double slider_angle = slider_angle_of(o, before, cursor2);
    aoku_vec2 v = sub(h->at, cursor);

    o->vector_angle = atan2(fabsf(v.y), fabsf(v.x));
    o->angle = min(angle, slider_angle);
    o->has_angle = true;
  }
}

static void make_object(calc *c, uint32_t i, const hit *base, const hit *last) {
  object *o = &c->objects[i];
  double rate = c->mods.rate;

  *o = (object){
    .base = base,
    .last = last,
    .index = i,
    .delta = (base->time - last->time) / rate,
    .start = base->time / rate,
    .end = base->end_time / rate,
    .great = 2 * (base->kind == AOKU_SPINNER ? 0 : c->great) / rate,
  };
  c->n = i;
  o->adjusted_delta = max(o->delta, MIN_DELTA_TIME);

  const object *before = prev(c, o, 0);

  o->last_end_delta =
    before ? max(o->start - before->end, MIN_DELTA_TIME) : o->adjusted_delta;
  slider_cursor(c, o);
  distances(c, o);
  c->n = i + 1;
}

/* ========================================================================== */
/* aim: snap, agility and flow.                                               */
/* ========================================================================== */

static inline double acuteness(double angle) {
  return smoothstep(angle, radians(140), radians(40));
}

static inline double wideness(double angle) {
  return smoothstep(angle, radians(40), radians(140));
}

static double angle_repetition(const calc *c, const object *o,
                               const object *last) {
  constexpr double NOTE_LIMIT = 6;
  constexpr double MAXIMUM_REPETITION_NERF = 0.15;
  constexpr double MAXIMUM_VECTOR_INFLUENCE = 0.5;

  if (!o->has_angle || !last->has_angle) {
    return 1;
  }

  double constant_angles = 0;

  for (int index = 0; index < NOTE_LIMIT; index++) {
    const object *x = prev(c, o, (uint32_t)index);

    if (!x) {
      break;
    }

    // a change of rhythm breaks the momentum of a jump section.
    if (max(o->adjusted_delta, x->adjusted_delta) >
        1.1 * min(o->adjusted_delta, x->adjusted_delta)) {
      break;
    }

    if (x->has_angle && o->has_angle) {
      double difference = fabs(o->vector_angle - x->vector_angle);

      constant_angles += cos(8 * min(radians(11.25), difference));
    }
  }

  double vector_repetition = pow2(min(0.5 / constant_angles, 1));
  double stack_factor = smootherstep(o->lazy_jump, 0, NORMALISED_DIAMETER);
  double adjusted =
    cos(2 * min(radians(45), fabs(o->angle - last->angle) * stack_factor));
  double base_nerf =
    1 - MAXIMUM_REPETITION_NERF * acuteness(last->angle) * adjusted;

  return pow2(base_nerf + (1 - base_nerf) * vector_repetition *
                            MAXIMUM_VECTOR_INFLUENCE * stack_factor);
}

static double snap_aim(const calc *c, const object *o, bool sliders) {
  constexpr double WIDE_ANGLE_MULTIPLIER = 9.67;
  constexpr double ACUTE_ANGLE_MULTIPLIER = 2.41;
  constexpr double SLIDER_MULTIPLIER = 1.5;
  constexpr double VELOCITY_CHANGE_MULTIPLIER = 0.9;
  // past 1.02, more distance makes the wiggle bonus smaller.
  constexpr double WIGGLE_MULTIPLIER = 1.02;
  constexpr double WIDE_ANGLE_TIME_SCALE = 1.45;
  constexpr int RADIUS = NORMALISED_RADIUS;
  constexpr int DIAMETER = NORMALISED_DIAMETER;

  const object *last = prev(c, o, 0);

  if (o->base->kind == AOKU_SPINNER || o->index <= 1 ||
      last->base->kind == AOKU_SPINNER) {
    return 0;
  }

  const object *last2 = prev(c, o, 2);
  double distance = sliders ? o->lazy_jump : o->jump;
  double velocity = distance / o->adjusted_delta;

  // a slider before carries the velocity through it into this object.
  if (last->base->kind == AOKU_SLIDER && sliders) {
    double slider_distance = last->lazy_travel + o->lazy_jump;

    velocity = max(velocity, slider_distance / o->adjusted_delta);
  }

  double prev_distance = sliders ? last->lazy_jump : last->jump;
  double prev_velocity = prev_distance / last->adjusted_delta;
  double snap = velocity;

  snap *= angle_repetition(c, o, last);

  if (o->has_angle && last->has_angle) {
    double angle = o->angle;
    double last_angle = last->angle;
    double influence = min(velocity, prev_velocity);
    double acute = 0;

    if (max(o->adjusted_delta, last->adjusted_delta) <
        1.25 * min(o->adjusted_delta, last->adjusted_delta)) {
      acute = acuteness(angle);
      // the raw acuteness is compared, before anything multiplies it.
      acute *= 0.08 + 0.92 * (1 - min(acute, pow3(acuteness(last_angle))));
      // past 300 bpm 1/2 and a diameter apart.
      acute *= influence *
               smootherstep(ms_to_bpm(o->adjusted_delta, 2), 300, 400) *
               smootherstep(distance, 0, DIAMETER * 2);
    }

    double wide = wideness(angle);

    wide *= 0.25 + 0.75 * (1 - min(wide, pow3(wideness(last_angle))));

    double wide_velocity =
      distance / pow(o->adjusted_delta, WIDE_ANGLE_TIME_SCALE);
    double wide_prev_velocity =
      prev_distance / pow(last->adjusted_delta, WIDE_ANGLE_TIME_SCALE);

    if (last->base->kind == AOKU_SLIDER && sliders) {
      double slider_distance = last->lazy_travel + o->lazy_jump;

      wide_velocity =
        max(wide_velocity,
            slider_distance / pow(o->adjusted_delta, WIDE_ANGLE_TIME_SCALE));
    }

    wide *= min(wide_velocity, wide_prev_velocity);

    // going back and forth through a middle point is less of a wide angle.
    if (last2) {
      float apart = length(sub(last2->base->at, last->base->at));

      if (apart < 1) {
        wide *= 1 - 0.55 * (1 - apart);
      }
    }

    snap += max(acute * ACUTE_ANGLE_MULTIPLIER, wide * WIDE_ANGLE_MULTIPLIER);

    // jumps of a radius to three diameters, under 110 degrees.
    double wiggle =
      influence * smootherstep(distance, RADIUS, DIAMETER) *
      pow(reverse_lerp(distance, DIAMETER * 3, DIAMETER), 1.8) *
      smootherstep(angle, radians(110), radians(60)) *
      smootherstep(prev_distance, RADIUS, DIAMETER) *
      pow(reverse_lerp(prev_distance, DIAMETER * 3, DIAMETER), 1.8) *
      smootherstep(last_angle, radians(110), radians(60));

    snap += wiggle * WIGGLE_MULTIPLIER;
  }

  if (max(prev_velocity, velocity) != 0) {
    // differences are of the jump alone, without the slider.
    if (sliders) {
      velocity = distance / o->adjusted_delta;
    }

    double ratio = smoothstep(
      fabs(prev_velocity - velocity) / max(prev_velocity, velocity), 0, 1);
    double overlap =
      min(DIAMETER * 1.25 / min(o->adjusted_delta, last->adjusted_delta),
          fabs(prev_velocity - velocity));
    double change = overlap * ratio;

    change *= pow2(min(o->adjusted_delta, last->adjusted_delta) /
                   max(o->adjusted_delta, last->adjusted_delta));
    snap += change * VELOCITY_CHANGE_MULTIPLIER;
  }

  if (o->base->kind == AOKU_SLIDER && sliders) {
    double slider = o->travel / o->travel_time;

    snap += (slider < 1 ? slider : pow(slider, 0.75)) * SLIDER_MULTIPLIER;
  }

  snap *= small_circle_bonus(c);
  snap *= 1 / (1 - pow(0.03, pow(o->adjusted_delta / 1000, 0.65)));
  return snap;
}

static double agility_aim(const calc *c, const object *o) {
  constexpr double DISTANCE_CAP = NORMALISED_DIAMETER * 1.2;

  if (o->base->kind == AOKU_SPINNER) {
    return 0;
  }

  const object *last = o->index > 0 ? prev(c, o, 0) : nullptr;
  double travel = last ? last->lazy_travel : 0;
  double distance = travel + o->lazy_jump;
  double scaled = min(distance, DISTANCE_CAP) / DISTANCE_CAP;
  double agility = scaled * 1000 / o->adjusted_delta;

  agility *= pow(small_circle_bonus(c), 1.5);
  agility *= 1 / (1 - pow(0.2, o->adjusted_delta / 1000));
  return agility;
}

static double overlap_of(const calc *c, const object *a, const object *b) {
  double radius = c->radius;
  double distance = length(sub(b->base->at, a->base->at));

  return clamp(1 - pow2(max(distance - radius, 0) / radius), 0, 1);
}

static double flow_aim(const calc *c, const object *o, bool sliders) {
  constexpr double VELOCITY_CHANGE_MULTIPLIER = 0.52;

  const object *last = prev(c, o, 0);

  if (o->base->kind == AOKU_SPINNER || o->index <= 1 ||
      last->base->kind == AOKU_SPINNER) {
    return 0;
  }

  const object *last2 = prev(c, o, 1);
  double distance = sliders ? o->lazy_jump : o->jump;
  double prev_distance = sliders ? last->lazy_jump : last->jump;
  double velocity = distance / o->adjusted_delta;

  if (last->base->kind == AOKU_SLIDER && sliders) {
    double slider_distance = last->lazy_travel + o->lazy_jump;

    velocity = max(velocity, slider_distance / o->adjusted_delta);
  }

  double prev_velocity = prev_distance / last->adjusted_delta;
  double flow = velocity;

  // a smaller bonus, it was made for another scale of distance and time.
  flow *= sqrt(small_circle_bonus(c));
  // changes of rhythm are harder to flow.
  flow *= 1 + min(0.25, pow4((max(o->adjusted_delta, last->adjusted_delta) -
                              min(o->adjusted_delta, last->adjusted_delta)) /
                             50));

  if (o->has_angle && last->has_angle) {
    double difference = fabs(o->angle - last->angle);
    double adjusted = sin(difference / 2) * 180.0;
    double angular_velocity = adjusted / (o->adjusted_delta * 0.1);

    flow *= 0.8 + sqrt(angular_velocity / 270.0);
  }

  // three objects on each other take no movement to reward.
  double overlapped = 1;

  if (o->index > 2) {
    double o1 = overlap_of(c, o, last);
    double o2 = overlap_of(c, o, last2);
    double o3 = overlap_of(c, last, last2);

    overlapped = 1 - o1 * o2 * o3;
  }

  if (o->has_angle) {
    flow += velocity * acuteness(o->angle) * overlapped;
  }

  if (max(prev_velocity, velocity) != 0) {
    if (sliders) {
      velocity = distance / o->adjusted_delta;
    }

    double ratio = smoothstep(
      fabs(prev_velocity - velocity) / max(prev_velocity, velocity), 0, 1);
    double overlap = min(NORMALISED_DIAMETER * 1.25 /
                           min(o->adjusted_delta, last->adjusted_delta),
                         fabs(prev_velocity - velocity));

    flow += overlap * ratio * overlapped * VELOCITY_CHANGE_MULTIPLIER;
  }

  if (o->base->kind == AOKU_SLIDER && sliders) {
    flow += o->travel / o->travel_time;
  }

  flow = pow(flow, 1.45);
  // below a radius apart, objects are always flowed.
  return flow * smootherstep(distance, 0, NORMALISED_RADIUS);
}

/* ========================================================================== */
/* speed: how fast, and how hard the rhythm is.                               */
/* ========================================================================== */

static double speed_of(const calc *c, const object *o) {
  constexpr double MIN_SPEED_BONUS = 200;
  constexpr double SPEED_BALANCING_FACTOR = 40;

  if (o->base->kind == AOKU_SPINNER) {
    return 0;
  }

  double strain_time = o->adjusted_delta;
  double feasibility = 1.0 - double_tap(o, next(c, o, 0));

  // the great window caps how fast it counts.
  strain_time /= clamp((strain_time / o->great) / 0.93, 0.92, 1);

  double speed_bonus = 0.0;

  if (ms_to_bpm(strain_time, 4) > MIN_SPEED_BONUS) {
    speed_bonus = 0.75 * pow2((bpm_to_ms(MIN_SPEED_BONUS, 4) - strain_time) /
                              SPEED_BALANCING_FACTOR);
  }

  double speed = (1 + speed_bonus) * 1000 / strain_time;

  speed *= 1 / (1 - pow(0.3, o->adjusted_delta / 1000));
  return speed * feasibility;
}

// objects one after another at the same delta.
typedef struct {
  int32_t delta, count, occurrences;
} island;

static inline island island_of(int32_t delta) {
  return (island){
    .delta = delta > MIN_DELTA_TIME ? delta : MIN_DELTA_TIME,
    .count = 1,
    .occurrences = 1,
  };
}

static inline void island_add(island *i, int32_t delta) {
  if (i->delta == INT32_MAX) {
    i->delta = delta > MIN_DELTA_TIME ? delta : MIN_DELTA_TIME;
  }

  i->count++;
}

static inline bool similar_polarity(island a, island b, double epsilon) {
  // islands of one delta are not compared.
  if (a.count <= 1 || b.count <= 1) {
    return false;
  }

  return abs(a.delta - b.delta) < epsilon && a.count % 2 == b.count % 2;
}

static inline bool almost_equals(island a, island b, double epsilon) {
  return abs(a.delta - b.delta) < epsilon && a.count == b.count;
}

static double effective_difficulty(double ratio) {
  constexpr double RATIO_MULTIPLIER = 26.0;
  // only multiples are let off.
  double fraction = ratio - trunc(ratio);

  return 1.0 + RATIO_MULTIPLIER * min(0.5, smoothstep_bell(fraction));
}

// .net's conversion of a double to an int, which saturates on arm.
static inline int32_t to_int(double x) {
  return isnan(x)         ? 0
         : x >= INT32_MAX ? INT32_MAX
         : x <= INT32_MIN ? INT32_MIN
                          : (int32_t)x;
}

static double rhythm_of(const calc *c, const object *o) {
  constexpr int HISTORY_TIME_MAX = 5 * 1000;
  constexpr int HISTORY_OBJECTS_MAX = 32;
  constexpr double OVERALL_MULTIPLIER = 0.95;
  constexpr double DELTA_MIN = 1e-7;

  if (o->base->kind == AOKU_SPINNER) {
    return 0;
  }

  double complexity = 0;
  double epsilon = o->great * 0.3;
  island current = island_of(INT32_MAX);
  island previous = island_of(INT32_MAX);
  island islands[HISTORY_OBJECTS_MAX + 1];
  uint32_t nislands = 0;
  double start_difficulty = 0;
  bool first_delta_switch = false;
  int history =
    o->index < HISTORY_OBJECTS_MAX ? (int)o->index : HISTORY_OBJECTS_MAX;
  int start = 0;

  while (start < history - 2 &&
         o->start - prev(c, o, (uint32_t)start)->start < HISTORY_TIME_MAX) {
    start++;
  }

  const object *last = prev(c, o, (uint32_t)start);
  const object *last2 = prev(c, o, (uint32_t)start + 1);

  // from the furthest object back to this one.
  for (int i = start; i > 0; i--) {
    const object *x = prev(c, o, (uint32_t)i - 1);

    if (x->base->kind == AOKU_SPINNER) {
      continue;
    }

    double time_decay =
      (HISTORY_TIME_MAX - (o->start - x->start)) / HISTORY_TIME_MAX;
    double note_decay = (double)(history - i) / history;
    double decay = min(note_decay, time_decay);
    double delta = max(x->delta, DELTA_MIN);
    double prev_delta = max(last->delta, DELTA_MIN);
    double difference = fabs(prev_delta - delta);

    if (current.delta == INT32_MAX) {
      current = island_of(to_int(delta));
    }

    double ratio = max(prev_delta, delta) / min(prev_delta, delta);
    double multiplier = clamp(2.0 - ratio / 8.0, 0.0, 1.0);
    double window_penalty = clamp((difference - epsilon) / epsilon, 0, 1);
    double effective =
      effective_difficulty(ratio) * window_penalty * multiplier;

    // releasing a slider and tapping is easier than a whole tap: a slider
    // and two circles is a triple, not a single and a double.
    if (last->base->kind == AOKU_SLIDER) {
      double lazy_delta = x->min_jump_time;
      double lazy_ratio = max(lazy_delta, delta) / min(lazy_delta, delta);
      double real_delta = x->last_end_delta;
      double real_ratio = max(real_delta, delta) / min(real_delta, delta);
      double slider_effective =
        min(effective_difficulty(lazy_ratio), effective_difficulty(real_ratio));

      effective = min(slider_effective, effective);
    }

    if (difference < epsilon) {
      island_add(&current, to_int(delta));
    }

    if (first_delta_switch) {
      if (difference > epsilon) {
        // a change of tempo into a slider, its window is easy.
        if (x->base->kind == AOKU_SLIDER) {
          effective *= 0.5;
        }

        // the same polarity again, 2 then 4 or 3 then 5.
        if (similar_polarity(current, previous, epsilon)) {
          effective *= 0.5;
        }

        // the speed went up a note ago too, 1/1 then 1/2 then 1/4.
        if (max(last2->delta, DELTA_MIN) > prev_delta + epsilon &&
            prev_delta > delta + epsilon) {
          effective *= 0.125;
        }

        // the same size again, lazer keeps it for balance.
        if (previous.count == current.count) {
          effective *= 0.5;
        }

        bool speeding_up = prev_delta > delta + epsilon;

        if (speeding_up) {
          effective *= 0.65;
        }

        bool found = false;

        for (uint32_t k = 0; k < nislands; k++) {
          island *existing = &islands[k];

          if (!almost_equals(*existing, current, epsilon)) {
            continue;
          }

          // occurrences only grow one right after another.
          if (almost_equals(previous, current, epsilon)) {
            existing->occurrences++;
          }

          double power = logistic(current.delta, 58.33, 0.24, 2.75);

          effective *= min(3.0 / existing->occurrences,
                           pow(1.0 / existing->occurrences, power));
          found = true;
          break;
        }

        if (!found && current.count > 0) {
          islands[nislands++] = current;
        }

        effective *= 1 - double_tap(last, x) * 0.75;

        if (current.count > 1) {
          complexity += sqrt(effective * start_difficulty) * decay;
        }
        else {
          // islands of one note are worth the same.
          complexity += 0.7 * decay;
        }

        start_difficulty = effective;

        // slowing down stops the count, speeding up keeps counting.
        if (prev_delta + epsilon < delta) {
          first_delta_switch = false;
        }

        previous = current;
        current = island_of(to_int(delta));
      }
    }
    else if (prev_delta > delta + epsilon) {
      // speeding up: an island is counted until the speed changes again.
      first_delta_switch = true;

      if (x->base->kind == AOKU_SLIDER) {
        effective *= 0.6;
      }

      // from a slider is easier than from a circle, bursts ending in kick
      // sliders may come out easier for it.
      if (last->base->kind == AOKU_SLIDER) {
        effective *= 0.6;
      }

      start_difficulty = effective;
      current = island_of(to_int(delta));
    }

    last2 = last;
    last = x;
  }

  // a long island weighs less in the sum.
  complexity *= reverse_lerp(current.count, 22, 3);
  return sqrt(4 + complexity * OVERALL_MULTIPLIER) / 2.0;
}

/* ========================================================================== */
/* reading.                                                                   */
/* ========================================================================== */

static constexpr double READING_WINDOW_SIZE = 3000;
static constexpr double DISTANCE_INFLUENCE_THRESHOLD =
  NORMALISED_DIAMETER * 1.5;

static inline double time_nerf(double delta) {
  return clamp(2 - delta / (READING_WINDOW_SIZE / 2), 0, 1);
}

// how many objects are seen when this one is to be clicked.
static double visible_density(const calc *c, const object *o) {
  double count = 0;

  for (const object *x = next(c, o, 0); x; x = next(c, x, 0)) {
    if (x->start - o->start > READING_WINDOW_SIZE ||
        o->start < x->start - preempt_of(c, x)) {
      break;
    }

    count +=
      opacity_at(x, o->base->time, false) * time_nerf(x->start - o->start);
  }

  return count;
}

// the objects still seen as this one appears.
static double past_influence(const calc *c, const object *o) {
  double influence = 0;

  for (uint32_t i = 0; i < o->index; i++) {
    const object *x = prev(c, o, i);

    if (!x || o->start - x->start > READING_WINDOW_SIZE ||
        x->start < o->start - preempt_of(c, o)) {
      break;
    }

    double difficulty = opacity_at(o, x->base->time, false);

    // objects near each other can be cheesed however they are arranged.
    difficulty *= smootherstep(x->lazy_jump, 15, DISTANCE_INFLUENCE_THRESHOLD);
    difficulty *= time_nerf(o->start - x->start);
    influence += difficulty;
  }

  return influence;
}

// how often the angle of this object was seen lately.
static double constant_angle_nerf(const calc *c, const object *o) {
  constexpr double MINIMUM_RELEVANCY_TIME = 2000;
  constexpr double MAXIMUM_RELEVANCY_TIME = 200;

  double count = 0;
  uint32_t index = 0;
  double gap = 0;
  const object *prev0 = o;
  const object *prev1 = nullptr;
  const object *prev2 = nullptr;

  while (gap < MINIMUM_RELEVANCY_TIME) {
    const object *x = prev(c, o, index);

    if (!x) {
      break;
    }

    // objects near the limit count less.
    double long_interval =
      1 - reverse_lerp(x->adjusted_delta, MAXIMUM_RELEVANCY_TIME,
                       MINIMUM_RELEVANCY_TIME);

    if (x->has_angle && o->has_angle) {
      double difference = fabs(o->angle - x->angle);
      double alternating = M_PI;

      if (prev0->has_angle && prev1 && prev1->has_angle && prev2 &&
          prev2->has_angle) {
        alternating = fabs(prev1->angle - x->angle);
        alternating += fabs(prev2->angle - prev0->angle);

        double weight = 1.0;

        // one angle very sharp while the other is wide.
        weight *= reverse_lerp(min(x->angle, prev0->angle) * 180 / M_PI, 20, 5);
        weight *=
          reverse_lerp(max(x->angle, prev0->angle) * 180 / M_PI, 60, 120);
        alternating = lerp_weighed(M_PI, 0.1 * alternating, weight);
      }

      double stack_factor = smootherstep(x->lazy_jump, 0, NORMALISED_RADIUS);

      count +=
        cos(3 * min(radians(30), min(difference, alternating) * stack_factor)) *
        long_interval;
    }

    gap = o->start - x->start;
    index++;
    prev2 = prev1;
    prev1 = prev0;
    prev0 = x;
  }

  return clamp(2 / count, 0.2, 1);
}

static double density_difficulty(const object *after, double velocity,
                                 double angle_nerf, double past,
                                 double density) {
  constexpr double DENSITY_MULTIPLIER = 2.4;
  constexpr double DENSITY_DIFFICULTY_BASE = 2.5;

  // what comes next can hide the path too.
  double future = sqrt(density);

  if (after) {
    future *= smootherstep(after->lazy_jump, 15, DISTANCE_INFLUENCE_THRESHOLD);
  }

  double difficulty = pow(past + future, 1.7) * 0.4 * angle_nerf * velocity;

  // only maps denser than most are rewarded, softly capped for what is
  // partly remembered.
  difficulty = max(0, difficulty - DENSITY_DIFFICULTY_BASE);
  difficulty = pow(difficulty, 0.45) * DENSITY_MULTIPLIER;
  return difficulty;
}

static double preempt_difficulty(double velocity, double angle_nerf,
                                 double preempt) {
  constexpr double BALANCING_FACTOR = 140000;
  // approach rate 9.66.
  constexpr double STARTING_POINT = 500;

  double difficulty =
    pow((STARTING_POINT - preempt + fabs(preempt - STARTING_POINT)) / 2, 2.5) /
    BALANCING_FACTOR;

  difficulty *= angle_nerf * velocity;
  return difficulty;
}

static double hidden_difficulty(const calc *c, const object *o, double past,
                                double density, double velocity,
                                double angle_nerf) {
  constexpr double HIDDEN_MULTIPLIER = 0.28;

  // the longer the preempt, the longer it is unseen.
  double preempt_factor = pow(preempt_of(c, o), 2.2) * 0.01;
  double density_factor = pow(density + past, 3.3) * 3;
  double difficulty =
    (preempt_factor + density_factor) * angle_nerf * velocity * 0.01;

  difficulty = pow(difficulty, 0.4) * HIDDEN_MULTIPLIER;

  const object *last = prev(c, o, 0);

  // a perfect stack is harder when unseen as the one under it is clicked.
  if (o->lazy_jump == 0 && opacity_at(o, last->base->time, true) == 0 &&
      last->start > o->start - preempt_of(c, o)) {
    difficulty += HIDDEN_MULTIPLIER * 2500 / pow(o->adjusted_delta, 1.5);
  }

  return difficulty;
}

static double reading_of(const calc *c, const object *o) {
  if (o->base->kind == AOKU_SPINNER || o->index == 0) {
    return 0;
  }

  const object *after = next(c, o, 0);
  // velocity only adds.
  double velocity = max(1, o->lazy_jump / o->adjusted_delta);
  double density = visible_density(c, o);
  double past = past_influence(c, o);
  double angle_nerf = constant_angle_nerf(c, o);
  double note_density =
    density_difficulty(after, velocity, angle_nerf, past, density);
  double hidden = c->mods.fading ? hidden_difficulty(c, o, past, density,
                                                     velocity, angle_nerf)
                                 : 0;
  double preempt = preempt_difficulty(velocity, angle_nerf, preempt_of(c, o));
  double reading = NORM(1.5, preempt, hidden, note_density);

  reading *= 1 / (1 - pow(0.8, o->adjusted_delta / 1000));
  return reading;
}

/* ========================================================================== */
/* flashlight.                                                                */
/* ========================================================================== */

static double flashlight_of(const calc *c, const object *o) {
  constexpr double MAX_OPACITY_BONUS = 0.4;
  constexpr double HIDDEN_BONUS = 0.2;
  constexpr double MIN_VELOCITY = 0.5;
  constexpr double SLIDER_MULTIPLIER = 1.3;
  constexpr double MIN_ANGLE_MULTIPLIER = 0.2;

  if (o->base->kind == AOKU_SPINNER) {
    return 0;
  }

  double scaling = 52.0 / c->radius;
  double small_distance_nerf = 1.0;
  double cumulative_time = 0.0;
  double difficulty = 0.0;
  const object *last = o;
  double angle_repeats = 0.0;

  // back in time from this object.
  for (uint32_t i = 0; i < o->index && i < 10; i++) {
    const object *x = prev(c, o, i);

    cumulative_time += last->adjusted_delta;

    if (x->base->kind != AOKU_SPINNER) {
      double jump = length(sub(o->base->at, x->base->end_at));

      // what the flashlight shows anyway, and stacks past their first.
      if (i == 0) {
        small_distance_nerf = min(1.0, jump / 75.0);
      }

      double stack_nerf = min(1.0, (x->lazy_jump / scaling) / 25.0);
      double opacity_bonus =
        1.0 + MAX_OPACITY_BONUS *
                (1.0 - opacity_at(o, x->base->time, c->mods.fading));

      difficulty +=
        stack_nerf * opacity_bonus * scaling * jump / cumulative_time;

      // older objects count less for the nerf.
      if (x->has_angle && o->has_angle && fabs(x->angle - o->angle) < 0.02) {
        angle_repeats += max(1.0 - 0.1 * i, 0.0);
      }
    }

    last = x;
  }

  difficulty = pow2(small_distance_nerf * difficulty);

  // there are no approach circles.
  if (c->mods.hidden) {
    difficulty *= 1.0 + HIDDEN_BONUS;
  }

  difficulty *=
    MIN_ANGLE_MULTIPLIER + (1.0 - MIN_ANGLE_MULTIPLIER) / (angle_repeats + 1.0);

  double slider_bonus = 0.0;

  if (o->base->kind == AOKU_SLIDER) {
    double travel = o->lazy_travel / scaling;

    // faster and longer sliders are more to remember, repeats are less.
    slider_bonus = pow(max(0.0, travel / o->travel_time - MIN_VELOCITY), 0.5);
    slider_bonus *= travel;

    if (o->base->spans > 1) {
      slider_bonus /= o->base->spans;
    }
  }

  difficulty += slider_bonus * SLIDER_MULTIPLIER;
  return difficulty;
}

/* ========================================================================== */
/* the skills, each fed every object in order.                                */
/* ========================================================================== */

typedef struct {
  double value, length;
} peak;

typedef struct {
  peak *at;
  uint32_t n, room;
} peaks;

static void peaks_room(cilo_arena *a, peaks *p, uint32_t more) {
  if (p->n + more <= p->room) {
    return;
  }

  uint32_t room = p->room ? p->room : 256;

  while (room < p->n + more) {
    room *= 2;
  }

  p->at = cilo_arena_realloc(a, p->at, p->room * sizeof *p->at,
                             room * sizeof *p->at, alignof(peak));
  p->room = room;
}

// List.AddInPlace, where .net's binary search puts it among the peaks sorted
// from the highest.
static void peaks_insert(cilo_arena *a, peaks *p, peak v) {
  int64_t lo = 0;
  int64_t hi = (int64_t)p->n - 1;

  while (lo <= hi) {
    int64_t i = lo + ((hi - lo) >> 1);
    int order = compare(v.value, p->at[i].value);

    if (order == 0) {
      lo = i;
      break;
    }

    if (order < 0) {
      lo = i + 1;
    }
    else {
      hi = i - 1;
    }
  }

  peaks_room(a, p, 1);
  memmove(p->at + lo + 1, p->at + lo, (p->n - lo) * sizeof *p->at);
  p->at[lo] = v;
  p->n++;
}

// a stable sort from the highest, as OrderByDescending.
static void peaks_sort(peak *at, peak *spare, uint32_t n) {
  peak *from = at;
  peak *to = spare;

  for (uint32_t width = 1; width < n; width *= 2) {
    for (uint32_t lo = 0; lo < n; lo += 2 * width) {
      uint32_t mid = lo + width < n ? lo + width : n;
      uint32_t hi = lo + 2 * width < n ? lo + 2 * width : n;
      uint32_t i = lo;
      uint32_t j = mid;
      uint32_t k = lo;

      while (i < mid && j < hi) {
        to[k++] = from[j].value > from[i].value ? from[j++] : from[i++];
      }

      while (i < mid) {
        to[k++] = from[i++];
      }

      while (j < hi) {
        to[k++] = from[j++];
      }
    }

    peak *swap = from;

    from = to;
    to = swap;
  }

  if (from != at) {
    memcpy(at, from, n * sizeof *at);
  }
}

static int descending(const void *a, const void *b) {
  double x = *(const double *)a;
  double y = *(const double *)b;

  return (x < y) - (x > y);
}

// the values of `v` above 0, from the highest.
static double *sorted_positive(cilo_arena *a, const double *v, uint32_t n,
                               uint32_t *count) {
  double *sorted = cilo_arena_alloc(a, (n + 1) * sizeof *sorted, 8);

  *count = 0;

  for (uint32_t i = 0; i < n; i++) {
    if (v[i] > 0) {
      sorted[(*count)++] = v[i];
    }
  }

  qsort(sorted, *count, sizeof *sorted, descending);
  return sorted;
}

// Enumerable.Max, which passes over NAN.
static double max_of(const double *v, uint32_t n) {
  uint32_t i = 0;

  while (i < n && isnan(v[i])) {
    i++;
  }

  if (i == n) {
    return v[n - 1];
  }

  double most = v[i];

  for (; i < n; i++) {
    if (v[i] > most) {
      most = v[i];
    }
  }

  return most;
}

// the weighted count of `v` against `top`, from Logistic.
static double weighted_count(const double *v, uint32_t n, double top,
                             double midpoint, double growth, double most) {
  double sum = 0;

  for (uint32_t i = 0; i < n; i++) {
    sum += logistic(v[i] / top, midpoint, growth, most);
  }

  return sum;
}

/* aim, a VariableLengthStrainSkill. ---------------------------------------- */

typedef struct {
  double strain, time;
} queued;

typedef struct {
  bool sliders;
  double strain;
  double *difficulties;
  uint32_t n;
  double *slider_strains;
  uint32_t nsliders;
  // the section being filled, and what was filled before.
  double peak, begin, end, total;
  peaks peaks;
  // strains that may still carry a later section.
  queued *queue;
  uint32_t head, tail;
} aim;

static double aim_strain(const calc *c, aim *s, const object *o) {
  constexpr double SNAP_MULTIPLIER = 70.9;
  constexpr double AGILITY_MULTIPLIER = 2.35;
  constexpr double FLOW_MULTIPLIER = 242.0;
  constexpr double TOTAL_MULTIPLIER = 1.12;
  constexpr double COMBINED_SNAP_NORM_EXPONENT = 1.2;
  // snap and flow weigh each other by a logistic, symmetric in both.
  constexpr double K = 7.27;

  if (c->mods.autopilot) {
    return 0;
  }

  double decay = pow(0.2, o->adjusted_delta / 1000);
  double snap = snap_aim(c, o, s->sliders) * SNAP_MULTIPLIER;
  double agility = agility_aim(c, o) * AGILITY_MULTIPLIER;
  double flow = flow_aim(c, o, s->sliders) * FLOW_MULTIPLIER;
  // agility, how fast velocity changes while snapping, is what makes a
  // stream easier to flow than to snap.
  double combined = NORM(COMBINED_SNAP_NORM_EXPONENT, snap, agility);
  double ratio = flow / combined;
  double p_snap = ratio == 0     ? 0
                  : isnan(ratio) ? 1
                                 : logistic_of(-K * log(ratio));
  double p_flow = 1 - p_snap;

  if (c->mods.touch) {
    snap = pow(snap, 0.89);
    combined = NORM(COMBINED_SNAP_NORM_EXPONENT, snap, agility);
  }

  if (c->mods.relax) {
    combined *= 0.75;
    flow *= 0.6;
  }

  double total = (combined * p_snap + flow * p_flow) * TOTAL_MULTIPLIER;

  if (c->mods.magnetised) {
    total *= 1.0 - c->mods.attraction;
  }

  total *= 0.985 + pow2(max(0, overall_difficulty(o))) / 4000;

  s->strain *= decay;
  s->strain += total * (1 - decay);

  if (o->base->kind == AOKU_SLIDER) {
    s->slider_strains[s->nsliders++] = s->strain;
  }

  return s->strain;
}

static double aim_initial(const calc *c, const aim *s, const object *o,
                          double time) {
  return s->strain * pow(0.2, (time - prev(c, o, 0)->start) / 1000);
}

static void aim_save(cilo_arena *a, aim *s, double length) {
  constexpr double MAX_STORED_LENGTH = 11 / (1 - DECAY_WEIGHT);

  peaks_insert(a, &s->peaks, (peak){s->peak, rint(length)});
  s->total += length;

  // what is this deep holds less than 0.001% of the difficulty.
  while (s->total > MAX_STORED_LENGTH * SECTION_LENGTH) {
    s->total -= s->peaks.at[--s->peaks.n].length;
  }
}

static void aim_process(cilo_arena *a, const calc *c, aim *s, const object *o) {
  double strain;

  if (o->index == 0) {
    s->begin = o->start;
    s->end = s->begin + SECTION_LENGTH;
    s->peak = aim_strain(c, s, o);
    s->difficulties[s->n++] = s->peak;
    return;
  }

  // sections up to this object, carried by the strains queued before.
  while (o->start > s->end) {
    aim_save(a, s, s->end - s->begin);
    s->begin = s->end;

    if (s->tail > s->head) {
      queued q = s->queue[s->head++];

      s->end = q.time + SECTION_LENGTH;
      s->peak = aim_initial(c, s, o, s->begin);
      s->peak = max(s->peak, q.strain);
    }
    else {
      s->end = s->begin + SECTION_LENGTH;
      s->peak = aim_initial(c, s, o, s->begin);
    }
  }

  strain = aim_strain(c, s, o);

  if (strain > s->peak) {
    s->head = s->tail = 0;
    aim_save(a, s, o->start - s->begin);
    s->begin = o->start;
    s->end = s->begin + SECTION_LENGTH;
    s->peak = strain;
  }
  else {
    while (s->tail > s->head && s->queue[s->tail - 1].strain < strain) {
      s->tail--;
    }

    s->queue[s->tail++] = (queued){strain, o->start};
  }

  s->difficulties[s->n++] = strain;
}

static double aim_value(cilo_arena *a, aim *s) {
  constexpr double REDUCED_SECTION_TIME = 4000;
  constexpr double REDUCED_STRAIN_BASELINE = 0.727;
  constexpr double CHUNK_SIZE = 20;

  // sections without strain add nothing, and would only slow the sort. the
  // one still open counts as if it ended here, the skill being left as it
  // is to go on.
  peaks strains = {};

  peaks_room(a, &strains, s->peaks.n + 1);

  for (uint32_t i = 0; i < s->peaks.n; i++) {
    if (s->peaks.at[i].value > 0) {
      strains.at[strains.n++] = s->peaks.at[i];
    }
  }

  if (s->n && s->peak > 0) {
    peaks_insert(a, &strains, (peak){s->peak, rint(s->end - s->begin)});
  }

  // the highest strains are cut in chunks of 20 ms and reduced, for spikes.
  double time = 0;
  uint32_t skip = 0;

  while (strains.n > skip && time < REDUCED_SECTION_TIME) {
    peak strain = strains.at[skip];

    for (double added = 0; added < strain.length; added += CHUNK_SIZE) {
      double scale_by =
        log10(lerp(1, 10, clamp((time + added) / REDUCED_SECTION_TIME, 0, 1)));

      peaks_room(a, &strains, 1);
      strains.at[strains.n++] = (peak){
        strain.value * lerp(REDUCED_STRAIN_BASELINE, 1.0, scale_by),
        rint(min(CHUNK_SIZE, strain.length - added)),
      };
    }

    time += strain.length;
    skip++;
  }

  uint32_t n = strains.n - skip;
  peak *sorted = strains.at + skip;
  peak *spare = cilo_arena_alloc(a, (n + 1) * sizeof *spare, alignof(peak));

  peaks_sort(sorted, spare, n);

  // a weighted sum continuous in time: each strain weighs the integral of
  // DecayWeight^x over its section, scaled for whole sections to weigh as
  // StrainSkill weighs them.
  double difficulty = 0;

  time = 0;

  for (uint32_t i = 0; i < n; i++) {
    double start = time;
    double end = time + sorted[i].length / SECTION_LENGTH;
    double weight = pow(DECAY_WEIGHT, start) - pow(DECAY_WEIGHT, end);

    difficulty += sorted[i].value * weight;
    time = end;
  }

  return difficulty / (1 - DECAY_WEIGHT);
}

static double aim_strain_count(const aim *s, double value) {
  if (s->n == 0) {
    return 0.0;
  }

  double top = value * (1 - DECAY_WEIGHT);

  if (top == 0) {
    return s->n;
  }

  return weighted_count(s->difficulties, s->n, top, 0.88, 10, 1.1);
}

static double aim_slider_count(const aim *s, double value) {
  if (s->nsliders == 0) {
    return 0;
  }

  double top = value * (1 - DECAY_WEIGHT);

  if (top == 0) {
    return 0;
  }

  return weighted_count(s->slider_strains, s->nsliders, top, 0.88, 10, 1.1);
}

static double aim_difficult_sliders(const aim *s) {
  if (s->nsliders == 0) {
    return 0;
  }

  double most = max_of(s->slider_strains, s->nsliders);

  if (most == 0) {
    return 0;
  }

  return weighted_count(s->slider_strains, s->nsliders, most, 0.5, 12.0, 1);
}

/* speed and reading, HarmonicSkills. --------------------------------------- */

typedef struct {
  double strain;
  double *difficulties;
  uint32_t n;
  double *slider_strains;
  uint32_t nsliders;
  double weight_sum;
  // reading: what the first minute holds, taken as remembered.
  double reduced_count, reduced_until;
  bool reduced;
} harmonic;

static double speed_process(const calc *c, harmonic *s, const object *o) {
  constexpr double SKILL_MULTIPLIER = 1.16;

  if (c->mods.relax) {
    return 0;
  }

  double decay = pow(0.3, o->adjusted_delta / 1000);
  double difficulty = speed_of(c, o);

  if (c->mods.autopilot) {
    difficulty *= 0.5;
  }

  s->strain *= decay;
  s->strain += difficulty * (1 - decay) * SKILL_MULTIPLIER;

  double total = s->strain * rhythm_of(c, o);

  if (o->base->kind == AOKU_SLIDER) {
    s->slider_strains[s->nsliders++] = total;
  }

  return total;
}

static double reading_process(const calc *c, harmonic *s, const object *o) {
  constexpr double SKILL_MULTIPLIER = 2.5;
  constexpr double REDUCED_DIFFICULTY_DURATION = 60 * 1000;

  double decay = pow(0.8, o->delta / 1000);
  double difficulty = reading_of(c, o);

  if (c->mods.touch) {
    difficulty = pow(difficulty, 0.89);
  }

  if (c->mods.magnetised) {
    difficulty *= 1.0 - c->mods.attraction;
  }

  if (c->mods.relax) {
    difficulty *= 0.4;
  }

  if (c->mods.autopilot) {
    difficulty *= 0.1;
  }

  difficulty *= 0.825 + pow(max(0, overall_difficulty(o)), 2.2) / 1125.0;
  s->strain *= decay;
  s->strain += difficulty * (1 - decay) * SKILL_MULTIPLIER;

  // objects come once each and in order, the first sets when it ends.
  if (!s->reduced) {
    s->reduced_until = o->start + REDUCED_DIFFICULTY_DURATION;
    s->reduced = true;
  }

  if (o->start <= s->reduced_until) {
    s->reduced_count++;
  }

  return s->strain;
}

static double harmonic_value(cilo_arena *a, harmonic *s, double scale_by,
                             double decay_exponent, bool reading) {
  s->weight_sum = 0;

  if (s->n == 0) {
    return 0;
  }

  const double *difficulties = s->difficulties;
  uint32_t n = s->n;

  if (reading) {
    // the first seconds are taken as wholly remembered.
    constexpr double REDUCED_BASELINE = 0.0;
    double *kept = cilo_arena_alloc(a, (n + 1) * sizeof *kept, 8);
    uint32_t count = 0;

    for (uint32_t i = 0; i < n; i++) {
      if (s->difficulties[i] > 0) {
        kept[count++] = s->difficulties[i];
      }
    }

    for (uint32_t i = 0; i < min(count, s->reduced_count); i++) {
      double scale_by = log10(lerp(1, 10, clamp(i / s->reduced_count, 0, 1)));

      kept[i] *= lerp(REDUCED_BASELINE, 1.0, scale_by);
    }

    difficulties = kept;
    n = count;
  }

  uint32_t count;
  double *sorted = sorted_positive(a, difficulties, n, &count);
  double difficulty = 0;

  // a harmonic sum, each object by a set weight.
  for (uint32_t index = 0; index < count; index++) {
    double weight = (1 + (scale_by / (1 + index))) /
                    (pow(index, decay_exponent) + 1 + (scale_by / (1 + index)));

    s->weight_sum += weight;
    difficulty += sorted[index] * weight;
  }

  return difficulty;
}

static double harmonic_count(const harmonic *s, double value, double midpoint,
                             double growth) {
  if (s->n == 0 || s->weight_sum == 0) {
    return 0.0;
  }

  // the top difficulty, were every object as hard.
  double top = value / s->weight_sum;

  if (top == 0) {
    return 0;
  }

  return weighted_count(s->difficulties, s->n, top, midpoint, growth, 1.1);
}

static double speed_slider_count(const harmonic *s, double value) {
  if (s->nsliders == 0 || s->weight_sum == 0) {
    return 0;
  }

  double top = value / s->weight_sum;

  if (top == 0) {
    return 0;
  }

  return weighted_count(s->slider_strains, s->nsliders, top, 0.88, 10, 1.1);
}

static double speed_relevant_count(const harmonic *s) {
  if (s->n == 0) {
    return 0;
  }

  double most = max_of(s->difficulties, s->n);

  if (most == 0) {
    return 0;
  }

  return weighted_count(s->difficulties, s->n, most, 0.5, 12.0, 1);
}

/* flashlight, a StrainSkill. ----------------------------------------------- */

typedef struct {
  double strain, peak, end;
  peaks peaks;
} strain_skill;

static double flashlight_strain(const calc *c, strain_skill *s,
                                const object *o) {
  constexpr double SKILL_MULTIPLIER = 0.058;

  double difficulty = flashlight_of(c, o);

  if (c->mods.touch) {
    difficulty = pow(difficulty, 0.9);
  }

  if (c->mods.magnetised) {
    difficulty *= 1.0 - c->mods.attraction;
  }

  if (c->mods.deflate) {
    difficulty *= clamp(reverse_lerp(c->mods.start_scale, 11, 1), 0.1, 1);
  }

  if (c->mods.relax) {
    difficulty *= 0.7;
  }

  if (c->mods.autopilot) {
    difficulty *= 0.4;
  }

  difficulty *= 0.985 + pow2(max(0, overall_difficulty(o))) / 4000;
  s->strain *= pow(0.15, o->delta / 1000);
  s->strain += difficulty * SKILL_MULTIPLIER;
  return s->strain;
}

static void flashlight_process(cilo_arena *a, const calc *c, strain_skill *s,
                               const object *o) {
  // the first object makes no strain, its section ends after it.
  if (o->index == 0) {
    s->end = ceil(o->start / SECTION_LENGTH) * SECTION_LENGTH;
  }

  while (o->start > s->end) {
    peaks_room(a, &s->peaks, 1);
    s->peaks.at[s->peaks.n++] = (peak){s->peak, 0};
    s->peak = s->strain * pow(0.15, (s->end - prev(c, o, 0)->start) / 1000);
    s->end += SECTION_LENGTH;
  }

  s->peak = max(flashlight_strain(c, s, o), s->peak);
}

static double flashlight_value(const strain_skill *s, uint32_t objects) {
  double sum = 0;

  for (uint32_t i = 0; i < s->peaks.n; i++) {
    sum += s->peaks.at[i].value;
  }

  sum += s->peak;
  // short maps have more of their objects at a small flashlight.
  sum *= 0.7 + 0.1 * min(1.0, objects / 200.0) +
         (objects > 200 ? 0.2 * min(1.0, (objects - 200) / 200.0) : 0.0);
  return sum;
}

/* ========================================================================== */
/* the score of the first game, its attributes are kept with the others.     */
/* ========================================================================== */

// LegacyRulesetExtensions.CalculateDifficultyPeppyStars, of the beatmap as
// read, without mods.
static int32_t peppy_stars(const aoku_beatmap *b) {
  int32_t objects = (int32_t)b->nobjects;
  int32_t drain = 0;

  if (objects > 0) {
    int32_t breaks = 0;

    for (uint32_t i = 0; i < b->nbreaks; i++) {
      breaks +=
        (int32_t)rint(b->breaks[i].end) - (int32_t)rint(b->breaks[i].start);
    }

    drain = ((int32_t)rint(b->objects[b->nobjects - 1].time) -
             (int32_t)rint(b->objects[0].time) - breaks) /
            1000;
  }

  float ratio = 16;

  if (drain != 0) {
    float x = (float)((double)objects / drain * 8);

    ratio = x < 0 ? 0 : x > 16 ? 16 : x;
  }

  float hp = (float)clamp(b->hp, 0, 10);
  float od = (float)clamp(b->od, 0, 10);
  float cs = (float)clamp(b->cs, 0, 10);

  return (int32_t)rint(((double)hp + od + cs + ratio) / 38 * 5);
}

// the bonus of a spinner, spun as fast as the first game lets.
static double spinner_score(const hit *h) {
  constexpr int SPIN_SCORE = 100;
  constexpr int BONUS_SPIN_SCORE = 1000;
  constexpr double MAXIMUM_ROTATIONS_PER_SECOND = 477.0 / 60;
  constexpr double MINIMUM_ROTATIONS_PER_SECOND = 3;

  double seconds = (h->end_time - h->time) / 1000;
  int32_t half_spins = (int32_t)(seconds * MAXIMUM_ROTATIONS_PER_SECOND * 2);
  int32_t for_completion = (int32_t)(seconds * MINIMUM_ROTATIONS_PER_SECOND);
  // 1.5 more rotations before any bonus.
  int32_t before_bonus = for_completion + 3;
  int64_t score = 0;
  int32_t full_spins = half_spins / 2;

  score += SPIN_SCORE * full_spins;

  int32_t bonus_spins = (half_spins - before_bonus) / 2;

  // the average case rather than the best.
  bonus_spins =
    bonus_spins - full_spins / 2 > 0 ? bonus_spins - full_spins / 2 : 0;
  score += BONUS_SPIN_SCORE * bonus_spins;
  return (double)score;
}

static void legacy_score(const aoku_beatmap *b, const hit *hits, uint32_t n,
                         aoku_difficulty_attributes *out) {
  constexpr double BIG_TICK_SCORE = 30;
  constexpr double SMALL_TICK_SCORE = 10;

  int32_t big_ticks = 0;
  int32_t small_ticks = 0;
  double spinners = 0;
  int32_t multiplier = peppy_stars(b);
  int64_t combo_score = 0;
  int32_t combo = 0;

  for (uint32_t i = 0; i < n; i++) {
    const hit *h = &hits[i];

    if (h->kind == AOKU_SLIDER) {
      big_ticks += 2 + (int32_t)(h->spans - 1);
      small_ticks += (int32_t)h->ticks;
      combo += (int32_t)h->nnested;
    }
    else if (h->kind == AOKU_SPINNER) {
      spinners += spinner_score(h);
    }

    // 300 a hit, multiplied by the combo before it, the first game's way.
    combo_score +=
      (int32_t)((combo > 1 ? combo - 1 : 0) * (300 / 25 * (double)multiplier));

    if (h->kind != AOKU_SLIDER) {
      combo++;
    }
  }

  double slider_score =
    big_ticks * BIG_TICK_SCORE + small_ticks * SMALL_TICK_SCORE;

  out->nested_score_per_object = (slider_score + spinners) / n;
  out->legacy_score_base_multiplier = multiplier;
  out->maximum_legacy_combo_score = (double)combo_score;
}

/* ========================================================================== */
/* OsuDifficultyCalculator.                                                   */
/* ========================================================================== */

static double aim_rating(double value) {
  return pow(value, 0.63) * 0.02275;
}

static double rating(double value) {
  return sqrt(value) * 0.0675;
}

static double harmonic_performance(double difficulty) {
  return 4.0 * pow3(difficulty);
}

static double cognition(double reading, double flashlight) {
  if (reading <= 0) {
    return flashlight;
  }

  if (flashlight <= 0) {
    return reading;
  }

  // flashlight counts less when reading is above it.
  return NORM(PERFORMANCE_NORM_EXPONENT, reading,
              flashlight * clamp(flashlight / reading, 0.25, 1.0));
}

// what every skill needs, fed object after object.
typedef struct {
  aim aims[2];
  harmonic speed, reading;
  strain_skill flashlight;
} skills;

static void skills_make(cilo_arena *a, skills *k, uint32_t count) {
  *k = (skills){.aims = {{.sliders = true}, {.sliders = false}}};

  for (uint32_t i = 0; i < 2; i++) {
    k->aims[i].difficulties = cilo_arena_alloc(a, (count + 1) * 8, 8);
    k->aims[i].slider_strains = cilo_arena_alloc(a, (count + 1) * 8, 8);
    k->aims[i].queue =
      cilo_arena_alloc(a, (count + 1) * sizeof *k->aims[i].queue, 8);
  }

  k->speed.difficulties = cilo_arena_alloc(a, (count + 1) * 8, 8);
  k->speed.slider_strains = cilo_arena_alloc(a, (count + 1) * 8, 8);
  k->reading.difficulties = cilo_arena_alloc(a, (count + 1) * 8, 8);
}

static void skills_process(cilo_arena *a, const calc *c, skills *k,
                           const object *o) {
  aim_process(a, c, &k->aims[0], o);
  aim_process(a, c, &k->aims[1], o);
  k->speed.difficulties[k->speed.n++] = speed_process(c, &k->speed, o);
  k->reading.difficulties[k->reading.n++] = reading_process(c, &k->reading, o);

  if (c->mods.flashlight) {
    flashlight_process(a, c, &k->flashlight, o);
  }
}

// lazer's CreateDifficultyAttributes, of the first `n` objects of `hits`
// once the skills had what is in them. the skills are left as they were.
// flashlight was made for the `all` objects of the beatmap and keeps
// weighing by them.
static void attributes(cilo_arena *a, const calc *c, skills *k,
                       const aoku_beatmap *b, const hit *hits, uint32_t n,
                       uint32_t all, aoku_difficulty_attributes *out) {
  *out = (aoku_difficulty_attributes){
    .flashlight = c->mods.flashlight ? 0 : NAN,
  };

  if (!n) {
    return;
  }

  double aim_value_ = aim_value(a, &k->aims[0]);
  double aim_no_sliders = aim_value(a, &k->aims[1]);
  double speed_value = harmonic_value(a, &k->speed, 20, 0.9, false);
  double reading_value = harmonic_value(a, &k->reading, 1.0, 0.9, true);
  double aim_strains = aim_strain_count(&k->aims[0], aim_value_);
  double speed_strains = harmonic_count(&k->speed, speed_value, 0.88, 10);
  double reading_notes = harmonic_count(&k->reading, reading_value, 1.15, 5);
  double speed_notes = speed_relevant_count(&k->speed);
  double no_sliders_sliders = aim_slider_count(&k->aims[1], aim_no_sliders);
  double no_sliders_strains = aim_strain_count(&k->aims[1], aim_no_sliders);
  double aim_slider_factor =
    no_sliders_sliders / max(1, no_sliders_strains - no_sliders_sliders);
  double speed_sliders = speed_slider_count(&k->speed, speed_value);
  double speed_slider_factor =
    speed_sliders / max(1, speed_strains - speed_sliders);
  double difficult_sliders = aim_difficult_sliders(&k->aims[0]);

  for (uint32_t i = 0; i < n; i++) {
    out->circles += hits[i].kind == AOKU_CIRCLE;
    out->sliders += hits[i].kind == AOKU_SLIDER;
    out->spinners += hits[i].kind == AOKU_SPINNER;
    out->max_combo += hits[i].kind == AOKU_SLIDER ? hits[i].nnested : 1;
  }

  double aim = aim_rating(aim_value_);
  double aim_without = aim_rating(aim_no_sliders);
  double flashlight_rating = NAN;

  if (c->mods.flashlight) {
    flashlight_rating = rating(flashlight_value(&k->flashlight, all));
  }

  out->aim = aim;
  out->aim_difficult_slider_count = difficult_sliders;
  out->speed = rating(speed_value);
  out->speed_note_count = speed_notes;
  out->flashlight = flashlight_rating;
  out->reading = rating(reading_value);
  out->slider_factor = aim_value_ > 0 ? aim_without / aim : 1;
  out->aim_difficult_strain_count = aim_strains;
  out->speed_difficult_strain_count = speed_strains;
  out->reading_difficult_note_count = reading_notes;
  out->aim_top_weighted_slider_factor = aim_slider_factor;
  out->speed_top_weighted_slider_factor = speed_slider_factor;
  legacy_score(b, hits, n, out);

  double aim_performance = 4.0 * pow3(aim);
  double speed_performance = harmonic_performance(out->speed);
  double reading_performance = harmonic_performance(out->reading);
  double flashlight_performance =
    c->mods.flashlight ? 25 * pow2(flashlight_rating) : 0.0;
  double cognition_performance =
    cognition(reading_performance, flashlight_performance);
  double performance = NORM(PERFORMANCE_NORM_EXPONENT, aim_performance,
                            speed_performance, cognition_performance);

  out->stars = cbrt(performance * PERFORMANCE_BASE_MULTIPLIER);
}

// what both ways of rating start with: the playable beatmap, its hits and
// the objects the skills are fed. false for a beatmap of another mode.
typedef struct {
  aoku_beatmap p;
  calc c;
  const hit *hits;
  uint32_t n;
} rated;

static bool rate_start(rated *r, const aoku_beatmap *b, const aoku_mods *m) {
  if (b->mode != 0) {
    return false;
  }

  // target practice and random make up their objects from a seed, they are
  // rated as if off, the approach rate target practice halves with them.
  aoku_mods own;

  if (m) {
    own = *m;
    own.on &= ~(AOKU_MOD_BIT(AOKU_MOD_TP) | AOKU_MOD_BIT(AOKU_MOD_RD));
    m = &own;
  }

  playable(&r->p, b, m);

  aoku_beatmap *p = &r->p;
  cilo_arena *a = &p->arena;

  r->c = (calc){
    .p = p,
    .mods = flags_of(m),
    .radius = AOKU_OBJECT_RADIUS * p->scale,
    .great = floor(difficulty_range(p->od, 80, 50, 20)) - 0.5,
  };

  if (m && m->on & (AOKU_MOD_BIT(AOKU_MOD_WU) | AOKU_MOD_BIT(AOKU_MOD_WD))) {
    r->c.mods.rate = ramp_rate(m, p);
  }

  r->n = p->nobjects;
  r->hits = nullptr;

  if (!r->n) {
    return true;
  }

  r->hits = hits_of(a, b, p, r->c.mods);

  // the first jump is from the first object to the second.
  r->c.objects = cilo_arena_alloc_array(a, r->n, sizeof *r->c.objects, 8);

  for (uint32_t i = 1; i < r->n; i++) {
    make_object(&r->c, i - 1, &r->hits[i], &r->hits[i - 1]);
  }

  return true;
}

bool aoku_difficulty(const aoku_beatmap *b, const aoku_mods *m,
                     aoku_difficulty_attributes *out) {
  rated r;

  if (!rate_start(&r, b, m)) {
    return false;
  }

  defer {
    cilo_arena_drop(&r.p.arena);
  }

  cilo_arena *a = &r.p.arena;
  skills k;

  skills_make(a, &k, r.c.n);

  for (uint32_t i = 0; i < r.c.n; i++) {
    skills_process(a, &r.c, &k, &r.c.objects[i]);
  }

  attributes(a, &r.c, &k, b, r.hits, r.n, r.n, out);
  return true;
}

bool aoku_difficulty_timed(const aoku_beatmap *b, const aoku_mods *m,
                           const volatile bool *stop,
                           aoku_timed_attributes **out, uint32_t *count) {
  rated r;

  *out = nullptr;
  *count = 0;

  if (!rate_start(&r, b, m)) {
    return false;
  }

  defer {
    cilo_arena_drop(&r.p.arena);
  }

  if (!r.n) {
    return true;
  }

  aoku_timed_attributes *timed = malloc(r.n * sizeof *timed);

  if (!timed) {
    return false;
  }

  cilo_arena *a = &r.p.arena;
  skills k;
  uint32_t fed = 0;

  skills_make(a, &k, r.c.n);

  // each object has what was rated up to its end, as lazer's CalculateTimed.
  for (uint32_t i = 0; i < r.n; i++) {
    if (stop && *stop) {
      free(timed);
      return false;
    }

    double end = r.hits[i].end_time;

    while (fed < r.c.n && r.c.objects[fed].base->end_time <= end) {
      skills_process(a, &r.c, &k, &r.c.objects[fed++]);
    }

    cilo_mark mark = cilo_mark_of(a);

    timed[i].time = end;
    attributes(a, &r.c, &k, b, r.hits, i + 1, r.n, &timed[i].attributes);
    cilo_rewind(mark);
  }

  *out = timed;
  *count = r.n;
  return true;
}

const aoku_timed_attributes *aoku_timed_at(const aoku_timed_attributes *timed,
                                           uint32_t count, double time) {
  if (!count) {
    return nullptr;
  }

  int64_t lo = 0;
  int64_t hi = (int64_t)count - 1;

  while (lo <= hi) {
    int64_t i = lo + ((hi - lo) >> 1);
    int order = compare(timed[i].time, time);

    if (order == 0) {
      return &timed[i];
    }

    if (order < 0) {
      lo = i + 1;
    }
    else {
      hi = i - 1;
    }
  }

  return &timed[lo > 0 ? lo - 1 : 0];
}

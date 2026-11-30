#include "convert.h"

#include <math.h>
#include <stddefer.h>
#include <stdlib.h>
#include <string.h>

// lazer's float math is never fused, nor is it here.
#pragma STDC FP_CONTRACT OFF

static constexpr float PI = (float)M_PI;
static constexpr aoku_vec2 CENTRE = {AOKU_FIELD_WIDTH / 2,
                                     AOKU_FIELD_HEIGHT / 2};

static inline aoku_vec2 add(aoku_vec2 a, aoku_vec2 b) {
  return (aoku_vec2){a.x + b.x, a.y + b.y};
}

static inline aoku_vec2 sub(aoku_vec2 a, aoku_vec2 b) {
  return (aoku_vec2){a.x - b.x, a.y - b.y};
}

static inline float length(aoku_vec2 a) {
  return sqrtf(a.x * a.x + a.y * a.y);
}

static inline float clampf(float v, float lo, float hi) {
  return v < lo ? lo : v > hi ? hi : v;
}

/* ========================================================================== */
/* .NET's Random, as it is with a seed.                                       */
/* ========================================================================== */

static constexpr int32_t MBIG = INT32_MAX;
static constexpr int32_t MSEED = 161803398;

void aoku__random_init(aoku__random *r, int32_t seed) {
  int32_t *s = r->seeds;
  int32_t mj = MSEED - (seed == INT32_MIN ? INT32_MAX : abs(seed));
  int32_t mk = 1;

  s[55] = mj;

  for (int32_t i = 1, ii = 0; i < 55; i++) {
    if ((ii += 21) >= 55) {
      ii -= 55;
    }

    s[ii] = mk;
    mk = mj - mk;

    if (mk < 0) {
      mk += MBIG;
    }

    mj = s[ii];
  }

  for (int32_t k = 1; k < 5; k++) {
    for (int32_t i = 1; i < 56; i++) {
      int32_t n = i + 30;

      if (n >= 55) {
        n -= 55;
      }

      s[i] -= s[1 + n];

      if (s[i] < 0) {
        s[i] += MBIG;
      }
    }
  }

  r->next = 0;
  r->nextp = 21;
}

int32_t aoku__random_next(aoku__random *r) {
  if (++r->next >= 56) {
    r->next = 1;
  }

  if (++r->nextp >= 56) {
    r->nextp = 1;
  }

  int32_t v = r->seeds[r->next] - r->seeds[r->nextp];

  if (v == MBIG) {
    v--;
  }

  if (v < 0) {
    v += MBIG;
  }

  r->seeds[r->next] = v;
  return v;
}

double aoku__random_double(aoku__random *r) {
  return aoku__random_next(r) * (1.0 / MBIG);
}

/* ========================================================================== */
/* osu!'s OsuHitObjectGenerationUtils.                                        */
/* ========================================================================== */

void aoku__end_at(const aoku_beatmap *b, aoku_object *o) {
  o->end_at = o->at;

  if (o->kind == AOKU_SLIDER && b->sliders[o->slider].spans % 2) {
    o->end_at = add(o->at, aoku_slider_at(b, &b->sliders[o->slider], 1));
  }
}

static void flip(aoku_beatmap *b, aoku_object *o, bool x, bool y) {
  if (x) {
    o->at.x = AOKU_FIELD_WIDTH - o->at.x;
  }

  if (y) {
    o->at.y = AOKU_FIELD_HEIGHT - o->at.y;
  }

  if (o->kind != AOKU_SLIDER) {
    return;
  }

  aoku_slider *s = &b->sliders[o->slider];
  aoku_control *c = b->controls + s->controls;

  for (uint32_t i = 0; i < s->ncontrols; i++) {
    c[i].at =
      (aoku_vec2){x ? -c[i].at.x : c[i].at.x, y ? -c[i].at.y : c[i].at.y};
  }
}

void aoku__hard_rock(aoku_beatmap *b) {
  for (uint32_t i = 0; i < b->nobjects; i++) {
    flip(b, &b->objects[i], false, true);
  }
}

void aoku__mirror(aoku_beatmap *b, const aoku_mods *m) {
  int axes = (int)m->values[AOKU_MOD_MR][AOKU_MR_AXES];

  for (uint32_t i = 0; i < b->nobjects; i++) {
    flip(b, &b->objects[i], axes != 1, axes != 0);
  }
}

static aoku_vec2 rotate_towards(aoku_vec2 initial, aoku_vec2 destination,
                                float ratio) {
  float from = atan2f(initial.y, initial.x);
  float diff = atan2f(destination.y, destination.x) - from;

  while (diff < -PI) {
    diff += 2 * PI;
  }

  while (diff > PI) {
    diff -= 2 * PI;
  }

  float angle = from + ratio * diff;

  return (aoku_vec2){length(initial) * cosf(angle),
                     length(initial) * sinf(angle)};
}

// turns a step from `from` towards the middle, the more the closer to an edge
// it starts.
static aoku_vec2 rotate_away_from_edge(aoku_vec2 from, aoku_vec2 step,
                                       float ratio) {
  constexpr float EDGE = 0.375f;
  constexpr float BORDER_X = AOKU_FIELD_WIDTH * EDGE;
  constexpr float BORDER_Y = AOKU_FIELD_HEIGHT * EDGE;
  float distance = 0;

  if (from.x < CENTRE.x) {
    distance = fmaxf((BORDER_X - from.x) / BORDER_X, distance);
  }
  else {
    distance =
      fmaxf((from.x - (AOKU_FIELD_WIDTH - BORDER_X)) / BORDER_X, distance);
  }

  if (from.y < CENTRE.y) {
    distance = fmaxf((BORDER_Y - from.y) / BORDER_Y, distance);
  }
  else {
    distance =
      fmaxf((from.y - (AOKU_FIELD_HEIGHT - BORDER_Y)) / BORDER_Y, distance);
  }

  return rotate_towards(step, sub(CENTRE, from), fminf(1, distance * ratio));
}

static aoku_vec2 rotate_vector(aoku_vec2 v, float rotation) {
  float angle = atan2f(v.y, v.x) + rotation;
  float size = length(v);

  return (aoku_vec2){size * cosf(angle), size * sinf(angle)};
}

static void rotate_slider(aoku__paths *p, aoku_beatmap *b, aoku_object *o,
                          float rotation) {
  aoku_slider *s = &b->sliders[o->slider];
  aoku_control *c = b->controls + s->controls;

  for (uint32_t i = 0; i < s->ncontrols; i++) {
    c[i].at = rotate_vector(c[i].at, rotation);
  }

  aoku__path_rebuild(p, b, o);
}

static float slider_rotation(const aoku_beatmap *b, const aoku_object *o) {
  aoku_vec2 end = aoku_slider_at(b, &b->sliders[o->slider], 1);

  return atan2f(end.y, end.x);
}

// lazer's timing point at `time`: the last that sets the tempo, the first
// one before them all. none without any.
static const aoku_timing *red_at(const aoku_beatmap *b, double time) {
  const aoku_timing *found = nullptr;

  for (uint32_t i = 0; i < b->ntimings; i++) {
    if (!b->timings[i].uninherited) {
      continue;
    }

    if (found && b->timings[i].time > time) {
      break;
    }

    found = &b->timings[i];
  }

  return found;
}

static bool on_beat(const aoku_beatmap *b, const aoku_object *o,
                    bool downbeats) {
  static const aoku_timing NONE = {.beat_length = 1000, .meter = 4};
  const aoku_timing *red = red_at(b, o->time);

  red = red ? red : &NONE;

  double beat = red->beat_length * (downbeats ? red->meter : 1);

  // within a millisecond of it.
  return fmod(fabs(o->time - red->time + 1), beat) < 2;
}

static float gaussian(aoku__random *r, float deviation) {
  double x1 = 1 - aoku__random_double(r);
  double x2 = 1 - aoku__random_double(r);
  double normal = sqrt(-2 * log(x1)) * sin(2 * M_PI * x2);

  return 0 + deviation * (float)normal;
}

/* ========================================================================== */
/* hidden.                                                                    */
/* ========================================================================== */

void aoku__hidden(aoku_beatmap *b) {
  for (uint32_t i = 0; i < b->nobjects; i++) {
    aoku_object *o = &b->objects[i];

    // sliders keep theirs, as in stable. their heads do not.
    if (o->kind != AOKU_SLIDER) {
      o->fade_in = o->preempt * 0.4;
    }
  }
}

/* ========================================================================== */
/* freeze frame: every object of a combo shows from when its first does.     */
/* ========================================================================== */

void aoku__freeze_frame(aoku_beatmap *b) {
  double last_new_combo = 0;

  for (uint32_t i = 0; i < b->nobjects; i++) {
    aoku_object *o = &b->objects[i];

    if (o->new_combo) {
      last_new_combo = o->time;
    }

    if (o->kind != AOKU_SPINNER) {
      o->preempt += o->time - last_new_combo;
    }
  }
}

/* ========================================================================== */
/* random.                                                                    */
/* ========================================================================== */

typedef struct {
  float angle, distance, rotation;
  float rotation_original;
  aoku_vec2 at, end_at;
} placing;

// osuTK's LengthFast of the playfield, an approximation of 640.
static float diagonal(void) {
  float x =
    AOKU_FIELD_WIDTH * AOKU_FIELD_WIDTH + AOKU_FIELD_HEIGHT * AOKU_FIELD_HEIGHT;
  float half = 0.5f * x;
  int32_t i;

  memcpy(&i, &x, sizeof i);
  i = 0x5f375a86 - (i >> 1);
  memcpy(&x, &i, sizeof x);
  x = x * (1.5f - half * x * x);
  return 1.0f / x;
}

static float random_offset(aoku__random *r, float sharpness, float deviation) {
  float multiplier = (1.5f * 10 - sharpness) / (1.5f * 10 - 7);

  return gaussian(r, deviation * multiplier);
}

static float target_angle(float sharpness, float distance, float offset,
                          bool flow) {
  float sharp = sharpness / 10;
  float wide = 1 - sharp;
  float offset_x = sharp * 100 - 70;
  float offset_y = wide * 0.25f - 0.075f;

  distance += offset_x;

  float angle =
    (float)(2.16 / (1 + 200 * exp(0.036 * (distance - 310 + offset_x))) + 0.5);

  angle += offset + offset_y;

  float relative = PI - angle;

  return flow ? -relative : relative;
}

static bool combo_started(const aoku_beatmap *b, uint32_t i) {
  const aoku_object *o = b->objects;

  return o[i < 2 ? 0 : i - 2].number - 1 > 1 && o[i - 1].new_combo;
}

static bool new_section(aoku__random *r, const aoku_beatmap *b, uint32_t i) {
  if (i == 0) {
    return true;
  }

  bool started = combo_started(b, i);
  bool downbeat = on_beat(b, &b->objects[i - 1], true);
  bool beat = on_beat(b, &b->objects[i - 1], false);

  return (started && aoku__random_double(r) < 0.6f) || downbeat ||
         (beat && aoku__random_double(r) < 0.4f);
}

static aoku_vec2 centre_of_mass(const aoku_beatmap *b, const aoku_slider *s) {
  constexpr double STEP = 50;

  if (s->distance <= STEP) {
    aoku_vec2 end = aoku_slider_at(b, s, 1);

    return (aoku_vec2){end.x / 2, end.y / 2};
  }

  int32_t count = 0;
  aoku_vec2 sum = {};

  for (double i = 0; i < s->distance; i += STEP) {
    sum = add(sum, aoku_slider_at(b, s, i / s->distance));
    count++;
  }

  return (aoku_vec2){sum.x / (float)count, sum.y / (float)count};
}

static void modified_position(aoku__paths *p, aoku_beatmap *b, placing *at,
                              uint32_t i) {
  aoku_object *o = b->objects;
  float previous_angle = 0;

  if (i > 0) {
    if (o[i - 1].kind == AOKU_SLIDER) {
      previous_angle = slider_rotation(b, &o[i - 1]);
    }
    else {
      aoku_vec2 earliest = i > 1 ? o[i - 2].end_at : CENTRE;
      aoku_vec2 relative = sub(o[i - 1].at, earliest);

      previous_angle = atan2f(relative.y, relative.x);
    }
  }

  float angle = previous_angle + at[i].angle;
  aoku_vec2 step = {at[i].distance * cosf(angle), at[i].distance * sinf(angle)};
  aoku_vec2 last_end = i > 0 ? at[i - 1].end_at : CENTRE;

  step = rotate_away_from_edge(last_end, step, 0.5f);
  at[i].at = add(last_end, step);

  if (o[i].kind != AOKU_SLIDER) {
    return;
  }

  angle = atan2f(step.y, step.x);

  aoku_vec2 original = centre_of_mass(b, &b->sliders[o[i].slider]);
  aoku_vec2 modified =
    rotate_vector(original, at[i].rotation + angle - slider_rotation(b, &o[i]));

  modified = rotate_away_from_edge(at[i].at, modified, 0.5f);

  float relative =
    atan2f(modified.y, modified.x) - atan2f(original.y, original.x);

  if (!(fabsf(relative - 0) <= 1e-3f)) {
    rotate_slider(p, b, &o[i], relative);
  }
}

static aoku_vec2 clamp_padded(aoku_vec2 v, float padding) {
  return (aoku_vec2){
    clampf(v.x, padding, AOKU_FIELD_WIDTH - padding),
    clampf(v.y, padding, AOKU_FIELD_HEIGHT - padding),
  };
}

static aoku_vec2 clamp_circle(aoku_beatmap *b, placing *at, aoku_object *o) {
  aoku_vec2 previous = at->at;

  at->end_at = at->at = clamp_padded(at->at, b->radius);
  o->at = o->end_at = at->at;
  return sub(at->at, previous);
}

aoku__bounds aoku__movement(const aoku_beatmap *b, const aoku_slider *s) {
  float min_x = INFINITY;
  float max_x = -INFINITY;
  float min_y = INFINITY;
  float max_y = -INFINITY;

  for (uint32_t i = 0; i < s->npoints; i++) {
    aoku_vec2 v = b->points[s->points + i];

    min_x = fminf(min_x, v.x);
    max_x = fmaxf(max_x, v.x);
    min_y = fminf(min_y, v.y);
    max_y = fmaxf(max_y, v.y);
  }

  min_x -= b->radius;
  min_y -= b->radius;
  max_x += b->radius;
  max_y += b->radius;

  float left = -min_x;
  float right = AOKU_FIELD_WIDTH - max_x;
  float top = -min_y;
  float bottom = AOKU_FIELD_HEIGHT - max_y;

  return (aoku__bounds){left, top, right - left, bottom - top};
}

static float angle_difference(float a, float b) {
  float diff = fmodf(fabsf(a - b), PI * 2);

  return fminf(diff, PI * 2 - diff);
}

static aoku_vec2 clamp_slider(aoku__paths *p, aoku_beatmap *b, placing *at,
                              aoku_object *o) {
  const aoku_slider *s = &b->sliders[o->slider];
  aoku__bounds r = aoku__movement(b, s);

  // turned so it cannot fit, it is turned back flat, either way.
  if (r.width < 0 || r.height < 0) {
    float current = slider_rotation(b, o);
    float straight = angle_difference(at->rotation_original, current);
    float back = angle_difference(at->rotation_original + PI, current);

    if (straight < back) {
      rotate_slider(p, b, o, at->rotation_original - slider_rotation(b, o));
    }
    else {
      rotate_slider(p, b, o,
                    at->rotation_original + PI - slider_rotation(b, o));
    }

    r = aoku__movement(b, s);
  }

  aoku_vec2 previous = at->at;
  float x = r.width < 0 ? clampf(r.left, 0, AOKU_FIELD_WIDTH)
                        : clampf(previous.x, r.left, r.left + r.width);
  float y = r.height < 0 ? clampf(r.top, 0, AOKU_FIELD_HEIGHT)
                         : clampf(previous.y, r.top, r.top + r.height);

  o->at = at->at = (aoku_vec2){x, y};
  aoku__end_at(b, o);
  at->end_at = o->end_at;
  return sub(at->at, previous);
}

// moves the circles before one moved back into the playfield along, less
// the further back they are.
static void shift_preceding(aoku_beatmap *b, uint32_t i, aoku_vec2 shift) {
  constexpr uint32_t PRECEDING = 10;
  uint32_t count = 0;

  while (count < PRECEDING && count < i &&
         b->objects[i - 1 - count].kind == AOKU_CIRCLE) {
    count++;
  }

  for (uint32_t j = 0; j < count; j++) {
    aoku_object *o = &b->objects[i - 1 - j];
    float scale = (float)(count - j) / (float)(count + 1);
    aoku_vec2 moved = add(o->at, (aoku_vec2){shift.x * scale, shift.y * scale});

    o->at = o->end_at = clamp_padded(moved, b->radius);
  }
}

void aoku__randomize(aoku__paths *p, aoku_beatmap *b, const aoku_mods *m) {
  if (!b->nobjects) {
    return;
  }

  aoku__random r;
  float sharpness = (float)m->values[AOKU_MOD_RD][AOKU_RD_SHARPNESS];
  double seed = m->values[AOKU_MOD_RD][AOKU_RD_SEED];
  aoku_object *o = b->objects;
  placing *at = calloc(b->nobjects, sizeof *at);

  if (!at) {
    cilo_oom(b->nobjects * sizeof *at);
  }

  defer {
    free(at);
  }

  aoku__random_init(&r, isnan(seed) ? 0 : (int32_t)seed);

  // where each object is from the one before: how far, and the angle it
  // turns by.
  aoku_vec2 previous = CENTRE;
  float previous_angle = 0;

  for (uint32_t i = 0; i < b->nobjects; i++) {
    aoku_vec2 relative = sub(o[i].at, previous);
    float angle = atan2f(relative.y, relative.x);

    at[i].angle = angle - previous_angle;
    at[i].distance = length(relative);

    if (o[i].kind == AOKU_SLIDER) {
      float rotation = slider_rotation(b, &o[i]);

      at[i].rotation = rotation - angle;
      angle = rotation;
    }

    previous = o[i].end_at;
    previous_angle = angle;
  }

  float section_offset = 0;
  bool flow = false;
  float diagonal_length = diagonal();

  for (uint32_t i = 0; i < b->nobjects; i++) {
    if (new_section(&r, b, i)) {
      section_offset = random_offset(&r, sharpness, 0.0008f);
      flow = !flow;
    }

    if (o[i].kind == AOKU_SLIDER && aoku__random_double(&r) < 0.5) {
      aoku_slider *s = &b->sliders[o[i].slider];
      aoku_control *c = b->controls + s->controls;

      for (uint32_t j = 0; j < s->ncontrols; j++) {
        c[j].at.x = -c[j].at.x;
      }

      aoku__path_rebuild(p, b, &o[i]);
    }

    if (i == 0) {
      at[i].distance = (float)(aoku__random_double(&r) * AOKU_FIELD_HEIGHT / 2);
      at[i].angle = (float)(aoku__random_double(&r) * 2 * M_PI - M_PI);
      continue;
    }

    float flow_change = 0;
    float once = random_offset(&r, sharpness, 0.002f);

    if (combo_started(b, i) && aoku__random_double(&r) < 0.6f) {
      flow_change = random_offset(&r, sharpness, 0.002f);
      flow = !flow;
    }

    float offset = (section_offset + once) * at[i].distance +
                   flow_change * (diagonal_length - at[i].distance);

    at[i].angle = target_angle(sharpness, at[i].distance, offset, flow);
  }

  for (uint32_t i = 0; i < b->nobjects; i++) {
    at[i].rotation_original =
      o[i].kind == AOKU_SLIDER ? slider_rotation(b, &o[i]) : 0;
    at[i].at = o[i].at;
    at[i].end_at = o[i].end_at;
  }

  for (uint32_t i = 0; i < b->nobjects; i++) {
    if (o[i].kind == AOKU_SPINNER) {
      continue;
    }

    modified_position(p, b, at, i);

    aoku_vec2 shift = o[i].kind == AOKU_CIRCLE
                        ? clamp_circle(b, &at[i], &o[i])
                        : clamp_slider(p, b, &at[i], &o[i]);

    if (shift.x != 0 || shift.y != 0) {
      shift_preceding(b, i, shift);
    }
  }
}

/* ========================================================================== */
/* target practice: a circle on every beat of the song instead.              */
/* ========================================================================== */

// lazer's Precision helpers at the millisecond target practice works to.
static bool almost_bigger(double a, double b) {
  return a > b - 1;
}

static bool definitely_bigger(double a, double b) {
  return a - 1 > b;
}

static bool in_break(const aoku_beatmap *b, double time) {
  for (uint32_t i = 0; i < b->nbreaks; i++) {
    const aoku_break *k = &b->breaks[i];
    const aoku_object *after = nullptr;

    for (uint32_t j = 0; j < b->nobjects && !after; j++) {
      if (almost_bigger(b->objects[j].time, k->end)) {
        after = &b->objects[j];
      }
    }

    if (almost_bigger(time, k->start) &&
        (!after || definitely_bigger(after->time, time))) {
      return true;
    }
  }

  return false;
}

typedef struct {
  double *at;
  uint32_t n, room;
} beats;

static void push_beat(beats *t, double beat) {
  if (t->n == t->room) {
    t->room = t->room ? t->room * 2 : 256;
    t->at = realloc(t->at, t->room * sizeof *t->at);

    if (!t->at) {
      cilo_oom(t->room * sizeof *t->at);
    }
  }

  t->at[t->n++] = beat;
}

static void beats_of(const aoku_beatmap *b, beats *out) {
  double start = b->objects[0].time;
  double end = -INFINITY;

  for (uint32_t i = 0; i < b->nobjects; i++) {
    end = fmax(end, b->objects[i].end_time);
  }

  for (uint32_t i = 0; i < b->ntimings; i++) {
    const aoku_timing *red = &b->timings[i];

    if (!red->uninherited || definitely_bigger(red->time, end)) {
      continue;
    }

    double time = red->time;

    for (uint32_t k = 1;
         !definitely_bigger(time, end) && red_at(b, time) == red; k++) {
      double beat = floor(time);

      if (almost_bigger(beat, start) && !in_break(b, beat)) {
        push_beat(out, beat);
      }

      time = red->time + k * red->beat_length;
    }
  }

  // none too close to the next, as where the timing changes.
  for (uint32_t i = out->n - (out->n > 0); i-- > 0;) {
    double beat = out->at[i];

    if (!definitely_bigger(out->at[i + 1] - beat,
                           red_at(b, beat)->beat_length / 2)) {
      memmove(out->at + i, out->at + i + 1, (out->n - i - 1) * sizeof *out->at);
      out->n--;
    }
  }
}

// lazer's getSamplesAtTime: the sound of the object at `time`, or of the end
// of the span of the slider running then. the closest object lends its
// normal sound when there is none.
static aoku_sample sample_at(const aoku_beatmap *b, double time) {
  const aoku_object *closest = nullptr;

  for (uint32_t i = 0; i < b->nobjects; i++) {
    const aoku_object *o = &b->objects[i];

    if (fabs(time - o->time) <= 1 && o->kind != AOKU_SLIDER) {
      return o->sample;
    }

    // its nodes are all within the millisecond lazer asks of their index.
    if (o->kind == AOKU_SLIDER && almost_bigger(time, o->time) &&
        almost_bigger(o->end_time, time)) {
      const aoku_slider *s = &b->sliders[o->slider];
      double span = (o->end_time - o->time) / s->spans;
      double node = span > 0 ? rint((time - o->time) / span) : 0;
      uint32_t last = s->nsamples - 1;

      return s->samples[node < 0           ? 0
                        : node >= s->spans ? last
                                           : (uint32_t)node];
    }

    // the one before, or the one after when it is closer.
    if (o->time < time) {
      closest = o;
    }
    else if (closest && o->time - time < time - closest->time) {
      closest = o;
      break;
    }
    else {
      break;
    }
  }

  aoku_sample plain = closest ? closest->sample : (aoku_sample){};

  plain.sounds &= AOKU_SOUND_NORMAL;
  return plain;
}

static bool overlaps(const aoku_beatmap *b, const aoku_object *o, uint32_t i) {
  for (uint32_t j = i > 5 ? i - 5 : 0; j < i; j++) {
    aoku_vec2 d = sub(o->at, b->objects[j].at);

    if (length(d) < (double)b->radius * 2) {
      return true;
    }
  }

  return false;
}

static aoku_vec2 clamp_to_field(aoku_vec2 v, float radius) {
  if (v.y < radius) {
    v.y = radius;
  }
  else if (v.y > AOKU_FIELD_HEIGHT - radius) {
    v.y = AOKU_FIELD_HEIGHT - radius;
  }

  if (v.x < radius) {
    v.x = radius;
  }
  else if (v.x > AOKU_FIELD_WIDTH - radius) {
    v.x = AOKU_FIELD_WIDTH - radius;
  }

  return v;
}

static void place_circles(aoku_beatmap *b, aoku__random *r) {
  constexpr float MAX_BASE_DISTANCE = 333;
  constexpr float DISTANCE_CAP = 380;
  constexpr float TWO_PI = PI * 2;
  aoku_object *o = b->objects;
  float direction = TWO_PI * (float)(aoku__random_double(r) * 1.0f);
  uint32_t last_combo = o[b->nobjects - 1].combo - 1;
  // circles made without a time take the kiai of the start of the song.
  bool kiai = aoku_timing_at(b, 1)->kiai;
  float radius = b->radius;

  for (uint32_t i = 0; i < b->nobjects; i++) {
    aoku_vec2 last = i == 0 ? CENTRE : o[i - 1].at;
    float distance = last_combo == 0 ? radius
                                     : ((float)(o[i].combo - 1) - 0) *
                                           (MAX_BASE_DISTANCE - radius) /
                                           ((float)last_combo - 0) +
                                         radius;

    if (o[i].new_combo) {
      distance *= 1.5f;
    }

    if (kiai) {
      distance *= 1.2f;
    }

    distance = fminf(DISTANCE_CAP, distance);

    // tried until it overlaps none of the five before it, from closer and
    // closer.
    uint32_t tries = 0;

    do {
      if (tries > 0) {
        direction = TWO_PI * (float)(aoku__random_double(r) * 1.0f);
      }

      aoku_vec2 step = {distance * cosf(direction), distance * sinf(direction)};

      step = rotate_away_from_edge(last, step, 0.75f);
      direction = atan2f(step.y, step.x);
      o[i].at = clamp_to_field(add(last, step), radius);
      o[i].end_at = o[i].at;
      tries++;

      if (tries % 10 == 0) {
        distance *= 0.9f;
      }
    } while (distance >= (double)radius * 2 && overlaps(b, &o[i], i));

    if (o[i].last_in_combo) {
      direction = TWO_PI * (float)(aoku__random_double(r) * 1.0f);
    }
    else {
      direction += distance / DISTANCE_CAP *
                   ((float)(aoku__random_double(r) * 1.0f) * TWO_PI - PI);
    }
  }
}

void aoku__target_practice(aoku_beatmap *b, const aoku_mods *m) {
  if (!b->nobjects) {
    return;
  }

  beats t = {};

  defer {
    free(t.at);
  }

  beats_of(b, &t);

  aoku_object *circles = cilo_arena_alloc_array(
    &b->arena, t.n + 1, sizeof *circles, alignof(aoku_object));
  uint32_t group = 0;
  uint32_t previous = 0;

  for (uint32_t i = 0; i < t.n; i++) {
    double time = t.at[i];
    uint32_t combo = 0;

    for (uint32_t j = 0; j < b->nobjects; j++) {
      if (almost_bigger(time, b->objects[j].time)) {
        combo = b->objects[j].combo;
      }
    }

    // the combos of the circles follow those of the objects they fall in,
    // counted again from 0 without gaps.
    bool new_combo = i == 0 || combo != previous;

    if (new_combo && i > 0) {
      group++;
      circles[i - 1].last_in_combo = true;
    }

    aoku_sample sample = sample_at(b, time);

    circles[i] = (aoku_object){
      .time = time,
      .end_time = time,
      .kind = AOKU_CIRCLE,
      .new_combo = new_combo,
      .sounds = sample.sounds,
      .sample = sample,
      .number = new_combo ? 1 : circles[i - 1].number + 1,
      .combo = group + 1,
      .preempt = b->preempt,
      .fade_in = b->fade_in,
    };
    previous = combo;
  }

  if (t.n) {
    circles[t.n - 1].last_in_combo = true;
  }

  aoku__random r;
  double seed = m->values[AOKU_MOD_TP][AOKU_TP_SEED];

  aoku__random_init(&r, isnan(seed) ? 0 : (int32_t)seed);
  b->objects = circles;
  b->nobjects = t.n;

  if (t.n) {
    place_circles(b, &r);
  }
}

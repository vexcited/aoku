#include <aoku/play.h>

#include "convert.h"

#include <math.h>
#include <stdcountof.h>
#include <stdlib.h>
#include <string.h>

// how early a click may be and still be taken for an object, as a miss.
static constexpr double MISS_WINDOW = 400;
// how much wider the area of a slider is once it is followed.
static constexpr float FOLLOW_AREA = 2.4f;
// turns of a spinner past what it asks for that give no bonus yet.
static constexpr uint32_t BONUS_GAP = 2;

static const uint16_t BASE[AOKU_RESULT_COUNT] = {
  [AOKU_RESULT_MEH] = 50,        [AOKU_RESULT_OK] = 100,
  [AOKU_RESULT_GREAT] = 300,     [AOKU_RESULT_TICK_HIT] = 30,
  [AOKU_RESULT_TAIL_HIT] = 150,  [AOKU_RESULT_SPIN] = 10,
  [AOKU_RESULT_SPIN_BONUS] = 50, [AOKU_RESULT_SMALL_TICK_HIT] = 10,
};

// what is judged, for the health it gives: a circle, a spinner or a slider
// itself, or a part of a slider.
typedef aoku_part part;

enum {
  PART_OBJECT = AOKU_PART_OBJECT,
  PART_HEAD = AOKU_PART_HEAD,
  PART_TICK = AOKU_PART_TICK,
  PART_REPEAT = AOKU_PART_REPEAT,
  PART_TAIL = AOKU_PART_TAIL,
};

static bool is_bonus(aoku_result r) {
  return r == AOKU_RESULT_SPIN || r == AOKU_RESULT_SPIN_BONUS;
}

static bool affects_combo(aoku_result r) {
  return r == AOKU_RESULT_MISS || r == AOKU_RESULT_MEH || r == AOKU_RESULT_OK ||
         r == AOKU_RESULT_GREAT || r == AOKU_RESULT_TICK_MISS ||
         r == AOKU_RESULT_TICK_HIT || r == AOKU_RESULT_TAIL_HIT;
}

static bool is_hit(aoku_result r) {
  return r != AOKU_RESULT_NONE && r != AOKU_RESULT_MISS &&
         r != AOKU_RESULT_TICK_MISS && r != AOKU_RESULT_TAIL_MISS &&
         r != AOKU_RESULT_SMALL_TICK_MISS && r != AOKU_RESULT_IGNORE_MISS;
}

static bool affects_accuracy(aoku_result r) {
  return r != AOKU_RESULT_NONE && r != AOKU_RESULT_TAIL_MISS && !is_bonus(r) &&
         r != AOKU_RESULT_IGNORE_MISS && r != AOKU_RESULT_IGNORE_HIT;
}

static bool raises_combo(aoku_result r) {
  return affects_combo(r) && is_hit(r);
}

static bool breaks_combo(aoku_result r) {
  return affects_combo(r) && !is_hit(r);
}

static bool on(const aoku_play *p, aoku_mod mod) {
  return p->map->mods.on & AOKU_MOD_BIT(mod);
}

static double setting(const aoku_play *p, aoku_mod mod, uint8_t which) {
  return p->map->mods.values[mod][which];
}

// classic's sliders: the head a tick, the tail a small one, the slider
// itself judged on how much of it was hit.
static bool classic_sliders(const aoku_play *p) {
  return on(p, AOKU_MOD_CL) &&
         setting(p, AOKU_MOD_CL, AOKU_CL_NO_HEAD_ACCURACY);
}

static inline aoku_vec2 add(aoku_vec2 a, aoku_vec2 b) {
  return (aoku_vec2){a.x + b.x, a.y + b.y};
}

static inline aoku_vec2 sub(aoku_vec2 a, aoku_vec2 b) {
  return (aoku_vec2){a.x - b.x, a.y - b.y};
}

static inline float distance(aoku_vec2 a, aoku_vec2 b) {
  return sqrtf((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y));
}

/* ========================================================================== */
/* the score, as lazer counts it: half for the combo, half for the accuracy,  */
/* out of a million.                                                          */
/* ========================================================================== */

// counts a result where `best` was the most to get.
static void count(aoku_play *p, aoku_result result, aoku_result best) {
  p->counts[result]++;

  if (raises_combo(result)) {
    p->combo++;
  }
  else if (breaks_combo(result)) {
    p->combo = 0;
  }

  p->highest_combo = p->combo > p->highest_combo ? p->combo : p->highest_combo;

  // a tail let go counts for nothing but what it could have been.
  if (affects_accuracy(best)) {
    p->base_max += BASE[best];
    p->judged++;
  }

  if (affects_accuracy(result)) {
    p->base += BASE[result];
  }

  if (is_bonus(result)) {
    p->bonus += BASE[result];
  }
  else if (affects_accuracy(result)) {
    p->combo_portion += BASE[best] * sqrt((double)p->combo);
  }
}

/* ========================================================================== */
/* health, as lazer's osu! health processor drains and fills it, and failing. */
/* ========================================================================== */

typedef enum : uint8_t {
  COMBO_NONE,
  COMBO_GOOD,
  COMBO_PERFECT,
} combo_result;

static double hp_range(const aoku_play *p, double low, double mid,
                       double high) {
  return aoku_difficulty_range(p->map->hp, low, mid, high);
}

// what a result gives, before what its combo adds.
static double health_of(const aoku_play *p, part part, aoku_result result) {
  switch (result) {
    case AOKU_RESULT_SMALL_TICK_MISS:
    case AOKU_RESULT_TICK_MISS:
      return hp_range(p, -0.02, -0.075, -0.14);

    case AOKU_RESULT_MISS:
      return hp_range(p, -0.03, -0.125, -0.2);

    case AOKU_RESULT_SMALL_TICK_HIT:
      return 0.02;

    case AOKU_RESULT_TAIL_HIT:
    case AOKU_RESULT_TICK_HIT:
      return part == PART_TICK ? 0.015 : 0.02;

    case AOKU_RESULT_MEH:
      return 0.002;

    case AOKU_RESULT_OK:
      return 0.011;

    case AOKU_RESULT_GREAT:
      return 0.03;

    case AOKU_RESULT_SPIN:
      return 0.0085;

    case AOKU_RESULT_SPIN_BONUS:
      return 0.01;

    default:
      return 0;
  }
}

static bool classic_health(const aoku_play *p) {
  return on(p, AOKU_MOD_CL) && setting(p, AOKU_MOD_CL, AOKU_CL_HEALTH);
}

static double health_for(aoku_play *p, uint32_t object, part part,
                         aoku_result result) {
  // the health of stable: a multiplier found with the drain, and no combo.
  if (classic_health(p)) {
    double gain = health_of(p, part, result);

    return gain > 0 ? p->hp_multiplier * gain : gain;
  }

  const aoku_object *o = &p->map->objects[object];
  bool top = part == PART_OBJECT;
  uint8_t worst = COMBO_PERFECT;

  if (top && o->new_combo) {
    p->combo_result = COMBO_PERFECT;
  }

  if (result == AOKU_RESULT_TICK_MISS || result == AOKU_RESULT_OK) {
    worst = COMBO_GOOD;
  }
  else if (result == AOKU_RESULT_MEH || result == AOKU_RESULT_MISS) {
    worst = COMBO_NONE;
  }

  if (part == PART_TAIL && !is_hit(result) && worst > COMBO_GOOD) {
    worst = COMBO_GOOD;
  }

  p->combo_result = worst < p->combo_result ? worst : p->combo_result;

  double gain = health_of(p, part, result);

  // the end of a combo gives more the better it went.
  if (top && o->last_in_combo && is_hit(result)) {
    static const double END[] = {0.03, 0.05, 0.07};

    gain += END[p->combo_result];
  }

  return gain;
}

// the periods health does not drain in: from the end of the object before
// a break to the start of the one after it.
static double undrained(const aoku_play *p, double from, double to) {
  const aoku_beatmap *b = p->map;
  double skipped = 0;

  for (uint32_t k = 0; k < b->nbreaks; k++) {
    double start = -INFINITY;
    double end = INFINITY;

    for (uint32_t i = 0; i < b->nobjects; i++) {
      if (b->objects[i].end_time <= b->breaks[k].start) {
        start = b->objects[i].end_time;
      }
    }

    for (uint32_t i = 0; i < b->nobjects; i++) {
      if (b->objects[i].time >= b->breaks[k].end) {
        end = b->objects[i].time;
        break;
      }
    }

    double a = start > from ? start : from;
    double z = end < to ? end : to;

    skipped += z > a ? z - a : 0;
  }

  return skipped;
}

static void drain_to(aoku_play *p, double time) {
  const aoku_beatmap *b = p->map;
  double start = b->nobjects ? b->objects[0].time : 0;
  double from = fmin(fmax(p->drained_to, start), p->drain_end);
  double to = fmin(fmax(time, start), p->drain_end);

  if (time <= p->drained_to) {
    return;
  }

  p->drained_to = time;

  if (to > from) {
    p->health -= p->drain * (to - from - undrained(p, from, to));
    p->health = p->health < 0 ? 0 : p->health;
  }
}

static bool relevant(aoku_result r) {
  return affects_accuracy(r) || affects_combo(r);
}

// the conditions lazer fails a play on, health running out and those of the
// mods.
static bool fails(const aoku_play *p, part part, aoku_result result,
                  aoku_result best) {
  bool missed = affects_combo(result) && !is_hit(result);

  if (!is_bonus(best) && result != AOKU_RESULT_IGNORE_HIT && p->health < 1e-7) {
    return true;
  }

  if (on(p, AOKU_MOD_SD) &&
      (missed || (setting(p, AOKU_MOD_SD, AOKU_SD_TAIL) && part == PART_TAIL &&
                  !is_hit(result)))) {
    return true;
  }

  if (on(p, AOKU_MOD_PF) && (relevant(best) || relevant(result)) &&
      result != best) {
    return true;
  }

  return on(p, AOKU_MOD_TP) && missed;
}

// a fail, unless a mod saves the play from it: no fail and cinema do, easy
// does while it has lives.
static void fail(aoku_play *p, double time) {
  static const aoku_mod SAVERS[] = {AOKU_MOD_EZ, AOKU_MOD_NF, AOKU_MOD_CN};

  if (p->failed) {
    return;
  }

  for (size_t i = 0; i < countof(SAVERS); i++) {
    if (!on(p, SAVERS[i])) {
      continue;
    }

    if (SAVERS[i] != AOKU_MOD_EZ) {
      return;
    }

    if (p->lives) {
      p->health = 1;
      p->lives--;
      return;
    }
  }

  p->failed = true;
  p->failed_time = time;
  p->restart =
    (on(p, AOKU_MOD_SD) && setting(p, AOKU_MOD_SD, AOKU_SD_RESTART)) ||
    (on(p, AOKU_MOD_PF) && setting(p, AOKU_MOD_PF, AOKU_PF_RESTART)) ||
    (on(p, AOKU_MOD_AC) && setting(p, AOKU_MOD_AC, AOKU_AC_RESTART));
}

static void judge(aoku_play *p, uint32_t object, part part, aoku_result result,
                  aoku_result best, double time, double offset, aoku_vec2 at) {
  // once failed, nothing counts.
  if (!p->failed) {
    drain_to(p, time);
    p->health += health_for(p, object, part, result);
    p->health = p->health < 0 ? 0 : p->health > 1 ? 1 : p->health;

    bool failing = fails(p, part, result, best);

    if (failing) {
      fail(p, time);
    }

    count(p, result, best);

    if (!failing && on(p, AOKU_MOD_AC)) {
      // the accuracy so far, or the best it can still end at.
      double accuracy =
        setting(p, AOKU_MOD_AC, AOKU_AC_MODE) == 0 && p->base_all > 0
          ? aoku_play_accuracy_most(p)
          : aoku_play_accuracy(p);

      if (accuracy < setting(p, AOKU_MOD_AC, AOKU_AC_MINIMUM)) {
        fail(p, time);
      }
    }
  }

  if (p->njudgements < countof(p->judgements)) {
    const aoku_object *o = &p->map->objects[object];
    uint32_t span = 0;
    uint32_t node = 0;

    if (part == PART_REPEAT) {
      const aoku_slider *s = &p->map->sliders[o->slider];

      span = p->map->nodes[s->nodes + p->states[object].node].span;
    }

    if (o->kind == AOKU_SLIDER && part == PART_TAIL) {
      node = p->map->sliders[o->slider].nnodes - 1;
    }
    else if (o->kind == AOKU_SLIDER && part != PART_HEAD) {
      node = p->states[object].node;
    }
    else if (o->kind == AOKU_SPINNER && part == PART_TICK) {
      node = p->states[object].spins;
    }

    const aoku_state *st = &p->states[object];
    bool circle =
      part == PART_HEAD || (part == PART_OBJECT && o->kind == AOKU_CIRCLE);

    p->judgements[p->njudgements++] = (aoku_judgement){
      .part = part,
      .span = span,
      .node = node,
      .time = time,
      .offset = offset,
      .at = at,
      .object = object,
      .result = result,
      .health = p->health,
      .whole =
        part == PART_OBJECT && p->map->objects[object].kind == AOKU_SLIDER,
      .pressed = {st->press.x - at.x, st->press.y - at.y},
      .has_pressed = circle && st->pressed,
    };
  }
}

double aoku_play_accuracy(const aoku_play *p) {
  return p->base_max > 0 ? p->base / p->base_max : 1;
}

double aoku_play_accuracy_least(const aoku_play *p) {
  return p->base_all > 0 ? p->base / p->base_all : 0;
}

double aoku_play_accuracy_most(const aoku_play *p) {
  return p->base_all > 0 ? (p->base + (p->base_all - p->base_max)) / p->base_all
                         : 1;
}

uint64_t aoku_play_score_without_mods(const aoku_play *p) {
  double accuracy = aoku_play_accuracy(p);
  double combo =
    p->combo_portion_max > 0 ? p->combo_portion / p->combo_portion_max : 1;
  double progress = p->judged_max ? (double)p->judged / p->judged_max : 1;

  // .NET's Math.Round, to the even.
  return (uint64_t)rint(500000 * accuracy * combo +
                        500000 * pow(accuracy, 5) * progress + p->bonus);
}

uint64_t aoku_play_score(const aoku_play *p) {
  return (uint64_t)rint((double)aoku_play_score_without_mods(p) *
                        p->multiplier);
}

aoku_rank aoku_play_rank(const aoku_play *p) {
  double accuracy = aoku_play_accuracy(p);
  bool missed = p->counts[AOKU_RESULT_MISS];
  aoku_rank rank = accuracy == 1      ? AOKU_RANK_X
                   : accuracy >= 0.95 ? AOKU_RANK_S
                   : accuracy >= 0.9  ? AOKU_RANK_A
                   : accuracy >= 0.8  ? AOKU_RANK_B
                   : accuracy >= 0.7  ? AOKU_RANK_C
                                      : AOKU_RANK_D;

  if (p->failed) {
    return AOKU_RANK_F;
  }

  if (missed && (rank == AOKU_RANK_X || rank == AOKU_RANK_S)) {
    rank = AOKU_RANK_A;
  }

  if (on(p, AOKU_MOD_HD) || on(p, AOKU_MOD_FL)) {
    rank = rank == AOKU_RANK_X   ? AOKU_RANK_XH
           : rank == AOKU_RANK_S ? AOKU_RANK_SH
                                 : rank;
  }

  return rank;
}

const char *aoku_rank_name(aoku_rank r) {
  static const char *const NAMES[] = {"F", "D",  "C", "B", "A",
                                      "S", "SH", "X", "XH"};

  return NAMES[r + 1];
}

bool aoku_play_over(const aoku_play *p) {
  return p->first >= p->map->nobjects;
}

/* ========================================================================== */
/* objects, where the mods put them.                                          */
/* ========================================================================== */

aoku_vec2 aoku_play_position(const aoku_play *p, uint32_t object) {
  const aoku_object *o = &p->map->objects[object];
  float stack = aoku_stack_offset(p->map, o);

  if (p->states && p->states[object].moving) {
    return p->states[object].moved;
  }

  return (aoku_vec2){o->at.x + stack, o->at.y + stack};
}

static double ease_out_sine(double t) {
  return sin(t * M_PI / 2);
}

static double ease_in_out_sine(double t) {
  return 0.5 - cos(M_PI * t) / 2;
}

static double progress(double time, double from, double length) {
  double t = length > 0 ? (time - from) / length : 1;

  return t < 0 ? 0 : t > 1 ? 1 : t;
}

// where wiggle has an object at `time`, from `origin`: a move every 100 ms
// to a random spot, as long as it shows and then as long as it lasts.
static aoku_vec2 wiggle(const aoku_play *p, const aoku_object *o,
                        aoku_vec2 origin, double time, bool lasting) {
  constexpr double STEP = 100;
  double strength = setting(p, AOKU_MOD_WG, AOKU_WG_STRENGTH);
  aoku__random r;
  aoku_vec2 at = origin;

  aoku__random_init(&r, (int32_t)o->time);

  for (int pass = 0; pass < (lasting ? 2 : 1); pass++) {
    double from = pass ? o->time : o->time - o->preempt;
    int32_t count = pass ? (int32_t)((o->end_time - o->time) / STEP)
                         : (int32_t)o->preempt / (int32_t)STEP;

    for (int32_t i = 0; i < count; i++) {
      double start = from + i * STEP;
      float angle = (float)(aoku__random_double(&r) * 2 * M_PI);
      float size = (float)(aoku__random_double(&r) * strength * 7);
      aoku_vec2 to = {(float)(size * cos(angle) + origin.x),
                      (float)(size * sin(angle) + origin.y)};

      if (time < start) {
        return at;
      }

      float t = (float)progress(time, start, STEP);

      at = (aoku_vec2){at.x + (to.x - at.x) * t, at.y + (to.y - at.y) * t};

      if (t < 1) {
        return at;
      }

      at = to;
    }
  }

  return at;
}

// depth's camera, over the middle of the playfield, and how far away an
// object is for it to look `scale` times its size.
static constexpr float CAMERA_Z = -200;

static float depth_scale(float z) {
  return -CAMERA_Z / fmaxf(1, z - CAMERA_Z);
}

// how far an object of depth is at `time`: coming at a steady speed, a
// slider slowing down before its time not to grow past half its size again.
static float depth(const aoku_play *p, const aoku_object *o, double time) {
  float max = (float)setting(p, AOKU_MOD_DP, AOKU_DP_DEPTH);
  float slider_min = -CAMERA_Z / 1.5f + CAMERA_Z;
  double speed = max / o->preempt;
  double appear = o->time - o->preempt;

  if (o->kind != AOKU_SLIDER ||
      max - (float)((fmax(o->end_time, appear) - appear) * speed) >
        slider_min) {
    return max - (float)((fmax(time, appear) - appear) * speed);
  }

  double after = o->end_time - o->time + 500;
  double slow = fmin(-slider_min / after, speed);
  double slowing = o->preempt * 0.2;
  float distance = (float)(slowing * (speed + slow) * 0.5);

  if (time < o->time - slowing) {
    float full = distance + (float)(speed * (o->preempt - slowing));

    return full - (float)((fmax(time, appear) - appear) * speed);
  }

  if (time < o->time) {
    double t = time - (o->time - slowing);
    double deceleration = (slow - speed) / slowing;

    return distance - (float)(speed * t + deceleration * t * t * 0.5);
  }

  return -(float)((fmin(time, o->time + after) - o->time) * slow);
}

aoku_place aoku_play_place(const aoku_play *p, uint32_t object, double time,
                           bool head) {
  const aoku_object *o = &p->map->objects[object];
  aoku_place place = {aoku_play_position(p, object), 1, 1, 0};
  // the first object is left as it is by the mods that hide it in a way.
  bool first = p->first_visible && object == 0;
  double appear = o->time - o->preempt;
  bool body = o->kind != AOKU_SPINNER;

  if (on(p, AOKU_MOD_WG)) {
    aoku_vec2 origin = place.at;

    place.at = wiggle(p, o, origin, time, o->kind != AOKU_CIRCLE);

    // the head of a slider wiggles in it, the same again.
    if (head && o->kind == AOKU_SLIDER) {
      aoku_vec2 own = wiggle(p, o, (aoku_vec2){}, time, false);

      place.at = add(place.at, own);
    }
  }

  if (on(p, AOKU_MOD_TR) && p->thetas) {
    float theta = p->thetas[object];
    float distance = (float)(o->preempt - o->fade_in) / 2;
    float left =
      1 - (float)ease_in_out_sine(progress(time, appear - 1, o->preempt + 1));

    place.at.x += cosf(theta) * distance * left;
    place.at.y += sinf(theta) * distance * left;
  }

  if (on(p, AOKU_MOD_DP) && body) {
    float scale = depth_scale(depth(p, o, time));
    aoku_vec2 at = aoku_play_position(p, object);

    place.at = (aoku_vec2){
      (at.x - AOKU_FIELD_WIDTH / 2) * scale + AOKU_FIELD_WIDTH / 2,
      (at.y - AOKU_FIELD_HEIGHT / 2) * scale + AOKU_FIELD_HEIGHT / 2};
    place.scale_x = place.scale_y = scale;
  }

  if (first || !body) {
    return place;
  }

  double t = progress(time, appear, o->preempt);

  // target practice's circles grow from half their size.
  if (on(p, AOKU_MOD_TP) && o->kind == AOKU_CIRCLE) {
    place.scale_x = place.scale_y = (float)(0.5 + 0.5 * t);
  }

  if (on(p, AOKU_MOD_GR) || on(p, AOKU_MOD_DF)) {
    double from = on(p, AOKU_MOD_GR) ? setting(p, AOKU_MOD_GR, AOKU_GR_SCALE)
                                     : setting(p, AOKU_MOD_DF, AOKU_DF_SCALE);
    float scale = (float)(from + (1 - from) * ease_out_sine(t));

    place.scale_x = place.scale_y = scale;
  }

  if (on(p, AOKU_MOD_SI)) {
    float e = (float)ease_in_out_sine(t);

    // a slider grows from nothing, a circle and the head of one turn in from
    // a line twice as wide.
    if (o->kind == AOKU_SLIDER) {
      place.scale_x = place.scale_y = e;
    }

    if (o->kind == AOKU_CIRCLE || head) {
      place.scale_x *= 2 + (1 - 2) * e;
      place.scale_y *= e;
      place.rotation = (float)(2 * M_PI) * (1 - e);
    }
  }

  return place;
}

// whether the cursor is on the circle of an object, or of a slider's head.
static bool hovered(const aoku_play *p, uint32_t i, double time) {
  aoku_place place = aoku_play_place(p, i, time, true);
  float radius = p->map->radius;

  if (place.scale_x == 1 && place.scale_y == 1 && place.rotation == 0) {
    return distance(p->cursor, place.at) <= radius;
  }

  if (place.scale_x <= 0 || place.scale_y <= 0) {
    return false;
  }

  aoku_vec2 d = sub(p->cursor, place.at);
  float c = cosf(-place.rotation);
  float s = sinf(-place.rotation);
  float x = (d.x * c - d.y * s) / place.scale_x;
  float y = (d.x * s + d.y * c) / place.scale_y;

  return x * x + y * y <= radius * radius;
}

aoku_vec2 aoku_play_ball(const aoku_play *p, uint32_t object, double time) {
  const aoku_beatmap *b = p->map;
  const aoku_object *o = &b->objects[object];
  aoku_place place = aoku_play_place(p, object, time, false);

  if (o->kind != AOKU_SLIDER) {
    return place.at;
  }

  const aoku_slider *s = &b->sliders[o->slider];
  aoku_vec2 along = aoku_slider_at(b, s, aoku_slider_progress(o, s, time));

  // the path grows with the slider.
  return (aoku_vec2){place.at.x + along.x * place.scale_x,
                     place.at.y + along.y * place.scale_y};
}

static void finish(aoku_play *p, uint32_t i, double time) {
  aoku_state *st = &p->states[i];

  st->done = true;
  st->done_time = time;

  if (st->tracking) {
    st->track_time = time;
  }

  st->tracking = false;
}

static aoku_vec2 tail_at(const aoku_play *p, uint32_t i) {
  const aoku_object *o = &p->map->objects[i];
  const aoku_slider *s = &p->map->sliders[o->slider];

  aoku_place place = aoku_play_place(p, i, o->end_time, false);
  aoku_vec2 along = aoku_slider_at(p->map, s, s->spans % 2);

  return (aoku_vec2){place.at.x + along.x * place.scale_x,
                     place.at.y + along.y * place.scale_y};
}

// whether a slider is followed at `time`: a key is held and the cursor is on
// its ball. once followed, the area to stay in is wider. it grows with the
// slider, lazer looking in the slider's own space.
static bool track(aoku_play *p, uint32_t i, double time) {
  aoku_state *st = &p->states[i];
  float reach = p->map->radius * (st->tracking ? FOLLOW_AREA : 1) *
                aoku_play_place(p, i, time, false).scale_x;
  bool was = st->tracking;

  st->tracking =
    p->keys && distance(p->cursor, aoku_play_ball(p, i, time)) <= reach;

  if (was != st->tracking) {
    st->track_time = time;
  }

  // strict tracking misses the tail as soon as a started slider is let go.
  if (was && !st->tracking && on(p, AOKU_MOD_ST) && !st->tail_judged &&
      time >= p->map->objects[i].time) {
    st->tail_judged = true;
    judge(p, i, PART_TAIL, AOKU_RESULT_TICK_MISS, AOKU_RESULT_TAIL_HIT, time, 0,
          tail_at(p, i));
  }

  return st->tracking;
}

// what a slider itself gets once all of it was judged: with classic's
// sliders, a result for how much of it was hit. otherwise nothing that is
// scored, a hit if anything of it was.
static void slider_end(aoku_play *p, uint32_t i) {
  const aoku_beatmap *b = p->map;
  const aoku_object *o = &b->objects[i];
  aoku_state *st = &p->states[i];
  uint32_t total = 1 + b->sliders[o->slider].nnodes;
  uint32_t hit = st->nodes_hit + is_hit(st->result);
  aoku_result result;

  if (classic_sliders(p)) {
    result = hit == total                 ? AOKU_RESULT_GREAT
             : hit == 0                   ? AOKU_RESULT_MISS
             : (double)hit / total >= 0.5 ? AOKU_RESULT_OK
                                          : AOKU_RESULT_MEH;
    judge(p, i, PART_OBJECT, result, AOKU_RESULT_GREAT, o->end_time, 0,
          aoku_play_ball(p, i, o->end_time));
  }
  else {
    result = hit ? AOKU_RESULT_IGNORE_HIT : AOKU_RESULT_IGNORE_MISS;
    judge(p, i, PART_OBJECT, result, AOKU_RESULT_IGNORE_HIT, o->end_time, 0,
          aoku_play_ball(p, i, o->end_time));
  }

  finish(p, i, o->end_time);
}

// judges what a slider has to be judged on up to `time`. nothing is until its
// head was, so a head hit late settles the ticks that passed meanwhile.
static void slider(aoku_play *p, uint32_t i, double time) {
  const aoku_beatmap *b = p->map;
  const aoku_object *o = &b->objects[i];
  const aoku_slider *s = &b->sliders[o->slider];
  aoku_state *st = &p->states[i];
  bool classic = classic_sliders(p);

  if (st->done || st->result == AOKU_RESULT_NONE) {
    return;
  }

  while (st->node < s->nnodes) {
    const aoku_node *node = &b->nodes[s->nodes + st->node];
    aoku_vec2 at = aoku_play_place(p, i, node->time, false).at;
    aoku_vec2 along = aoku_slider_at(b, s, node->progress);
    aoku_result hit_as =
      classic ? AOKU_RESULT_SMALL_TICK_HIT : AOKU_RESULT_TAIL_HIT;
    // strict tracking's tail is missed as a tick, and breaks the combo.
    aoku_result miss_as = classic              ? AOKU_RESULT_SMALL_TICK_MISS
                          : on(p, AOKU_MOD_ST) ? AOKU_RESULT_TICK_MISS
                                               : AOKU_RESULT_TAIL_MISS;

    at.x += along.x;
    at.y += along.y;

    if (node->kind == AOKU_NODE_TAIL) {
      // followed at any time from the leniency on is enough.
      if (st->tail_judged) {}
      else if (time >= o->end_time) {
        bool hit = track(p, i, o->end_time);

        if (!st->tail_judged) {
          judge(p, i, PART_TAIL, hit ? hit_as : miss_as, hit_as, o->end_time, 0,
                at);
          st->nodes_hit += hit;
          st->tail_hit = hit;
        }
      }
      else if (time >= node->time && track(p, i, time)) {
        judge(p, i, PART_TAIL, hit_as, hit_as, time, 0, at);
        st->nodes_hit++;
        st->tail_hit = true;
      }
      else {
        break;
      }

      st->tail_judged = true;
      st->node++;
      break;
    }

    if (node->time > time) {
      break;
    }

    double when = node->time > st->result_time ? node->time : st->result_time;
    bool hit = track(p, i, when);

    judge(p, i, node->kind == AOKU_NODE_REPEAT ? PART_REPEAT : PART_TICK,
          hit ? AOKU_RESULT_TICK_HIT : AOKU_RESULT_TICK_MISS,
          AOKU_RESULT_TICK_HIT, when, 0, at);
    st->nodes_hit += hit;
    st->node++;
  }

  if (st->node >= s->nnodes) {
    if (time >= o->end_time) {
      slider_end(p, i);
    }

    return;
  }

  if (time >= o->time && time <= o->end_time) {
    track(p, i, time);
  }
}

static void head(aoku_play *p, uint32_t i, aoku_result result, double time,
                 double offset) {
  aoku_state *st = &p->states[i];
  bool slider = p->map->objects[i].kind == AOKU_SLIDER;
  aoku_result best = AOKU_RESULT_GREAT;

  // classic's heads are ticks, hit in any window.
  if (slider && classic_sliders(p)) {
    result = is_hit(result) ? AOKU_RESULT_TICK_HIT : AOKU_RESULT_TICK_MISS;
    best = AOKU_RESULT_TICK_HIT;
  }

  st->result = result;
  st->result_time = time;
  judge(p, i, slider ? PART_HEAD : PART_OBJECT, result, best, time, offset,
        aoku_play_place(p, i, time, true).at);

  if (!slider) {
    finish(p, i, time);
  }
}

// counts the turns a spinner made, each a tick and those past what it asks
// a bonus.
static void spun(aoku_play *p, uint32_t i, double time) {
  const aoku_object *o = &p->map->objects[i];
  aoku_state *st = &p->states[i];

  for (uint32_t spins = (uint32_t)(st->spin / (2 * M_PI)); st->spins < spins;
       st->spins++) {
    uint32_t turn = st->spins + 1;

    if (turn >= st->spins_required && !st->cleared) {
      st->cleared = true;
      st->cleared_time = time;
    }

    if (turn <= st->spins_required + BONUS_GAP) {
      judge(p, i, PART_TICK, AOKU_RESULT_SPIN, AOKU_RESULT_SPIN, time, 0,
            o->at);
    }
    else if (turn <= st->spins_required + BONUS_GAP + st->spins_bonus) {
      judge(p, i, PART_TICK, AOKU_RESULT_SPIN_BONUS, AOKU_RESULT_SPIN_BONUS,
            time, 0, o->at);
    }
  }
}

static void spinner_end(aoku_play *p, uint32_t i) {
  const aoku_object *o = &p->map->objects[i];
  aoku_state *st = &p->states[i];
  double progress =
    st->spins_required ? st->spin / (2 * M_PI) / st->spins_required : 1;
  aoku_result result = progress >= 1     ? AOKU_RESULT_GREAT
                       : progress > 0.9  ? AOKU_RESULT_OK
                       : progress > 0.75 ? AOKU_RESULT_MEH
                                         : AOKU_RESULT_MISS;

  st->result = result;
  st->result_time = o->end_time;
  judge(p, i, PART_OBJECT, result, AOKU_RESULT_GREAT, o->end_time, 0, o->at);
  finish(p, i, o->end_time);
}

static void advance(aoku_play *p, double time) {
  const aoku_beatmap *b = p->map;

  if (time < p->time) {
    return;
  }

  for (uint32_t i = p->first; i < b->nobjects && b->objects[i].time <= time;
       i++) {
    const aoku_object *o = &b->objects[i];
    aoku_state *st = &p->states[i];

    if (st->done) {
      continue;
    }

    if (o->kind == AOKU_SPINNER) {
      if (time >= o->end_time) {
        spinner_end(p, i);
      }

      continue;
    }

    // nobody clicked it in time.
    if (st->result == AOKU_RESULT_NONE && time > o->time + b->meh) {
      head(p, i, AOKU_RESULT_MISS, o->time + b->meh, 0);
    }

    if (o->kind == AOKU_SLIDER) {
      slider(p, i, time);
    }
  }

  while (p->first < b->nobjects && p->states[p->first].done) {
    p->first++;
  }

  drain_to(p, time);
  p->time = time;
}

// alternate and single tap take no press outside of gameplay: before the
// first object can be hit, and in breaks until the next one can.
static bool resting(const aoku_play *p, double time) {
  const aoku_beatmap *b = p->map;

  if (!b->nobjects) {
    return true;
  }

  // the earliest a hit counts, a spinner having no window.
  const aoku_object *o = b->objects;
  double first = o->time - (o->kind == AOKU_SPINNER ? 0 : b->meh) - 1;

  if (time <= first) {
    return true;
  }

  for (uint32_t k = 0; k < b->nbreaks; k++) {
    for (uint32_t i = 0; i < b->nobjects; i++) {
      o = &b->objects[i];

      if (o->time >= b->breaks[k].end) {
        double end = o->time - (o->kind == AOKU_SPINNER ? 0 : b->meh) - 1;

        if (time >= b->breaks[k].start && time <= end) {
          return true;
        }

        break;
      }
    }
  }

  return false;
}

// whether alternate or single tap let a press through.
static bool allowed(aoku_play *p, double time, uint32_t key) {
  bool alternate = on(p, AOKU_MOD_AL);

  if (!alternate && !on(p, AOKU_MOD_SG)) {
    return true;
  }

  if (resting(p, time)) {
    p->last_key = 0;
    return true;
  }

  if (alternate ? p->last_key != key : !p->last_key || p->last_key == key) {
    p->last_key = (uint8_t)key;
    return true;
  }

  p->refused_time = time;
  return false;
}

static void shake(aoku_play *p, uint32_t i, double time) {
  if (p->njudgements < countof(p->judgements)) {
    p->judgements[p->njudgements++] = (aoku_judgement){
      .time = time,
      .at = aoku_play_place(p, i, time, true).at,
      .object = i,
      .shake = true,
      .health = p->health,
    };
  }
}

static aoku_result result_for(const aoku_beatmap *b, double offset) {
  double off = fabs(offset);

  return off <= b->great ? AOKU_RESULT_GREAT
         : off <= b->ok  ? AOKU_RESULT_OK
         : off <= b->meh ? AOKU_RESULT_MEH
                         : AOKU_RESULT_MISS;
}

// classic's note lock, stable's: an object is hit only once those that end
// before it are judged, and within 400 ms of its time.
static void press_classic(aoku_play *p, uint32_t i, double time) {
  const aoku_beatmap *b = p->map;
  const aoku_object *o = &b->objects[i];
  double offset = time - o->time;
  double range = MISS_WINDOW - (on(p, AOKU_MOD_AP) ? 200 : 0);

  // a click on a stack goes to its top, unjudged.
  if (i > 0 && b->objects[i - 1].stack > 0 && !p->states[i - 1].done &&
      time >= b->objects[i - 1].time - b->objects[i - 1].preempt) {
    return;
  }

  if (fabs(offset) > MISS_WINDOW) {
    shake(p, i, time);
    return;
  }

  for (uint32_t j = p->first; j < i; j++) {
    if (!p->states[j].done && b->objects[j].end_time + 3 < o->time) {
      shake(p, i, time);
      return;
    }
  }

  if (fabs(offset) < range) {
    head(p, i, result_for(b, offset), time, offset);
  }
  else {
    shake(p, i, time);
  }
}

static void press(aoku_play *p, double time, uint32_t key) {
  const aoku_beatmap *b = p->map;
  bool classic =
    on(p, AOKU_MOD_CL) && setting(p, AOKU_MOD_CL, AOKU_CL_NOTE_LOCK);
  bool frozen = on(p, AOKU_MOD_FR);

  advance(p, time);
  time = p->time;
  p->keys |= key;

  // a refused press still holds a slider, it only hits nothing.
  if (!allowed(p, time, key)) {
    return;
  }

  // every circle that shows keeps the press nearest to it, as lazer's
  // HitReceptor does, hovered or not.
  for (uint32_t i = p->first; i < b->nobjects; i++) {
    const aoku_object *o = &b->objects[i];
    aoku_state *st = &p->states[i];
    double offset = time - o->time;

    if (offset < -MISS_WINDOW && offset < -o->preempt) {
      break;
    }

    if (o->kind == AOKU_SPINNER || offset < -o->preempt ||
        st->result != AOKU_RESULT_NONE) {
      continue;
    }

    aoku_vec2 at = aoku_play_place(p, i, time, true).at;
    float near = hypotf(p->cursor.x - at.x, p->cursor.y - at.y);
    float was = hypotf(st->press.x - at.x, st->press.y - at.y);

    if (!st->pressed || near < was) {
      st->press = p->cursor;
      st->pressed = true;
    }
  }

  // the earliest object under the cursor that can take the click takes it.
  for (uint32_t i = p->first; i < b->nobjects; i++) {
    const aoku_object *o = &b->objects[i];
    aoku_state *st = &p->states[i];
    double offset = time - o->time;

    // objects that do not show yet take no click. freeze frame shows some
    // far ahead.
    if (offset < -MISS_WINDOW && offset < -o->preempt && !frozen) {
      break;
    }

    if (o->kind == AOKU_SPINNER || offset < -o->preempt ||
        !hovered(p, i, time)) {
      continue;
    }

    // with classic's note lock, a slider takes the clicks on its head until
    // all of it was judged.
    if (st->result != AOKU_RESULT_NONE) {
      if (classic && !st->done) {
        break;
      }

      continue;
    }

    if (classic) {
      press_classic(p, i, time);
      break;
    }

    // an object waits its turn: the one before it must have been judged, or
    // its time must have come.
    bool blocked = false;

    for (uint32_t j = i; j-- > p->first;) {
      if (b->objects[j].kind == AOKU_SPINNER || b->objects[j].time >= o->time) {
        continue;
      }

      blocked =
        p->states[j].result == AOKU_RESULT_NONE && time < b->objects[j].time;
      break;
    }

    if (blocked) {
      shake(p, i, time);
      continue;
    }

    // too early to be meant for it.
    if (offset < -MISS_WINDOW) {
      continue;
    }

    head(p, i, result_for(b, offset), time, offset);

    // what was skipped to get to it is missed.
    for (uint32_t j = p->first; j < i; j++) {
      if (b->objects[j].kind != AOKU_SPINNER &&
          p->states[j].result == AOKU_RESULT_NONE &&
          b->objects[j].time < o->time) {
        head(p, j, AOKU_RESULT_MISS, time, 0);
      }
    }

    break;
  }

  // a head that was just judged lets its slider be followed from now.
  for (uint32_t i = p->first;
       i < b->nobjects && b->objects[i].time <= time + MISS_WINDOW; i++) {
    if (b->objects[i].kind == AOKU_SLIDER) {
      slider(p, i, time);
    }
  }

  while (p->first < b->nobjects && p->states[p->first].done) {
    p->first++;
  }
}

static void release(aoku_play *p, double time, uint32_t key) {
  advance(p, time);
  p->keys &= ~key;
}

static void move(aoku_play *p, double time, aoku_vec2 at) {
  const aoku_beatmap *b = p->map;
  // spun out turns spinners on its own, the cursor turning them too.
  bool spun_out = on(p, AOKU_MOD_SO);

  advance(p, time);
  time = p->time;

  for (uint32_t i = p->first; i < b->nobjects && b->objects[i].time <= time;
       i++) {
    const aoku_object *o = &b->objects[i];
    aoku_state *st = &p->states[i];

    if (o->kind != AOKU_SPINNER || st->done) {
      continue;
    }

    float angle = atan2f(at.y - o->at.y, at.x - o->at.x);

    // turning counts while a key is held, whichever way it goes.
    if (st->has_angle && (p->keys || spun_out)) {
      float delta = angle - st->angle;

      delta = delta > (float)M_PI    ? delta - 2 * (float)M_PI
              : delta < -(float)M_PI ? delta + 2 * (float)M_PI
                                     : delta;
      st->spin += fabsf(delta);
      spun(p, i, time);
    }

    st->angle = angle;
    st->has_angle = true;
  }

  p->cursor = at;
}

/* ========================================================================== */
/* the mods that act each frame.                                              */
/* ========================================================================== */

static double damp(double current, double target, double half, double elapsed) {
  return target + (current - target) * pow(0.5, elapsed / half);
}

// magnetised pulls objects to the cursor, repel pushes them away.
static void pull(aoku_play *p, double time, double elapsed) {
  const aoku_beatmap *b = p->map;
  bool magnet = on(p, AOKU_MOD_MG);
  double strength = magnet ? setting(p, AOKU_MOD_MG, AOKU_MG_STRENGTH)
                           : setting(p, AOKU_MOD_RP, AOKU_RP_STRENGTH);
  aoku_vec2 cursor = p->cursor;

  for (uint32_t i = p->first; i < b->nobjects; i++) {
    const aoku_object *o = &b->objects[i];
    aoku_state *st = &p->states[i];

    if (o->time - o->preempt > time) {
      break;
    }

    if (o->kind == AOKU_SPINNER || st->done) {
      continue;
    }

    if (!st->moving) {
      st->moved = aoku_play_position(p, i);
      st->moving = true;
    }

    aoku_vec2 to = cursor;
    double half = 3000 + (40 - 3000) * strength;

    if (!magnet) {
      to = (aoku_vec2){2 * st->moved.x - cursor.x, 2 * st->moved.y - cursor.y};
      to.x = to.x < 0 ? 0 : to.x > AOKU_FIELD_WIDTH ? AOKU_FIELD_WIDTH : to.x;
      to.y = to.y < 0 ? 0 : to.y > AOKU_FIELD_HEIGHT ? AOKU_FIELD_HEIGHT : to.y;

      if (o->kind == AOKU_SLIDER) {
        aoku__bounds r = aoku__movement(b, &b->sliders[o->slider]);
        float right = r.left + r.width;
        float bottom = r.top + r.height;

        to.x = to.x < r.left ? r.left : to.x > right ? right : to.x;
        to.y = to.y < r.top ? r.top : to.y > bottom ? bottom : to.y;
      }

      half = distance(st->moved, cursor) / (0.04 * strength + 0.04);
    }

    // a slider whose head was judged brings its ball instead.
    if (o->kind == AOKU_SLIDER && st->result != AOKU_RESULT_NONE) {
      const aoku_slider *s = &b->sliders[o->slider];

      to = sub(to, aoku_slider_at(b, s, aoku_slider_progress(o, s, time)));
    }

    st->moved = (aoku_vec2){(float)damp(st->moved.x, to.x, half, elapsed),
                            (float)damp(st->moved.y, to.y, half, elapsed)};
  }
}

static void spin_out(aoku_play *p, double from, double time) {
  const aoku_beatmap *b = p->map;

  for (uint32_t i = p->first; i < b->nobjects && b->objects[i].time <= time;
       i++) {
    const aoku_object *o = &b->objects[i];
    aoku_state *st = &p->states[i];
    double start = from > o->time ? from : o->time;
    double end = time < o->end_time ? time : o->end_time;

    if (o->kind != AOKU_SPINNER || st->done || end <= start) {
      continue;
    }

    // a hundredth more than it asks, so it surely clears.
    st->spin += 2 * M_PI * 1.01 * st->spins_required / (o->end_time - o->time) *
                (end - start);
    spun(p, i, time);
  }
}

static void relax_key(aoku_play *p, double time, bool down) {
  if (p->relax_down == down) {
    return;
  }

  p->relax_down = down;
  p->relax_time = time;
  release(p, time, AOKU_KEY_LEFT | AOKU_KEY_RIGHT);

  if (down) {
    press(p, time, p->relax_left ? AOKU_KEY_LEFT : AOKU_KEY_RIGHT);
    p->relax_left = !p->relax_left;
  }
}

// relax presses for the player: on a circle under the cursor once it can be
// hit, held on a followed slider and on a spinner, alternating.
static void relax(aoku_play *p, double time) {
  constexpr double LENIENCY = 12;
  constexpr double KEY_UP = 50;
  const aoku_beatmap *b = p->map;
  bool hold = false;
  bool hit = false;

  for (uint32_t i = p->first; i < b->nobjects; i++) {
    const aoku_object *o = &b->objects[i];
    const aoku_state *st = &p->states[i];

    if (time < o->time - LENIENCY) {
      break;
    }

    if (st->done || (o->kind != AOKU_CIRCLE && time > o->end_time)) {
      continue;
    }

    if (o->kind != AOKU_SPINNER && st->result == AOKU_RESULT_NONE &&
        hovered(p, i, time)) {
      hit |= time - o->time <= b->meh;
    }

    if (o->kind == AOKU_SLIDER) {
      float reach = b->radius * (st->tracking ? FOLLOW_AREA : 1);

      hold |= distance(p->cursor, aoku_play_ball(p, i, time)) <= reach;
    }
    else if (o->kind == AOKU_SPINNER) {
      hold |= st->spins_required > 0;
    }
  }

  if (hit) {
    relax_key(p, time, false);
    relax_key(p, time, true);
  }

  if (hold) {
    relax_key(p, time, true);
  }
  else if (p->relax_down && time - p->relax_time > KEY_UP) {
    relax_key(p, time, false);
  }
}

static void update(aoku_play *p) {
  double time = p->time;
  double from = isnan(p->moved_to) ? time : p->moved_to;

  if (time < from) {
    return;
  }

  p->moved_to = time;

  if (on(p, AOKU_MOD_AP)) {
    move(p, time, aoku_auto_cursor(p, time));
  }

  if (on(p, AOKU_MOD_MG) || on(p, AOKU_MOD_RP)) {
    pull(p, time, time - from);
  }

  if (on(p, AOKU_MOD_SO)) {
    spin_out(p, from, time);
  }

  if (on(p, AOKU_MOD_RX)) {
    relax(p, time);
  }
}

void aoku_play_advance(aoku_play *p, double time) {
  advance(p, time);
  update(p);
}

void aoku_play_press(aoku_play *p, double time, uint32_t key) {
  press(p, time, key);
  update(p);
}

void aoku_play_release(aoku_play *p, double time, uint32_t key) {
  release(p, time, key);
  update(p);
}

void aoku_play_move(aoku_play *p, double time, aoku_vec2 at) {
  move(p, time, on(p, AOKU_MOD_AP) ? aoku_auto_cursor(p, time) : at);
  update(p);
}

bool aoku_play_presses(const aoku_play *p) {
  return on(p, AOKU_MOD_RX);
}

bool aoku_play_moves(const aoku_play *p) {
  return on(p, AOKU_MOD_AP);
}

/* ========================================================================== */
/* what a play can get, and how fast health drains.                           */
/* ========================================================================== */

typedef struct {
  double time, amount;
} gain;

// lazer's drain: the most that leaves the health of a perfect play at its
// lowest at what the drain rate of the map asks, found by halving.
static double drain_rate(const aoku_play *p, const gain *gains, uint32_t n) {
  const aoku_beatmap *b = p->map;
  double target = hp_range(p, 0.99, 0.9, 0.4);
  double start = b->objects[0].time;
  int32_t adjustment = 1;
  double result = 1;

  if (n <= 1) {
    return 0;
  }

  while (adjustment > 0) {
    double health = 1;
    double lowest = 1;
    uint32_t k = 0;

    for (uint32_t i = 0; i < n; i++) {
      double now = gains[i].time;
      double last = i > 0 ? gains[i - 1].time : start;

      while (k < b->nbreaks && b->breaks[k].end <= now) {
        last = now;
        k++;
      }

      health -= (now - last) * result;
      lowest = fmin(lowest, health);
      health = fmin(1, health + gains[i].amount);

      if (lowest < 0) {
        break;
      }
    }

    if (fabs(lowest - target) <= 0.01) {
      break;
    }

    // an int of .NET's, that ends the search when it wraps.
    adjustment = (int32_t)((uint32_t)adjustment * 2);
    result += 1.0 / adjustment * ((lowest > target) - (lowest < target));
  }

  return result;
}

// stable's drain, with classic's health: a drop that keeps a perfect play
// above a floor, and a multiplier on what is gained found with it.
static double drain_legacy(aoku_play *p) {
  const aoku_beatmap *b = p->map;
  double lowest_ever = hp_range(p, 0.975, 0.8, 0.3);
  double lowest_end = hp_range(p, 0.99, 0.9, 0.4);
  double recovery_available = hp_range(p, 0.04, 0.02, 0);
  bool classic = classic_sliders(p);
  double drop = 0.00025;

  p->hp_multiplier = 1;

  for (;;) {
    double hp = 1;
    double uncapped = 1;
    double last = b->objects[0].time;
    double m = p->hp_multiplier;
    uint32_t k = 0;
    bool failed = false;

#define REDUCE(amount)                       \
  do {                                       \
    uncapped = fmax(0, uncapped - (amount)); \
    hp = fmax(0, hp - (amount));             \
  } while (0)
#define INCREASE(amount)                  \
  do {                                    \
    uncapped += (amount);                 \
    hp = fmax(0, fmin(1, hp + (amount))); \
  } while (0)

    for (uint32_t i = 0; i < b->nobjects && !failed; i++) {
      const aoku_object *o = &b->objects[i];

      while (k < b->nbreaks && b->breaks[k].end <= o->time) {
        last = o->time;
        k++;
      }

      REDUCE(drop * (o->time - last));
      last = o->end_time;

      if (hp <= lowest_ever) {
        failed = true;
        drop *= 0.96;
        break;
      }

      double reduction = drop * (o->end_time - o->time);
      double overkill = fmax(0, reduction - hp);

      REDUCE(reduction);

      if (o->kind == AOKU_SLIDER) {
        const aoku_slider *s = &b->sliders[o->slider];

        INCREASE(m * (classic ? 0.02 : 0.03));

        for (uint32_t n = 0; n < s->nnodes; n++) {
          INCREASE(
            m * (b->nodes[s->nodes + n].kind == AOKU_NODE_TICK ? 0.015 : 0.02));
        }
      }
      else if (o->kind == AOKU_SPINNER) {
        for (uint32_t n = 0; n < p->states[i].spins_required + BONUS_GAP; n++) {
          INCREASE(m * 0.0085);
        }
      }

      if (overkill > 0 && hp - overkill <= lowest_ever) {
        failed = true;
        drop *= 0.96;
        break;
      }

      INCREASE(o->kind == AOKU_SLIDER && !classic ? 0 : m * 0.03);
    }

#undef REDUCE
#undef INCREASE

    if (!failed && hp < lowest_end) {
      failed = true;
      drop *= 0.94;
      p->hp_multiplier *= 1.01;
    }

    double recovery = (uncapped - 1) / fmax(1, b->nobjects);

    if (!failed && recovery < recovery_available) {
      failed = true;
      drop *= 0.96;
      p->hp_multiplier *= 1.01;
    }

    if (!failed && isinf(p->hp_multiplier)) {
      p->hp_multiplier = 1;
      return 0;
    }

    if (!failed) {
      return drop;
    }
  }
}

static void prepare_health(aoku_play *p) {
  const aoku_beatmap *b = p->map;
  bool classic = classic_sliders(p);
  gain *gains;
  uint32_t n = 0;
  uint32_t room = b->nobjects * 2 + b->nnodes + 1;

  if (!b->nobjects) {
    return;
  }

  p->drain_end = b->objects[b->nobjects - 1].end_time;

  if (classic_health(p)) {
    p->drain = drain_legacy(p);
    return;
  }

  gains = malloc(room * sizeof *gains);

  if (!gains) {
    cilo_oom(room * sizeof *gains);
  }

  // what a perfect play gains, when, nested objects first.
  for (uint32_t i = 0; i < b->nobjects; i++) {
    const aoku_object *o = &b->objects[i];

    if (o->kind == AOKU_SLIDER) {
      const aoku_slider *s = &b->sliders[o->slider];

      gains[n++] = (gain){o->time, classic ? 0.02 : 0.03};

      for (uint32_t k = 0; k < s->nnodes; k++) {
        const aoku_node *node = &b->nodes[s->nodes + k];

        gains[n++] =
          node->kind == AOKU_NODE_TAIL
            ? (gain){o->end_time, 0.02}
            : (gain){node->time, node->kind == AOKU_NODE_TICK ? 0.015 : 0.02};
      }

      gains[n++] = (gain){o->end_time, classic ? 0.03 : 0};
    }
    else {
      gains[n++] = (gain){o->end_time, 0.03};
    }
  }

  p->drain = drain_rate(p, gains, n);
  free(gains);
}

static int compare_times(const void *a, const void *b) {
  double x = *(const double *)a;
  double y = *(const double *)b;

  return (x > y) - (x < y);
}

// the angle transform has each object come in from, turning a little with
// each object that shows and each that is judged.
static void prepare_thetas(aoku_play *p) {
  const aoku_beatmap *b = p->map;
  double *judged = malloc((b->nobjects + 1) * 2 * sizeof *judged);
  float theta = 0;

  p->thetas = calloc(b->nobjects + 1, sizeof *p->thetas);

  if (!judged || !p->thetas) {
    cilo_oom(b->nobjects * sizeof *judged);
  }

  for (uint32_t i = 0; i < b->nobjects; i++) {
    judged[2 * i] = b->objects[i].end_time;
    judged[2 * i + 1] = b->objects[i].fade_in;
  }

  qsort(judged, b->nobjects, 2 * sizeof *judged, compare_times);

  for (uint32_t i = 0, j = 0; i < b->nobjects; i++) {
    const aoku_object *o = &b->objects[i];

    while (j < b->nobjects && judged[2 * j] <= o->time - o->preempt) {
      theta += (float)judged[2 * j + 1] / 1000;
      j++;
    }

    p->thetas[i] = theta;
    theta += (float)o->fade_in / 1000;
  }

  free(judged);
}

void aoku_play_init(aoku_play *p, const aoku_beatmap *b) {
  bool classic;

  *p = (aoku_play){
    .map = b,
    .states = calloc(b->nobjects ? b->nobjects : 1, sizeof *p->states),
    .time = -INFINITY,
    .cursor = {AOKU_FIELD_WIDTH / 2, AOKU_FIELD_HEIGHT / 2},
    .multiplier = aoku_mods_multiplier(&b->mods, b->original),
    .health = 1,
    .first_visible = true,
    .drained_to = -INFINITY,
    .hp_multiplier = 1,
    .combo_result = COMBO_PERFECT,
    .moved_to = NAN,
  };

  if (!p->states) {
    cilo_oom(b->nobjects * sizeof *p->states);
  }

  classic = classic_sliders(p);

  if (on(p, AOKU_MOD_EZ)) {
    p->lives = (uint32_t)setting(p, AOKU_MOD_EZ, AOKU_EZ_RETRIES);
  }

  // what a play that misses nothing gets, to score against.
  aoku_play best = {.map = b};

  for (uint32_t i = 0; i < b->nobjects; i++) {
    const aoku_object *o = &b->objects[i];

    if (o->kind == AOKU_SLIDER) {
      const aoku_slider *s = &b->sliders[o->slider];
      aoku_result tail =
        classic ? AOKU_RESULT_SMALL_TICK_HIT : AOKU_RESULT_TAIL_HIT;
      aoku_result head = classic ? AOKU_RESULT_TICK_HIT : AOKU_RESULT_GREAT;
      aoku_result self = classic ? AOKU_RESULT_GREAT : AOKU_RESULT_IGNORE_HIT;

      count(&best, head, head);

      for (uint32_t n = 0; n < s->nnodes; n++) {
        bool last = b->nodes[s->nodes + n].kind == AOKU_NODE_TAIL;
        aoku_result r = last ? tail : AOKU_RESULT_TICK_HIT;

        count(&best, r, r);
      }

      count(&best, self, self);
    }
    else {
      count(&best, AOKU_RESULT_GREAT, AOKU_RESULT_GREAT);
    }

    if (o->kind == AOKU_SPINNER) {
      double seconds = (o->end_time - o->time) / 1000;
      double clear = aoku_difficulty_range(b->od, 90, 150, 225) / 60;
      double complete = aoku_difficulty_range(b->od, 250, 380, 430) / 60;
      int required = (int)(clear * seconds + 0.0001);
      int bonus =
        (int)(complete * seconds + 0.0001) - required - (int)BONUS_GAP;

      p->states[i].spins_required = (uint32_t)required;
      p->states[i].spins_bonus = bonus > 0 ? (uint32_t)bonus : 0;
    }
  }

  p->combo_portion_max = best.combo_portion;
  p->judged_max = best.judged;
  p->base_all = best.base_max;
  prepare_health(p);

  if (on(p, AOKU_MOD_TR)) {
    prepare_thetas(p);
  }
}

void aoku_play_free(aoku_play *p) {
  free(p->states);
  free(p->thetas);
  *p = (aoku_play){};
}

/* ========================================================================== */
/* a perfect player.                                                          */
/* ========================================================================== */

// how long a circle is held, how fast a spinner is turned and how far from
// its middle.
static constexpr double TAP = 40;
static constexpr double SPIN_SPEED = 0.05;
static constexpr double SPIN_STEP = 4;
static constexpr float SPIN_REACH = 60;

static aoku_vec2 spin_at(const aoku_object *o, double time) {
  double angle = (time - o->time) * SPIN_SPEED;

  return (aoku_vec2){o->at.x + SPIN_REACH * (float)cos(angle),
                     o->at.y + SPIN_REACH * (float)sin(angle)};
}

void aoku_auto_play(aoku_auto *a, aoku_play *p, double time) {
  const aoku_beatmap *b = p->map;

  for (;;) {
    if (a->holding) {
      const aoku_object *o = &b->objects[a->held];
      aoku_state *st = &p->states[a->held];
      double end = o->end_time;

      if (o->kind == AOKU_CIRCLE) {
        end = o->time + TAP;

        // let go in time for the next one.
        if (a->next < b->nobjects && b->objects[a->next].time < end) {
          end = b->objects[a->next].time;
        }
      }

      double upto = time < end ? time : end;

      if (o->kind == AOKU_SLIDER) {
        const aoku_slider *s = &b->sliders[o->slider];

        // on the ball each time the slider is judged.
        while (!st->done && st->node < s->nnodes) {
          const aoku_node *node = &b->nodes[s->nodes + st->node];
          double when = node->kind == AOKU_NODE_TAIL ? end : node->time;
          uint32_t before = st->node;

          if (when > upto) {
            break;
          }

          aoku_play_move(p, when, aoku_play_ball(p, a->held, when));
          aoku_play_advance(p, when);

          if (st->node == before) {
            break;
          }
        }

        if (upto > p->time) {
          aoku_play_move(p, upto, aoku_play_ball(p, a->held, upto));
        }
      }
      else if (o->kind == AOKU_SPINNER) {
        for (double at = p->time > o->time ? p->time : o->time; at < upto;) {
          at = at + SPIN_STEP < upto ? at + SPIN_STEP : upto;
          aoku_play_move(p, at, spin_at(o, at));
        }
      }

      if (time < end) {
        aoku_play_advance(p, time);
        return;
      }

      aoku_play_release(p, end, 1);
      a->holding = false;
      a->from = p->cursor;
      a->from_time = end;
      continue;
    }

    if (a->next >= b->nobjects) {
      aoku_play_advance(p, time);
      return;
    }

    const aoku_object *o = &b->objects[a->next];
    aoku_vec2 to = o->kind == AOKU_SPINNER ? spin_at(o, o->time)
                                           : aoku_play_position(p, a->next);

    // glides to the next object, there by the time it is due.
    if (o->time > time) {
      double span = o->time - a->from_time;
      double t = span > 0 ? (time - a->from_time) / span : 1;

      t = t < 0 ? 0 : t > 1 ? 1 : t;
      // eases in and out.
      t = t * t * (3 - 2 * t);
      aoku_play_move(p, time,
                     (aoku_vec2){a->from.x + (to.x - a->from.x) * (float)t,
                                 a->from.y + (to.y - a->from.y) * (float)t});
      return;
    }

    aoku_play_move(p, o->time, to);
    aoku_play_press(p, o->time, 1);
    a->holding = true;
    a->held = a->next++;
  }
}

aoku_vec2 aoku_auto_cursor(const aoku_play *p, double time) {
  const aoku_beatmap *b = p->map;
  aoku_vec2 from = {AOKU_FIELD_WIDTH / 2, AOKU_FIELD_HEIGHT / 2};
  double from_time = -INFINITY;
  uint32_t next = 0;

  // the last object started by now: on it while it is held, from where it
  // left the cursor after.
  while (next < b->nobjects && b->objects[next].time <= time) {
    next++;
  }

  if (next > 0) {
    uint32_t i = next - 1;
    const aoku_object *o = &b->objects[i];
    double end = o->end_time;

    if (o->kind == AOKU_CIRCLE) {
      end = o->time + TAP;

      if (next < b->nobjects && b->objects[next].time < end) {
        end = b->objects[next].time;
      }
    }

    double at = time < end ? time : end;
    aoku_vec2 on = o->kind == AOKU_SPINNER  ? spin_at(o, at)
                   : o->kind == AOKU_SLIDER ? aoku_play_ball(p, i, at)
                                            : aoku_play_position(p, i);

    if (time <= end) {
      return on;
    }

    from = on;
    from_time = end;
  }

  if (next >= b->nobjects) {
    return from;
  }

  const aoku_object *o = &b->objects[next];
  aoku_vec2 to =
    o->kind == AOKU_SPINNER ? spin_at(o, o->time) : aoku_play_position(p, next);
  double span = o->time - from_time;
  double t = isfinite(span) && span > 0 ? (time - from_time) / span : 1;

  t = t < 0 ? 0 : t > 1 ? 1 : t;
  t = t * t * (3 - 2 * t);
  return (aoku_vec2){from.x + (to.x - from.x) * (float)t,
                     from.y + (to.y - from.y) * (float)t};
}

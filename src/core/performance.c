#include <aoku/performance.h>

#include <math.h>
#include <stdint.h>

// lazer rounds after every operation, a multiply is never fused with the add
// that follows it.
#pragma STDC FP_CONTRACT OFF

static constexpr double PERFORMANCE_BASE_MULTIPLIER = 1.12;
static constexpr double PERFORMANCE_NORM_EXPONENT = 1.1;

static inline double min(double a, double b) {
  return a < b ? a : b;
}

static inline double max(double a, double b) {
  return a > b ? a : b;
}

static inline double clamp(double x, double low, double high) {
  return min(max(x, low), high);
}

static inline double pow2(double x) {
  return x * x;
}

static inline double pow3(double x) {
  return x * x * x;
}

static inline double pow5(double x) {
  return x * x * x * x * x;
}

// .net's double.Lerp, which weighs both ends.
static inline double lerp_weighed(double start, double end, double amount) {
  return start * (1.0 - amount) + end * amount;
}

static double norm(double p, const double *values, uint32_t n) {
  double sum = 0;

  for (uint32_t i = 0; i < n; i++) {
    sum += pow(values[i], p);
  }

  return pow(sum, 1.0 / p);
}

static inline double reverse_lerp(double x, double start, double end) {
  return clamp((x - start) / (end - start), 0.0, 1.0);
}

static inline double smoothstep(double x, double start, double end) {
  x = clamp((x - start) / (end - start), 0.0, 1.0);
  return x * x * (3.0 - 2.0 * x);
}

static inline double logistic(double x, double midpoint, double multiplier) {
  return 1 / (1 + exp(multiplier * (midpoint - x)));
}

// lazer's own approximations, Abramowitz and Stegun's 7.1.26 and Winitzki's
// with a correction, not those of the C library.
static double erf_of(double x) {
  if (x == 0) {
    return 0;
  }

  if (isinf(x)) {
    return x > 0 ? 1 : -1;
  }

  if (isnan(x)) {
    return NAN;
  }

  double t = 1.0 / (1.0 + 0.3275911 * fabs(x));
  double tau =
    t * (0.254829592 +
         t * (-0.284496736 +
              t * (1.421413741 + t * (-1.453152027 + t * 1.061405429))));
  double e = 1.0 - tau * exp(-x * x);

  return x >= 0 ? e : -e;
}

static double erf_inverse(double x) {
  constexpr double A = 0.147;

  if (x <= -1) {
    return -INFINITY;
  }

  if (x >= 1) {
    return INFINITY;
  }

  if (x == 0) {
    return 0;
  }

  double sign = x > 0 ? 1 : -1;

  x = fabs(x);

  double ln = log(1 - x * x);
  double t1 = 2 / (M_PI * A) + ln / 2;
  double t2 = ln / A;
  double approximation = sqrt(t1 * t1 - t2) - t1;
  double correction = x >= 0.85 ? pow((x - 0.85) / 0.293, 8) : 0;

  return sign * (sqrt(approximation) + correction);
}

// IBeatmapDifficultyInfo.DifficultyRange, its steps in lazer's order.
static double difficulty_range(double d, double low, double mid, double high) {
  if (d > 5) {
    return mid + (high - mid) * ((d - 5) / 5);
  }

  if (d < 5) {
    return mid + (mid - low) * ((d - 5) / 5);
  }

  return mid;
}

static double inverse_difficulty_range(double value, double low, double mid,
                                       double high) {
  double side = (value > mid) - (value < mid);
  double towards = (high > mid) - (high < mid);

  return side == towards ? (value - mid) / (high - mid) * 5 + 5
                         : (value - mid) / (mid - low) * 5 + 5;
}

// what the calculator keeps while it rates a score.
typedef struct {
  const aoku_difficulty_attributes *a;
  const aoku_score_state *score;
  uint64_t on;
  bool classic_sliders, score_v2;
  double accuracy;
  int32_t max_combo;
  int32_t great, ok, meh, miss;
  int32_t tick_miss, ends_dropped;
  double effective_misses;
  double great_window, ok_window, meh_window;
  double od, ar, hp;
  double speed_deviation;
  double aim_breaks, speed_breaks;
} calc;

static inline bool has(const calc *c, aoku_mod mod) {
  return c->on & AOKU_MOD_BIT(mod);
}

static inline int32_t total(const calc *c) {
  return c->great + c->ok + c->meh + c->miss;
}

static inline int32_t successful(const calc *c) {
  return c->great + c->ok + c->meh;
}

static inline int32_t imperfect(const calc *c) {
  return c->ok + c->meh + c->miss;
}

static double miss_penalty(double misses, double difficult_strains) {
  return 0.93 / (misses / (4 * log(max(1, difficult_strains))) + 1);
}

static double combo_scaling(const calc *c) {
  if (c->a->max_combo <= 0) {
    return 1.0;
  }

  return min(pow(c->max_combo, 0.8) / pow(c->a->max_combo, 0.8), 1.0);
}

static double combo_misses(const calc *c) {
  const aoku_difficulty_attributes *a = c->a;

  if (a->sliders <= 0) {
    return c->miss;
  }

  double misses = c->miss;

  if (c->classic_sliders) {
    // hard sliders drop their ends, easy ones break.
    double dropped_portion =
      0.04 + 0.06 * pow2(min(a->aim_top_weighted_slider_factor, 1));
    double full_combo =
      a->max_combo - min(4 + dropped_portion * a->sliders, a->sliders);

    if (c->max_combo < full_combo) {
      misses = full_combo / max(1.0, c->max_combo);
    }

    misses = min(misses, imperfect(c));

    // a slider has at least two of the combo, losing one is an end.
    int32_t breaks_at_most =
      (int32_t)min(a->sliders, ((int32_t)a->max_combo - c->max_combo) / 2);

    if (misses - c->miss > breaks_at_most) {
      misses = c->miss + breaks_at_most;
    }
  }
  else {
    double full_combo = (double)a->max_combo - c->ends_dropped;

    if (c->max_combo < full_combo) {
      misses = full_combo / max(1.0, c->max_combo);
    }

    misses = min(misses, c->tick_miss + c->miss);
  }

  return misses;
}

static double slider_breaks(const calc *c, double top_weighted) {
  int32_t mistakes = c->ok + c->meh;

  if (!c->classic_sliders || mistakes == 0) {
    return 0;
  }

  double missed_combo = 1.0 - (double)c->max_combo / c->a->max_combo;
  double breaks = min(mistakes, c->effective_misses * top_weighted);
  double adjustment = (mistakes - breaks + 4.5) / (mistakes + 4);

  breaks *= smoothstep(c->effective_misses, 1, 2);
  return breaks * adjustment * logistic(missed_combo, 0.33, 15);
}

static double deviation(const calc *c, double great, double ok, double meh) {
  if (great + ok + meh <= 0) {
    return NAN;
  }

  // 99% sure the share of greats is at least the lower bound.
  constexpr double Z = 2.32634787404;
  double n = max(1, great + ok);
  double p = great / n;
  double lower = min(p, (n * p + Z * Z / 2) / (n + Z * Z) -
                          Z / (n + Z * Z) * sqrt(n * p * (1 - p) + Z * Z / 4));
  double d;

  if (lower > 0.01) {
    d = c->great_window / (M_SQRT2 * erf_inverse(lower));

    // what lands past the ok window does not count.
    double tail = sqrt(2 / M_PI) * c->ok_window *
                  exp(-0.5 * pow2(c->ok_window / d)) /
                  (d * erf_of(c->ok_window / (M_SQRT2 * d)));

    d *= sqrt(1 - tail);
  }
  else {
    d = c->ok_window / sqrt(3);
  }

  // mehs as if spread evenly.
  double meh_variance =
    (c->meh_window * c->meh_window + c->ok_window * c->meh_window +
     c->ok_window * c->ok_window) /
    3;

  return sqrt(((great + ok) * pow2(d) + meh * meh_variance) /
              (great + ok + meh));
}

static double speed_deviation(const calc *c) {
  if (successful(c) == 0) {
    return NAN;
  }

  // the worst case: every mistake was on a note of speed.
  double notes = c->a->speed_note_count;

  notes += (total(c) - c->a->speed_note_count) * 0.1;

  double miss = min(c->miss, notes);
  double meh = min(c->meh, notes - miss);
  double ok = min(c->ok, notes - miss - meh);
  double great = max(0, notes - miss - meh - ok);

  return deviation(c, great, ok, meh);
}

static double speed_deviation_nerf(const calc *c) {
  if (isnan(c->speed_deviation)) {
    return 0;
  }

  double value = 4.0 * pow3(c->a->speed);
  double cutoff = 100 + 220 * pow(22 / c->speed_deviation, 6.5);

  if (value <= cutoff) {
    return 1.0;
  }

  constexpr double SCALE = 50;
  double adjusted =
    SCALE * (log((value - cutoff) / SCALE + 1) + cutoff / SCALE);
  double amount = 1 - reverse_lerp(c->speed_deviation, 22.0, 27.0);

  adjusted = lerp_weighed(adjusted, value, amount);
  return adjusted / value;
}

static double traceable_bonus(const calc *c, double slider_factor) {
  double high = 0.5 + pow(slider_factor, 6) / 2;
  double low = pow(slider_factor, 6);
  double bonus = 0.0275;

  bonus += 0.025 * (12.0 - max(c->ar, 7)) * high;

  if (c->ar < 7) {
    bonus += 0.025 * (7.0 - max(c->ar, 0)) * low;
  }

  if (c->ar < 0) {
    bonus += 0.025 * (1 - pow(1.5, c->ar)) * low;
  }

  return bonus;
}

static double aim_value(const calc *c) {
  const aoku_difficulty_attributes *a = c->a;

  if (has(c, AOKU_MOD_AP)) {
    return 0.0;
  }

  double difficulty = a->aim;

  if (a->sliders > 0 && a->aim_difficult_slider_count > 0) {
    double badly_followed;

    if (c->classic_sliders) {
      // all combo missing is taken as hard sliders dropped.
      badly_followed =
        clamp(min(imperfect(c), (double)a->max_combo - c->max_combo), 0,
              a->aim_difficult_slider_count);
    }
    else {
      badly_followed =
        clamp(c->ends_dropped + c->tick_miss, 0, a->aim_difficult_slider_count);
    }

    double nerf = (1 - a->slider_factor) *
                    pow3(1 - badly_followed / a->aim_difficult_slider_count) +
                  a->slider_factor;

    difficulty *= nerf;
  }

  double value = 4.0 * pow3(difficulty);
  int32_t hits = total(c);
  double length = 0.95 + 0.35 * min(1.0, hits / 2000.0) +
                  (hits > 2000 ? log10(hits / 2000.0) * 0.5 : 0.0);

  value *= length;

  if (c->effective_misses > 0) {
    double relevant =
      min(c->effective_misses + c->aim_breaks, imperfect(c) + c->tick_miss);

    value *= miss_penalty(relevant, a->aim_difficult_strain_count);
  }

  // seeing more matters not once blinds hides the notes.
  if (has(c, AOKU_MOD_BL)) {
    value *= 1.3 + (hits * (0.0016 / (1 + 2 * c->effective_misses)) *
                    pow(c->accuracy, 16)) *
                     (1 - 0.003 * c->hp * c->hp);
  }
  else if (has(c, AOKU_MOD_TC)) {
    value *= 1.0 + traceable_bonus(c, a->slider_factor);
  }

  return value * c->accuracy;
}

static double speed_value(const calc *c) {
  const aoku_difficulty_attributes *a = c->a;

  if (has(c, AOKU_MOD_RX) || isnan(c->speed_deviation)) {
    return 0.0;
  }

  double value = 4.0 * pow3(a->speed);

  if (c->effective_misses > 0) {
    double relevant =
      min(c->effective_misses + c->speed_breaks, imperfect(c) + c->tick_miss);

    value *= miss_penalty(relevant, a->speed_difficult_strain_count);
  }

  if (has(c, AOKU_MOD_BL)) {
    value *= 1.12;
  }

  value *= speed_deviation_nerf(c);

  // the harder the speed, the narrower the window it is rated on.
  double window = 20 * pow(4 / a->speed, 0.35);
  double effective = erf_of(window / c->speed_deviation);

  return value * pow2(effective);
}

static double accuracy_value(const calc *c) {
  const aoku_difficulty_attributes *a = c->a;

  if (has(c, AOKU_MOD_RX)) {
    return 0.0;
  }

  // only circles, and sliders unless their heads are not timed.
  int32_t timed = (int32_t)a->circles;

  if (!c->classic_sliders || c->score_v2) {
    timed += (int32_t)a->sliders;
  }

  double better = 0;

  if (timed > 0) {
    better = ((c->great - max(total(c) - timed, 0)) * 6 + c->ok * 2 + c->meh) /
             (double)(timed * 6);
  }

  better = max(better, 0);

  double value = pow(1.52163, c->od) * pow(better, 24) * 2.83;

  value *= timed < 1000 ? pow(timed / 1000.0, 0.3) : pow(timed / 1000.0, 0.1);

  if (has(c, AOKU_MOD_BL)) {
    value *= 1.14;
  }
  else if (has(c, AOKU_MOD_TC)) {
    value *= 1 + 0.08 * reverse_lerp(c->ar, 11.5, 10);
  }

  return value;
}

static double flashlight_value(const calc *c) {
  const aoku_difficulty_attributes *a = c->a;

  if (!has(c, AOKU_MOD_FL)) {
    return 0.0;
  }

  double value = 25 * pow2(a->flashlight);

  // a miss costs at least 3%, more the more of the objects they are.
  if (c->effective_misses > 0) {
    value *= 0.97 * pow(1 - pow(c->effective_misses / total(c), 0.775),
                        pow(c->effective_misses, 0.875));
  }

  value *= combo_scaling(c);
  return value * (0.5 + c->accuracy / 2.0);
}

static double reading_value(const calc *c) {
  double value = 4.0 * pow3(c->a->reading);

  if (c->effective_misses > 0) {
    value *= miss_penalty(c->effective_misses + c->aim_breaks,
                          c->a->reading_difficult_note_count);
  }

  return value * pow3(c->accuracy);
}

static double cognition(double reading, double flashlight) {
  if (reading <= 0) {
    return flashlight;
  }

  if (flashlight <= 0) {
    return reading;
  }

  // flashlight counts less when reading is above it.
  double values[] = {reading,
                     flashlight * clamp(flashlight / reading, 0.25, 1.0)};

  return norm(PERFORMANCE_NORM_EXPONENT, values, 2);
}

/* ========================================================================== */
/* OsuLegacyScoreMissCalculator: the misses of a score of the first game,     */
/* guessed from its total, which grows with the combo.                        */
/* ========================================================================== */

// what the mods multiply a score of the first game by.
static double legacy_multiplier(const calc *c) {
  double multiplier = 1.0;

  if (has(c, AOKU_MOD_RX) || has(c, AOKU_MOD_AP)) {
    return 0;
  }

  if (has(c, AOKU_MOD_NF)) {
    multiplier *= c->score_v2 ? 1.0 : 0.5;
  }

  if (has(c, AOKU_MOD_EZ)) {
    multiplier *= 0.5;
  }

  if (has(c, AOKU_MOD_HT) || has(c, AOKU_MOD_DC)) {
    multiplier *= 0.3;
  }

  if (has(c, AOKU_MOD_HR)) {
    multiplier *= c->score_v2 ? 1.10 : 1.06;
  }

  if (has(c, AOKU_MOD_DT) || has(c, AOKU_MOD_NC)) {
    multiplier *= c->score_v2 ? 1.20 : 1.12;
  }

  if (has(c, AOKU_MOD_HD)) {
    multiplier *= 1.06;
  }

  if (has(c, AOKU_MOD_FL)) {
    multiplier *= 1.12;
  }

  if (has(c, AOKU_MOD_SO)) {
    multiplier *= 0.9;
  }

  return multiplier;
}

// the score a combo of `combo` would give.
static double legacy_score_at(const calc *c, double combo, double per_object,
                              double multiplier) {
  const aoku_difficulty_attributes *a = c->a;
  double accuracy = c->score->accuracy;
  double objects = combo / per_object - 1;
  // the combo part of the first game's score is an arithmetic progression.
  double combo_score =
    per_object > 0
      ? (2 * (per_object - 1) + (objects - 1) * per_object) * objects / 2
      : 0;

  combo_score *= accuracy * 300 / 25 * multiplier;

  double hit = (total(c) - c->miss) * combo / a->max_combo;
  double rest = (300 + a->nested_score_per_object) * accuracy * hit;

  return combo_score + rest;
}

// the combo an object gives for the score, circles and sliders taken as
// spread evenly.
static double legacy_combo_per_object(const calc *c) {
  const aoku_difficulty_attributes *a = c->a;
  double combo_score = a->maximum_legacy_combo_score;
  int32_t max_combo = (int32_t)a->max_combo;

  combo_score /= 300.0 / 25.0 * a->legacy_score_base_multiplier;

  double result = (max_combo - 2) * max_combo;

  result /= max(max_combo + 2 * (combo_score - 1), 1);
  return result;
}

// a harsher guess from the combo, for when the score cannot tell.
static double legacy_misses_at_most(const calc *c) {
  const aoku_difficulty_attributes *a = c->a;
  int32_t max_combo = (int32_t)a->max_combo;
  int32_t combo = (int32_t)c->score->max_combo;

  if (a->sliders <= 0) {
    return c->miss;
  }

  double misses = 0;
  double dropped_portion =
    0.04 + 0.06 * pow2(min(a->aim_top_weighted_slider_factor, 1));
  double full_combo =
    max_combo - min(4 + dropped_portion * a->sliders, a->sliders);

  if (combo < full_combo) {
    misses = pow(full_combo / max(1.0, combo), 2.5);
  }

  misses = min(misses, imperfect(c));

  int32_t breaks_at_most = (max_combo - combo) / 2;

  if (breaks_at_most > (int32_t)a->sliders) {
    breaks_at_most = (int32_t)a->sliders;
  }

  if (misses - c->miss > breaks_at_most) {
    misses = c->miss + breaks_at_most;
  }

  return misses;
}

static double legacy_misses(const calc *c) {
  const aoku_difficulty_attributes *a = c->a;
  double combo = c->score->max_combo;

  if (a->max_combo == 0 || c->score->legacy_total_score == 0) {
    return 0;
  }

  double multiplier = a->legacy_score_base_multiplier * legacy_multiplier(c);
  double per_object = legacy_combo_per_object(c);
  double at_most = legacy_misses_at_most(c);
  double during_combo = legacy_score_at(c, combo, per_object, multiplier);
  double remaining = (double)c->score->legacy_total_score - during_combo;

  if (remaining <= 0) {
    return at_most;
  }

  double expected =
    legacy_score_at(c, a->max_combo - combo, per_object, multiplier);
  // under one miss, the combo says whether it is a full combo.
  double misses = max(expected / remaining, 1);

  return min(misses, at_most);
}

double aoku_judgement_end(const aoku_play *p, const aoku_judgement *j) {
  const aoku_beatmap *b = p->map;
  const aoku_object *o = &b->objects[j->object];

  if (o->kind == AOKU_SPINNER && j->part == AOKU_PART_TICK) {
    // Spinner.CreateNestedHitObjects: every turn it can give, the two
    // between what it asks for and its bonus among them, their share kept
    // in a float.
    const aoku_state *st = &p->states[j->object];
    uint32_t turns = st->spins_bonus + st->spins_required + 2;

    return o->time + (float)(j->node + 1) / turns * (o->end_time - o->time);
  }

  if (o->kind != AOKU_SLIDER) {
    return o->kind == AOKU_CIRCLE ? o->time : o->end_time;
  }

  switch (j->part) {
    case AOKU_PART_HEAD:
      return o->time;

    case AOKU_PART_TICK:
    case AOKU_PART_REPEAT:
      return b->nodes[b->sliders[o->slider].nodes + j->node].time;

    default:
      return o->end_time;
  }
}

void aoku_score_of(const aoku_play *p, aoku_score_state *out) {
  *out = (aoku_score_state){
    .accuracy = aoku_play_accuracy(p),
    .max_combo = p->highest_combo,
    .great = p->counts[AOKU_RESULT_GREAT],
    .ok = p->counts[AOKU_RESULT_OK],
    .meh = p->counts[AOKU_RESULT_MEH],
    .miss = p->counts[AOKU_RESULT_MISS],
    .slider_tail_hit = p->counts[AOKU_RESULT_TAIL_HIT],
    .large_tick_miss = p->counts[AOKU_RESULT_TICK_MISS],
  };
}

void aoku_performance_of(const aoku_beatmap *b, const aoku_mods *m,
                         const aoku_difficulty_attributes *attributes,
                         const aoku_score_state *score, aoku_performance *out) {
  const aoku_difficulty_attributes *a = attributes;
  // what the beatmap is set to, before the mods it may be prepared with.
  aoku_stats stats =
    b->prepared ? b->original : (aoku_stats){b->cs, b->ar, b->od, b->hp};
  double rate = 1;

  stats.cs = (float)clamp(stats.cs, 0, 10);
  stats.ar = (float)clamp(stats.ar, 0, 10);
  stats.od = (float)clamp(stats.od, 0, 10);
  stats.hp = (float)clamp(stats.hp, 0, 10);

  if (m) {
    stats = aoku_mods_stats(m, stats);
    rate = aoku_mods_rate(m);
  }

  calc c = {
    .a = a,
    .score = score,
    .on = m ? m->on : 0,
    .accuracy = clamp(score->accuracy, 0, 1),
    .max_combo = (int32_t)min(score->max_combo, a->max_combo),
    .great = (int32_t)score->great,
    .ok = (int32_t)score->ok,
    .meh = (int32_t)score->meh,
    .miss = (int32_t)score->miss,
    .tick_miss = (int32_t)score->large_tick_miss,
    .ends_dropped = (int32_t)a->sliders - (int32_t)score->slider_tail_hit,
    .hp = stats.hp,
  };

  c.classic_sliders =
    has(&c, AOKU_MOD_CL) && m->values[AOKU_MOD_CL][AOKU_CL_NO_HEAD_ACCURACY];
  c.score_v2 = has(&c, AOKU_MOD_SV2);
  c.great_window = (floor(difficulty_range(stats.od, 80, 50, 20)) - 0.5) / rate;
  c.ok_window = (floor(difficulty_range(stats.od, 140, 100, 60)) - 0.5) / rate;
  c.meh_window =
    (floor(difficulty_range(stats.od, 200, 150, 100)) - 0.5) / rate;
  c.ar = inverse_difficulty_range(
    difficulty_range(stats.ar, 1800, 1200, 450) / rate, 1800, 1200, 450);
  c.od = (79.5 - c.great_window) / 6;

  double combo_based = combo_misses(&c);
  double score_based = NAN;

  // a score of the first game tells its misses by its total, any other by
  // its combo.
  if (c.classic_sliders && !c.score_v2 && score->legacy_total_score > 0) {
    score_based = legacy_misses(&c);
    c.effective_misses = score_based;
  }
  else {
    c.effective_misses = combo_based;
  }

  c.effective_misses = max(c.miss, c.effective_misses);
  c.effective_misses = min(total(&c), c.effective_misses);
  c.effective_misses = max(0, c.effective_misses);

  if (c.effective_misses > 0) {
    c.aim_breaks = slider_breaks(&c, a->aim_top_weighted_slider_factor);
    c.speed_breaks = slider_breaks(&c, a->speed_top_weighted_slider_factor);
  }

  double multiplier = PERFORMANCE_BASE_MULTIPLIER;

  if (has(&c, AOKU_MOD_NF)) {
    multiplier *= max(0.90, 1.0 - 0.02 * c.effective_misses);
  }

  if (has(&c, AOKU_MOD_SO) && total(&c) > 0) {
    multiplier *= 1.0 - pow((double)a->spinners / total(&c), 0.85);
  }

  if (has(&c, AOKU_MOD_RX)) {
    // od 13.33 is where the great window closes.
    double ok_share = 0.75 * max(0.0, c.od > 0.0 ? 1 - c.od / 13.33 : 1.0);
    double meh_share = max(0.0, c.od > 0.0 ? 1 - pow5(c.od / 13.33) : 1.0);

    c.effective_misses =
      min(c.effective_misses + c.ok * ok_share + c.meh * meh_share, total(&c));
  }

  c.speed_deviation = speed_deviation(&c);

  double aim = aim_value(&c);
  double speed = speed_value(&c);
  double accuracy = accuracy_value(&c);
  double reading = reading_value(&c);
  double flashlight = flashlight_value(&c);
  double values[] = {aim, speed, accuracy, cognition(reading, flashlight)};

  *out = (aoku_performance){
    .total = norm(PERFORMANCE_NORM_EXPONENT, values, 4) * multiplier,
    .aim = aim,
    .speed = speed,
    .accuracy = accuracy,
    .flashlight = flashlight,
    .reading = reading,
    .effective_miss_count = c.effective_misses,
    .combo_based_estimated_miss_count = combo_based,
    .score_based_estimated_miss_count = score_based,
    .aim_estimated_slider_breaks = c.aim_breaks,
    .speed_estimated_slider_breaks = c.speed_breaks,
    .speed_deviation = c.speed_deviation,
  };
}

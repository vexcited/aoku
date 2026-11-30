#include <aoku/performance.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;

#define CHECK(cond)                                              \
  do {                                                           \
    if (!(cond)) {                                               \
      fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
      failures++;                                                \
    }                                                            \
  } while (0)

static aoku_beatmap load(const char *name) {
  char path[512];
  aoku_beatmap b;

  snprintf(path, sizeof path, "%s/%s.osu", AOKU_TEST_DATA, name);
  CHECK(aoku_beatmap_load(&b, path) == AOKU_OK);
  return b;
}

static aoku_mods with(aoku_mod mod) {
  aoku_mods m;

  aoku_mods_init(&m);
  aoku_mod_toggle(&m, mod, true);
  return m;
}

// every object a great, every slider followed.
static aoku_score_state perfect(const aoku_difficulty_attributes *a) {
  return (aoku_score_state){
    .accuracy = 1,
    .max_combo = a->max_combo,
    .great = a->circles + a->sliders + a->spinners,
    .slider_tail_hit = a->sliders,
  };
}

static double worth(const aoku_beatmap *b, const aoku_mods *m,
                    const aoku_difficulty_attributes *a,
                    const aoku_score_state *s) {
  aoku_performance p;

  aoku_performance_of(b, m, a, s, &p);
  CHECK(isfinite(p.total) && p.total >= 0);

  // the total is the norm of its parts, times what the mods ask.
  double cognition = p.reading > 0 && p.flashlight > 0 ? NAN : p.reading;

  if (!isnan(cognition) && !(m && m->on)) {
    double parts = pow(pow(p.aim, 1.1) + pow(p.speed, 1.1) +
                         pow(p.accuracy, 1.1) + pow(cognition, 1.1),
                       1 / 1.1);

    CHECK(fabs(parts * 1.12 - p.total) < 1e-9 * fmax(1, p.total));
  }

  return p.total;
}

static void scores(void) {
  static const char *const NAMES[] = {"diffcalc-test", "801165"};

  for (size_t i = 0; i < sizeof NAMES / sizeof *NAMES; i++) {
    aoku_beatmap b = load(NAMES[i]);
    aoku_difficulty_attributes a;

    CHECK(aoku_difficulty(&b, nullptr, &a));

    aoku_score_state best = perfect(&a);
    double ss = worth(&b, nullptr, &a, &best);

    CHECK(ss > 0);

    // a miss, a broken combo and worse hits are each worth less.
    aoku_score_state missed = best;

    missed.great--;
    missed.miss++;
    missed.max_combo = a.max_combo / 2;
    missed.accuracy = 0.99;
    CHECK(worth(&b, nullptr, &a, &missed) < ss);

    aoku_score_state oks = best;

    oks.great -= 10;
    oks.ok += 10;
    oks.accuracy = 0.98;
    CHECK(worth(&b, nullptr, &a, &oks) < ss);

    // double time rates higher, relax drops speed and accuracy, autopilot
    // aim, no fail costs a little for each miss.
    aoku_mods dt = with(AOKU_MOD_DT);
    aoku_mods rx = with(AOKU_MOD_RX);
    aoku_mods ap = with(AOKU_MOD_AP);
    aoku_mods nf = with(AOKU_MOD_NF);
    aoku_difficulty_attributes fast;
    aoku_performance p;

    CHECK(aoku_difficulty(&b, &dt, &fast));
    CHECK(worth(&b, &dt, &fast, &best) > ss);

    aoku_performance_of(&b, &rx, &a, &best, &p);
    CHECK(p.speed == 0 && p.accuracy == 0 && p.aim > 0);
    aoku_performance_of(&b, &ap, &a, &best, &p);
    CHECK(p.aim == 0 && p.speed > 0);
    CHECK(worth(&b, &nf, &a, &missed) < worth(&b, nullptr, &a, &missed));

    // nothing judged yet is worth nothing.
    aoku_score_state none = {.accuracy = 1};

    aoku_performance_of(&b, nullptr, &a, &none, &p);
    CHECK(isnan(p.speed_deviation) && p.speed == 0);
    aoku_beatmap_free(&b);
  }
}

// the counter as the app runs it: a perfect play rated after each judgement
// ends worth what the whole beatmap is.
static void counter(void) {
  aoku_beatmap b = load("diffcalc-test");
  aoku_timed_attributes *t;
  uint32_t n;

  CHECK(aoku_difficulty_timed(&b, nullptr, nullptr, &t, &n) && n);
  aoku_beatmap_prepare(&b);

  aoku_play p;
  aoku_auto a = {};
  double last = b.objects[b.nobjects - 1].end_time;
  double shown = 0;
  double before = -INFINITY;
  uint32_t judged = 0;

  aoku_play_init(&p, &b);

  for (double time = 0; time < last + 1000; time += 2) {
    aoku_auto_play(&a, &p, time);

    for (uint32_t i = 0; i < p.njudgements; i++) {
      const aoku_judgement *j = &p.judgements[i];
      const aoku_object *o = &b.objects[j->object];
      double end = aoku_judgement_end(&p, j);

      CHECK(end >= o->time && end <= o->end_time);
      judged++;

      // only the last of a frame is shown.
      if (i + 1 < p.njudgements) {
        continue;
      }

      const aoku_timed_attributes *at = aoku_timed_at(t, n, end);
      aoku_score_state score;
      aoku_performance out;

      CHECK(at->time <= end || at == &t[0]);
      CHECK(at->time >= before);
      before = at->time;
      aoku_score_of(&p, &score);
      aoku_performance_of(&b, nullptr, &at->attributes, &score, &out);
      CHECK(isfinite(out.total) && out.total >= 0);
      shown = out.total;
    }

    p.njudgements = 0;
  }

  CHECK(aoku_play_over(&p) && judged > b.nobjects);

  aoku_score_state best = perfect(&t[n - 1].attributes);
  aoku_score_state score;
  aoku_performance whole;

  aoku_score_of(&p, &score);
  CHECK(score.great == best.great && score.max_combo == best.max_combo);
  CHECK(score.slider_tail_hit == best.slider_tail_hit && score.accuracy == 1);
  aoku_performance_of(&b, nullptr, &t[n - 1].attributes, &best, &whole);
  CHECK(shown == whole.total && shown > 0);
  aoku_play_free(&p);
  free(t);
  aoku_beatmap_free(&b);
}

// a score of the first game tells its misses by its total.
static void legacy(void) {
  aoku_beatmap b = load("diffcalc-test");
  aoku_mods cl = with(AOKU_MOD_CL);
  aoku_difficulty_attributes a;
  aoku_performance p;

  CHECK(aoku_difficulty(&b, &cl, &a));

  aoku_score_state broken = perfect(&a);

  broken.slider_tail_hit = 0;
  broken.max_combo = a.max_combo / 2;
  broken.great -= 4;
  broken.ok += 4;
  broken.accuracy = 0.98;

  // without a total, or without classic, the combo decides.
  aoku_performance_of(&b, &cl, &a, &broken, &p);
  CHECK(isnan(p.score_based_estimated_miss_count));
  CHECK(p.effective_miss_count == p.combo_based_estimated_miss_count);

  broken.legacy_total_score = 400000;
  aoku_performance_of(&b, nullptr, &a, &broken, &p);
  CHECK(isnan(p.score_based_estimated_miss_count));

  aoku_performance_of(&b, &cl, &a, &broken, &p);
  CHECK(p.score_based_estimated_miss_count >= 1);
  CHECK(p.effective_miss_count == p.score_based_estimated_miss_count);

  double few = p.score_based_estimated_miss_count;

  // a lower total for the same combo is more misses.
  broken.legacy_total_score = 100000;
  aoku_performance_of(&b, &cl, &a, &broken, &p);
  CHECK(p.score_based_estimated_miss_count >= few);

  // score v2 has slider heads timed again, and no total to read.
  aoku_mods v2 = cl;
  aoku_performance classic;

  aoku_mod_toggle(&v2, AOKU_MOD_SV2, true);
  CHECK(v2.on & AOKU_MOD_BIT(AOKU_MOD_CL));
  aoku_performance_of(&b, &cl, &a, &broken, &classic);
  aoku_performance_of(&b, &v2, &a, &broken, &p);
  CHECK(isnan(p.score_based_estimated_miss_count));
  CHECK(a.sliders && p.accuracy != classic.accuracy);
  aoku_beatmap_free(&b);
}

// a beatmap prepared with mods is rated on what it was set to, once.
static void prepared(void) {
  aoku_beatmap b = load("diffcalc-test");
  aoku_beatmap hard;
  aoku_mods hr = with(AOKU_MOD_HR);
  aoku_difficulty_attributes a;
  aoku_performance cold, warm;

  CHECK(aoku_difficulty(&b, &hr, &a));

  aoku_score_state best = perfect(&a);

  CHECK(aoku_beatmap_playable(&hard, &b, &hr) == AOKU_OK);
  aoku_performance_of(&b, &hr, &a, &best, &cold);
  aoku_performance_of(&hard, &hr, &a, &best, &warm);
  CHECK(cold.total == warm.total && cold.accuracy == warm.accuracy);
  aoku_beatmap_free(&hard);
  aoku_beatmap_free(&b);
}

int main(void) {
  scores();
  counter();
  legacy();
  prepared();

  if (failures) {
    fprintf(stderr, "%d failed\n", failures);
    return 1;
  }

  puts("ok");
  return 0;
}

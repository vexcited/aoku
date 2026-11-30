#include <aoku/play.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                              \
  do {                                                           \
    if (!(cond)) {                                               \
      fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
      failures++;                                                \
    }                                                            \
  } while (0)

// the map of tests/play.c: two circles, a slider and a spinner.
static const char MAP[] = "osu file format v14\n"
                          "\n"
                          "[General]\n"
                          "AudioFilename: audio.mp3\n"
                          "StackLeniency: 0.7\n"
                          "\n"
                          "[Difficulty]\n"
                          "HPDrainRate:5\n"
                          "CircleSize:4\n"
                          "OverallDifficulty:5\n"
                          "ApproachRate:9\n"
                          "SliderMultiplier:1\n"
                          "SliderTickRate:2\n"
                          "\n"
                          "[TimingPoints]\n"
                          "0,500,4,2,0,100,1,0\n"
                          "\n"
                          "[HitObjects]\n"
                          "100,100,1000,5,0\n"
                          "300,100,2000,1,0\n"
                          "100,300,3000,2,0,L|300:300,1,200\n"
                          "256,192,5000,12,0,7000\n";

static aoku_mods none(void) {
  aoku_mods m;

  aoku_mods_init(&m);
  return m;
}

static aoku_mods with(aoku_mod mod) {
  aoku_mods m;

  aoku_mods_init(&m);
  m.on |= AOKU_MOD_BIT(mod);
  return m;
}

static aoku_beatmap map(const aoku_mods *m) {
  aoku_beatmap b;

  CHECK(aoku_beatmap_decode(&b, MAP, sizeof MAP - 1) == AOKU_OK);
  aoku_beatmap_prepare_mods(&b, m);
  return b;
}

static aoku_beatmap real(const char *name, const aoku_mods *m) {
  char path[1024];
  aoku_beatmap b;

  snprintf(path, sizeof path, "%s/%s.osu", AOKU_TEST_DATA, name);
  CHECK(aoku_beatmap_load(&b, path) == AOKU_OK);
  aoku_beatmap_prepare_mods(&b, m);
  return b;
}

static void autoplay(aoku_play *p, double from, double to) {
  aoku_auto a = {};

  for (double t = from; t <= to; t += 4) {
    aoku_auto_play(&a, p, t);
    p->njudgements = 0;
  }
}

static void flips_with_hard_rock(void) {
  aoku_mods m = with(AOKU_MOD_HR);
  aoku_beatmap b = map(&m);

  CHECK(b.objects[0].at.x == 100 && b.objects[0].at.y == 284);
  CHECK(b.objects[2].end_at.x == 300 && b.objects[2].end_at.y == 84);
  CHECK(fabsf(b.cs - 5.2f) < 1e-5f && b.ar == 10);
  aoku_beatmap_free(&b);

  m = with(AOKU_MOD_MR);
  b = map(&m);
  // mirror flips across by default.
  CHECK(b.objects[0].at.x == 412 && b.objects[0].at.y == 100);
  aoku_beatmap_free(&b);
}

static void randomises_by_seed(void) {
  aoku_mods m = with(AOKU_MOD_RD);

  m.values[AOKU_MOD_RD][AOKU_RD_SEED] = 1234;

  aoku_beatmap first = real("1124896", &m);
  aoku_beatmap again = real("1124896", &m);
  aoku_mods off = none();
  aoku_beatmap plain = real("1124896", &off);
  bool same = true;
  bool moved = false;

  for (uint32_t i = 0; i < first.nobjects; i++) {
    same &= first.objects[i].at.x == again.objects[i].at.x &&
            first.objects[i].at.y == again.objects[i].at.y;
    moved |= first.objects[i].at.x != plain.objects[i].at.x;
    CHECK(first.objects[i].at.x >= 0 && first.objects[i].at.x <= 512);
    CHECK(first.objects[i].at.y >= 0 && first.objects[i].at.y <= 384);
  }

  CHECK(same && moved);
  aoku_beatmap_free(&first);
  aoku_beatmap_free(&again);
  aoku_beatmap_free(&plain);
}

static void practices_targets(void) {
  aoku_mods m = with(AOKU_MOD_TP);

  m.values[AOKU_MOD_TP][AOKU_TP_SEED] = 7;

  aoku_beatmap b = real("1124896", &m);
  bool circles = b.nobjects > 0;

  for (uint32_t i = 0; i < b.nobjects; i++) {
    circles &= b.objects[i].kind == AOKU_CIRCLE;
  }

  CHECK(circles && b.first_shown == -1);
  aoku_beatmap_free(&b);
}

static void drains_to_a_fail(void) {
  aoku_mods off = none();
  aoku_beatmap b = real("1124896", &off);
  aoku_play p;

  aoku_play_init(&p, &b);
  aoku_play_advance(&p, b.objects[b.nobjects - 1].end_time + 1000);
  CHECK(p.failed && p.health < 1e-7 && aoku_play_rank(&p) == AOKU_RANK_F);
  // nothing counts once failed.
  CHECK(p.counts[AOKU_RESULT_MISS] < b.nobjects);
  aoku_play_free(&p);
  aoku_beatmap_free(&b);

  aoku_mods m = with(AOKU_MOD_NF);

  b = real("1124896", &m);
  aoku_play_init(&p, &b);
  aoku_play_advance(&p, b.objects[b.nobjects - 1].end_time + 1000);
  CHECK(!p.failed && p.counts[AOKU_RESULT_MISS] > 0);
  aoku_play_free(&p);
  aoku_beatmap_free(&b);
}

static void dies_suddenly(void) {
  aoku_mods m = with(AOKU_MOD_SD);
  aoku_beatmap b = map(&m);
  aoku_play p;

  aoku_play_init(&p, &b);
  aoku_play_advance(&p, 10000);
  CHECK(p.failed && !p.restart && p.counts[AOKU_RESULT_MISS] == 1);
  aoku_play_free(&p);
  aoku_beatmap_free(&b);

  m.values[AOKU_MOD_SD][AOKU_SD_RESTART] = true;
  b = map(&m);
  aoku_play_init(&p, &b);
  aoku_play_advance(&p, 10000);
  CHECK(p.failed && p.restart);
  aoku_play_free(&p);
  aoku_beatmap_free(&b);
}

static void wants_perfection(void) {
  aoku_mods m = with(AOKU_MOD_PF);
  aoku_beatmap b = map(&m);
  aoku_play p;

  aoku_play_init(&p, &b);
  aoku_play_move(&p, 0, (aoku_vec2){100, 100});
  aoku_play_press(&p, 1060, AOKU_KEY_LEFT);
  CHECK(p.states[0].result == AOKU_RESULT_OK && p.failed);
  aoku_play_free(&p);
  aoku_beatmap_free(&b);
}

static void lives_easy(void) {
  aoku_mods m = with(AOKU_MOD_EZ);
  aoku_beatmap b = map(&m);
  aoku_play p;

  aoku_play_init(&p, &b);
  CHECK(p.lives == 2);

  // each time the health is gone, a life brings it back.
  for (uint32_t i = 0; i < 3; i++) {
    p.health = 0;
    aoku_play_advance(&p, 1000 + 1000.0 * i + 500);
  }

  CHECK(p.failed && p.lives == 0);
  aoku_play_free(&p);
  aoku_beatmap_free(&b);
}

static void multiplies_and_ranks(void) {
  aoku_mods m = with(AOKU_MOD_HD);
  aoku_beatmap b = map(&m);
  aoku_play p;

  aoku_play_init(&p, &b);
  autoplay(&p, 0, 8000);
  CHECK(aoku_play_rank(&p) == AOKU_RANK_XH);
  CHECK(p.multiplier == aoku_mods_multiplier(&m, b.original));
  CHECK(
    aoku_play_score(&p) ==
    (uint64_t)rint((double)aoku_play_score_without_mods(&p) * p.multiplier));
  CHECK(!strcmp(aoku_rank_name(aoku_play_rank(&p)), "XH"));
  aoku_play_free(&p);
  aoku_beatmap_free(&b);
}

static void slides_classically(void) {
  aoku_mods m = with(AOKU_MOD_CL);
  aoku_beatmap b = map(&m);
  aoku_play p;

  aoku_play_init(&p, &b);
  autoplay(&p, 0, 8000);
  // the head is a tick, the tail a small one, the slider itself is judged.
  CHECK(p.counts[AOKU_RESULT_GREAT] == 4 &&
        p.counts[AOKU_RESULT_TICK_HIT] == 4);
  CHECK(p.counts[AOKU_RESULT_SMALL_TICK_HIT] == 1);
  CHECK(aoku_play_accuracy(&p) == 1);
  aoku_play_free(&p);
  aoku_beatmap_free(&b);
}

static void tracks_strictly(void) {
  aoku_mods m = with(AOKU_MOD_ST);
  aoku_beatmap b = map(&m);
  aoku_play p;

  aoku_play_init(&p, &b);
  aoku_play_move(&p, 2900, (aoku_vec2){100, 300});
  aoku_play_press(&p, 3000, AOKU_KEY_LEFT);
  CHECK(p.states[2].result == AOKU_RESULT_GREAT);
  // the ball leaves the cursor behind, the tail is missed at once.
  aoku_play_advance(&p, 3700);
  CHECK(p.states[2].tail_judged && !p.states[2].done);

  bool missed = false;

  for (uint32_t i = 0; i < p.njudgements; i++) {
    missed |= p.judgements[i].result == AOKU_RESULT_TICK_MISS &&
              p.judgements[i].time < 4000 && p.judgements[i].object == 2;
  }

  CHECK(missed);
  aoku_play_free(&p);
  aoku_beatmap_free(&b);
}

static void relaxes(void) {
  aoku_mods m = with(AOKU_MOD_RX);
  aoku_beatmap b = map(&m);
  aoku_play p;

  aoku_play_init(&p, &b);
  CHECK(aoku_play_presses(&p));
  aoku_play_move(&p, 900, (aoku_vec2){100, 100});
  aoku_play_advance(&p, 1000);
  CHECK(p.states[0].result == AOKU_RESULT_GREAT);
  aoku_play_free(&p);
  aoku_beatmap_free(&b);
}

static void alternates(void) {
  aoku_mods m = with(AOKU_MOD_AL);
  aoku_beatmap b = map(&m);
  aoku_play p;

  aoku_play_init(&p, &b);
  aoku_play_move(&p, 0, (aoku_vec2){100, 100});
  aoku_play_press(&p, 1000, AOKU_KEY_LEFT);
  aoku_play_release(&p, 1050, AOKU_KEY_LEFT);
  aoku_play_move(&p, 1500, (aoku_vec2){300, 100});
  // the same key twice is refused, the other one is taken.
  aoku_play_press(&p, 2000, AOKU_KEY_LEFT);
  CHECK(p.states[1].result == AOKU_RESULT_NONE);
  aoku_play_press(&p, 2010, AOKU_KEY_RIGHT);
  CHECK(p.states[0].result == AOKU_RESULT_GREAT);
  CHECK(p.states[1].result == AOKU_RESULT_GREAT);
  aoku_play_free(&p);
  aoku_beatmap_free(&b);
}

static void comes_from_afar(void) {
  aoku_mods m = with(AOKU_MOD_DP);
  aoku_beatmap b = map(&m);
  aoku_play p;

  aoku_play_init(&p, &b);

  const aoku_object *o = &b.objects[0];
  aoku_place far = aoku_play_place(&p, 0, o->time - o->preempt, true);
  aoku_place near = aoku_play_place(&p, 0, o->time, true);

  // a depth of 100 from a camera 200 away shows it at two thirds.
  CHECK(fabsf(far.scale_x - 2.0f / 3) < 1e-5f && far.at.x > 100);
  CHECK(near.scale_x == 1 && near.at.x == 100 && near.at.y == 100);
  aoku_play_free(&p);
  aoku_beatmap_free(&b);
}

int main(void) {
  flips_with_hard_rock();
  randomises_by_seed();
  practices_targets();
  drains_to_a_fail();
  dies_suddenly();
  wants_perfection();
  lives_easy();
  multiplies_and_ranks();
  slides_classically();
  tracks_strictly();
  relaxes();
  alternates();
  comes_from_afar();

  if (failures) {
    fprintf(stderr, "%d failed\n", failures);
    return 1;
  }

  puts("ok");
  return 0;
}

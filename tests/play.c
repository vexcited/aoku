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

// od 5: great within 49.5 ms, ok within 99.5, meh within 149.5. a beat is
// 500 ms and a slider runs 100 pixels of it.
static const char MAP[] = "osu file format v14\n"
                          "\n"
                          "[General]\n"
                          "AudioFilename: audio.mp3\n"
                          "StackLeniency: 0.7\n"
                          "\n"
                          "[Metadata]\n"
                          "Title:Test // not a comment\n"
                          "Artist:Aoku\n"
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
                          "[Colours]\n"
                          "Combo1 : 255,0,0\n"
                          "Combo2 : 0,255,0 // green\n"
                          "\n"
                          "[HitObjects]\n"
                          "100,100,1000,5,0\n"
                          "300,100,2000,1,0\n"
                          "100,300,3000,2,0,L|300:300,1,200\n"
                          "256,192,5000,12,0,7000\n";

static aoku_beatmap map(void) {
  aoku_beatmap b;

  CHECK(aoku_beatmap_decode(&b, MAP, sizeof MAP - 1) == AOKU_OK);
  aoku_beatmap_prepare(&b);
  return b;
}

static bool is(aoku_str s, const char *text) {
  return s.len == strlen(text) && !memcmp(s.at, text, s.len);
}

static void reads_the_file(void) {
  aoku_beatmap b = map();

  CHECK(b.version == 14 && b.nobjects == 4 && b.nsliders == 1);
  CHECK(is(b.audio, "audio.mp3") && is(b.artist, "Aoku"));
  CHECK(is(b.title, "Test // not a comment"));
  CHECK(b.cs == 4 && b.od == 5 && b.ar == 9);
  CHECK(b.ncolors == 2 && b.colors[0] == 0xff0000 && b.colors[1] == 0x00ff00);
  CHECK(b.ntimings == 1 && b.timings[0].beat_length == 500);
  CHECK(b.great == 49.5 && b.ok == 99.5 && b.meh == 149.5);
  CHECK(b.preempt == 600);

  const aoku_object *slider = &b.objects[2];
  const aoku_slider *s = &b.sliders[slider->slider];

  // 200 pixels at 100 a beat: two beats, a tick every half beat but the last.
  CHECK(slider->kind == AOKU_SLIDER && s->distance == 200);
  CHECK(slider->end_time == 4000 && slider->end_at.x == 300);
  CHECK(s->nnodes == 4 && b.nodes[s->nodes].time == 3250);
  CHECK(b.nodes[s->nodes + 3].kind == AOKU_NODE_TAIL);
  CHECK(b.objects[3].kind == AOKU_SPINNER && b.objects[3].end_time == 7000);
  // a head, three ticks and a tail, and one for each other object.
  CHECK(b.max_combo == 8);
  CHECK(b.objects[0].number == 1 && b.objects[1].number == 2);

  aoku_beatmap none;

  CHECK(aoku_beatmap_decode(&none, "hello\n", 6) == AOKU_ERROR_FORMAT);
  CHECK(aoku_beatmap_decode(&none, "", 0) == AOKU_ERROR_FORMAT);
  aoku_beatmap_free(&b);
}

static void misses_everything_alone(void) {
  aoku_beatmap b = map();
  aoku_play p;

  aoku_play_init(&p, &b);
  aoku_play_advance(&p, 10000);
  CHECK(aoku_play_over(&p));
  CHECK(p.counts[AOKU_RESULT_MISS] == 4);
  CHECK(p.counts[AOKU_RESULT_TICK_MISS] == 3);
  CHECK(p.counts[AOKU_RESULT_TAIL_MISS] == 1);
  CHECK(aoku_play_score(&p) == 0 && aoku_play_accuracy(&p) == 0);
  CHECK(aoku_play_rank(&p) == AOKU_RANK_D && p.highest_combo == 0);
  aoku_play_free(&p);
  aoku_beatmap_free(&b);
}

static void plays_perfectly(void) {
  aoku_beatmap b = map();
  aoku_play p;
  aoku_auto a = {};

  aoku_play_init(&p, &b);

  for (double t = 0; t < 8000; t += 4) {
    aoku_auto_play(&a, &p, t);
    p.njudgements = 0;
  }

  CHECK(aoku_play_over(&p));
  CHECK(p.counts[AOKU_RESULT_GREAT] == 4 &&
        p.counts[AOKU_RESULT_TICK_HIT] == 3);
  CHECK(p.counts[AOKU_RESULT_TAIL_HIT] == 1 && p.highest_combo == 8);
  CHECK(aoku_play_accuracy(&p) == 1 && aoku_play_rank(&p) == AOKU_RANK_X);
  // a million and what the spinner gave on top.
  CHECK(aoku_play_score(&p) == 1000000 + (uint64_t)p.bonus && p.bonus > 0);
  aoku_play_free(&p);
  aoku_beatmap_free(&b);
}

// the result a click on the first circle gets `offset` ms from its time.
static aoku_result click_at(double offset, aoku_vec2 cursor) {
  aoku_beatmap b = map();
  aoku_play p;

  aoku_play_init(&p, &b);
  aoku_play_move(&p, 0, cursor);
  aoku_play_press(&p, 1000 + offset, 1);

  aoku_result result = p.states[0].result;

  aoku_play_free(&p);
  aoku_beatmap_free(&b);
  return result;
}

static void judges_by_the_windows(void) {
  aoku_vec2 on = {100, 100};

  CHECK(click_at(0, on) == AOKU_RESULT_GREAT);
  CHECK(click_at(49.5, on) == AOKU_RESULT_GREAT);
  CHECK(click_at(-49.5, on) == AOKU_RESULT_GREAT);
  CHECK(click_at(50, on) == AOKU_RESULT_OK);
  CHECK(click_at(-99.5, on) == AOKU_RESULT_OK);
  CHECK(click_at(100, on) == AOKU_RESULT_MEH);
  CHECK(click_at(149.5, on) == AOKU_RESULT_MEH);
  // too late, it was missed already. too early, the click is a miss.
  CHECK(click_at(150, on) == AOKU_RESULT_MISS);
  CHECK(click_at(-200, on) == AOKU_RESULT_MISS);
  // far too early or off the circle, the click is for nothing.
  CHECK(click_at(-401, on) == AOKU_RESULT_NONE);
  CHECK(click_at(0, (aoku_vec2){200, 100}) == AOKU_RESULT_NONE);
  CHECK(click_at(0, (aoku_vec2){100 + 36, 100}) == AOKU_RESULT_GREAT);
}

static void waits_its_turn(void) {
  aoku_beatmap b = map();
  aoku_play p;

  // the second circle, brought close enough to show with the first, only
  // shakes when clicked before the time of the first.
  b.objects[1].time = b.objects[1].end_time = 1300;
  aoku_play_init(&p, &b);
  aoku_play_move(&p, 0, (aoku_vec2){300, 100});
  aoku_play_press(&p, 900, 1);
  CHECK(p.states[1].result == AOKU_RESULT_NONE);
  CHECK(p.njudgements == 1 && p.judgements[0].shake);
  aoku_play_release(&p, 950, 1);

  // once that time came it is taken, and the first is missed for it.
  aoku_play_press(&p, 1100, 1);
  CHECK(p.states[1].result == AOKU_RESULT_MISS);
  CHECK(p.states[0].result == AOKU_RESULT_MISS);
  aoku_play_free(&p);
  b.objects[1].time = b.objects[1].end_time = 2000;

  aoku_play_init(&p, &b);
  aoku_play_move(&p, 0, (aoku_vec2){300, 100});
  aoku_play_press(&p, 1010, 1);
  CHECK(p.states[1].result == AOKU_RESULT_NONE);
  aoku_play_release(&p, 1020, 1);
  aoku_play_press(&p, 2000, 1);
  CHECK(p.states[1].result == AOKU_RESULT_GREAT);
  CHECK(p.states[0].result == AOKU_RESULT_MISS && p.combo == 1);
  aoku_play_free(&p);
  aoku_beatmap_free(&b);
}

static void follows_sliders(void) {
  aoku_beatmap b = map();
  aoku_play p;

  // held on the head and never moved: the ball leaves the cursor behind.
  aoku_play_init(&p, &b);
  aoku_play_advance(&p, 2500);
  aoku_play_move(&p, 2900, (aoku_vec2){100, 300});
  aoku_play_press(&p, 3000, 1);
  CHECK(p.states[2].result == AOKU_RESULT_GREAT && p.states[2].tracking);
  // 50 pixels away at the first tick, inside the wider area. 100 at the next.
  aoku_play_advance(&p, 3300);
  CHECK(p.counts[AOKU_RESULT_TICK_HIT] == 1 && p.combo == 2);
  aoku_play_advance(&p, 3600);
  CHECK(p.counts[AOKU_RESULT_TICK_MISS] == 1 && p.combo == 0);
  CHECK(!p.states[2].tracking);

  // back on the ball, but the area to catch it in is the small one.
  aoku_play_move(&p, 3700, (aoku_vec2){100 + 140 + 50, 300});
  aoku_play_advance(&p, 3710);
  CHECK(!p.states[2].tracking);
  aoku_play_move(&p, 3720, (aoku_vec2){100 + 144, 300});
  aoku_play_advance(&p, 3760);
  CHECK(p.counts[AOKU_RESULT_TICK_HIT] == 2);

  // let go before the end: the tail is lost, the combo is not.
  aoku_play_release(&p, 3800, 1);
  aoku_play_advance(&p, 4100);
  CHECK(p.counts[AOKU_RESULT_TAIL_MISS] == 1 && p.combo == 1);
  CHECK(p.states[2].done);
  aoku_play_free(&p);

  // let go within the leniency of the end: the tail is kept.
  aoku_play_init(&p, &b);
  aoku_play_advance(&p, 2500);
  aoku_play_move(&p, 2900, (aoku_vec2){100, 300});
  aoku_play_press(&p, 3000, 1);

  for (double t = 3010; t <= 3970; t += 10) {
    aoku_play_move(&p, t, aoku_play_ball(&p, 2, t));
  }

  aoku_play_release(&p, 3975, 1);
  aoku_play_advance(&p, 4100);
  CHECK(p.counts[AOKU_RESULT_TAIL_HIT] == 1 &&
        p.counts[AOKU_RESULT_TICK_HIT] == 3);
  CHECK(p.combo == 5);
  aoku_play_free(&p);
  aoku_beatmap_free(&b);
}

static void spins(void) {
  aoku_beatmap b = map();
  aoku_play p;

  aoku_play_init(&p, &b);
  aoku_play_advance(&p, 4500);
  // 150 turns a minute to clear at od 5: five in two seconds.
  CHECK(p.states[3].spins_required == 5);

  // turning without a key held counts for nothing.
  for (double t = 5000; t < 5400; t += 4) {
    double angle = (t - 5000) * 0.05;

    aoku_play_move(
      &p, t,
      (aoku_vec2){256 + 50 * (float)cos(angle), 192 + 50 * (float)sin(angle)});
  }

  CHECK(p.states[3].spin == 0);
  aoku_play_press(&p, 5400, 1);

  for (double t = 5400; t < 6400; t += 4) {
    double angle = (t - 5000) * 0.05;

    aoku_play_move(
      &p, t,
      (aoku_vec2){256 + 50 * (float)cos(angle), 192 + 50 * (float)sin(angle)});
  }

  // 50 radians in the second held, near eight turns.
  CHECK(p.states[3].spins == 7 && p.counts[AOKU_RESULT_SPIN] == 7);
  aoku_play_advance(&p, 7001);
  CHECK(p.states[3].result == AOKU_RESULT_GREAT && p.bonus == 70);
  aoku_play_free(&p);
  aoku_beatmap_free(&b);
}

// the maps of the game's own tests, played without a fault.
static void clears_real_maps(void) {
  static const char *const names[] = {"1124896", "1341554", "2593923",
                                      "801165"};

  for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
    char path[1024];
    aoku_beatmap b;
    aoku_play p;
    aoku_auto a = {};

    snprintf(path, sizeof path, "%s/%s.osu", AOKU_TEST_DATA, names[i]);
    CHECK(aoku_beatmap_load(&b, path) == AOKU_OK);
    aoku_beatmap_prepare(&b);
    aoku_play_init(&p, &b);

    double end = b.objects[b.nobjects - 1].end_time + 500;

    for (double t = b.objects[0].time - 500; t <= end; t += 1000.0 / 60) {
      aoku_auto_play(&a, &p, t);
      p.njudgements = 0;
    }

    if (p.highest_combo != b.max_combo || aoku_play_accuracy(&p) != 1) {
      fprintf(stderr, "%s: combo %u of %u, %.3f%%\n", names[i], p.highest_combo,
              b.max_combo, aoku_play_accuracy(&p) * 100);
      failures++;
    }

    CHECK(aoku_play_over(&p));
    aoku_play_free(&p);
    aoku_beatmap_free(&b);
  }
}

int main(void) {
  reads_the_file();
  misses_everything_alone();
  plays_perfectly();
  judges_by_the_windows();
  waits_its_turn();
  follows_sliders();
  spins();
  clears_real_maps();

  if (failures) {
    fprintf(stderr, "%d failed\n", failures);
    return 1;
  }

  puts("ok");
  return 0;
}

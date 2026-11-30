#include <aoku/play.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now_ms(void) {
  struct timespec ts;

  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (double)ts.tv_sec * 1e3 + (double)ts.tv_nsec / 1e6;
}

// aoku-map <file.osu> [bench]: what a beatmap holds and what a perfect play
// of it scores, or how long reading it takes.
int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: %s <file.osu> [bench]\n", argv[0]);
    return 2;
  }

  aoku_beatmap b;

  if (aoku_beatmap_load(&b, argv[1]) != AOKU_OK) {
    fprintf(stderr, "cannot read %s\n", argv[1]);
    return 1;
  }

  if (argc > 2 && !strcmp(argv[2], "bench")) {
    FILE *f = fopen(argv[1], "rb");
    static char text[16 << 20];
    size_t len = f ? fread(text, 1, sizeof text, f) : 0;
    constexpr int rounds = 200;
    double decode = 1e30;
    double prepare = 1e30;

    if (f) {
      fclose(f);
    }

    aoku_beatmap_free(&b);

    for (int i = 0; i < rounds; i++) {
      double t0 = now_ms();

      aoku_beatmap_decode(&b, text, len);

      double t1 = now_ms();

      aoku_beatmap_prepare(&b);

      double t2 = now_ms();

      decode = t1 - t0 < decode ? t1 - t0 : decode;
      prepare = t2 - t1 < prepare ? t2 - t1 : prepare;
      aoku_beatmap_free(&b);
    }

    printf("%zu bytes, decode %.1f us at %.0f MB/s, prepare %.1f us\n", len,
           decode * 1000, (double)len / 1e6 / (decode / 1000), prepare * 1000);
    return 0;
  }

  aoku_beatmap_prepare(&b);

  uint32_t kinds[3] = {};

  for (uint32_t i = 0; i < b.nobjects; i++) {
    kinds[b.objects[i].kind]++;
  }

  printf("%.*s - %.*s [%.*s] by %.*s\n", (int)b.artist.len, b.artist.at,
         (int)b.title.len, b.title.at, (int)b.difficulty_name.len,
         b.difficulty_name.at, (int)b.creator.len, b.creator.at);
  printf("v%u mode %u, cs %g ar %g od %g hp %g, sv %g, tick rate %g\n",
         b.version, b.mode, b.cs, b.ar, b.od, b.hp, b.slider_multiplier,
         b.slider_tick_rate);
  printf("%u circles, %u sliders, %u spinners, %u timings, %u path points\n",
         kinds[AOKU_CIRCLE], kinds[AOKU_SLIDER], kinds[AOKU_SPINNER],
         b.ntimings, b.npoints);
  printf("max combo %u, preempt %g ms, radius %g, windows %g %g %g\n",
         b.max_combo, b.preempt, b.radius, b.great, b.ok, b.meh);

  if (argc > 2 && !strcmp(argv[2], "objects")) {
    for (uint32_t i = 0; i < b.nobjects; i++) {
      const aoku_object *o = &b.objects[i];

      printf("%u %.17g %.17g %.9g %.9g %.9g %.9g %d %u %u", o->kind, o->time,
             o->end_time, o->at.x, o->at.y, o->end_at.x, o->end_at.y, o->stack,
             o->number, o->color);

      if (o->kind == AOKU_SLIDER) {
        const aoku_slider *s = &b.sliders[o->slider];

        printf(" %.17g %u %u", s->distance, s->spans, s->nnodes);
      }

      puts("");
    }
  }

  aoku_play p;
  aoku_auto a = {};
  double end = b.nobjects ? b.objects[b.nobjects - 1].end_time + 1000 : 0;

  aoku_play_init(&p, &b);

  for (double t = b.nobjects ? b.objects[0].time - 1000 : 0; t <= end;
       t += 1000.0 / 240) {
    aoku_auto_play(&a, &p, t);
    p.njudgements = 0;
  }

  printf("auto: %llu points, %.2f%%, combo %u, rank %s, %u great %u ok %u meh"
         " %u miss, %u ticks missed, %u tails missed\n",
         (unsigned long long)aoku_play_score(&p), aoku_play_accuracy(&p) * 100,
         p.highest_combo, aoku_rank_name(aoku_play_rank(&p)),
         p.counts[AOKU_RESULT_GREAT], p.counts[AOKU_RESULT_OK],
         p.counts[AOKU_RESULT_MEH], p.counts[AOKU_RESULT_MISS],
         p.counts[AOKU_RESULT_TICK_MISS], p.counts[AOKU_RESULT_TAIL_MISS]);

  aoku_play_free(&p);
  aoku_beatmap_free(&b);
  return 0;
}

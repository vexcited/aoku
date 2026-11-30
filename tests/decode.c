#include <aoku/play.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                              \
  do {                                                           \
    if (!(cond)) {                                               \
      fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
      failures++;                                                \
    }                                                            \
  } while (0)

typedef struct {
  double start, end;
  float x, y;
} value;

// how far off a value may be, the tolerance the game's own tests take.
static constexpr double LENIENCE = 2;

static bool close_to(double a, double b) {
  return fabs(a - b) <= LENIENCE;
}

// the values the game's conversion test lists for an object: itself, or for
// a slider everything it is judged on, in time order.
static uint32_t values_of(const aoku_beatmap *b, const aoku_play *p, uint32_t i,
                          value *out, uint32_t max) {
  const aoku_object *o = &b->objects[i];
  aoku_vec2 at = aoku_play_position(p, i);
  uint32_t n = 0;

  if (o->kind != AOKU_SLIDER) {
    out[n++] = (value){o->time, o->end_time, at.x, at.y};
    return n;
  }

  const aoku_slider *s = &b->sliders[o->slider];

  out[n++] = (value){o->time, o->time, at.x, at.y};

  for (uint32_t k = 0; k < s->nnodes && n < max; k++) {
    const aoku_node *node = &b->nodes[s->nodes + k];
    aoku_vec2 along = aoku_slider_at(b, s, node->progress);
    double time = node->time;

    // the game's test times the tail where the old game judged it.
    if (node->kind == AOKU_NODE_TAIL) {
      double middle = o->time + (o->end_time - o->time) / 2;

      time = time > middle ? time : middle;
    }

    out[n++] = (value){time, time, at.x + along.x, at.y + along.y};
  }

  return n;
}

// checks a beatmap against what lazer makes of it, from the expectations of
// its own conversion tests.
static void matches_lazer(const char *name) {
  char path[1024];
  aoku_beatmap b;

  snprintf(path, sizeof path, "%s/%s.osu", AOKU_TEST_DATA, name);

  if (aoku_beatmap_load(&b, path) != AOKU_OK) {
    fprintf(stderr, "%s: cannot read\n", name);
    failures++;
    return;
  }

  aoku_beatmap_prepare(&b);

  aoku_play p;

  aoku_play_init(&p, &b);
  snprintf(path, sizeof path, "%s/%s.expected", AOKU_TEST_DATA, name);

  FILE *f = fopen(path, "r");
  static value mine[1 << 16];
  uint32_t object = 0;
  uint32_t wrong = 0;
  uint32_t count;

  CHECK(f);

  while (f && fscanf(f, " o %u", &count) == 1) {
    if (object >= b.nobjects) {
      fprintf(stderr, "%s: more objects expected than read\n", name);
      failures++;
      break;
    }

    uint32_t n = values_of(&b, &p, object, mine, 1 << 16);

    if (n != count && !wrong++) {
      fprintf(stderr, "%s: object %u has %u values, expected %u\n", name,
              object, n, count);
    }

    for (uint32_t k = 0; k < count; k++) {
      value want;

      if (fscanf(f, "%lf %lf %f %f", &want.start, &want.end, &want.x,
                 &want.y) != 4) {
        break;
      }

      if (k >= n) {
        continue;
      }

      // the expectations were made without the 24 ms old maps are moved by.
      double moved = b.version < 5 ? 24 : 0;
      bool same = close_to(mine[k].start - moved, want.start) &&
                  close_to(mine[k].end - moved, want.end) &&
                  close_to(mine[k].x, want.x) && close_to(mine[k].y, want.y);

      if (!same && wrong++ < 5) {
        fprintf(stderr,
                "%s: object %u value %u is %.3f %.3f %.3f %.3f, expected "
                "%.3f %.3f %.3f %.3f\n",
                name, object, k, mine[k].start, mine[k].end, mine[k].x,
                mine[k].y, want.start, want.end, want.x, want.y);
      }
    }

    object++;
  }

  if (object != b.nobjects) {
    fprintf(stderr, "%s: read %u objects, expected %u\n", name, b.nobjects,
            object);
    wrong++;
  }

  if (wrong) {
    fprintf(stderr, "%s: %u values differ\n", name, wrong);
    failures++;
  }

  if (f) {
    fclose(f);
  }

  aoku_play_free(&p);
  aoku_beatmap_free(&b);
}

// the sounds of objects, as lazer's decoder leaves them: what an object
// names, and the timing a little past it for the rest.
static void reads_samples(void) {
  static const char text[] =
    "osu file format v14\n\n"
    "[General]\nSampleSet: Soft\n\n"
    "[Difficulty]\nSliderMultiplier:1\nSliderTickRate:1\n\n"
    "[TimingPoints]\n"
    "0,500,4\n"
    "1000,-100,4,3,2,40,0,0\n"
    "1996,-100,4,1,0,70,0,0\n"
    "3000,-100,4,0,5,0,0,0\n\n"
    "[HitObjects]\n"
    "10,10,500,1,0\n"
    "10,10,1000,1,10,2:1:7:90:hit.wav\n"
    "10,10,2000,2,2,L|110:10,2,100,4|0|8,1:2|0:0|3:0,2:0:0:0:\n"
    "256,192,2800,12,4,2999,0:3:0:0:\n";
  aoku_beatmap b;

  CHECK(aoku_beatmap_decode(&b, text, sizeof text - 1) == AOKU_OK);
  aoku_beatmap_prepare(&b);
  CHECK(b.nobjects == 4 && b.ntimings == 4);
  // nothing said: the bank of [General], every sound at 100.
  CHECK(b.timings[0].bank == AOKU_BANK_SOFT && b.timings[0].volume == 100);
  // no bank is the normal one.
  CHECK(b.timings[3].bank == AOKU_BANK_NORMAL && b.timings[3].custom == 5);

  const aoku_sample *s = &b.objects[0].sample;

  CHECK(s->bank == AOKU_BANK_SOFT && s->addition_bank == AOKU_BANK_SOFT);
  CHECK(s->volume == 100 && s->custom == 0 && !s->layered && !s->file.len);

  // what it names wins, others without the normal one make that one layered,
  // and a file is the beatmap's own.
  s = &b.objects[1].sample;
  CHECK(s->bank == AOKU_BANK_SOFT && s->addition_bank == AOKU_BANK_NORMAL);
  CHECK(s->volume == 90 && s->custom == 1 && s->layered);
  CHECK(s->file.len == 7 && !memcmp(s->file.at, "hit.wav", 7));

  // a slider: its own sounds take the timing just past its start, each end
  // of a span the one just past its own time.
  const aoku_slider *sl = &b.sliders[b.objects[2].slider];

  s = &b.objects[2].sample;
  CHECK(s->sounds == 2 && s->bank == AOKU_BANK_SOFT && s->volume == 70);
  CHECK(s->addition_bank == AOKU_BANK_SOFT);
  CHECK(sl->nsamples == 3);
  CHECK(sl->samples[0].sounds == 4 && sl->samples[0].bank == AOKU_BANK_NORMAL);
  CHECK(sl->samples[0].addition_bank == AOKU_BANK_SOFT);
  // no bank on an end leaves it to the timing, whatever the slider names.
  CHECK(sl->samples[1].sounds == 0 && sl->samples[1].bank == AOKU_BANK_NORMAL);
  CHECK(sl->samples[2].sounds == 8 && sl->samples[2].bank == AOKU_BANK_DRUM);
  CHECK(sl->samples[2].addition_bank == AOKU_BANK_DRUM);
  // it ends at 3000: the tail is under the last timing, no volume there
  // being the quietest there is.
  CHECK(sl->samples[2].volume == 0 && sl->samples[2].custom == 5);
  CHECK(sl->samples[1].volume == 70 && sl->samples[1].custom == 0);

  // a spinner takes the timing past its end.
  s = &b.objects[3].sample;
  CHECK(s->bank == AOKU_BANK_NORMAL && s->addition_bank == AOKU_BANK_DRUM);
  CHECK(s->custom == 5 && s->layered);
  aoku_beatmap_free(&b);
}

int main(void) {
  reads_samples();
  static const char *const names[] = {
    "basic",
    "colinear-perfect-curve",
    "slider-ticks",
    "slider-ticks-edge-case",
    "slider-paths-edge-case",
    "repeat-slider",
    "uneven-repeat-slider",
    "old-stacking",
    "multi-segment-slider",
    "nan-slider",
    "1124896",
    "1341554",
    "2593923",
    "801165",
  };

  for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
    matches_lazer(names[i]);
  }

  if (failures) {
    fprintf(stderr, "%d failed\n", failures);
    return 1;
  }

  puts("ok");
  return 0;
}

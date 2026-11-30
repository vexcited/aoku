#include "nightcore.h"

#include <math.h>

// the beats of lazer's container: two to a beat, none shorter than 50 ms,
// counted by segments of four bars.
static constexpr int32_t DIVISOR = 2;
static constexpr double SHORTEST = 50;
static constexpr int32_t BARS = 4;
// the point of a stopped clock, lazer's default one.
static constexpr int64_t STOPPED = -1;

void nightcore_start(nightcore *n) {
  *n = (nightcore){.point = STOPPED - 1, .played = -1};
}

// the point setting the tempo at `time`, the first one before them all.
// under 0 for a map that has none.
static int64_t point_at(const aoku_beatmap *b, double time) {
  const aoku_timing *at = aoku_timing_at(b, time);
  int64_t i = at == &b->lead ? -1 : at - b->timings;

  while (i >= 0 && !b->timings[i].uninherited) {
    i--;
  }

  for (uint32_t k = 0; i < 0 && k < b->ntimings; k++) {
    if (b->timings[k].uninherited) {
      i = k;
    }
  }

  return i;
}

uint32_t nightcore_at(nightcore *n, const aoku_beatmap *b, double time,
                      bool running) {
  aoku_timing point = {.beat_length = 1000, .meter = 4};
  int64_t which = running ? point_at(b, time) : STOPPED;

  if (which >= 0) {
    point = b->timings[which];
  }

  double length = point.beat_length / DIVISOR;

  while (length < SHORTEST) {
    length *= 2;
  }

  int32_t beat =
    (int32_t)((time - point.time) / length) - (point.omit_first_bar ? 1 : 0);

  // the beats before the point are off by one in lazer.
  if (time < point.time) {
    beat--;
  }

  if (which == n->point && beat == n->beat) {
    return 0;
  }

  n->point = which;
  n->beat = beat;

  if (!running) {
    n->counting = false;
    return 0;
  }

  int32_t segment = (int32_t)point.meter * DIVISOR * BARS;

  if (!n->counting || beat < n->first) {
    n->first = beat < 0 ? 0 : beat / segment * segment;
    n->counting = true;
  }

  if (beat < n->first || beat == n->played) {
    return 0;
  }

  n->played = beat;

  uint32_t bits = 0;
  int32_t in = beat % segment;
  // stable's: a tick rate that is not even has no offbeat for the hats.
  bool hats = fabs(fmod(b->slider_tick_rate, 2)) < 1e-7;

  if (in == 0 && (beat > 0 || !point.omit_first_bar)) {
    bits |= NIGHTCORE_FINISH;
  }

  switch (point.meter) {
    case 3:
      bits |= in % 6 == 0   ? NIGHTCORE_KICK
              : in % 6 == 3 ? NIGHTCORE_CLAP
              : hats        ? NIGHTCORE_HAT
                            : 0;
      break;

    case 4:
      bits |= in % 4 == 0   ? NIGHTCORE_KICK
              : in % 4 == 2 ? NIGHTCORE_CLAP
              : hats        ? NIGHTCORE_HAT
                            : 0;
      break;

    default:
      break;
  }

  return bits;
}

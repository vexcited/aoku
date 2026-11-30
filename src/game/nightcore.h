#ifndef AOKU_NIGHTCORE_H
#define AOKU_NIGHTCORE_H

#include <aoku/beatmap.h>

// the samples lazer's nightcore plays on a beat.
enum {
  NIGHTCORE_HAT = 1 << 0,
  NIGHTCORE_CLAP = 1 << 1,
  NIGHTCORE_KICK = 1 << 2,
  NIGHTCORE_FINISH = 1 << 3,
};

// lazer's NightcoreBeatContainer, a BeatSyncedContainer of half beats.
typedef struct {
  // the beat of the last frame and the point setting the tempo it was of.
  int32_t beat;
  int64_t point;
  // the beat its segments of four bars count from, while the clock runs,
  // and the last one played.
  int32_t first, played;
  bool counting;
} nightcore;

void nightcore_start(nightcore *n);
// the samples to play in a frame at `time` of `b`, NIGHTCORE_ bits. nothing
// is played while the clock of the play is not `running`.
uint32_t nightcore_at(nightcore *n, const aoku_beatmap *b, double time,
                      bool running);

#endif

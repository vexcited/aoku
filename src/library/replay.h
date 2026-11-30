#ifndef AOKU_REPLAY_H
#define AOKU_REPLAY_H

#include "library.h"

enum {
  REPLAY_LEFT = 1 << 0,
  REPLAY_RIGHT = 1 << 1,
};

typedef struct {
  // milliseconds of the map.
  double time;
  float x, y;
  uint8_t held;
} replay_frame;

// what the player did during a play, as lazer keeps it: where the pointer
// was and what was held, every so often and each time a key moved.
typedef struct {
  replay_frame *frames;
  uint32_t nframes, room;
} replay;

void replay_clear(replay *r);
void replay_free(replay *r);
// a moment of the play. one that only tells the time passing is dropped
// when the one before it is less than a sixtieth of a second old, as lazer
// records, unless `important`: a key moved.
void replay_add(replay *r, double time, float x, float y, uint8_t held,
                bool important);

// the file lazer keeps of a play, an .osr, from malloc. nullptr when out of
// memory.
uint8_t *replay_encode(const replay *r, const library *l,
                       const library_score *sc, size_t *len);

// `len` bytes as an lzma stream with its header of 13 bytes, the way an .osr
// holds its parts. from malloc.
uint8_t *replay_lzma(const uint8_t *bytes, size_t len, size_t *out_len);

#endif

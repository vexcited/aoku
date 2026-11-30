#ifndef AOKU_RISERS_H
#define AOKU_RISERS_H

#include "canvas.h"

// lazer's TrianglesV2 as its LoadingSpinner has them: the outlines of a few
// triangles, 0.4 of lazer's size, rising in a box.

constexpr uint32_t RISERS_MOST = 4;

// where the top of one is in the box, from 0 to 1, and how fast it rises.
typedef struct {
  float x, y, speed;
} riser;

typedef struct {
  riser all[RISERS_MOST];
  uint32_t count;
  // when they last rose, in milliseconds.
  double rose;
} risers;

// they rise up to `time` in a box of `width` by `height` units, as many as
// lazer's SpawnRatio `ratio` has in it, at its Velocity `velocity`. the
// first call makes them, anywhere in the box.
void risers_rise(risers *r, float width, float height, float ratio,
                 float velocity, double time);
// they stay where they are until they rise again.
void risers_rest(risers *r);
// draws them in the box about `at`, `k` pixels to a unit. they are upright
// on the screen in a box turned by `angle`: drawn turned with it, from
// where they are turned back. `top` of `color` at the top of the box, all
// of it at its bottom.
void risers_draw(canvas *c, const risers *r, civue_vec2 at, float width,
                 float height, float k, float angle, civue_color color,
                 float top);

#endif

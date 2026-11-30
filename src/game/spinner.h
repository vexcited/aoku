#ifndef AOKU_SPINNER_H
#define AOKU_SPINNER_H

#include "canvas.h"
#include "risers.h"

// lazer's LoadingSpinner as its overlays have it, and its LoadingLayer.

typedef struct {
  // its triangles: in its box, and in its ring.
  risers boxed, ringed;
  canvas_image notch;
} spinner;

void spinner_init(spinner *s, canvas *c);
void spinner_free(spinner *s, canvas *c);
// `wide` units of `u` pixels about `at`, in its box when `boxed`.
void spinner_draw(spinner *s, canvas *c, aoku_vec2 at, float wide, float u,
                  bool boxed, float alpha, double time);
// lazer's LoadingLayer over `r`: what is under it dimmed, its spinner in
// its box.
void spinner_layer(spinner *s, canvas *c, civue_rect r, float corner, float u,
                   float alpha, double time);

#endif

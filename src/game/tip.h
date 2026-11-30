#ifndef AOKU_TIP_H
#define AOKU_TIP_H

#include "canvas.h"
#include "tween.h"

#include <math.h>

// lazer's TooltipContainer with its OsuTooltip, for an overlay: shown once
// the pointer stayed 220 ms within 20 units of where it stopped, and going
// 150 ms after it left.

static constexpr int32_t TIP_NONE = -1;

typedef struct {
  // what the pointer rests on, since when and where, and what is shown.
  int32_t of, last;
  double since;
  aoku_vec2 still;
  bool shown;
  tween alpha;
} tip;

static inline void tip_init(tip *t) {
  *t = (tip){.of = TIP_NONE, .last = TIP_NONE};
}

// the pointer is on `target` at `time`, TIP_NONE for nothing with a tip.
static inline void tip_follow(tip *t, int32_t target, aoku_vec2 pointer,
                              float u, double time) {
  if (target != t->of) {
    t->of = target;
    t->since = time;
    t->still = pointer;

    if (t->shown && target == TIP_NONE) {
      t->shown = false;
      tween_to(&t->alpha, time, 0, 150, 300, EASE_OUT_QUINT);
    }
    else if (t->shown) {
      t->last = target;
    }
  }

  if (target == TIP_NONE || t->shown) {
    return;
  }

  float dx = (pointer.x - t->still.x) / u;
  float dy = (pointer.y - t->still.y) / u;

  if (dx * dx + dy * dy > 20 * 20) {
    t->still = pointer;
    t->since = time;
  }

  if (time - t->since >= 220) {
    t->shown = true;
    t->last = target;
    tween_to(&t->alpha, time, 1, 0, 300, EASE_OUT_QUINT);
  }
}

// gone at once, as with what it was of.
static inline void tip_drop(tip *t) {
  t->of = t->last = TIP_NONE;
  t->shown = false;
  tween_set(&t->alpha, 0);
}

// `text` under and right of the pointer, above it when there is no room
// under, on a surface `width` by `height` pixels.
static inline void tip_draw(canvas *c, const tip *t, const char *text,
                            aoku_vec2 pointer, float u, float width,
                            float height, double time) {
  static constexpr float RADIUS = 14;
  float alpha = tween_at(&t->alpha, time);

  if (alpha <= 0 || t->last == TIP_NONE || !text[0]) {
    return;
  }

  canvas_style style = {.size = 16 * u, .weight = 400};
  float w = canvas_text(c, text, (aoku_vec2){}, style, (civue_color){}) / u;

  w += 10;

  float h = 16 + 10;
  float cx = pointer.x / u, cy = pointer.y / u;
  float x = fminf(cx + RADIUS * 0.7071f, width / u - w - 5);
  float across = fmaxf(0, x - cx);
  float down = sqrtf(fmaxf(0, RADIUS * RADIUS - across * across));
  float y =
    cy + RADIUS * 0.7071f > height / u - h - 5 ? cy - down - h : cy + down;
  civue_rect r = {x * u, y * u, (x + w) * u, (y + h) * u};

  civue_dl_shadow(&c->list, r, 5 * u, 5 * u, rgb(0x000000, 0.25f * alpha));
  civue_dl_fill(&c->list, r, 5 * u, rgb(0x333333, 0.9f * alpha));
  canvas_text(c, text, (aoku_vec2){(x + 5) * u, (y + 5 + 8) * u}, style,
              fade(CANVAS_WHITE, alpha));
}

#endif

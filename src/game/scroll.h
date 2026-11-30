#ifndef AOKU_SCROLL_H
#define AOKU_SCROLL_H

#include "canvas.h"
#include "tween.h"

#include <math.h>

// osu!framework's ScrollContainer: how fast the scroll closes on its target
// per ms after a jump, a wheel, a trackpad and a drag, how far past the ends
// the target goes, and the units of a line of the wheel.
static constexpr float SCROLL_JUMP = 0.01f;
static constexpr float SCROLL_WHEEL = 0.01f;
static constexpr float SCROLL_PRECISE = 0.05f;
static constexpr float SCROLL_DRAG = 0.0035f;
static constexpr float SCROLL_EXTENSION = 500;
static constexpr float SCROLL_DISTANCE = 80;

typedef struct {
  float decay;
  // how far past the ends the target goes, SCROLL_EXTENSION when 0.
  float extension;
  // the target it last set. one set elsewhere is a jump.
  float aimed;
  // where the pointer of a drag is and when it last moved, and the averages
  // of its moves and of the time between them.
  float y;
  double last, average_time, average_delta;
} scroll_motion;

static inline float scroll_extension(const scroll_motion *m) {
  return m->extension > 0 ? m->extension : SCROLL_EXTENSION;
}

// osu!framework's lines of a scroll, 10 pixels of a wheel and 10 points of
// a trackpad.
static inline float scroll_lines(const canvas *c, float d) {
  return d / (10 * (c->density > 0 ? c->density : 1));
}

// its OnMouseDown: a press stops the scroll where it is.
static inline void scroll_grab(scroll_motion *m, float scroll, float *to,
                               float y, double time) {
  *to = scroll;
  m->aimed = scroll;
  m->y = y;
  m->last = time;
  m->average_time = 0;
  m->average_delta = 0;
}

// its OnDrag: the pointer is `y` units down, which gives the drag its speed.
static inline void scroll_follow(scroll_motion *m, float y, double time) {
  double dt = fmax(time - m->last, 0);
  double k = pow(0.95, dt);

  m->average_time = m->average_time * k + dt;
  m->average_delta = m->average_delta * k - (y - m->y);
  m->y = y;
  m->last = time;
}

// where a drag puts the scroll it would take to `to`: half as far past
// the ends.
static inline float scroll_dragged(const scroll_motion *m, float to,
                                   float most) {
  float held = clampf(to, 0, most);
  float extension = scroll_extension(m);

  return clampf(held + (to - held) / 2, -extension, most + extension);
}

// its OnDragEnd: a drag let go while moving goes on and slows down.
static inline void scroll_fling(scroll_motion *m, float scroll, float *to,
                                float most, double time) {
  *to = scroll;
  m->aimed = scroll;

  if (m->average_time <= 0) {
    return;
  }

  double speed = m->average_delta / m->average_time;

  if (fabs(pow(0.95, time - m->last) * speed) < 0.1) {
    speed = 0;
  }

  float distance = (float)(speed / (1 - exp(-SCROLL_DRAG)));
  float extension = scroll_extension(m);

  *to = clampf(*to + distance, -extension, most + extension);
  m->decay = SCROLL_DRAG;
  m->aimed = *to;
}

// its OnScroll, `lines` up.
static inline void scroll_wheel(scroll_motion *m, float *to, float most,
                                float lines, bool precise) {
  float extension = scroll_extension(m);

  *to = clampf(*to - SCROLL_DISTANCE * lines, -extension, most + extension);
  m->decay = precise ? SCROLL_PRECISE : SCROLL_WHEEL;
  m->aimed = *to;
}

// its updatePosition: the scroll heads for its target, and the target back
// within the ends once past them.
static inline void scroll_step(scroll_motion *m, float *scroll, float *to,
                               float most, bool dragging, float dt) {
  if (*to != m->aimed || m->decay <= 0) {
    m->decay = SCROLL_JUMP;
  }

  float decay = m->decay;

  if (!dragging && (*scroll < 0 || *scroll > most) &&
      (*to < -0.01f || *to > most + 0.01f)) {
    float extension = scroll_extension(m);

    *to = clampf(*to, -extension, most + extension);

    if ((*scroll < *to && *to < 0) || (*scroll > *to && *to > most)) {
      decay = 0.024f;
    }

    *to = lerp(clampf(*to, 0, most), *to, expf(-0.012f * dt));

    if (fabsf(clampf(*to, 0, most) - *to) < 0.001f) {
      *to = clampf(*to, 0, most);
    }
  }

  if (!dragging) {
    *scroll = lerp(*to, *scroll, expf(-decay * dt));

    if (fabsf(*scroll - *to) < 0.001f) {
      *scroll = *to;
    }
  }

  m->aimed = *to;
}

#endif

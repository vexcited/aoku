#ifndef AOKU_TWEEN_H
#define AOKU_TWEEN_H

#include <math.h>
#include <stdint.h>

// the easings of osu!framework the screens move with.
typedef enum : uint8_t {
  EASE_NONE,
  EASE_IN,
  EASE_OUT,
  EASE_IN_SINE,
  EASE_OUT_SINE,
  EASE_IN_OUT_SINE,
  EASE_IN_QUINT,
  EASE_OUT_QUINT,
  EASE_OUT_CUBIC,
  EASE_IN_OUT_CUBIC,
  EASE_IN_OUT_QUART,
  EASE_OUT_QUART,
  EASE_OUT_EXPO,
  EASE_IN_OUT_EXPO,
  EASE_OUT_ELASTIC,
  EASE_OUT_ELASTIC_HALF,
  EASE_OUT_ELASTIC_QUARTER,
  EASE_IN_CUBIC,
  EASE_IN_OUT_QUINT,
  EASE_OUT_QUAD,
  EASE_OUT_POW10,
  EASE_OUT_BOUNCE,
} ease;

// a value on its way to another, as the transforms of osu!framework are.
typedef struct {
  float from, to;
  double start, length;
  ease kind;
} tween;

static inline float eased(ease kind, float t) {
  static constexpr float TURN = 2 * (float)M_PI / 0.3f;
  // what osu!framework adds for an expo to end where it is headed.
  static constexpr float OFFSET = 1.0f / 1024;

  switch (kind) {
    case EASE_IN:
      return t * t;

    case EASE_OUT:
      return t * (2 - t);

    case EASE_IN_SINE:
      return 1 - cosf(t * (float)M_PI / 2);

    case EASE_OUT_SINE:
      return sinf(t * (float)M_PI / 2);

    case EASE_IN_OUT_SINE:
      return 0.5f - 0.5f * cosf(t * (float)M_PI);

    case EASE_IN_QUINT:
      return t * t * t * t * t;

    case EASE_OUT_QUINT:
      return 1 - powf(1 - t, 5);

    case EASE_OUT_CUBIC:
      return 1 - powf(1 - t, 3);

    case EASE_IN_OUT_CUBIC:
      return t < 0.5f ? 4 * t * t * t : 1 - powf(2 - 2 * t, 3) / 2;

    case EASE_IN_OUT_QUART:
      return t < 0.5f ? 8 * t * t * t * t : 1 - 8 * powf(t - 1, 4);

    case EASE_OUT_QUART:
      return 1 - powf(1 - t, 4);

    case EASE_OUT_EXPO:
      return 1 - powf(2, -10 * t);

    case EASE_IN_OUT_EXPO:
      return t < 0.5f
               ? 0.5f * (powf(2, 20 * t - 10) + OFFSET * (2 * t - 1))
               : 1 - 0.5f * (powf(2, -20 * t + 10) + OFFSET * (1 - 2 * t));

    case EASE_OUT_ELASTIC:
      return powf(2, -10 * t) * sinf((t - 0.075f) * TURN) + 1;

    case EASE_OUT_ELASTIC_HALF:
      return powf(2, -10 * t) * sinf((0.5f * t - 0.075f) * TURN) + 1;

    case EASE_OUT_ELASTIC_QUARTER:
      return powf(2, -10 * t) * sinf((0.25f * t - 0.075f) * TURN) + 1;

    case EASE_IN_CUBIC:
      return t * t * t;

    case EASE_IN_OUT_QUINT:
      return t < 0.5f ? 16 * powf(t, 5) : 1 - powf(2 - 2 * t, 5) / 2;

    case EASE_OUT_QUAD:
      return t * (2 - t);

    case EASE_OUT_POW10:
      return 1 - powf(1 - t, 11);

    case EASE_OUT_BOUNCE:
      if (t < 1 / 2.75f) {
        return 7.5625f * t * t;
      }

      if (t < 2 / 2.75f) {
        t -= 1.5f / 2.75f;
        return 7.5625f * t * t + 0.75f;
      }

      if (t < 2.5f / 2.75f) {
        t -= 2.25f / 2.75f;
        return 7.5625f * t * t + 0.9375f;
      }

      t -= 2.625f / 2.75f;
      return 7.5625f * t * t + 0.984375f;

    default:
      return t;
  }
}

static inline float tween_at(const tween *t, double time) {
  if (time >= t->start + t->length) {
    return t->to;
  }

  if (time <= t->start) {
    return t->from;
  }

  float along = (float)((time - t->start) / t->length);

  return t->from + (t->to - t->from) * eased(t->kind, along);
}

static inline void tween_set(tween *t, float value) {
  *t = (tween){.from = value, .to = value};
}

// heads for `to` from where it is at `time`, after `delay`.
static inline void tween_to(tween *t, double time, float to, double delay,
                            double length, ease kind) {
  *t = (tween){
    .from = tween_at(t, time),
    .to = to,
    .start = time + delay,
    .length = length,
    .kind = kind,
  };
}

static inline float lerp(float a, float b, float t) {
  return a + (b - a) * t;
}

// two moves one after the other. the second has no length when there is
// only one.
static inline float chain_at(const tween pair[2], double time) {
  return pair[1].length > 0 && time >= pair[1].start ? tween_at(&pair[1], time)
                                                     : tween_at(&pair[0], time);
}

// heads for `to` from where it is, then for `then`, each in `length`.
static inline void chain_to(tween pair[2], double time, float to, float then,
                            double length, ease first, ease second) {
  float from = chain_at(pair, time);

  pair[0] = (tween){from, to, time, length, first};
  pair[1] = (tween){to, then, time + length, length, second};
}

static inline void chain_end(tween pair[2], double time, float to,
                             double length, ease kind) {
  float from = chain_at(pair, time);

  pair[0] = (tween){from, to, time, length, kind};
  pair[1] = (tween){};
}

#endif

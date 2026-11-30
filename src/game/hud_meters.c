#include "hud_parts.h"

#include <math.h>
#include <stdcountof.h>
#include <string.h>

// lazer's ColourHitErrorMeter: shapes 8 big, moving over 200.
static constexpr float SHAPE = 8;
static constexpr double SHAPE_MOVE = 200;
// lazer's AimErrorMeter: 100 big, its disc 0.85 of it, and how many of
// its markers show before the oldest goes quickly.
static constexpr float AIM = 100, INNER = 0.85f;
static constexpr uint32_t AIMS_MOST = 30;
static constexpr double AIM_IN = 100, AIM_OUT = 5000, AIM_GONE = 300;

void meters_restart(hud *h) {
  h->ncolours = 0;
  h->naims = 0;
  h->aim_has_last = false;

  for (uint32_t m = 0; m < 2; m++) {
    h->aim_average[m] = h->aim_from[m] = (aoku_vec2){};
    h->aim_averaged[m] = false;
    h->aim_moved[m] = -INFINITY;
  }
}

// lazer's IsScorable without the bonus: what the colour meter shows.
static bool coloured(aoku_result r) {
  switch (r) {
    case AOKU_RESULT_MISS:
    case AOKU_RESULT_MEH:
    case AOKU_RESULT_OK:
    case AOKU_RESULT_GREAT:
    case AOKU_RESULT_TICK_MISS:
    case AOKU_RESULT_TICK_HIT:
    case AOKU_RESULT_TAIL_HIT:
    case AOKU_RESULT_SMALL_TICK_MISS:
    case AOKU_RESULT_SMALL_TICK_HIT:
      return true;

    default:
      return false;
  }
}

static aoku_vec2 average_at(const hud *h, uint32_t m, double time) {
  float t = eased(EASE_OUT_QUINT,
                  clampf((float)((time - h->aim_moved[m]) / 800), 0, 1));

  return (aoku_vec2){lerp(h->aim_from[m].x, h->aim_average[m].x, t),
                     lerp(h->aim_from[m].y, h->aim_average[m].y, t)};
}

// when a marker of the aim meter is gone.
static double aim_end(const aim *a) {
  return isfinite(a->gone) ? a->gone + AIM_GONE : a->time + AIM_IN + AIM_OUT;
}

static uint32_t aim_rgb(aoku_vec2 at) {
  float distance = hypotf(at.x, at.y);

  return distance >= 0.5f * INNER    ? 0xed1121
         : distance >= 0.35f * INNER ? 0xffcc22
         : distance >= 0.2f * INNER  ? 0x88b300
                                     : 0x66ccff;
}

static void colours_judged(hud *h, const aoku_judgement *j) {
  if (!coloured(j->result)) {
    return;
  }

  if (h->ncolours == countof(h->colours)) {
    memmove(h->colours, h->colours + 1, sizeof h->colours - sizeof *h->colours);
    h->ncolours--;
  }

  // the newest is on top, the flow moving the others down.
  for (uint32_t i = 0; i < h->ncolours; i++) {
    tween *below = &h->colours[i].below;

    tween_to(below, j->time, below->to + 1, 0, SHAPE_MOVE, EASE_OUT_QUINT);
  }

  colour_shape *c = &h->colours[h->ncolours++];

  *c = (colour_shape){.rgb = hud_judgement_rgb(j->result), .time = j->time};
  tween_set(&c->below, 0);
}

static aoku_vec2 clamped(aoku_vec2 v) {
  return (aoku_vec2){clampf(v.x, -0.5f, 0.5f), clampf(v.y, -0.5f, 0.5f)};
}

// a press of a circle, put as lazer's AimErrorMeter puts it: from where the
// circle was, and turned so the circle before is towards the bottom left.
static void aim_judged(hud *h, const aoku_play *p, const aoku_judgement *j) {
  if (!j->has_pressed) {
    return;
  }

  float radius = p->map->radius;
  aoku_vec2 end = aoku_play_position(p, j->object);
  aoku_vec2 hit = {end.x + j->pressed.x, end.y + j->pressed.y};
  aoku_vec2 placed[2] = {
    {j->pressed.x / radius / 2 * INNER, j->pressed.y / radius / 2 * INNER},
  };

  placed[1] = placed[0];

  // lazer's AccuracyHeatmap.FindRelativeHitPosition, turned by 45.
  if (h->aim_has_last) {
    aoku_vec2 last = h->aim_last;
    double hit_angle = atan2(end.y - hit.y, hit.x - end.x);
    double last_angle = atan2(end.y - last.y, last.x - end.x);
    double turned = last_angle - hit_angle - 45 * M_PI / 180;
    float distance = hypotf(hit.x - end.x, hit.y - end.y) / radius;

    placed[1] = (aoku_vec2){-distance * (float)cos(turned) * INNER / 2,
                            -distance * (float)sin(turned) * INNER / 2};
  }

  uint32_t count = h->naims < countof(h->aims) ? h->naims : countof(h->aims);
  uint32_t alive = 0;
  aim *oldest = nullptr;

  for (uint32_t i = h->naims - count; i < h->naims; i++) {
    aim *a = &h->aims[i % countof(h->aims)];

    if (aim_end(a) > j->time) {
      alive++;
    }

    if (!oldest && aim_end(a) > j->time + AIM_GONE * 1.1) {
      oldest = a;
    }
  }

  if (alive > AIMS_MOST && oldest) {
    oldest->gone = j->time;
  }

  aim *a = &h->aims[h->naims++ % countof(h->aims)];

  *a = (aim){.time = j->time, .gone = INFINITY};

  for (uint32_t m = 0; m < 2; m++) {
    aoku_vec2 at = clamped(placed[m]);
    aoku_vec2 before = h->aim_averaged[m] ? h->aim_average[m] : at;

    a->at[m] = at;
    a->rgb[m] = aim_rgb(at);
    h->aim_from[m] = average_at(h, m, j->time);
    h->aim_average[m] =
      (aoku_vec2){0.1f * at.x + 0.9f * before.x, 0.1f * at.y + 0.9f * before.y};
    h->aim_averaged[m] = true;
    h->aim_moved[m] = j->time;
  }

  h->aim_last = end;
  h->aim_has_last = true;
}

void meters_judged(hud *h, const aoku_play *p, const aoku_judgement *j) {
  colours_judged(h, j);
  aim_judged(h, p, j);
}

/* ========================================================================== */
/* the colour hit error meter.                                                */
/* ========================================================================== */

static void colours_draw(hud *h, const hud_frame *f, const placed *at) {
  uint32_t count = (uint32_t)clampf(roundf(at->set.judgement_count), 1, 50);
  float spacing = at->set.judgement_spacing;
  float tall = (float)count * (SHAPE + spacing) - spacing;
  spot s = hud_put(f, at, SHAPE, tall, 0, 0, 0, 0);
  float k = fabsf(s.ky);

  for (uint32_t i = 0; i < h->ncolours; i++) {
    const colour_shape *c = &h->colours[i];
    uint32_t newer = h->ncolours - 1 - i;
    float in = eased(EASE_OUT_QUINT,
                     clampf((float)((f->time - c->time) / SHAPE_MOVE), 0, 1));
    float alpha = in;

    // past the count, the one that pushed it out fades it away.
    if (newer >= count) {
      double removed = h->colours[i + count].time;
      float out = clampf((float)((f->time - removed) / SHAPE_MOVE), 0, 1);
      float then =
        eased(EASE_OUT_QUINT,
              clampf((float)((removed - c->time) / SHAPE_MOVE), 0, 1));

      alpha = then * (1 - eased(EASE_OUT_QUINT, out));
    }

    if (alpha <= 0) {
      continue;
    }

    float y =
      tween_at(&c->below, f->time) * (SHAPE + spacing) - SHAPE * (1 - in);
    civue_rect r = hud_rect(s, 0, y, SHAPE, SHAPE);
    civue_color color = rgb(c->rgb, alpha);

    if (at->set.judgement_shape == 1) {
      hud_fill(h, r, color, false);
    }
    else {
      hud_round(h, r, SHAPE / 2 * k, color);
    }
  }
}

/* ========================================================================== */
/* the aim error meter.                                                       */
/* ========================================================================== */

// the middle of what is drawn and the pixels a unit is along each side.
typedef struct {
  aoku_vec2 c;
  float kx, ky;
} middle;

static civue_vec2 on(middle m, float x, float y) {
  return (civue_vec2){m.c.x + x * m.kx, m.c.y + y * m.ky};
}

// lazer's Circle `length` long and `width` wide with its middle at `x`,
// `y`, turned `turn` degrees clockwise from standing.
static void capsule(hud *h, middle m, float x, float y, float length,
                    float width, float turn, civue_color color) {
  float a = turn * (float)M_PI / 180;
  float half = fmaxf(length - width, 0) / 2;
  float dx = -sinf(a) * half;
  float dy = cosf(a) * half;

  civue_dl_line(&h->c->list, on(m, x - dx, y - dy), on(m, x + dx, y + dy),
                width * fabsf(m.ky), color, false);
}

// a marker of `size`: two bars a quarter as wide, crossed as an x, or as a
// plus when `plus`.
static void marker(hud *h, middle m, float size, bool plus, civue_color c) {
  if (size <= 0 || c.a <= 0) {
    return;
  }

  float turn = plus ? 0 : 45;

  capsule(h, m, 0, 0, size, size / 4, turn, c);
  capsule(h, m, 0, 0, size, size / 4, turn + 90, c);
}

static void aim_draw(hud *h, const hud_frame *f, const placed *at) {
  uint32_t m = at->set.position_display_style == 1;
  spot s = hud_put(f, at, AIM, AIM, 0, 0, 0, 0);
  middle frame = {{s.x + AIM / 2 * s.kx, s.y + AIM / 2 * s.ky}, s.kx, s.ky};
  bool turned = h->turn != 0;
  civue_color white = CANVAS_WHITE;
  float k = fabsf(s.ky);

  // put on their own, all of it stays upright.
  if (!m && turned) {
    frame.c = hud_turned(h, frame.c);
    civue_dl_set_turn(&h->c->list, 0, (civue_vec2){});
  }

  disc(&h->c->list, frame.c, AIM * INNER / 2 * k,
       (civue_color){0.5f, 0.5f, 0.5f, 0.3f}, white, 2 * k);

  // from the circle before, an arrow towards the top right.
  if (m) {
    float length = AIM * (INNER + 0.2f);
    float c = cosf((float)M_PI / 4);
    float tip = -length / 2;

    capsule(h, frame, 0, 0, length, 1, 45, white);

    for (int32_t side = -1; side <= 1; side += 2) {
      // its head, 5 long from the tip, before the whole turns by 45.
      float hx = -sinf((float)side * (float)M_PI / 4) * 2.5f;
      float hy = tip + cosf((float)side * (float)M_PI / 4) * 2.5f;

      capsule(h, frame, hx * c - hy * c, hx * c + hy * c, 5, 1,
              45 + (float)side * 45, white);
    }
  }

  float cross = AIM * INNER * 0.9f;

  capsule(h, frame, 0, 0, cross, 2, 0, fade(white, 0.5f));
  capsule(h, frame, 0, 0, cross, 2, 90, fade(white, 0.5f));
  capsule(h, frame, 0, 0, cross, 1, 45, fade(white, 0.2f));
  capsule(h, frame, 0, 0, cross, 1, 135, fade(white, 0.2f));

  // the markers stay upright as the meter turns.
  if (m && turned) {
    civue_dl_set_turn(&h->c->list, 0, (civue_vec2){});
  }

  uint32_t count = h->naims < countof(h->aims) ? h->naims : countof(h->aims);
  float size = at->set.hit_marker_size;

  for (uint32_t i = h->naims - count; i < h->naims; i++) {
    const aim *a = &h->aims[i % countof(h->aims)];
    double t = f->time - a->time;
    double until = fmin(f->time, a->gone) - a->time;

    if (t < 0 || f->time >= aim_end(a)) {
      continue;
    }

    float in = eased(EASE_OUT_QUINT, clampf((float)(until / AIM_IN), 0, 1));
    float alpha = until < AIM_IN
                    ? in
                    : 1 - clampf((float)((until - AIM_IN) / AIM_OUT), 0, 1);

    if (f->time >= a->gone) {
      alpha *= 1 - clampf((float)((f->time - a->gone) / AIM_GONE), 0, 1);
    }

    civue_vec2 p = on(frame, a->at[m].x * AIM, a->at[m].y * AIM);
    aoku_vec2 placed = {p.x, p.y};

    if (m && turned) {
      placed = hud_turned(h, placed);
    }

    marker(h, (middle){placed, k, k}, size * in, at->set.hit_marker_style == 1,
           rgb(a->rgb[m], alpha));
  }

  aoku_vec2 average = average_at(h, m, f->time);
  civue_vec2 p = on(frame, average.x * AIM, average.y * AIM);
  aoku_vec2 placed = {p.x, p.y};

  if (m && turned) {
    placed = hud_turned(h, placed);
  }

  marker(h, (middle){placed, k, k}, at->set.average_marker_size,
         at->set.average_marker_style == 1, white);

  if (turned) {
    hud_unturn(h);
  }
}

void meters_draw(hud *h, const hud_frame *f, const placed *at) {
  switch (at->kind) {
    case PIECE_COLOUR_ERRORS:
      colours_draw(h, f, at);
      break;

    case PIECE_AIM_ERRORS:
      aim_draw(h, f, at);
      break;

    default:
      break;
  }
}

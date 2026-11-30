#include "risers.h"

#include <math.h>
#include <stdlib.h>

static constexpr float SIZE = 0.4f * 100;
static constexpr float RATIO = 0.866f;
static constexpr float SPEED = 50;
// half of how thick their outlines are on their sides and their bottom.
static constexpr float SIDE = 0.97f * SIZE / 100;
static constexpr float BOTTOM = 0.02f * SIZE * RATIO / 2;

static float random01(void) {
  return (float)arc4random_uniform(1 << 24) / (float)(1 << 24);
}

static void spawn(riser *r, float height, bool anywhere) {
  float u1 = 1 - random01();
  float u2 = 1 - random01();
  float normal = sqrtf(-2 * logf(u1)) * sinf(2 * (float)M_PI * u2);
  // drawn from their top, they may start a bit over the box.
  float most = SIZE * RATIO / height;

  *r = (riser){random01(), anywhere ? -most + (1 + most) * random01() : 1,
               fmaxf(0.5f + 0.16f * normal, 0.1f)};
}

void risers_rise(risers *r, float width, float height, float ratio,
                 float velocity, double time) {
  float aim = width * 0.02f * ratio;
  uint32_t count = aim < 1             ? 1
                   : aim > RISERS_MOST ? RISERS_MOST
                                       : (uint32_t)aim;
  bool made = r->count > 0;

  if (!made) {
    r->rose = time;
  }

  // what a wider box has more of comes from under it.
  while (r->count < count) {
    spawn(&r->all[r->count++], height, !made);
  }

  float seconds =
    isfinite(r->rose) ? (float)fmin(fmax(time - r->rose, 0), 100) / 1000 : 0;
  float moved = -seconds * velocity * SPEED / height;

  for (uint32_t i = 0; i < r->count; i++) {
    riser *t = &r->all[i];

    t->y += fmaxf(0.5f, t->speed) * moved;

    if (t->y + SIZE * RATIO / height < 0) {
      spawn(t, height, false);
    }
  }

  r->rose = time;
}

void risers_rest(risers *r) {
  r->rose = NAN;
}

static civue_vec2 turned(civue_vec2 p, civue_vec2 about, float angle) {
  float c = cosf(angle), s = sinf(angle);
  double dx = p.x - about.x, dy = p.y - about.y;

  return (civue_vec2){about.x + dx * c - dy * s, about.y + dx * s + dy * c};
}

void risers_draw(canvas *c, const risers *r, civue_vec2 at, float width,
                 float height, float k, float angle, civue_color color,
                 float top) {
  civue_draw_list *d = &c->list;
  uint32_t first = d->quads.len;
  float side = SIDE * k;
  float under = BOTTOM * k;
  float tall = SIZE * RATIO * k;
  // how far along the middle of a side its bottom line starts.
  float down = (tall - 2 * under - 2 * side) / RATIO;
  // how far from its middle the bottom line goes, at its own middle.
  float out = (tall - under) * 0.5f / RATIO;

  for (uint32_t i = 0; i < r->count; i++) {
    const riser *t = &r->all[i];
    double ax = at.x + (t->x - 0.5f) * width * k;
    double ay = at.y + (t->y - 0.5f) * height * k;
    double base = ay + tall - under;
    // the lines end square and meet without one over another, which would
    // show where they are not opaque.
    civue_vec2 peak = {ax, ay + 2 * side};
    civue_vec2 ends[3][2] = {
      {peak, {ax - 0.5f * down, peak.y + RATIO * down}},
      {peak, {ax + 0.5f * down, peak.y + RATIO * down}},
      {{ax - out, base}, {ax + out, base}},
    };

    for (uint32_t j = 0; j < 3; j++) {
      civue_dl_line(d, turned(ends[j][0], at, -angle),
                    turned(ends[j][1], at, -angle), 2 * (j == 2 ? under : side),
                    color, true);
    }
  }

  if (top < 1) {
    float y0 = (float)at.y - height * k / 2;

    civue_dl_fade_down(d, first, y0, top, y0 + height * k, 1, 1);
  }
}

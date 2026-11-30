#include "dialogbutton.h"

#include "shapes.h"

#include <math.h>
#include <stdlib.h>

// lazer's DialogButton.
static constexpr float IDLE_WIDTH = 0.8f;
static constexpr float HOVER_WIDTH = 0.9f;
static constexpr float GLOW_WIDTH = 1.08f;
static constexpr float HOVER_SPACING = 1.4f;
static constexpr float CORNER = 5;
static constexpr float SHADOW = 6;
static constexpr double HOVER = 400;
static constexpr double CLICK = 200;
static constexpr double FLASH = 100;
// lazer's TrianglesV2 in it: how big one is, how fast they go up, and half
// of how thick an outline is along its bottom and its sides.
static constexpr float TRIANGLE = 100;
static constexpr float RATIO = 0.866f;
static constexpr float VELOCITY = 50;
static constexpr float OUTLINE_VELOCITY = 0.7f;
static constexpr float OUTLINE_BOTTOM = 0.02f * TRIANGLE * RATIO / 2;
static constexpr float OUTLINE_SIDE = 0.97f;
// the glow kept in the atlas, a texel of nothing on each side.
static constexpr uint32_t MASK_WIDTH = 258;
static constexpr uint32_t MASK_HEIGHT = 3;

static float to_linear(float c) {
  return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

static float to_srgb(float c) {
  return c <= 0.0031308f ? c * 12.92f : 1.055f * powf(c, 1 / 2.4f) - 0.055f;
}

// lazer multiplies colours in linear light.
static civue_color squared(civue_color c) {
  return (civue_color){to_srgb(to_linear(c.r) * to_linear(c.r)),
                       to_srgb(to_linear(c.g) * to_linear(c.g)),
                       to_srgb(to_linear(c.b) * to_linear(c.b)), c.a};
}

static float next_random(dialogbutton *b) {
  b->seed ^= b->seed << 13;
  b->seed ^= b->seed >> 7;
  b->seed ^= b->seed << 17;
  return (float)(b->seed >> 40) / (float)(1 << 24);
}

// lazer's random normal of a mean of 0.5 and a deviation of 0.16.
static float spread(dialogbutton *b) {
  float u1 = 1 - next_random(b);
  float u2 = 1 - next_random(b);

  return 0.5f + 0.16f * sqrtf(-2 * logf(u1)) * sinf(2 * (float)M_PI * u2);
}

static void init_outline(dialogbutton *b, dialogbutton_outline *o,
                         bool anywhere) {
  float y = 1;

  if (anywhere) {
    y = lerp(-TRIANGLE * RATIO / b->height, 1, next_random(b));
  }

  *o = (dialogbutton_outline){next_random(b), y, fmaxf(spread(b), 0.1f)};
}

void dialogbutton_init(dialogbutton *b, float width, float height,
                       uint64_t seed, double time) {
  *b = (dialogbutton){
    .height = height,
    .flash = -INFINITY,
    .moved = time,
    .seed = seed ? seed : 0x9e3779b97f4a7c15,
  };

  tween_set(&b->width, IDLE_WIDTH);
  tween_set(&b->glow, IDLE_WIDTH);
  tween_set(&b->scale, 1);
  b->noutlines =
    (uint32_t)fminf(width * IDLE_WIDTH * 0.02f, (float)DIALOGBUTTON_OUTLINES);

  for (uint32_t i = 0; i < b->noutlines; i++) {
    init_outline(b, &b->outlines[i], true);
  }
}

static void selection(dialogbutton *b, double time) {
  if (b->clicking) {
    return;
  }

  if (b->selected) {
    tween_to(&b->spacing, time, HOVER_SPACING, 0, HOVER, EASE_OUT_QUINT);
    tween_to(&b->scale, time, 1.02f, 0, HOVER, EASE_OUT_QUINT);
    tween_to(&b->width, time, HOVER_WIDTH, 0, HOVER, EASE_OUT_QUINT);
    tween_to(&b->glow, time, HOVER_WIDTH * GLOW_WIDTH, 0, HOVER,
             EASE_OUT_QUINT);
    tween_to(&b->glow_alpha, time, 1, 0, HOVER, EASE_OUT_QUINT);
  }
  else {
    tween_to(&b->width, time, IDLE_WIDTH, 0, HOVER / 2, EASE_OUT_QUINT);
    tween_to(&b->glow, time, IDLE_WIDTH * GLOW_WIDTH, 0, HOVER, EASE_OUT_QUINT);
    tween_to(&b->spacing, time, 0, 0, HOVER / 2, EASE_OUT_QUINT);
    tween_to(&b->scale, time, 1, 0, HOVER / 2, EASE_OUT_QUINT);
    tween_to(&b->glow_alpha, time, 0, 0, HOVER / 2, EASE_OUT_QUINT);
  }
}

void dialogbutton_select(dialogbutton *b, bool on, double time) {
  if (b->selected == on) {
    return;
  }

  b->selected = on;
  selection(b, time);
}

void dialogbutton_press(dialogbutton *b, double time) {
  tween_to(&b->width, time, HOVER_WIDTH * 0.98f, 0, CLICK * 4, EASE_OUT);
}

void dialogbutton_release(dialogbutton *b, double time) {
  if (b->selected) {
    tween_to(&b->width, time, HOVER_WIDTH, 0, CLICK, EASE_IN);
  }
}

void dialogbutton_click(dialogbutton *b, double time) {
  b->flash = time;
  b->clicking = true;
  b->click_end = time + FLASH;
  tween_to(&b->width, time, tween_at(&b->width, time) * 1.05f, 0, FLASH,
           EASE_OUT_QUINT);
}

void dialogbutton_step(dialogbutton *b, float width, double time) {
  if (b->clicking && time >= b->click_end) {
    b->clicking = false;
    selection(b, b->click_end);
  }

  float seconds = (float)fmax(time - b->moved, 0) / 1000;
  float rise = -seconds * OUTLINE_VELOCITY * VELOCITY / b->height;
  float wide = tween_at(&b->width, time) * width;
  uint32_t aim =
    (uint32_t)fminf(fmaxf(wide * 0.02f, 1), (float)DIALOGBUTTON_OUTLINES);

  b->moved = fmax(time, b->moved);

  for (; b->noutlines < aim; b->noutlines++) {
    init_outline(b, &b->outlines[b->noutlines], false);
  }

  for (uint32_t i = 0; i < b->noutlines;) {
    dialogbutton_outline *o = &b->outlines[i];

    o->y += fmaxf(0.5f, o->speed) * rise;

    if (o->y + TRIANGLE * RATIO / b->height < 0) {
      *o = b->outlines[--b->noutlines];
      continue;
    }

    i++;
  }
}

/* ========================================================================== */
/* drawing.                                                                   */
/* ========================================================================== */

static float glow_at(float along) {
  return along < 0.125f   ? along / 0.125f
         : along > 0.875f ? (1 - along) / 0.125f
                          : 1;
}

// lazer's glow across a button, from nothing to its colour and back.
static bool place_glow(canvas *c, dialogbutton_glow *g) {
  civue_atlas *atlas = civue_gfx_atlas(c->gfx);

  if (g->placed && g->generation == atlas->generation) {
    return true;
  }

  uint8_t pixels[MASK_WIDTH * MASK_HEIGHT] = {};

  for (uint32_t j = 0; j < MASK_HEIGHT; j++) {
    for (uint32_t i = 0; i < MASK_WIDTH - 2; i++) {
      float along = (float)i / (float)(MASK_WIDTH - 3);

      pixels[j * MASK_WIDTH + i + 1] = (uint8_t)lroundf(glow_at(along) * 255);
    }
  }

  float uv[4];
  bool placed = civue_atlas_insert(atlas, MASK_WIDTH, MASK_HEIGHT, pixels, uv);

  // a full atlas starts over, like the shapes do.
  if (!placed) {
    civue_atlas_clear(atlas);
    placed = civue_atlas_insert(atlas, MASK_WIDTH, MASK_HEIGHT, pixels, uv);
  }

  g->placed = placed;
  g->generation = atlas->generation;

  if (placed) {
    float du = (uv[2] - uv[0]) / MASK_WIDTH;
    float dv = (uv[3] - uv[1]) / MASK_HEIGHT;

    g->uv[0] = uv[0] + du * 1.5f;
    g->uv[2] = uv[0] + du * (MASK_WIDTH - 1.5f);
    g->uv[1] = g->uv[3] = uv[1] + dv * 1.5f;
  }

  return placed;
}

// lazer's glow behind a selected button, leaning about its middle.
static void glow(canvas *c, const dialogbutton_glow *g, civue_rect whole,
                 float wide, civue_color color) {
  float high = (float)(whole.y1 - whole.y0);
  float middle_x = (float)(whole.x0 + whole.x1) / 2;
  float top = floorf((float)whole.y0), bottom = ceilf((float)whole.y1);

  civue_dl_push_clip(&c->list, (civue_rect){0, whole.y0, c->width, whole.y1});

  for (float y = top; y < bottom; y += 2) {
    float y1 = fminf(y + 2, bottom);
    float lean = SHEAR * (high / 2 - ((y + y1) / 2 - (float)whole.y0));
    float x = middle_x - wide / 2 + lean;

    civue_dl_mask(&c->list, (civue_rect){x, y, x + wide, y1}, g->uv, color, 1);
  }

  civue_dl_pop_clip(&c->list);
}

// cuts the segment from `a` to `b` to what is inside every edge, each a
// line `x * e[0] + y * e[1] + e[2]` that is under 0 outside. false when
// nothing is left.
static bool cut(civue_vec2 *a, civue_vec2 *b, const float edges[4][3]) {
  double t0 = 0, t1 = 1;

  for (uint32_t i = 0; i < 4; i++) {
    const float *e = edges[i];
    double fa = a->x * e[0] + a->y * e[1] + e[2];
    double fb = b->x * e[0] + b->y * e[1] + e[2];

    if (fa < 0 && fb < 0) {
      return false;
    }

    if (fa < 0) {
      t0 = fmax(t0, fa / (fa - fb));
    }
    else if (fb < 0) {
      t1 = fmin(t1, fa / (fa - fb));
    }
  }

  if (t0 >= t1) {
    return false;
  }

  civue_vec2 from = *a, to = *b;

  *a =
    (civue_vec2){from.x + (to.x - from.x) * t0, from.y + (to.y - from.y) * t0};
  *b =
    (civue_vec2){from.x + (to.x - from.x) * t1, from.y + (to.y - from.y) * t1};
  return true;
}

// lazer's TrianglesV2 of a button, their outlines upright inside it.
static void outlines(canvas *c, const dialogbutton *b, civue_rect r, float u,
                     civue_color color) {
  float x0 = (float)r.x0, y0 = (float)r.y0;
  float wide = (float)(r.x1 - r.x0), high = (float)(r.y1 - r.y0);
  const float edges[4][3] = {
    {0, 1, -y0},
    {0, -1, y0 + high},
    {1, SHEAR, -SHEAR * y0 - x0},
    {-1, -SHEAR, x0 + wide + SHEAR * y0},
  };
  float side = OUTLINE_SIDE * u, bottom = OUTLINE_BOTTOM * u;
  float tall = TRIANGLE * RATIO * u;
  // how far along a side its inner corner at the bottom is.
  float along = (tall - bottom - 0.5f * side) / RATIO;

  for (uint32_t i = 0; i < b->noutlines; i++) {
    const dialogbutton_outline *o = &b->outlines[i];
    float ax = x0 + o->x * wide;
    float ay = y0 + o->y * high;
    civue_vec2 top = {ax, ay + 2 * side};
    civue_vec2 left = {ax + RATIO * side - 0.5f * along, ay + tall - bottom};
    civue_vec2 right = {2 * ax - left.x, left.y};
    civue_vec2 lines[3][2] = {{top, left}, {left, right}, {right, top}};

    for (uint32_t j = 0; j < 3; j++) {
      civue_vec2 a = lines[j][0], z = lines[j][1];

      if (cut(&a, &z, edges)) {
        civue_dl_line(&c->list, a, z, j == 1 ? 2 * bottom : 2 * side, color,
                      false);
      }
    }
  }
}

void dialogbutton_draw(canvas *c, dialogbutton_glow *g, const dialogbutton *b,
                       civue_rect r, float unit, civue_color color,
                       const char *text, float size, float progress,
                       double time) {
  float wide = (float)(r.x1 - r.x0), high = (float)(r.y1 - r.y0);
  float mid = (float)(r.x0 + r.x1) / 2;
  float glowing = tween_at(&b->glow_alpha, time);

  if (glowing > 0 && place_glow(c, g)) {
    glow(c, g, r, tween_at(&b->glow, time) * wide, fade(color, glowing));
  }

  // the colour leans about its middle, in a container as large as the
  // button that cuts its shadow.
  float inner = tween_at(&b->width, time) * wide;
  float lean = SHEAR * high / 2;
  civue_rect body = {mid - inner / 2 + lean, r.y0, mid + inner / 2 + lean,
                     r.y1};

  civue_dl_push_clip(&c->list, r);
  shape_shadow(c, body, SHEAR, CORNER * unit, SHADOW * unit, false,
               rgb(0x000000, 0.05f));
  shape_lean(c, body, SHEAR, CORNER * unit, SHAPE_BOTH, color);

  uint32_t light = c->list.quads.len;

  outlines(c, b, body, unit, fade(color, 0.1f));

  if (progress >= 1) {
    shape_lean(c, body, SHEAR, CORNER * unit, SHAPE_BOTH, color);
  }
  else if (progress > 0) {
    shape_lean_cut(
      c, (civue_rect){body.x0, body.y0, body.x0 + progress * inner, body.y1},
      SHEAR, CORNER * unit, SHAPE_LEFT, color);
  }

  float flash = 1 - (float)((time - b->flash) / FLASH);

  if (flash > 0 && flash <= 1) {
    shape_lean(c, body, SHEAR, CORNER * unit, SHAPE_BOTH,
               fade(squared(color), flash));
  }

  canvas_added_since(c, light);
  civue_dl_pop_clip(&c->list);

  // its text grows and spreads out once selected.
  uint32_t first = c->list.quads.len;
  aoku_vec2 at = {mid, (float)(r.y0 + r.y1) / 2};
  canvas_style style = {
    .size = size * unit,
    .weight = 700,
    .spacing = tween_at(&b->spacing, time) * unit,
    .anchor = 0.5f,
  };

  canvas_text(c, text, (aoku_vec2){at.x, at.y + style.size * 0.06f}, style,
              rgb(0x000000, 0.1f));
  canvas_text(c, text, at, style, CANVAS_WHITE);
  canvas_scale_since(c, first, at, tween_at(&b->scale, time));
}

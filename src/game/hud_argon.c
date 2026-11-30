#include "gpu.h"
#include "hud_parts.h"
#include "shapes.h"

#include <math.h>
#include <stdcountof.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void argon_layout(hud *h, bool global) {
  if (global) {
    placed wedge = hud_made(PIECE_ARGON_WEDGE);
    placed score = hud_made(PIECE_ARGON_SCORE);
    placed health = hud_made(PIECE_ARGON_HEALTH);
    placed line = hud_made(PIECE_BOX);
    placed accuracy = hud_made(PIECE_ARGON_ACCURACY);
    placed pp = hud_made(PIECE_ARGON_PP);
    placed progress = hud_made(PIECE_ARGON_PROGRESS);
    placed keys = hud_made(PIECE_ARGON_KEYS);

    wedge.x = -50;
    wedge.y = 15;
    wedge.width = 380;
    wedge.height = 72;
    wedge.anchor = wedge.origin = TOP_LEFT;
    hud_add(h, wedge);
    wedge.x = -46;
    wedge.y = 20;
    hud_add(h, wedge);

    score.x = 250;
    score.y = 50;
    score.anchor = TOP_LEFT;
    score.origin = TOP_RIGHT;
    score.set.show_label = false;
    hud_add(h, score);

    health.x = 50;
    health.y = 20;
    health.width = 300;
    health.anchor = health.origin = TOP_LEFT;
    health.set.use_relative_size = false;
    health.set.bar_height = 30;
    hud_add(h, health);

    line.y = 30;
    line.width = 45;
    line.height = 3;
    line.anchor = TOP_LEFT;
    line.origin = CENTRE_LEFT;
    line.set.corner_radius = 0.5f;
    hud_add(h, line);

    accuracy.x = -20;
    accuracy.y = 20;
    accuracy.anchor = accuracy.origin = TOP_RIGHT;
    hud_add(h, accuracy);

    // under the accuracy, which is 42 high with its label.
    pp.x = -20;
    pp.y = 20 + 42 + 10;
    pp.sx = pp.sy = 0.8f;
    pp.anchor = pp.origin = TOP_RIGHT;
    hud_add(h, pp);

    progress.y = -10;
    progress.sx = 0.9f;
    progress.anchor = progress.origin = BOTTOM_CENTRE;
    hud_add(h, progress);

    keys.x = -(26 + 10);
    keys.y = -(10 * 2 + 36 + 10);
    keys.anchor = keys.origin = BOTTOM_RIGHT;
    hud_add(h, keys);
    return;
  }

  placed board = hud_made(PIECE_LEADERBOARD);
  placed combo = hud_made(PIECE_ARGON_COMBO);
  placed watchers = hud_made(PIECE_SPECTATORS);
  placed errors = hud_made(PIECE_ERRORS);

  board.x = 36;
  board.y = 115;
  board.anchor = board.origin = TOP_LEFT;
  hud_add(h, board);

  combo.x = 36;
  combo.y = -66;
  combo.sx = combo.sy = 1.3f;
  combo.anchor = combo.origin = BOTTOM_LEFT;
  hud_add(h, combo);

  // over the combo, which is 42 high with its label.
  watchers.x = 36;
  watchers.y = -66 - (42 * 1.4f + 20);
  watchers.anchor = watchers.origin = BOTTOM_LEFT;
  hud_add(h, watchers);

  errors.anchor = errors.origin = CENTRE_LEFT;
  hud_add(h, errors);
  errors.anchor = CENTRE_RIGHT;
  errors.sx = -1;
  hud_add(h, errors);
}

void argon_restart(hud *h) {
  h->argon_combo = 0;
  tween_set(&h->combo_scale, 1);
  h->combo_flash = -INFINITY;

  h->argon_health.bar = h->argon_health.glow = 0;
  h->argon_health.main_alpha = h->argon_health.glow_alpha = 0;
  h->argon_health.last = 0;
  h->argon_health.miss = INFINITY;
  h->argon_health.pending = false;
  h->argon_health.colour[0] = (paint){.from = CANVAS_WHITE, .to = CANVAS_WHITE};
  h->argon_health.colour[1] = (paint){};

  civue_color glow = rgb(0x7ed7fd, 0.5f);

  h->argon_health.light[0] = (paint){.from = glow, .to = glow};
  h->argon_health.light[1] = (paint){};
}

void argon_judged(hud *h, const aoku_play *p, const aoku_judgement *j) {
  (void)p;

  switch (j->result) {
    case AOKU_RESULT_MISS:
    case AOKU_RESULT_TICK_MISS:
    case AOKU_RESULT_TAIL_MISS:
    case AOKU_RESULT_SMALL_TICK_MISS:
      h->argon_health.pending = true;
      break;

    default:
      if (hud_landed(j->result)) {
        argon_flash(h, j->time);
      }

      break;
  }
}

void argon_flash(hud *h, double time) {
  if (isfinite(h->argon_health.miss)) {
    return;
  }

  hud_paint_to(h->argon_health.light, time, CANVAS_WHITE, 30, EASE_OUT_QUINT,
               rgb(0x7ed7fd, 0.5f), 300, EASE_OUT_QUINT);
}

void argon_free(hud *h) {
  for (uint32_t i = 0; i < 3; i++) {
    if (h->argon_health.textures[i]) {
      civue_gfx_free_texture(h->c->gfx, h->argon_health.textures[i]);
    }

    gpu_release(h->argon_health.targets[i]);
  }

  gpu_release(h->argon_health.pipeline);
}

/* ========================================================================== */
/* the digits of argon's counters.                                            */
/* ========================================================================== */

void argon_glyphs(hud *h) {
  static const char *const ARGON[] = {
    "0", "1", "2", "3",   "4",          "5", "6",
    "7", "8", "9", "dot", "percentage", "x", "wireframes",
  };
  char name[96];

  if (h->argon_read) {
    return;
  }

  h->argon_read = true;

  for (uint32_t i = 0; i < countof(ARGON); i++) {
    snprintf(name, sizeof name, "Textures/Gameplay/Fonts/argon-counter-%s.png",
             ARGON[i]);
    h->argon[i] = canvas_image_built(h->c, name);
  }
}

static const canvas_image *glyph(hud *h, char c) {
  argon_glyphs(h);

  switch (c) {
    case '.':
      return &h->argon[10];

    case '%':
      return &h->argon[11];

    case 'x':
      return &h->argon[12];

    case '#':
      return &h->argon[13];

    default:
      return c >= '0' && c <= '9' ? &h->argon[c - '0'] : nullptr;
  }
}

// how wide the digits are in units: a glyph is an eighth of its pixels,
// two units into the next.
static float digits_width(hud *h, const char *text) {
  float w = 0;
  uint32_t n = 0;

  for (const char *c = text; *c; c++) {
    const canvas_image *g = glyph(h, *c);

    if (g && g->texture) {
      w += (float)g->width * 0.125f;
      n++;
    }
  }

  return n ? w - 2 * (float)(n - 1) : 0;
}

// the digits with their top left at `x` and `y` of the piece, `scale`
// times their size.
static void digits(hud *h, spot s, float x, float y, float scale,
                   const char *text, civue_color c) {
  for (const char *at = text; *at; at++) {
    const canvas_image *g = glyph(h, *at);

    if (!g || !g->texture) {
      continue;
    }

    float w = (float)g->width * 0.125f * scale;
    float tall = (float)g->height * 0.125f * scale;

    hud_image(h, g, hud_rect(s, x, y, w, tall), c, false);
    x += w - 2 * scale;
  }
}

static float label_width(hud *h, const argon_counter *c, float k) {
  canvas_style style = {.size = 12 * k, .weight = 700, .shadow = true};

  return c->labelled && c->label
           ? 2.5f + canvas_text(h->c, c->label, (aoku_vec2){}, style,
                                (civue_color){}) /
                      k
           : 0;
}

aoku_vec2 argon_counter_size(hud *h, const argon_counter *c, float k) {
  float numbers = fmaxf(digits_width(h, c->wire), digits_width(h, c->text));

  return (aoku_vec2){fmaxf(label_width(h, c, k), numbers),
                     (c->labelled ? 12 : 0) + 30};
}

void argon_counter_draw(hud *h, spot s, float x, float y, float wide,
                        const argon_counter *c) {
  float k = fabsf(s.ky);
  float top = y + (c->labelled ? 12 : 0);
  float wire = digits_width(h, c->wire);
  float text = digits_width(h, c->text);
  float numbers = fmaxf(wire, text) * c->grown;
  float left = c->right ? x + wide - numbers : x;

  if (c->labelled && c->label) {
    canvas_style style = {.size = 12 * k, .weight = 700, .shadow = true};
    civue_color label = c->label_color.a > 0 ? c->label_color : rgb(BLUE0, 1);

    label = (civue_color){label.r * c->color.r, label.g * c->color.g,
                          label.b * c->color.b, c->color.a};
    hud_text(h, c->label, (aoku_vec2){s.x + (x + 2.5f) * s.kx, s.y + y * s.ky},
             0, 0, style, label);
  }

  // both are put on the right of what holds them.
  digits(h, s, left + numbers - wire * c->grown, top, c->grown, c->wire,
         fade(c->color, c->wire_alpha));
  digits(h, s, left + numbers - text * c->grown, top, c->grown, c->text,
         c->color);
}

static void score(hud *h, const hud_frame *f, const placed *at) {
  roll *r = &h->rolls[ROLL_ARGON_SCORE];
  char text[32], wires[32];

  hud_roll_to(r, f->time, (double)f->score, 250, EASE_OUT);

  uint64_t shown = (uint64_t)llround(hud_roll_at(r, f->time));

  snprintf(text, sizeof text, "%llu", (unsigned long long)shown);
  hud_wire(wires, sizeof wires,
           f->digits > hud_digit_count(shown) ? f->digits
                                              : hud_digit_count(shown));

  argon_counter c = {
    .label = "SCORE",
    .text = text,
    .wire = wires,
    .right = true,
    .labelled = at->set.show_label,
    .wire_alpha = at->set.wireframe_opacity,
    .color = CANVAS_WHITE,
    .grown = 1,
  };
  float k = hud_unit(f) * fabsf(at->sy);
  aoku_vec2 size = argon_counter_size(h, &c, k);
  spot s = hud_put(f, at, size.x, size.y, 0, 0, 0, 0);

  argon_counter_draw(h, s, 0, 0, size.x, &c);
}

static void accuracy(hud *h, const aoku_play *p, const hud_frame *f,
                     const placed *at) {
  char whole[8], fraction[8];
  double rolled =
    hud_rolled(h, at, f->time, hud_accuracy(p, at), 250, EASE_OUT);

  // never rounded up: lazer shows no rank's accuracy before it is reached.
  double shown = floor(rolled * 10000 + 1e-7) / 100;
  uint32_t hundredths = (uint32_t)llround(shown * 100);

  snprintf(whole, sizeof whole, "%u", hundredths / 100);
  snprintf(fraction, sizeof fraction, ".%02u", hundredths % 100);

  bool labelled = at->set.show_label;
  argon_counter big = {
    .label = "ACCURACY",
    .text = whole,
    .wire = "###",
    .right = true,
    .labelled = labelled,
    .wire_alpha = at->set.wireframe_opacity,
    .color = CANVAS_WHITE,
    .grown = 1,
  };
  argon_counter small = {
    .text = fraction,
    .wire = ".##",
    .wire_alpha = at->set.wireframe_opacity,
    .color = CANVAS_WHITE,
    .grown = 1,
  };
  argon_counter percent = {
    .text = "%",
    .wire = "#",
    .wire_alpha = at->set.wireframe_opacity,
    .color = CANVAS_WHITE,
    .grown = 1,
  };
  float k = hud_unit(f) * fabsf(at->sy);
  aoku_vec2 a = argon_counter_size(h, &big, k);
  aoku_vec2 b = argon_counter_size(h, &small, k);
  aoku_vec2 c = argon_counter_size(h, &percent, k);
  // the fraction is half as big, its margin too, the percent level with the
  // whole part.
  float b_top = (labelled ? 12 * 2 + 4 : 4) * 0.5f;
  float c_top = labelled ? 12 : 0;
  float w = a.x + b.x * 0.5f + c.x;
  float tall = fmaxf(a.y, fmaxf(b_top + b.y * 0.5f, c_top + c.y));
  spot s = hud_put(f, at, w, tall, 0, 0, 0, 0);
  spot half = s;

  argon_counter_draw(h, s, 0, 0, a.x, &big);

  half.x = s.x + (a.x) * s.kx;
  half.y = s.y + b_top * s.ky;
  half.kx *= 0.5f;
  half.ky *= 0.5f;
  argon_counter_draw(h, half, 0, 0, b.x, &small);
  argon_counter_draw(h, s, a.x + b.x * 0.5f, c_top, c.x, &percent);
}

static void pp(hud *h, const hud_frame *f, const placed *at) {
  char text[16], wires[16];
  int64_t shown = llround(hud_roll_at(&h->rolls[ROLL_ARGON_PP], f->time));
  uint32_t count = hud_digit_count((uint64_t)(shown > 0 ? shown : 0));

  snprintf(text, sizeof text, "%lld", (long long)shown);
  hud_wire(wires, sizeof wires, count > 3 ? count : 3);

  argon_counter c = {
    .label = "PP",
    .text = text,
    .wire = wires,
    .right = true,
    .labelled = at->set.show_label,
    .wire_alpha = at->set.wireframe_opacity,
    .color = CANVAS_WHITE,
    .grown = 1,
  };
  float k = hud_unit(f) * fabsf(at->sy);
  aoku_vec2 size = argon_counter_size(h, &c, k);
  spot s = hud_put(f, at, size.x, size.y, 0, 0, 0, 0);

  argon_counter_draw(h, s, 0, 0, size.x, &c);
}

static void combo(hud *h, const aoku_play *p, const hud_frame *f,
                  const placed *at) {
  roll *r = &h->rolls[ROLL_ARGON_COMBO];
  char text[16], wires[16];

  if (p->combo != h->argon_combo) {
    bool grew = p->combo > h->argon_combo;
    bool broke = h->argon_combo > 1 && p->combo == 0;
    float now = tween_at(&h->combo_scale, f->time);

    h->combo_scale = (tween){
      .from = clampf(now * (grew ? 1.1f : 0.8f), 0.6f, 1.4f),
      .to = 1,
      .start = f->time,
      .length = broke ? 2000 : 500,
      .kind = EASE_OUT_QUINT,
    };

    if (broke) {
      h->combo_flash = f->time;
    }

    h->argon_combo = p->combo;
  }

  hud_roll_to(r, f->time, p->combo, 250, EASE_OUT);

  uint32_t shown = (uint32_t)llround(fmax(hud_roll_at(r, f->time), 0));

  snprintf(text, sizeof text, "%ux", shown);
  hud_wire(wires, sizeof wires, hud_digit_count(shown) + 1);

  // a broken combo flashes red, back to white in two seconds.
  float red =
    1 - eased(EASE_OUT_QUINT,
              clampf((float)((f->time - h->combo_flash) / 2000), 0, 1));
  argon_counter c = {
    .label = "COMBO",
    .text = text,
    .wire = wires,
    .labelled = at->set.show_label,
    .wire_alpha = at->set.wireframe_opacity,
    .color = {1, 1 - red, 1 - red, 1},
    .grown = tween_at(&h->combo_scale, f->time),
  };
  float k = hud_unit(f) * fabsf(at->sy);
  argon_counter plain = c;

  plain.grown = 1;

  aoku_vec2 size = argon_counter_size(h, &plain, k);
  spot s = hud_put(f, at, size.x, size.y, 0, 0, 0, 0);

  argon_counter_draw(h, s, 0, 0, size.x, &c);
}

/* ========================================================================== */
/* the wedges.                                                                */
/* ========================================================================== */

static void wedge(hud *h, const hud_frame *f, const placed *at) {
  static constexpr float LEAN = 0.8f;
  float w = at->width != 0 ? at->width : 400;
  float tall = at->height != 0 ? at->height : 100;
  spot s = hud_put(f, at, w, tall, 0, 0, 0, 0);
  civue_rect r = hud_rect(s, 0, 0, w, tall);
  civue_color c = at->set.accent_colour;
  float k = fminf(fabsf(s.kx), fabsf(s.ky));
  float lean = LEAN * s.kx / s.ky;
  // lazer leans it about its origin.
  float pivot = s.y + hud_along(at->origin, Y0) * tall * s.ky;

  if (!at->set.invert_shear) {
    shape_lean_fade(h->c, shape_about(r, lean, pivot), lean, 10 * k, SHAPE_BOTH,
                    c, 0, 0.25f);
    return;
  }

  // leaning the other way, it is drawn a row of pixels at a time.
  float radius = 10 * k;
  uint32_t rows = (uint32_t)ceilf(r.y1 - r.y0);

  for (uint32_t i = 0; i < rows; i++) {
    float y0 = r.y0 + (float)i;
    float y1 = fminf(y0 + 1, r.y1);
    float y = (y0 + y1) / 2 - r.y0;
    float in = 0;

    // how far in the corners take the row.
    if (y < radius) {
      in =
        radius - sqrtf(fmaxf(radius * radius - (radius - y) * (radius - y), 0));
    }
    else if (y > (r.y1 - r.y0) - radius) {
      float d = y - ((r.y1 - r.y0) - radius);

      in = radius - sqrtf(fmaxf(radius * radius - d * d, 0));
    }

    float moved = lean * ((y0 + y1) / 2 - pivot);

    hud_fill(h, (civue_rect){r.x0 + moved + in, y0, r.x1 + moved - in, y1},
             fade(c, 0.25f * y / (r.y1 - r.y0)), false);
  }
}

/* ========================================================================== */
/* the health.                                                                */
/* ========================================================================== */

// lazer's DampContinuously: `half` milliseconds to go half the way.
static double damp(double from, double to, double half, double elapsed) {
  return to + (from - to) * pow(0.5, fmax(elapsed, 0) / half);
}

static void health_follow(hud *h, const hud_frame *f) {
  typeof(h->argon_health) *a = &h->argon_health;
  double now = h->health;
  civue_color glow = rgb(0x7ed7fd, 0.5f);

  // the glow of a miss stays, then goes back to the health.
  if (isfinite(a->miss) && f->time >= a->miss) {
    a->miss = INFINITY;

    if (now > 0) {
      hud_paint_to(a->colour, f->time, CANVAS_WHITE, 300, EASE_IN, CANVAS_WHITE,
                   0, EASE_NONE);
      hud_paint_to(a->light, f->time, glow, 300, EASE_IN, glow, 0, EASE_NONE);
    }
  }

  if (fabs(now - a->last) > 0.001) {
    a->last = now;

    if (now >= a->glow && isfinite(a->miss)) {
      a->miss = INFINITY;

      if (now > 0) {
        hud_paint_to(a->colour, f->time, CANVAS_WHITE, 300, EASE_IN,
                     CANVAS_WHITE, 0, EASE_NONE);
        hud_paint_to(a->light, f->time, glow, 300, EASE_IN, glow, 0, EASE_NONE);
      }
    }

    if (a->pending) {
      a->pending = false;
      a->miss = f->time + 500;
      hud_paint_to(a->colour, f->time, rgb(0xff9393, 1), 100, EASE_OUT_QUINT,
                   rgb(0xff5d5d, 1), 800, EASE_OUT_QUINT);
      a->light[0] = (paint){
        .from = {253 / 255.0f * 1.2f, 0, 0, 1},
        .to = rgb(0xfd0000, 1),
        .start = f->time,
        .length = 800,
        .kind = EASE_OUT_QUINT,
      };
      a->light[1] = (paint){};
    }
  }

  a->bar = damp(a->bar, now, 50, f->elapsed);

  if (!isfinite(a->miss)) {
    a->glow = damp(a->glow, now, 50, f->elapsed);
  }

  a->main_alpha = (float)damp(a->main_alpha, now > 0, 40, f->elapsed);
  a->glow_alpha = (float)damp(a->glow_alpha, a->glow > 0, 40, f->elapsed);
}

// one of the bars of the health drawn on the gpu into a texture of its
// own, again only once what it shows moved.
static canvas_image bar_drawn(hud *h, uint32_t i, const gpu_bar *bar, float k) {
  typeof(h->argon_health) *a = &h->argon_health;
  uint32_t w = (uint32_t)fmaxf(ceilf(bar->size[0] * k), 1);
  uint32_t tall = (uint32_t)fmaxf(ceilf(bar->size[1] * k), 1);
  float key[12] = {
    (float)w,     (float)tall,  bar->progress[0], bar->progress[1],
    bar->bar[0],  bar->bar[1],  bar->bar[2],      bar->bar[3],
    bar->glow[0], bar->glow[1], bar->glow[2],     bar->glow[3],
  };

  if (!a->pipeline) {
    a->pipeline = gpu_bars(h->c->device);
  }

  if (!a->pipeline) {
    return (canvas_image){};
  }

  if (!a->targets[i] || a->width[i] != w || a->height[i] != tall) {
    if (a->textures[i]) {
      civue_gfx_free_texture(h->c->gfx, a->textures[i]);
    }

    gpu_release(a->targets[i]);
    a->targets[i] = gpu_target(h->c->device, w, tall);
    a->textures[i] =
      a->targets[i] ? civue_gfx_register_texture(h->c->gfx, a->targets[i]) : 0;
    a->width[i] = w;
    a->height[i] = tall;
    memset(a->drawn[i], 0, sizeof a->drawn[i]);
  }

  if (!a->textures[i]) {
    return (canvas_image){};
  }

  if (memcmp(key, a->drawn[i], sizeof key)) {
    gpu_bar scaled = *bar;

    gpu_bars_draw(a->pipeline, h->c->queue, a->targets[i], w, tall, &scaled);
    memcpy(a->drawn[i], key, sizeof key);
  }

  return (canvas_image){.texture = a->textures[i], .width = w, .height = tall};
}

static void color_of(float out[4], civue_color c) {
  out[0] = c.r;
  out[1] = c.g;
  out[2] = c.b;
  out[3] = c.a;
}

static void health(hud *h, const hud_frame *f, const placed *at) {
  static constexpr float RADIUS = 10, GLOW = 40;
  typeof(h->argon_health) *a = &h->argon_health;
  float w = fmaxf(hud_wide(f, at, 0.98f), RADIUS * 2);
  float tall = at->set.bar_height + RADIUS * 2;
  spot s = hud_put(f, at, w, tall, 0, 0, 0, 0);
  float k = fabsf(s.ky);
  float pad = GLOW - RADIUS;

  health_follow(h, f);

  gpu_bar back = {
    .size = {w, tall},
    .progress = {0, 1},
    .radius = RADIUS,
    .left = 1,
    .background = 1,
  };
  gpu_bar main = {
    .size = {w, tall},
    .progress = {0, (float)a->bar},
    .radius = RADIUS,
    .glow_portion = 0.6f,
    .bar = {1, 1, 1, 1},
    .glow = {0x7e / 255.0f, 0xd7 / 255.0f, 0xfd / 255.0f, 0.5f},
    .left = 1,
  };
  gpu_bar glow = {
    .size = {w + 2 * pad, tall + 2 * pad},
    .progress = {(float)fmin(a->bar, fmax(a->glow, a->bar)),
                 (float)fmax(a->glow, a->bar)},
    .radius = GLOW,
    .glow_portion = (GLOW - RADIUS * (1 - 0.6f)) / GLOW,
    .left = 0.8f,
  };

  color_of(glow.bar, hud_paint_at(a->colour, f->time));
  color_of(glow.glow, hud_paint_at(a->light, f->time));

  canvas_image image = bar_drawn(h, 0, &back, k);

  if (image.texture) {
    hud_image(h, &image, hud_rect(s, 0, 0, w, tall), CANVAS_WHITE, false);
  }

  image = bar_drawn(h, 1, &glow, k);

  if (image.texture && a->glow_alpha > 0.001f) {
    hud_image(h, &image, hud_rect(s, -pad, -pad, w + 2 * pad, tall + 2 * pad),
              fade(CANVAS_WHITE, a->glow_alpha), true);
  }

  image = bar_drawn(h, 2, &main, k);

  if (image.texture && a->main_alpha > 0.001f) {
    hud_image(h, &image, hud_rect(s, 0, 0, w, tall),
              fade(CANVAS_WHITE, a->main_alpha), true);
  }
}

/* ========================================================================== */
/* how far the song is.                                                       */
/* ========================================================================== */

static void progress(hud *h, const hud_frame *f, const placed *at) {
  static constexpr float BAR = 10;

  if (!h->map || !h->map->nobjects) {
    return;
  }

  float u = hud_unit(f);
  float w = hud_wide(f, at, 1);
  // the times keep half of how much bigger the surface makes them.
  float used = 1 + (u * fabsf(at->sy) - 1) * 0.5f;
  float info = 18 * used / (u * fabsf(at->sy));
  float tall = BAR * 2 + info;
  spot s = hud_put(f, at, w, tall, 0, 0, 0, 0);
  double since = f->time - h->began;
  float alpha = eased(EASE_OUT_QUINT, clampf((float)(since / 500), 0, 1));
  civue_color accent = fade(at->set.accent_colour, alpha);
  bool intro;
  double along = hud_progress(h, f, &intro);
  float step = clampf((float)(f->elapsed / 40), 0, 1);
  float k = fabsf(s.ky);

  h->played = lerp(h->played, intro ? 0 : clampf((float)along, 0, 1), step);

  if (accent.a <= 0) {
    return;
  }

  civue_rect all = hud_rect(s, 0, 0, w, tall);
  civue_rect bar = hud_rect(s, 0, tall - BAR, w, BAR);
  float round = 5 * k;
  civue_color tint = {accent.r, accent.g, accent.b, 1};

  civue_dl_push_round(&h->c->list, all, (float[4]){round, round, round, round});
  civue_dl_push_round(&h->c->list, bar, (float[4]){round, round, round, round});
  hud_fill(h, bar,
           (civue_color){0.2f * tint.r, 0.2f * tint.g, 0.2f * tint.b,
                         0.3f * accent.a *
                           eased(EASE_IN, clampf((float)(since / 200), 0, 1))},
           false);
  hud_round(
    h, hud_rect(s, 0, tall - BAR, w * h->played, BAR), round,
    (civue_color){0.9f * tint.r, 0.9f * tint.g, 0.9f * tint.b, accent.a});
  civue_dl_pop_round(&h->c->list);

  // how busy each part of the map is, five times more or less lit.
  if (at->set.show_graph) {
    uint32_t most = 0;

    for (uint32_t i = 0; i < countof(h->busy); i++) {
      most = h->busy[i] > most ? h->busy[i] : most;
    }

    civue_dl_push_round(&h->c->list, bar,
                        (float[4]){round, round, round, round});

    for (uint32_t tier = 0; tier < 5 && most; tier++) {
      for (uint32_t i = 0; i < countof(h->busy);) {
        if ((uint32_t)floorf((float)h->busy[i] / (float)most * 5) < tier) {
          i++;
          continue;
        }

        uint32_t end = i;

        while (end < countof(h->busy) &&
               (uint32_t)floorf((float)h->busy[end] / (float)most * 5) >=
                 tier) {
          end++;
        }

        float x0 = w * (float)i / countof(h->busy);
        float x1 = w * (float)end / countof(h->busy);

        if (x1 - x0 > 1) {
          hud_fill(h, hud_rect(s, x0, tall - BAR, x1 - x0, BAR),
                   (civue_color){0.2f * tint.r, 0.2f * tint.g, 0.2f * tint.b,
                                 0.1f * accent.a},
                   true);
        }

        i = end;
      }
    }

    civue_dl_pop_round(&h->c->list);
  }

  if (at->set.show_time) {
    char played[16], left[16];
    canvas_style style = {.size = 18 * used, .weight = 700, .shadow = true};
    float middle = s.y + info / 2 * s.ky;

    hud_times(h, f, played, left, sizeof played);
    hud_text(h, played, (aoku_vec2){all.x0, middle}, 0, 0.5f, style, accent);
    hud_text(h, left, (aoku_vec2){all.x1, middle}, 1, 0.5f, style, accent);
  }

  civue_dl_pop_round(&h->c->list);
}

/* ========================================================================== */
/* the keys.                                                                  */
/* ========================================================================== */

static void keys(hud *h, const hud_frame *f, const placed *at) {
  static constexpr float W = 35 * 1.5f, TALL = 30 * 1.5f, ROOM = 2;
  static constexpr float LINE = 3 * 1.5f, DOWN = 4;

  if (!f->keys) {
    return;
  }

  spot s = hud_put(f, at, KEYS * W + (KEYS - 1) * ROOM, TALL, 0, 0, 0, 0);
  float k = fabsf(s.ky);
  float alpha = clampf((float)((f->time - h->began) / 100), 0, 1);
  canvas_style name = {.size = 15 * k, .weight = 700, .shadow = true};
  canvas_style count = {.size = 21 * k, .weight = 700, .shadow = true};

  for (uint32_t i = 0; i < KEYS; i++) {
    const key *key = &h->keys[i];
    float x = (float)i * (W + ROOM);
    float lit = tween_at(&key->lit, f->time);
    civue_color blue = rgb(BLUE0, alpha);
    char text[32];

    hud_round(h, hud_rect(s, x, tween_at(&key->drop, f->time), W, LINE),
              LINE / 2 * k,
              fade(CANVAS_WHITE, alpha * tween_at(&key->line, f->time)));

    snprintf(text, sizeof text, "B%u", i + 1);
    hud_text(h, text, (aoku_vec2){s.x + x * s.kx, s.y + (LINE + DOWN) * s.ky},
             0, 0, name,
             (civue_color){lerp(blue.r, 1, lit), lerp(blue.g, 1, lit),
                           lerp(blue.b, 1, lit), alpha});
    hud_grouped(text, sizeof text, key->presses);
    hud_text(h, text, (aoku_vec2){s.x + x * s.kx, s.y + TALL * s.ky}, 0, 1,
             count, fade(CANVAS_WHITE, alpha));
  }
}

void argon_draw(hud *h, const aoku_play *p, const hud_frame *f,
                const placed *at) {
  switch (at->kind) {
    case PIECE_ARGON_WEDGE:
      wedge(h, f, at);
      break;

    case PIECE_ARGON_SCORE:
      score(h, f, at);
      break;

    case PIECE_ARGON_ACCURACY:
      accuracy(h, p, f, at);
      break;

    case PIECE_ARGON_COMBO:
      combo(h, p, f, at);
      break;

    case PIECE_ARGON_PP:
      pp(h, f, at);
      break;

    case PIECE_ARGON_HEALTH:
      health(h, f, at);
      break;

    case PIECE_ARGON_PROGRESS:
      progress(h, f, at);
      break;

    case PIECE_ARGON_KEYS:
      keys(h, f, at);
      break;

    default:
      break;
  }
}

#include "hud_parts.h"
#include "shapes.h"

#include <math.h>
#include <stdcountof.h>
#include <stdio.h>
#include <string.h>

// lazer's OsuColour.BlueLighter and BlueDarker.
static constexpr uint32_t LIGHTER = 0xddffff, DARKER = 0x2299bb;

static canvas_style venera(float size, bool fixed) {
  return (canvas_style){
    .size = size,
    .weight = 700,
    .font = FONT_VENERA,
    .fixed = fixed,
    .shadow = true,
  };
}

static float measure(hud *h, const char *text, canvas_style style) {
  return canvas_text(h->c, text, (aoku_vec2){}, style, (civue_color){});
}

static void zeros(char *out, size_t size, uint32_t count) {
  uint32_t n = count < size ? count : (uint32_t)size - 1;

  memset(out, '0', n);
  out[n] = 0;
}

void triangles_layout(hud *h, const hud_frame *f, bool global) {
  if (!global) {
    placed board = hud_made(PIECE_LEADERBOARD);
    placed watchers = hud_made(PIECE_SPECTATORS);
    placed errors = hud_made(PIECE_ERRORS);

    board.x = 40;
    board.y = 60;
    board.anchor = board.origin = TOP_LEFT;
    hud_add(h, board);

    watchers.x = 10;
    watchers.y = -(73 + 10);
    watchers.anchor = watchers.origin = BOTTOM_LEFT;
    hud_add(h, watchers);

    errors.anchor = errors.origin = CENTRE_LEFT;
    hud_add(h, errors);
    errors.anchor = CENTRE_RIGHT;
    errors.sx = -1;
    hud_add(h, errors);
    return;
  }

  // the score is as wide as its zeros, which the accuracy and the combo go
  // either side of.
  char text[16];
  float u = hud_unit(f);

  zeros(text, sizeof text, f->digits);

  float score_w = measure(h, text, venera(40 * u, true)) / u;
  placed combo = hud_made(PIECE_DEFAULT_COMBO);
  placed score = hud_made(PIECE_DEFAULT_SCORE);
  placed accuracy = hud_made(PIECE_DEFAULT_ACCURACY);
  placed health = hud_made(PIECE_DEFAULT_HEALTH);
  placed progress = hud_made(PIECE_DEFAULT_PROGRESS);
  placed keys = hud_made(PIECE_DEFAULT_KEYS);
  placed pp = hud_made(PIECE_TRIANGLES_PP);

  combo.x = score_w / 2 + 20;
  combo.y = 30 + 5;
  combo.anchor = TOP_CENTRE;
  combo.origin = TOP_LEFT;
  hud_add(h, combo);

  score.y = 30;
  score.anchor = score.origin = TOP_CENTRE;
  hud_add(h, score);

  accuracy.x = -score_w / 2 - 20;
  accuracy.y = 30 + 5;
  accuracy.anchor = TOP_CENTRE;
  accuracy.origin = TOP_RIGHT;
  hud_add(h, accuracy);

  health.anchor = health.origin = TOP_LEFT;
  hud_add(h, health);

  progress.anchor = progress.origin = BOTTOM_RIGHT;
  hud_add(h, progress);

  keys.x = -10;
  keys.y = -(73 + 10);
  keys.anchor = keys.origin = BOTTOM_RIGHT;
  hud_add(h, keys);

  // under the score, which is 40 high.
  pp.y = 30 + 40 - 4;
  pp.anchor = pp.origin = TOP_CENTRE;
  hud_add(h, pp);
}

void triangles_restart(hud *h) {
  h->default_fill = 0;
  h->default_heard = 0;
  tween_set(&h->default_glow[0], 0.6f);
  h->default_glow[1] = (tween){};
}

// lazer's DefaultHealthDisplay flash: its glow a bit brighter for a moment.
void triangles_flash(hud *h, double time) {
  float now = chain_at(h->default_glow, time);

  h->default_glow[0] =
    (tween){now, fminf(1, now + 0.4f / 8), time, 50, EASE_OUT_QUINT};
  h->default_glow[1] =
    (tween){fminf(1, now + 0.4f / 8), 0.6f, time + 100, 500, EASE_OUT_QUINT};
}

void triangles_judged(hud *h, const aoku_judgement *j) {
  if (hud_landed(j->result)) {
    triangles_flash(h, j->time);
  }
}

/* ========================================================================== */
/* the counters.                                                              */
/* ========================================================================== */

static void counter(hud *h, const hud_frame *f, const placed *at,
                    const char *text, canvas_style style, float size) {
  float u = hud_unit(f);
  float k = u * fabsf(at->sy);

  style.size = size * k;

  float w = measure(h, text, style) / k;
  spot s = hud_put(f, at, w, size, 0, 0, 0, 0);

  hud_text(h, text, (aoku_vec2){s.x, s.y}, s.kx < 0 ? 1 : 0, 0, style,
           rgb(LIGHTER, 1));
}

static void score(hud *h, const hud_frame *f, const placed *at) {
  roll *r = &h->rolls[ROLL_DEFAULT_SCORE];
  char text[32];

  hud_roll_to(r, f->time, (double)f->score, 1000, EASE_OUT);
  snprintf(text, sizeof text, "%0*llu", (int)f->digits,
           (unsigned long long)llround(hud_roll_at(r, f->time)));
  counter(h, f, at, text, venera(0, true), 40);
}

static void accuracy(hud *h, const aoku_play *p, const hud_frame *f,
                     const placed *at) {
  char text[16];
  double rolled =
    hud_rolled(h, at, f->time, hud_accuracy(p, at), 375, EASE_OUT);

  // never rounded up: lazer shows no rank's accuracy before it is reached.
  snprintf(text, sizeof text, "%.2f%%", floor(rolled * 10000 + 1e-7) / 100);
  counter(h, f, at, text, venera(0, true), 20);
}

static void combo(hud *h, const aoku_play *p, const hud_frame *f,
                  const placed *at) {
  char text[16];

  snprintf(text, sizeof text, "%ux", p->combo);
  counter(h, f, at, text, venera(0, false), 20);
}

static void pp(hud *h, const hud_frame *f, const placed *at) {
  char text[16];
  float k = hud_unit(f) * fabsf(at->sy);
  canvas_style big = venera(16 * k, true);
  canvas_style small = venera(8 * k, false);
  // dim until the difficulty of the map is known.
  float alpha =
    h->pp.valid
      ? lerp(0.3f, 1,
             eased(EASE_OUT_QUINT,
                   clampf((float)((f->time - h->pp.valid_at) / 1000), 0, 1)))
      : 0.3f;

  snprintf(
    text, sizeof text, "%lld",
    (long long)llround(hud_roll_at(&h->rolls[ROLL_TRIANGLES_PP], f->time)));

  float tw = measure(h, text, big) / k;
  float pw = measure(h, "pp", small) / k;
  spot s = hud_put(f, at, tw + 2 + pw, 16, 0, 0, 0, 0);
  civue_color c = rgb(LIGHTER, alpha);

  hud_text(h, text, (aoku_vec2){s.x, s.y + 16 * s.ky}, 0, 1, big, c);
  hud_text(h, "pp",
           (aoku_vec2){s.x + (tw + 2) * s.kx, s.y + (16 - 1.5f) * s.ky}, 0, 1,
           small, c);
}

/* ========================================================================== */
/* the health.                                                                */
/* ========================================================================== */

static void health(hud *h, const hud_frame *f, const placed *at) {
  static constexpr float PAD = 20, BAR = 5;
  float w = hud_wide(f, at, 1);
  spot s = hud_put(f, at, w, BAR + PAD * 2, 0, 0, 0, 0);
  float moved = (float)fmin(fmax(f->elapsed, 0), 200) / 200;
  float k = fabsf(s.ky);

  h->default_fill +=
    ((float)h->health - h->default_fill) * eased(EASE_OUT_QUINT, moved);

  civue_rect fill = hud_rect(s, 0, PAD, w * h->default_fill, BAR);

  hud_fill(h, hud_rect(s, 0, PAD, w, BAR), (civue_color){0, 0, 0, 1}, false);

  if (fill.x1 > fill.x0) {
    uint32_t first = h->c->list.quads.len;

    shape_shadow(h->c, fill, 0, 0, 8 * k, true,
                 rgb(DARKER, chain_at(h->default_glow, f->time)));
    canvas_added_since(h->c, first);
    hud_fill(h, fill, rgb(LIGHTER, 1), false);
  }
}

/* ========================================================================== */
/* how far the song is.                                                       */
/* ========================================================================== */

static void progress(hud *h, const hud_frame *f, const placed *at) {
  static constexpr float BAR = 5, GRAPH = 36, HANDLE = 18, CUBE = 6;

  if (!h->map || !h->map->nobjects) {
    return;
  }

  const aoku_beatmap *b = h->map;
  float u = hud_unit(f);
  float w = hud_wide(f, at, 1);
  float used = 1 + (u * fabsf(at->sy) - 1) * 0.5f;
  float info = 16 * used / (u * fabsf(at->sy));
  float tall = BAR + GRAPH + HANDLE + info;
  spot s = hud_put(f, at, w, tall, 0, 0, 0, 0);
  double since = f->time - h->began;
  float alpha = eased(EASE_OUT_QUINT, clampf((float)(since / 500), 0, 1));
  civue_color accent = fade(at->set.accent_colour, alpha);
  civue_color lit = rgb(LIGHTER, 1);
  bool intro;
  double along = hud_progress(h, f, &intro);
  double first = b->objects[0].time;
  double last = b->objects[b->nobjects - 1].end_time;
  double length = last - first;
  float heard =
    length > 0 ? (float)(fmin(fmax(f->time - first, 0), length) / length) : 1;
  float step = clampf((float)(f->elapsed / 40), 0, 1);
  bool handle = f->watching;

  h->default_heard = lerp(h->default_heard, heard * w, step);

  if (accent.a <= 0) {
    return;
  }

  lit = (civue_color){lit.r * accent.r, lit.g * accent.g, lit.b * accent.b,
                      accent.a};

  // its columns of cubes, as many lit as the play went through.
  float shown =
    eased(EASE_OUT_QUINT, clampf((float)((since - 500) / 500), 0, 1));

  if (at->set.show_graph && shown > 0) {
    uint32_t columns = (uint32_t)ceilf(w / CUBE);
    uint32_t most = 0;
    int32_t reached = intro ? 0 : (int32_t)((float)columns * (float)along);

    for (uint32_t i = 0; i < countof(h->busy); i++) {
      most = h->busy[i] > most ? h->busy[i] : most;
    }

    float stride = (float)countof(h->busy) / (float)columns;
    float top = tall - BAR - GRAPH;

    for (uint32_t i = 0; i < columns && most; i++) {
      uint32_t at_value = (uint32_t)((float)i * stride);
      float value =
        (float)h->busy[at_value < countof(h->busy) ? at_value
                                                   : countof(h->busy) - 1] /
        (float)most;
      int32_t filled = (int32_t)clampf(value * 6, 0, 6);
      civue_color on = (int32_t)i <= reached
                         ? lit
                         : (civue_color){accent.r, accent.g, accent.b,
                                         140 / 255.0f * accent.a};

      for (int32_t row = 0; row < 6; row++) {
        // the cubes fill from the bottom.
        civue_color c = 5 - row < filled
                          ? on
                          : (civue_color){accent.r, accent.g, accent.b,
                                          20 / 255.0f * accent.a};

        hud_fill(
          h, hud_rect(s, (float)i * CUBE, top + (float)row * CUBE + 2, 4, 4),
          fade(c, shown), false);
      }
    }
  }

  hud_fill(h, hud_rect(s, 0, tall - BAR, w, BAR),
           (civue_color){0, 0, 0, 0.5f * accent.a}, false);
  hud_fill(h, hud_rect(s, 0, tall - BAR, h->default_heard, BAR), lit, false);

  if (handle) {
    float x = h->default_heard;
    float k = fabsf(s.ky);

    hud_fill(h, hud_rect(s, x, tall - BAR - GRAPH, 2, BAR + GRAPH),
             fade(CANVAS_WHITE, accent.a), false);
    hud_round(h,
              hud_rect(s, x + 1 - 5, tall - BAR - GRAPH - HANDLE, 10, HANDLE),
              5 * k, fade(CANVAS_WHITE, accent.a));
  }

  if (at->set.show_time) {
    char played[16], left[16], percent[8];
    canvas_style style = venera(16 * used, false);
    float bottom =
      BAR + (handle ? HANDLE : 0) + (at->set.show_graph ? GRAPH : 0);
    float middle = s.y + (tall - bottom - info / 2) * s.ky;
    civue_rect all = hud_rect(s, 0, 0, w, tall);
    double since_first = f->time - first;
    int32_t part =
      length == 0
        ? 0
        : (int32_t)fmax(0, fmin(100, (int32_t)(since_first / length * 100)));

    hud_times(h, f, played, left, sizeof played);
    snprintf(percent, sizeof percent, "%d%%", part);
    hud_text(h, played, (aoku_vec2){all.x0, middle}, 0, 0.5f, style, lit);
    hud_text(h, percent, (aoku_vec2){(all.x0 + all.x1) / 2, middle}, 0.5f, 0.5f,
             style, lit);
    hud_text(h, left, (aoku_vec2){all.x1, middle}, 1, 0.5f, style, lit);
  }
}

/* ========================================================================== */
/* the keys.                                                                  */
/* ========================================================================== */

static void keys(hud *h, const hud_frame *f, const placed *at) {
  if (!f->keys || !h->key_up.texture) {
    return;
  }

  float kw = (float)h->key_up.width / 2;
  float kt = (float)h->key_up.height / 2;
  float gw = (float)h->key_glow.width / 2;
  float gt = (float)h->key_glow.height / 2;
  spot s = hud_put(f, at, KEYS * kw, kt, 0, 0, 0, 0);
  float k = fabsf(s.ky);
  float alpha = clampf((float)((f->time - h->began) / 100), 0, 1);
  canvas_style name = venera(12 * k, false);
  canvas_style count = {.size = 16 * k, .weight = 500, .shadow = true};

  for (uint32_t i = 0; i < KEYS; i++) {
    const key *key = &h->keys[i];
    float x = (float)i * kw;
    float glow = tween_at(&key->glow, f->time);
    // white going dark gray as it is held.
    float gray = lerp(1, 169 / 255.0f, glow);
    civue_color text = {gray, gray, gray, alpha};
    char label[32];

    hud_image(h, &h->key_up, hud_rect(s, x, 0, kw, kt),
              fade(CANVAS_WHITE, alpha), false);
    hud_image(h, &h->key_glow,
              hud_rect(s, x + kw / 2 - gw / 2, kt / 2 - gt / 2, gw, gt),
              fade(CANVAS_WHITE, alpha * glow), false);

    snprintf(label, sizeof label, "B%u", i + 1);
    hud_text(h, label,
             (aoku_vec2){s.x + (x + kw / 2) * s.kx, s.y + kt / 4 * s.ky}, 0.5f,
             0.5f, name, text);
    hud_grouped(label, sizeof label, key->presses);
    hud_text(h, label,
             (aoku_vec2){s.x + (x + kw / 2) * s.kx, s.y + kt * 3 / 4 * s.ky},
             0.5f, 0.5f, count, text);
  }
}

void triangles_draw(hud *h, const aoku_play *p, const hud_frame *f,
                    const placed *at) {
  switch (at->kind) {
    case PIECE_DEFAULT_SCORE:
      score(h, f, at);
      break;

    case PIECE_DEFAULT_ACCURACY:
      accuracy(h, p, f, at);
      break;

    case PIECE_DEFAULT_COMBO:
      combo(h, p, f, at);
      break;

    case PIECE_DEFAULT_HEALTH:
      health(h, f, at);
      break;

    case PIECE_DEFAULT_PROGRESS:
      progress(h, f, at);
      break;

    case PIECE_DEFAULT_KEYS:
      keys(h, f, at);
      break;

    case PIECE_TRIANGLES_PP:
      pp(h, f, at);
      break;

    default:
      break;
  }
}

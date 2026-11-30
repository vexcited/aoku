#include "hud_parts.h"

#include <math.h>
#include <stdcountof.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// lazer's KeyCounter: its side, the room between two and how long it takes
// to give in.
static constexpr float KEY = 46;
static constexpr float KEY_ROOM = 1.2f;
static constexpr float KEYS_TOP = 7.35f;

static void font(hud *h, skin_font *f, bool *has, const char *prefix,
                 const char *overlap, const char *fallback) {
  const char *named = prefix ? skin_set(h->s, prefix) : nullptr;
  const char *by = overlap ? skin_set(h->s, overlap) : nullptr;

  *has = skin_font_load(h->s, f, named ? named : fallback,
                        by        ? strtof(by, nullptr)
                        : overlap ? 0
                                  : 1,
                        0, 0);
}

void legacy_load(hud *h) {
  skin *s = h->s;

  font(h, &h->font.score, &h->has_score, "ScorePrefix", "ScoreOverlap",
       "score");
  font(h, &h->font.combo, &h->has_combo, "ComboPrefix", "ComboOverlap",
       "score");
  font(h, &h->font.entry, &h->has_entry, nullptr, nullptr, "scoreentry");

  skin_from from =
    skin_image(s, "scorebar-bg", SKIN_OWN) ? SKIN_OWN : SKIN_CLASSIC;

  h->bar = skin_image(s, "scorebar-bg", from);
  h->marker = skin_image(s, "scorebar-marker", from);
  h->marked = h->marker;
  h->ki[0] = skin_image(s, "scorebar-ki", from);
  h->ki[1] = skin_image(s, "scorebar-kidanger", from);
  h->ki[2] = skin_image(s, "scorebar-kidanger2", from);
  h->nfill = skin_frames(s, "scorebar-colour", from, true, "-", h->fill,
                         countof(h->fill), nullptr);

  const char *rate = skin_set(s, "AnimationFramerate");
  double frames = rate ? strtod(rate, nullptr) : 0;

  h->fill_frame = 1000 / (frames > 0 ? frames : fmax(h->nfill, 1));

  uint32_t text = 0;

  h->keys_back = skin_image(s, "inputoverlay-background", SKIN_ANY);
  h->key = skin_image(s, "inputoverlay-key", SKIN_ANY);
  h->key_text =
    rgb(skin_color(s, "InputOverlayText", &text) ? text : 0x000000, 1);
}

static void add(hud *h, placed one) {
  if (h->nplaced < countof(h->placed)) {
    h->placed[h->nplaced++] = one;
  }
}

static placed at(piece kind, float x, float y, float scale, uint32_t anchor,
                 uint32_t origin) {
  placed p = {
    .kind = kind,
    .x = x,
    .y = y,
    .sx = scale,
    .sy = scale,
    .anchor = anchor,
    .origin = origin,
  };

  p.set.show_label = true;
  p.set.use_relative_size = true;
  p.set.collapse_during_gameplay = true;
  return p;
}

// where lazer's LegacySkin puts what every ruleset shows, and where its
// OsuLegacySkinTransformer puts what osu! shows.
void legacy_layout(hud *h, bool global) {
  if (global) {
    float tall = skin_text_size(&h->font.score, "000000", true).y;
    aoku_vec2 accuracy = skin_text_size(&h->font.score, "100.00%", true);
    float below = tall * 0.96f;

    add(h, at(PIECE_LEGACY_SCORE, 0, 0, 0.96f, TOP_RIGHT, TOP_RIGHT));
    add(h, at(PIECE_LEGACY_ACCURACY, 0, below, 0.576f, TOP_RIGHT, TOP_RIGHT));
    add(h,
        at(PIECE_LEGACY_PROGRESS, -accuracy.x * 0.576f - 18,
           below + (9 + accuracy.y / 2) * 0.576f, 1, TOP_RIGHT, CENTRE_RIGHT));
    add(h, at(PIECE_LEGACY_HEALTH, 0, 0, 1, TOP_LEFT, TOP_LEFT));
    return;
  }

  float combo = skin_text_size(&h->font.combo, "0x", false).y;
  float y = -(combo * 1.56f + 20) * 1.28f;

  add(h, at(PIECE_LEGACY_COMBO, 0, 0, 1.28f, BOTTOM_LEFT, BOTTOM_LEFT));
  add(h, at(PIECE_LEGACY_KEYS, 0, -40 * MAGIC, 1, CENTRE_RIGHT, TOP_RIGHT));
  add(h, at(PIECE_SPECTATORS, 10, y, 1, BOTTOM_LEFT, BOTTOM_LEFT));
  // the list of who watches is at most around 172 high.
  add(h, at(PIECE_LEADERBOARD, 10, y - 185, 1, BOTTOM_LEFT, BOTTOM_LEFT));
  add(h, at(PIECE_LEGACY_ERRORS, 0, 0, 1, BOTTOM_CENTRE, BOTTOM_CENTRE));
}

void legacy_restart(hud *h) {
  h->combo = h->combo_shown = 0;
  h->combo_seen = false;
  h->rolling = false;
  h->combo_gone = h->pop = h->bumped = -INFINITY;
  h->bump = NAN;
}

static float part(double time, double start, double length) {
  return clampf((float)((time - start) / length), 0, 1);
}

/* ========================================================================== */
/* the score and the accuracy.                                                */
/* ========================================================================== */

static void score(hud *h, const hud_frame *f, const placed *at) {
  char text[32];

  // lazer rolls to a new score for a second, from where it had rolled to.
  double now =
    h->score_from + (h->score_to - h->score_from) *
                      eased(EASE_OUT, part(f->time, h->score_start, 1000));

  if ((double)f->score != h->score_to) {
    h->score_from = now;
    h->score_to = (double)f->score;
    h->score_start = f->time;
  }

  snprintf(text, sizeof text, "%0*llu", (int)f->digits,
           (unsigned long long)now);

  aoku_vec2 size = skin_text_size(&h->font.score, text, true);
  spot s = hud_put(f, at, size.x, size.y, 10, 0, 10, 0);

  skin_text(h->c, &h->font.score, text, (aoku_vec2){s.x, s.y}, 0, 0,
            fabsf(s.kx), CANVAS_WHITE, 1, true, false);
}

static void accuracy(hud *h, const aoku_play *p, const hud_frame *f,
                     const placed *at) {
  char text[32];
  double now = hud_rolled(h, at, f->time, hud_accuracy(p, at), 375, EASE_OUT);

  // never rounded up: lazer shows no rank's accuracy before it is reached.
  snprintf(text, sizeof text, "%.2f%%", floor(now * 10000 + 1e-7) / 100);

  aoku_vec2 size = skin_text_size(&h->font.score, text, true);
  spot s = hud_put(f, at, size.x, size.y, 17, 9, 17, 9);

  skin_text(h->c, &h->font.score, text, (aoku_vec2){s.x, s.y}, 0, 0,
            fabsf(s.kx), CANVAS_WHITE, 1, true, false);
}

/* ========================================================================== */
/* the combo.                                                                 */
/* ========================================================================== */

static void combo_show(hud *h, uint32_t value, double time) {
  if (value == h->combo_shown) {
    return;
  }

  if (value && !h->combo_seen) {
    h->combo_seen = true;
  }
  else if (!value && h->combo_seen) {
    h->combo_seen = false;
    h->combo_gone = time;
  }

  h->combo_shown = value;
}

static void combo_follow(hud *h, const aoku_play *p, double time) {
  if (p->combo != h->combo) {
    uint32_t before = h->combo;

    h->combo = p->combo;
    h->bump = NAN;

    if (!p->combo) {
      // a combo that broke counts down, a fiftieth of a second a hit.
      h->rolling = true;
      h->roll_from = h->combo_shown;
      h->roll_start = time;
    }
    else if (p->combo > before) {
      // the new one pops out big, and the one shown catches up after.
      h->rolling = false;
      h->combo_shown = p->combo - 1;
      h->combo_seen = true;
      h->pop = time;
      h->pop_value = p->combo;
      h->bump = time + 160;
    }
    else {
      h->rolling = false;
      h->combo_shown = p->combo;
      h->combo_seen = true;
    }
  }

  if (h->rolling) {
    double length = h->roll_from * 20.0;
    float left = length > 0 ? 1 - part(time, h->roll_start, length) : 0;

    combo_show(h, (uint32_t)((float)h->roll_from * left), time);

    if (left <= 0) {
      h->rolling = false;
    }
  }

  if (!isnan(h->bump) && time >= h->bump) {
    h->combo_shown = h->combo;
    h->bumped = h->bump;
    h->bump = NAN;
  }
}

static void combo(hud *h, const aoku_play *p, const hud_frame *f,
                  const placed *at) {
  // lazer's font_height_ratio and vertical_offset.
  static constexpr float RATIO = 0.625f;
  static constexpr float DOWN = 9;
  char text[32];

  combo_follow(h, p, f->time);
  snprintf(text, sizeof text, "%ux", h->combo_shown);

  aoku_vec2 size = skin_text_size(&h->font.combo, text, false);
  spot s = hud_put(f, at, size.x, size.y, 10, 10, 10, 10);
  float k = fabsf(s.kx);
  // what the two texts grow about.
  float pivot = s.y + (RATIO * size.y + DOWN) * s.ky;
  float since = (float)(f->time - h->pop);

  if (since >= 0 && since < 300) {
    char big[32];
    float grown = 1.56f - 0.56f * since / 300;

    snprintf(big, sizeof big, "%ux", h->pop_value);

    float tall = skin_text_size(&h->font.combo, big, false).y;

    skin_text(
      h->c, &h->font.combo, big,
      (aoku_vec2){s.x - 3 * grown * k, s.y + (RATIO * tall + DOWN) * s.ky -
                                         (RATIO * tall + DOWN) * grown * s.ky},
      0, 0, k * grown, CANVAS_WHITE, 0.6f * (1 - since / 300), false, true);
  }

  float alpha = h->combo_seen ? 1 : 1 - part(f->time, h->combo_gone, 100);
  float grown = 1;

  since = (float)(f->time - h->bumped);

  if (since >= 0 && since < 50) {
    grown = 1 + 0.1f * eased(EASE_IN, since / 50);
  }
  else if (since >= 50 && since < 100) {
    grown = 1.1f - 0.1f * eased(EASE_OUT, (since - 50) / 50);
  }

  skin_text(h->c, &h->font.combo, text,
            (aoku_vec2){s.x, pivot - (RATIO * size.y + DOWN) * grown * s.ky}, 0,
            0, k * grown, CANVAS_WHITE, alpha, false, false);
}

/* ========================================================================== */
/* the health.                                                                */
/* ========================================================================== */

// lazer's getFillColour.
static civue_color health_color(double hp) {
  if (hp < 0.2) {
    return (civue_color){(float)((0.2 - hp) / 0.2), 0, 0, 1};
  }

  if (hp < 0.5) {
    float light = 1 - (float)((0.5 - hp) / 0.5);

    return (civue_color){light, light, light, 1};
  }

  return CANVAS_WHITE;
}

static void health(hud *h, const hud_frame *f, const placed *at) {
  if (!h->bar || !h->nfill) {
    return;
  }

  spot s = hud_put(f, at, h->bar->width, h->bar->height, 0, 0, 0, 0);
  const skin_texture *bar =
    &h->fill[(uint32_t)(fmax(f->time - h->began, 0) / h->fill_frame) %
             h->nfill];
  float fx = (h->marked ? 7.5f : 3) * MAGIC;
  float fy = (h->marked ? 7.8f : 10) * MAGIC;
  float full = h->fill[0].width;
  float moved = (float)fmin(fmax(f->elapsed, 0), 200) / 200;
  civue_color tint = h->marked ? health_color(h->health) : CANVAS_WHITE;

  h->filled +=
    ((float)h->health * full - h->filled) * eased(EASE_OUT_QUINT, moved);

  skin_put(h->c, h->bar, (aoku_vec2){s.x, s.y}, 0, 0, s.kx, s.ky, CANVAS_WHITE,
           1, false);

  civue_dl_push_clip(&h->c->list,
                     hud_rect(s, fx, fy, h->filled, h->fill[0].height));
  skin_put(h->c, bar, (aoku_vec2){s.x + fx * s.kx, s.y + fy * s.ky}, 0, 0, s.kx,
           s.ky, tint, 1, false);
  civue_dl_pop_clip(&h->c->list);

  const skin_texture *mark = h->marker;

  if (!h->marked) {
    mark = h->health < 0.2 ? h->ki[2] : h->health < 0.5 ? h->ki[1] : h->ki[0];
    mark = mark ? mark : h->ki[0];
  }

  if (!mark) {
    return;
  }

  aoku_vec2 where = {
    s.x + (fx + h->filled) * s.kx,
    s.y + (fy + (h->marked ? h->fill[0].height / 2 : 0)) * s.ky,
  };
  float since = (float)(f->time - h->bulge);
  float grown = since < 0 ? 1 : since < 150 ? 1.2f - 0.4f * since / 150 : 0.8f;

  skin_put(h->c, mark, where, 0.5f, 0.5f, s.kx * grown, s.ky * grown, tint, 1,
           h->marked && h->health >= 0.5);

  since = (float)(f->time - h->flash);

  if (since >= 0 && since < 120) {
    float out = eased(EASE_OUT, since / 120);

    grown = 1 + ((h->epic ? 2 : 1.6f) - 1) * out;
    skin_put(h->c, mark, where, 0.5f, 0.5f, s.kx * grown, s.ky * grown, tint,
             1 - out, h->epic);
  }
}

/* ========================================================================== */
/* how far the song is.                                                       */
/* ========================================================================== */

// a white disc of `size` pixels, the `shown` of it from its top clockwise,
// the other way when `mirrored`.
static void pie_make(hud *h, uint32_t size, float shown, bool mirrored) {
  uint8_t *pixels = calloc((size_t)size * size, 4);

  if (!pixels) {
    return;
  }

  float middle = (float)size / 2;
  float end = shown * 2 * (float)M_PI;

  for (uint32_t y = 0; y < size; y++) {
    for (uint32_t x = 0; x < size; x++) {
      float dx = ((float)x + 0.5f - middle) * (mirrored ? -1 : 1);
      float dy = (float)y + 0.5f - middle;
      float far = hypotf(dx, dy);
      // the angle from the top, negative on its left.
      float angle = atan2f(dx, -dy);
      float cover;

      if (end <= (float)M_PI) {
        cover = fminf(clampf(angle * far + 0.5f, 0, 1),
                      clampf((end - angle) * far + 0.5f, 0, 1));
      }
      else {
        // more than a half is all but the slice that is left.
        float left = end - 2 * (float)M_PI;

        cover = 1 - fminf(clampf((angle - left) * far + 0.5f, 0, 1),
                          clampf(-angle * far + 0.5f, 0, 1));
      }

      cover *= clampf(middle - far + 0.5f, 0, 1);

      memset(&pixels[((size_t)y * size + x) * 4], (uint8_t)lroundf(cover * 255),
             4);
    }
  }

  canvas_image_free(h->c, &h->pie);
  h->pie = canvas_image_of(h->c, pixels, size, size);
  h->pie_size = size;
  h->pie_shown = shown;
  h->pie_mirrored = mirrored;
  free(pixels);
}

static void progress(hud *h, const hud_frame *f, const placed *at) {
  static constexpr float SIZE = 33;
  bool intro;
  double along = hud_progress(h, f, &intro);

  if (!h->map || !h->map->nobjects) {
    return;
  }

  float shown = clampf((float)(intro ? 1 - along : along), 0, 1);
  spot s = hud_put(f, at, SIZE, SIZE, 0, 0, 0, 0);
  float side = SIZE * 0.92f * fabsf(s.kx);
  uint32_t size = (uint32_t)fmaxf(ceilf(side), 1);
  aoku_vec2 middle = {s.x + SIZE / 2 * s.kx, s.y + SIZE / 2 * s.ky};

  // drawn again once its edge moved a quarter of a pixel.
  if (!h->pie.texture || size != h->pie_size || intro != h->pie_mirrored ||
      fabsf(shown - h->pie_shown) * (float)M_PI * (float)size > 0.25f) {
    pie_make(h, size, shown, intro);
  }

  civue_color tint = intro ? rgb(0xc7ff2f, 0.6f) : rgb(0xffffff, 0.6f);

  hud_image(h, &h->pie,
            (civue_rect){middle.x - side / 2, middle.y - side / 2,
                         middle.x + side / 2, middle.y + side / 2},
            tint, false);

  float round = SIZE / 2 * fabsf(s.kx);
  float dot = 2 * fabsf(s.kx);

  civue_dl_rect(&h->c->list, hud_rect(s, 0, 0, SIZE, SIZE),
                (float[4]){round, round, round, round}, (civue_color){},
                CANVAS_WHITE, 2 * fabsf(s.kx));
  civue_dl_fill(&h->c->list,
                (civue_rect){middle.x - dot, middle.y - dot, middle.x + dot,
                             middle.y + dot},
                dot, CANVAS_WHITE);
}

/* ========================================================================== */
/* the keys.                                                                  */
/* ========================================================================== */

static void keys(hud *h, const hud_frame *f, const placed *at) {
  // lazer's active_colour_top and active_colour_bottom.
  static const uint32_t ACTIVE[KEYS] = {0xffde00, 0xffde00, 0xf8009e};
  const skin_texture *back = h->keys_back;
  float w = KEY;
  float tall = KEYS_TOP + KEYS * KEY + (KEYS - 1) * KEY_ROOM;

  if (!f->keys) {
    return;
  }

  // what is behind lies on its side, a pixel past the right of the keys.
  if (back) {
    w = fmaxf(w, back->height - 1);
    tall = fmaxf(tall, back->width * 1.05f);
  }

  spot s = hud_put(f, at, w, tall, 0, 0, 0, 0);
  float right = s.x + w * s.kx;

  if (back) {
    aoku_vec2 corner = {right + s.kx, s.y};
    aoku_vec2 shift = hud_turn(h, (float)M_PI / 2, corner);

    skin_put(h->c, back, (aoku_vec2){corner.x + shift.x, corner.y + shift.y}, 0,
             0, s.kx * 1.05f, s.ky, CANVAS_WHITE, 1, false);
    hud_unturn(h);
  }

  for (uint32_t i = 0; i < KEYS; i++) {
    key *k = &h->keys[i];
    aoku_vec2 middle = {
      right - KEY / 2 * s.kx,
      s.y + (KEYS_TOP + KEY / 2 + (float)i * (KEY + KEY_ROOM)) * s.ky,
    };
    float size = tween_at(&k->size, f->time);
    float counted = tween_at(&k->counted, f->time);
    float scale = fabsf(s.kx) * size;
    char text[16];

    skin_put(h->c, h->key, middle, 0.5f, 0.5f, s.kx * size, s.ky * size,
             k->down ? rgb(ACTIVE[i], 1) : CANVAS_WHITE, 1, false);

    if (counted < 1) {
      snprintf(text, sizeof text, "B%u", i + 1);
      canvas_label(h->c, text, middle, 16 * scale, 600,
                   fade(h->key_text, 1 - counted), 0.5f);
    }

    if (counted > 0 && h->has_entry) {
      snprintf(text, sizeof text, "%u", k->presses);
      skin_text(h->c, &h->font.entry, text, middle, 0.5f, 0.5f, scale,
                h->key_text, counted, false, false);
    }
  }
}

/* ========================================================================== */
/* how early or late the hits are.                                            */
/* ========================================================================== */

void legacy_judged(hud *h, const aoku_judgement *j) {
  const aoku_beatmap *b = h->map;

  if (hud_landed(j->result)) {
    h->bulge = h->flash = j->time;
    h->epic = h->health >= 0.5;
  }

  // only what has a window to be hit in is shown: a circle and the head of
  // a slider.
  bool timed =
    j->part == AOKU_PART_HEAD || (j->part == AOKU_PART_OBJECT && !j->whole &&
                                  b->objects[j->object].kind == AOKU_CIRCLE);

  if (!timed || j->result < AOKU_RESULT_MEH || j->result > AOKU_RESULT_GREAT ||
      b->meh <= 0) {
    return;
  }

  float at = clampf((float)(j->offset / b->meh) / 2, -0.5f, 0.5f);

  h->floating = h->floating * 0.8f + at * 0.2f;
  tween_to(&h->arrow, j->time, h->floating, 0, 800, EASE_OUT);
}

static void errors(hud *h, const hud_frame *f, const placed *at) {
  static constexpr float BAR = 3 * MAGIC;
  static const aoku_result RESULTS[] = {AOKU_RESULT_MEH, AOKU_RESULT_OK,
                                        AOKU_RESULT_GREAT};
  const aoku_beatmap *b = h->map;

  if (!b || b->meh <= 0) {
    return;
  }

  const double windows[] = {b->meh, b->ok, b->great};
  float w = (float)b->meh * MAGIC;
  spot s = hud_put(f, at, w, BAR * 4, 0, 0, 0, 0);
  float middle = s.x + w / 2 * s.kx;

  hud_fill(h, hud_rect(s, 0, 0, w, BAR * 4), (civue_color){0, 0, 0, 0.6f},
           false);

  for (uint32_t i = 0; i < countof(RESULTS); i++) {
    float wide = (float)windows[i] * MAGIC;

    hud_fill(h, hud_rect(s, (w - wide) / 2, BAR * 1.5f, wide, BAR),
             rgb(hud_result_rgb(RESULTS[i]), 1), false);
  }

  hud_fill(h, hud_rect(s, w / 2 - 0.75f * MAGIC, 0, 1.5f * MAGIC, BAR * 4),
           CANVAS_WHITE, false);

  // each hit is a line of light, ten seconds to fade. lazer keeps them 3
  // wide whatever the layout stretches the meter by.
  float thick = 3 * hud_unit(f);
  uint32_t count =
    h->nlines < countof(h->lines) ? h->nlines : countof(h->lines);

  for (uint32_t i = 0; i < count; i++) {
    const line *l = &h->lines[i];
    double since = f->time - l->time;

    if (since < 0 || since >= 10000) {
      continue;
    }

    float x =
      middle + clampf((float)(l->offset / b->meh) / 2, -0.5f, 0.5f) * w * s.kx;
    civue_rect r = hud_rect(s, 0, 0, 0, BAR * 4);

    hud_fill(h, (civue_rect){x - thick / 2, r.y0, x + thick / 2, r.y1},
             rgb(l->rgb, 0.4f * (1 - (float)(since / 10000))), true);
  }

  // an arrow under its top points down at where the hits land.
  float wide = 17 * 0.6f * fabsf(s.kx);
  float deep = 8 * 0.6f * fabsf(s.ky);
  float tip = middle + tween_at(&h->arrow, f->time) * w * s.kx;
  uint32_t rows = (uint32_t)fmaxf(ceilf(deep), 1);
  float top = hud_rect(s, 0, 0, 0, 0).y0;

  for (uint32_t i = 0; i < rows; i++) {
    float left = 1 - ((float)i + 0.5f) / (float)rows;

    hud_fill(h,
             (civue_rect){tip - wide * left / 2,
                          top + deep * (float)i / (float)rows,
                          tip + wide * left / 2,
                          top + deep * (float)(i + 1) / (float)rows},
             CANVAS_WHITE, false);
  }
}

void legacy_draw(hud *h, const aoku_play *p, const hud_frame *f,
                 const placed *at) {
  switch (at->kind) {
    case PIECE_LEGACY_SCORE:
      if (h->has_score) {
        score(h, f, at);
      }

      break;

    case PIECE_LEGACY_ACCURACY:
      if (h->has_score) {
        accuracy(h, p, f, at);
      }

      break;

    case PIECE_LEGACY_PROGRESS:
      progress(h, f, at);
      break;

    case PIECE_LEGACY_HEALTH:
      health(h, f, at);
      break;

    case PIECE_LEGACY_COMBO:
      if (h->has_combo) {
        combo(h, p, f, at);
      }

      break;

    case PIECE_LEGACY_KEYS:
      if (h->key) {
        keys(h, f, at);
      }

      break;

    case PIECE_LEGACY_ERRORS:
      errors(h, f, at);
      break;

    default:
      break;
  }
}

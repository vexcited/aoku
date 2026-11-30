#include "hud_parts.h"
#include "shapes.h"

#include <math.h>
#include <stdcountof.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ========================================================================== */
/* lazer's BoxElement.                                                        */
/* ========================================================================== */

void box_draw(hud *h, const hud_frame *f, const placed *at) {
  float w = at->width != 0 ? at->width : 400;
  float tall = at->height != 0 ? at->height : 80;
  spot s = hud_put(f, at, w, tall, 0, 0, 0, 0);
  float k = fminf(fabsf(s.kx), fabsf(s.ky));

  hud_round(h, hud_rect(s, 0, 0, w, tall),
            at->set.corner_radius * fminf(w, tall) * k, at->set.accent_colour);
}

/* ========================================================================== */
/* lazer's BarHitErrorMeter.                                                  */
/* ========================================================================== */

// how long a line of a hit shows, and how many show at most.
static constexpr double LINE_IN = 100, LINE_OUT = 5000, LINE_GONE = 100;
static constexpr uint32_t LINES_MOST = 50;

// where a hit is along the meter, from its early end to its late one.
static float along_meter(const aoku_beatmap *b, double offset) {
  return clampf((float)(offset / b->meh + 1) / 2, 0, 1);
}

static double line_end(const line *l) {
  return isfinite(l->gone) ? l->gone + LINE_GONE : l->time + LINE_IN + LINE_OUT;
}

void errors_judged(hud *h, const aoku_judgement *j) {
  const aoku_beatmap *b = h->map;

  // only what has a window to be hit in is shown: a circle and the head of
  // a slider.
  bool timed =
    j->part == AOKU_PART_HEAD || (j->part == AOKU_PART_OBJECT && !j->whole &&
                                  b->objects[j->object].kind == AOKU_CIRCLE);

  if (!timed || j->result < AOKU_RESULT_MEH || j->result > AOKU_RESULT_GREAT ||
      b->meh <= 0) {
    return;
  }

  uint32_t count =
    h->nlines < countof(h->lines) ? h->nlines : countof(h->lines);
  uint32_t alive = 0;
  line *oldest = nullptr;

  for (uint32_t i = h->nlines - count; i < h->nlines; i++) {
    line *l = &h->lines[i % countof(h->lines)];

    if (line_end(l) > j->time) {
      alive++;
    }

    if (!oldest && line_end(l) > j->time + LINE_GONE * 1.1) {
      oldest = l;
    }
  }

  // past 50, the oldest that is not going already goes quickly.
  if (alive > LINES_MOST && oldest) {
    oldest->gone = j->time;
  }

  h->lines[h->nlines++ % countof(h->lines)] = (line){
    .offset = j->offset,
    .time = j->time,
    .gone = INFINITY,
    .rgb = hud_result_rgb(j->result),
  };

  h->bar_floating = h->bar_floating * 0.9 + j->offset * 0.1;
  tween_to(&h->bar_arrow, j->time, along_meter(b, h->bar_floating), 0, 800,
           EASE_OUT_QUINT);
}

// how much of a line shows and how wide it is, at `time`.
static void line_at(const line *l, double time, float *alpha, float *wide) {
  double at = fmin(time, l->gone);
  double since = at - l->time;

  if (since < LINE_IN) {
    float in = eased(EASE_OUT_QUINT, clampf((float)(since / LINE_IN), 0, 1));

    *alpha = 0.6f * in;
    *wide = in;
  }
  else {
    float out = clampf((float)((since - LINE_IN) / LINE_OUT), 0, 1);

    *alpha = 0.6f * (1 - out);
    *wide = 1 - eased(EASE_IN_QUINT, out);
  }

  if (time > l->gone) {
    *alpha *= 1 - clampf((float)((time - l->gone) / LINE_GONE), 0, 1);
  }
}

// a rect with round ends added to what is under it: lazer's Circle with
// additive blending, out of the halves of a disc.
static void pill(hud *h, civue_rect r, civue_color c) {
  float w = r.x1 - r.x0;
  float tall = r.y1 - r.y0;
  float tint[4] = {c.r * c.a, c.g * c.a, c.b * c.a, 0};

  if (w <= 0 || tall <= 0 || c.a <= 0 || !h->disc.texture) {
    return;
  }

  civue_draw_list *d = &h->c->list;

  if (w >= tall) {
    float end = tall / 2;

    civue_dl_image_tinted(d, h->disc.texture,
                          (civue_rect){r.x0, r.y0, r.x0 + end, r.y1},
                          (float[4]){0, 0, 0.5f, 1}, tint, false);
    civue_dl_image_tinted(d, h->disc.texture,
                          (civue_rect){r.x0 + end, r.y0, r.x1 - end, r.y1},
                          (float[4]){0.5f, 0, 0.5f, 1}, tint, false);
    civue_dl_image_tinted(d, h->disc.texture,
                          (civue_rect){r.x1 - end, r.y0, r.x1, r.y1},
                          (float[4]){0.5f, 0, 1, 1}, tint, false);
  }
  else {
    float end = w / 2;

    civue_dl_image_tinted(d, h->disc.texture,
                          (civue_rect){r.x0, r.y0, r.x1, r.y0 + end},
                          (float[4]){0, 0, 1, 0.5f}, tint, false);
    civue_dl_image_tinted(d, h->disc.texture,
                          (civue_rect){r.x0, r.y0 + end, r.x1, r.y1 - end},
                          (float[4]){0, 0.5f, 1, 0.5f}, tint, false);
    civue_dl_image_tinted(d, h->disc.texture,
                          (civue_rect){r.x0, r.y1 - end, r.x1, r.y1},
                          (float[4]){0, 0.5f, 1, 1}, tint, false);
  }
}

// an icon standing upright and unmirrored, whatever turns the piece.
static void upright_icon(hud *h, uint32_t icon, aoku_vec2 at, float size,
                         civue_color c) {
  if (h->turn != 0) {
    at = hud_turned(h, at);
    civue_dl_set_turn(&h->c->list, 0, (civue_vec2){});
  }

  canvas_icon(h->c, (canvas_icon_kind)icon, at, size, c);

  if (h->turn != 0) {
    hud_unturn(h);
  }
}

void errors_draw(hud *h, const hud_frame *f, const placed *at) {
  static constexpr float TALL = 200, BARS = 8, WIDE = 14, CHEVRON = 8;
  static constexpr float MARKER = 8;
  static const aoku_result RESULTS[] = {AOKU_RESULT_MEH, AOKU_RESULT_OK,
                                        AOKU_RESULT_GREAT};
  const aoku_beatmap *b = h->map;
  const piece_settings *set = &at->set;

  if (!b || b->meh <= 0) {
    return;
  }

  const double windows[] = {b->meh, b->ok, b->great};
  spot s = hud_put(f, at, BARS + WIDE, TALL, 2, 2, 2, 2);
  double since = f->time - h->began;
  // the colour bars grow from the middle as the play starts.
  float grown =
    TALL * eased(EASE_OUT_QUINT, clampf((float)(since / 800), 0, 1));
  float top = (TALL - grown) / 2;
  float mid = BARS + WIDE / 2;
  civue_color great = rgb(hud_result_rgb(AOKU_RESULT_GREAT), 1);
  float shown = eased(EASE_OUT_QUINT, clampf((float)(since / 500), 0, 1));
  float marker =
    eased(EASE_OUT_ELASTIC_HALF, clampf((float)(since / 1000), 0, 1));
  float bars = set->colour_bar_visibility ? shown : 0;

  // the marker behind is under everything else of the bars.
  if (set->centre_marker_style == 1) {
    float r = MARKER / 2 * marker;

    hud_round(h, hud_rect(s, mid - r, TALL / 2 - r, 2 * r, 2 * r),
              r * fabsf(s.ky), fade(great, shown));
  }
  else if (set->centre_marker_style == 2) {
    float w = WIDE * marker;
    float tall = MARKER / 3 * marker;

    hud_fill(h, hud_rect(s, mid - w / 2, TALL / 2 - tall / 2, w, tall),
             fade(great, shown), false);
  }

  for (uint32_t i = 0; i < countof(RESULTS) && bars > 0; i++) {
    civue_color c = rgb(hud_result_rgb(RESULTS[i]), bars);
    float half = grown / 2 * (float)(windows[i] / windows[0]);

    // the widest has its outer fifth fading out.
    float solid = i ? half : half * 0.8f;

    hud_fill(h, hud_rect(s, mid - 1, TALL / 2 - solid, 2, 2 * solid), c, false);

    if (!i) {
      shape_fade(h->c, hud_rect(s, mid - 1, TALL / 2 - half, 2, half - solid),
                 c, 0, 1, true);
      shape_fade(h->c, hud_rect(s, mid - 1, TALL / 2 + solid, 2, half - solid),
                 c, 1, 0, true);
    }
  }

  uint32_t count =
    h->nlines < countof(h->lines) ? h->nlines : countof(h->lines);

  for (uint32_t i = h->nlines - count; i < h->nlines; i++) {
    const line *l = &h->lines[i % countof(h->lines)];
    float alpha, wide;

    if (f->time < l->time || f->time >= line_end(l)) {
      continue;
    }

    line_at(l, f->time, &alpha, &wide);

    float y = top + along_meter(b, l->offset) * grown;
    float w = WIDE * wide;
    float thick = set->judgement_line_thickness;

    pill(h, hud_rect(s, mid - w / 2, y - thick / 2, w, thick),
         rgb(l->rgb, alpha));
  }

  float labels = clampf((float)(since / 500), 0, 1);
  float size = 14 * fabsf(s.ky);
  aoku_vec2 early = {s.x + mid * s.kx, s.y + (top - 10) * s.ky};
  aoku_vec2 late = {s.x + mid * s.kx, s.y + (top + grown + 10) * s.ky};

  if (set->label_style == 1 && h->icons) {
    upright_icon(h, ICON_HARE, early, size, fade(CANVAS_WHITE, labels));
    upright_icon(h, ICON_TORTOISE, late, size, fade(CANVAS_WHITE, labels));
  }
  else if (set->label_style == 2) {
    canvas_style style = {
      .size = 10 * fabsf(s.ky), .weight = 500, .shadow = true};

    hud_text(h, "Early", early, 0.5f, 0.5f, style, fade(CANVAS_WHITE, labels));
    hud_text(h, "Late", late, 0.5f, 0.5f, style, fade(CANVAS_WHITE, labels));
  }

  if (set->centre_marker_style == 1) {
    float r = MARKER / 4 * marker;

    hud_round(h, hud_rect(s, mid - r, TALL / 2 - r, 2 * r, 2 * r),
              r * fabsf(s.ky), fade(darken(great, 1 / 1.3f), shown));
  }
  else if (set->centre_marker_style == 2) {
    float w = (WIDE - 1.5f) * marker;
    float tall = (MARKER / 3 - 1.5f) * marker;

    hud_fill(h, hud_rect(s, mid - w / 2, TALL / 2 - tall / 2, w, tall),
             fade(darken(great, 1 / 1.3f), shown), false);
  }

  if (!set->show_moving_average) {
    return;
  }

  // the arrow pointing at where the hits land on average.
  float in = eased(EASE_OUT_QUINT, clampf((float)((since - 450) / 250), 0, 1));
  float y = tween_at(&h->bar_arrow, f->time) * TALL;
  float w = CHEVRON * in;

  if (w > 0) {
    canvas_icon_in(h->c, s.kx < 0 ? ICON_LEFT : ICON_RIGHT,
                   hud_rect(s, BARS - w, y - CHEVRON / 2, w, CHEVRON),
                   fade(CANVAS_WHITE, in));
  }
}

/* ========================================================================== */
/* lazer's DrawableGameplayLeaderboard.                                       */
/* ========================================================================== */

// a panel, the room its lean takes and how far its bounce may go.
static constexpr float PANEL = 38, LEAN = PANEL * SHEAR, BOUNCE = 10;
static constexpr float FLOW = LEAN + BOUNCE, GAP = 2.5f;
static constexpr float LEFT = PANEL * 1.5f, EXTENDED = LEFT + 20;
static constexpr float BOARD_WIDE = 260 + FLOW, BOARD_TALL = 300;

static void board_sort(hud *h) {
  if (!h->nboard) {
    return;
  }

  uint32_t order[h->nboard];

  for (uint32_t i = 0; i < h->nboard; i++) {
    order[i] = i;
  }

  // the highest first, the oldest of a tie first and the play last.
  for (uint32_t i = 1; i < h->nboard; i++) {
    for (uint32_t j = i; j > 0; j--) {
      const board_score *a = &h->board[order[j - 1]];
      const board_score *b = &h->board[order[j]];
      int64_t ta = a->tracked ? INT64_MAX : a->date;
      int64_t tb = b->tracked ? INT64_MAX : b->date;

      if (a->total > b->total || (a->total == b->total && ta <= tb)) {
        break;
      }

      uint32_t swap = order[j];

      order[j] = order[j - 1];
      order[j - 1] = swap;
    }
  }

  for (uint32_t i = 0; i < h->nboard; i++) {
    board_score *b = &h->board[order[i]];

    b->order = i;
    // a list that is not all of them knows no place of the play.
    b->position = h->partial ? 0 : i + 1;
  }
}

// the guest's picture as a panel shows it: upright, grown by a tenth, in
// the leaning square with round corners its panel has for it.
static void face_make(hud *h, float kx, float ky) {
  static constexpr float INNER = PANEL / 2 - 1.3f, ROUND = 10;
  static constexpr float SHOWN = (PANEL - 2.6f) * 1.1f;
  float half_w = INNER * (1 + SHEAR);
  uint32_t w = (uint32_t)ceilf(2 * half_w * kx) + 2;
  uint32_t tall = (uint32_t)ceilf(2 * INNER * ky) + 2;
  uint8_t *pixels = calloc((size_t)w * tall, 4);
  uint32_t size = h->guest_size;

  if (!pixels) {
    return;
  }

  for (uint32_t y = 0; y < tall && h->guest; y++) {
    for (uint32_t x = 0; x < w; x++) {
      float ux = ((float)x + 0.5f - (float)w / 2) / kx;
      float uy = ((float)y + 0.5f - (float)tall / 2) / ky;
      // where it is before the panel leans.
      float lx = ux + SHEAR * uy;
      float qx = fabsf(lx) - INNER + ROUND;
      float qy = fabsf(uy) - INNER + ROUND;
      float far =
        hypotf(fmaxf(qx, 0), fmaxf(qy, 0)) + fminf(fmaxf(qx, qy), 0) - ROUND;
      float cover = clampf(0.5f - far * kx, 0, 1);
      float gx = (ux / SHOWN + 0.5f) * (float)size - 0.5f;
      float gy = (uy / SHOWN + 0.5f) * (float)size - 0.5f;

      if (cover <= 0 || gx < -0.5f || gy < -0.5f || gx > (float)size - 0.5f ||
          gy > (float)size - 0.5f) {
        continue;
      }

      int32_t x0 = (int32_t)floorf(gx);
      int32_t y0 = (int32_t)floorf(gy);
      float fx = gx - (float)x0;
      float fy = gy - (float)y0;
      uint8_t *out = &pixels[((size_t)y * w + x) * 4];

      for (uint32_t c = 0; c < 4; c++) {
        float sum = 0;

        for (int32_t dy = 0; dy < 2; dy++) {
          for (int32_t dx = 0; dx < 2; dx++) {
            int32_t sx = x0 + dx < 0                ? 0
                         : x0 + dx >= (int32_t)size ? (int32_t)size - 1
                                                    : x0 + dx;
            int32_t sy = y0 + dy < 0                ? 0
                         : y0 + dy >= (int32_t)size ? (int32_t)size - 1
                                                    : y0 + dy;
            float weight = (dx ? fx : 1 - fx) * (dy ? fy : 1 - fy);

            sum += weight * h->guest[((size_t)sy * size + (size_t)sx) * 4 + c];
          }
        }

        out[c] = (uint8_t)lroundf(sum * cover);
      }
    }
  }

  canvas_image_free(h->c, &h->face);
  h->face = canvas_image_of(h->c, pixels, w, tall);
  h->face_kx = kx;
  h->face_ky = ky;
  free(pixels);
}

// lazer's FormatRank: a place past a thousand in thousands.
static void rank(char *out, size_t size, uint32_t position) {
  if (!position) {
    snprintf(out, size, "-");
  }
  else if (position < 1000) {
    snprintf(out, size, "#%u", position);
  }
  else {
    double k = position / 1000.0;
    int decimals = position < 10000 ? 1 : 0;

    snprintf(out, size, "#%.*f", decimals, floor(k * 10) / 10);

    // a whole number has no decimal left.
    size_t length = strlen(out);

    if (decimals && length > 2 && !strcmp(out + length - 2, ".0")) {
      out[length - 2] = 0;
    }

    snprintf(out + strlen(out), size - strlen(out), "k");
  }
}

static float measure(hud *h, const char *text, canvas_style style) {
  return canvas_text(h->c, text, (aoku_vec2){}, style, (civue_color){});
}

// lazer's TruncatingSpriteText: what does not fit ends with an ellipsis.
static void truncated(hud *h, const char *text, float most, canvas_style style,
                      char *out, size_t size) {
  snprintf(out, size, "%s", text);

  if (measure(h, out, style) <= most) {
    return;
  }

  for (size_t length = strlen(out); length > 0; length--) {
    // a character of utf-8 is cut whole.
    if ((out[length - 1] & 0xc0) == 0x80) {
      continue;
    }

    snprintf(out + length - 1, size - (length - 1), "\xe2\x80\xa6");

    if (measure(h, out, style) <= most) {
      return;
    }
  }
}

typedef struct {
  spot s;
  float y, right, text, alpha;
} panel_at;

static void panel(hud *h, const hud_frame *f, const board_score *b,
                  const panel_at *p) {
  spot s = p->s;
  float k = fabsf(s.kx);
  float lean = SHEAR * s.kx / s.ky;
  float wide = tween_at(&b->wide, f->time);
  float left = LEFT + 20 * wide;
  float x = FLOW + 20 * (1 - wide);
  float y = p->y;
  civue_color base = b->position == 1 ? rgb(0x99eb47, p->alpha)
                     : b->tracked     ? rgb(0xebc247, p->alpha)
                                      : rgb(0x2e576b, p->alpha);
  civue_rect all = hud_rect(s, x, y, left + p->right, PANEL);

  shape_lean_fade(h->c, hud_rect(s, x, y, left, PANEL), lean, 10 * k,
                  SHAPE_LEFT, base, 0.2f, 0.5f);
  shape_lean_fade(h->c, hud_rect(s, x + left, y, p->right, PANEL), lean, 10 * k,
                  SHAPE_RIGHT, base, 0.1f, 0.3f);

  // its border fades in down it, drawn a band at a time.
  constexpr uint32_t BANDS = 8;
  float band = (all.y1 - all.y0) / BANDS;

  for (uint32_t i = 0; i < BANDS; i++) {
    float t = ((float)i + 0.5f) / BANDS;

    civue_dl_push_clip(
      &h->c->list, (civue_rect){all.x0 - LEAN * k - 2, all.y0 + band * (float)i,
                                all.x1 + 2, all.y0 + band * (float)(i + 1)});
    shape_lean_border(h->c, all, lean, 10 * k, 2 * k,
                      fade(base, lerp(0.2f, 1, t)));
    civue_dl_pop_clip(&h->c->list);
  }

  char text[64];
  canvas_style style = {.size = 14 * k, .weight = 600, .shadow = true};

  rank(text, sizeof text, b->position);
  hud_text(h, text,
           (aoku_vec2){s.x + (x + left - 36.1f - LEAN / 2) * s.kx,
                       s.y + (y + PANEL / 2) * s.ky},
           0.5f, 0.5f, style, fade(CANVAS_WHITE, p->alpha));

  if (h->face.texture) {
    float cx = s.x + (x + left - LEAN / 2) * s.kx;
    float cy = s.y + (y + PANEL / 2) * s.ky;
    float hw = (float)h->face.width / 2;
    float hh = (float)h->face.height / 2;

    hud_image(h, &h->face, (civue_rect){cx - hw, cy - hh, cx + hw, cy + hh},
              fade(CANVAS_WHITE, p->alpha), false);
  }

  float alpha = p->text * p->alpha;

  if (alpha <= 0 || p->right < 50) {
    return;
  }

  // the texts stand upright from the top left of the right of the panel.
  float from = x + left + PANEL / 2 + 4;
  float to = x + left + p->right - 20;
  bool more = p->right >= 150;
  canvas_style small = {.size = 12 * k, .weight = 600, .shadow = true};
  canvas_style body = {.size = 16 * k, .weight = 400, .shadow = true};
  float accuracy_w = 0, combo_w = 0;
  char accuracy[16], combo[16], score[32], shown[64];

  snprintf(accuracy, sizeof accuracy, "%.2f%%",
           floor(b->accuracy * 10000 + 1e-7) / 100);
  snprintf(combo, sizeof combo, "%ux", b->combo);
  hud_grouped(score, sizeof score, hud_display(h, f, b->total));

  if (more) {
    accuracy_w = measure(h, accuracy, small) / s.kx;
    combo_w = measure(h, combo, small) / s.kx;
  }

  civue_dl_push_clip(&h->c->list, hud_rect(s, x + left, y, p->right, PANEL));

  truncated(h, b->user, (to - from - accuracy_w) * s.kx, style, shown,
            sizeof shown);
  hud_text(h, shown, (aoku_vec2){s.x + from * s.kx, s.y + (y + 19) * s.ky}, 0,
           1, style, fade(CANVAS_WHITE, alpha));
  truncated(h, score, (to - from - combo_w) * s.kx, body, shown, sizeof shown);
  hud_text(h, shown, (aoku_vec2){s.x + from * s.kx, s.y + (y + 33) * s.ky}, 0,
           1, body, fade(CANVAS_WHITE, alpha));

  if (more) {
    hud_text(h, accuracy,
             (aoku_vec2){s.x + (to - accuracy_w) * s.kx, s.y + (y + 19) * s.ky},
             0, 1, small, fade(CANVAS_WHITE, alpha));
    hud_text(h, combo, (aoku_vec2){s.x + to * s.kx, s.y + (y + 33) * s.ky}, 1,
             1, small, fade(CANVAS_WHITE, alpha));
  }

  civue_dl_pop_clip(&h->c->list);
}

// the play's own panel follows it, and the list sorts itself every second
// once its score moved.
static void board_follow(hud *h, const aoku_play *p, const hud_frame *f,
                         const placed *at, float wide) {
  board_score *own = nullptr;

  for (uint32_t i = 0; i < h->nboard; i++) {
    if (h->board[i].tracked) {
      own = &h->board[i];
    }
  }

  if (own) {
    own->total = aoku_play_score(p);
    own->accuracy = aoku_play_accuracy(p);
    own->combo = p->highest_combo;
  }

  if (f->time >= h->sorted + 1000) {
    h->sorted += 1000 * floor((f->time - h->sorted) / 1000);

    if (own && own->total != h->sorted_total) {
      h->sorted_total = own->total;
      board_sort(h);
    }
  }

  for (uint32_t i = 0; i < h->nboard; i++) {
    board_score *b = &h->board[i];
    float y = (float)b->order * (PANEL + GAP);
    bool widened = b->position == 1 || b->tracked;

    if (b->y.to != y) {
      tween_to(&b->y, f->time, y, 0, 450, EASE_OUT_QUINT);
    }

    if (widened != b->widened) {
      b->widened = widened;
      tween_to(&b->wide, f->time, widened, 0, 500, EASE_OUT_ELASTIC);
    }
  }

  bool expanded =
    !at->set.collapse_during_gameplay || f->watching || f->resting;
  float right = expanded ? fmaxf(0, wide - EXTENDED - PANEL / 2) : PANEL / 2;

  if (expanded != h->expanded) {
    h->expanded = expanded;
    tween_to(&h->board_text, f->time, expanded, 0, expanded ? 500 : 200,
             EASE_OUT_QUINT);
  }

  if (h->board_right.to != right) {
    tween_to(&h->board_right, f->time, right, 0, 500, EASE_OUT_QUINT);
  }

  if (h->board_on != f->board) {
    h->board_on = f->board;
    tween_to(&h->board_alpha, f->time, f->board, 0, 100, EASE_OUT_QUINT);
  }
}

void board_restart(hud *h, const hud_frame *f) {
  h->sorted = f->time;
  h->sorted_total = 0;
  h->scrolled = 0;
  h->board_on = false;
  tween_set(&h->board_alpha, 0);
  // how wide it is and its texts are set once the layout is known.
  h->board_right = (tween){.from = -1, .to = -1};

  for (uint32_t i = 0; i < h->nboard; i++) {
    board_score *b = &h->board[i];

    if (b->tracked) {
      b->total = 0;
      b->combo = 0;
      b->accuracy = 1;
    }
  }

  board_sort(h);

  for (uint32_t i = 0; i < h->nboard; i++) {
    board_score *b = &h->board[i];

    b->widened = b->position == 1 || b->tracked;
    tween_set(&b->y, (float)b->order * (PANEL + GAP));
    tween_set(&b->wide, b->widened);
  }
}

void board_draw(hud *h, const aoku_play *p, const hud_frame *f,
                const placed *at) {
  if (!h->nboard) {
    return;
  }

  float wide = fmaxf(at->width != 0 ? at->width : BOARD_WIDE,
                     FLOW + EXTENDED + PANEL / 2 + 5);
  float tall = fmaxf(at->height != 0 ? at->height : BOARD_TALL, PANEL);

  // what the panels are when the play starts is not animated.
  if (h->board_right.to < 0) {
    bool expanded =
      !at->set.collapse_during_gameplay || f->watching || f->resting;

    h->expanded = expanded;
    tween_set(&h->board_text, expanded);
    tween_set(&h->board_right,
              expanded ? fmaxf(0, wide - EXTENDED - PANEL / 2) : PANEL / 2);
  }

  board_follow(h, p, f, at, wide);

  float alpha = tween_at(&h->board_alpha, f->time);

  if (alpha <= 0) {
    return;
  }

  spot s = hud_put(f, at, wide, tall, 0, 0, 0, 0);
  float k = fabsf(s.kx);

  if (!h->face.texture || fabsf(h->face_kx - k) > k * 0.01f ||
      fabsf(h->face_ky - fabsf(s.ky)) > fabsf(s.ky) * 0.01f) {
    face_make(h, k, fabsf(s.ky));
  }

  // the list scrolls to keep the play's panel in its middle.
  float content = (float)h->nboard * (PANEL + GAP) - GAP;
  bool scrolls = content > tall;
  float own = 0;

  for (uint32_t i = 0; i < h->nboard; i++) {
    if (h->board[i].tracked) {
      own = tween_at(&h->board[i].y, f->time);
    }
  }

  double target =
    scrolls ? fmin(fmax(own + PANEL / 2 - tall / 2, 0), content - tall) : 0;

  h->scrolled =
    target + (h->scrolled - target) * exp(-0.01 * fmax(f->elapsed, 0));

  float scroll = (float)h->scrolled;
  float bottom = scroll + tall;
  float top = scroll + PANEL;

  if (scroll <= 1e-3f) {
    top -= PANEL;
  }

  if (scroll < content - tall - 1e-3f) {
    bottom -= PANEL;
  }

  civue_dl_push_clip(&h->c->list, hud_rect(s, 0, 0, wide, tall));

  panel_at at_panel = {
    .s = s,
    .right = tween_at(&h->board_right, f->time),
    .text = tween_at(&h->board_text, f->time),
  };

  for (uint32_t i = 0; i < h->nboard; i++) {
    const board_score *b = &h->board[i];
    float y = tween_at(&b->y, f->time);
    float y1 = y + PANEL;
    // the panels at the ends of a list that scrolls fade out down or up.
    float a0 = 1, a1 = 1;

    if (scrolls && (y <= top || y1 >= bottom)) {
      if (y > bottom + PANEL || y1 < top - PANEL) {
        continue;
      }

      if (y1 >= bottom) {
        a0 = fminf(1 - (y - bottom) / PANEL, 1);
        a1 = fminf(1 - (y1 - bottom) / PANEL, 1);
      }
      else {
        a0 = fminf(1 - (top - y) / PANEL, 1);
        a1 = fminf(1 - (top - y1) / PANEL, 1);
      }
    }

    at_panel.y = y - scroll;

    if (a0 == a1) {
      at_panel.alpha = alpha * clampf(a0, 0, 1);
      panel(h, f, b, &at_panel);
      continue;
    }

    constexpr uint32_t BANDS = 6;
    civue_rect r = hud_rect(s, 0, at_panel.y, wide, PANEL);
    float band = (r.y1 - r.y0) / BANDS;

    for (uint32_t j = 0; j < BANDS; j++) {
      float t = ((float)j + 0.5f) / BANDS;

      civue_dl_push_clip(
        &h->c->list, (civue_rect){r.x0 - LEAN * k - 2, r.y0 + band * (float)j,
                                  r.x1, r.y0 + band * (float)(j + 1)});
      at_panel.alpha = alpha * clampf(lerp(a0, a1, t), 0, 1);
      panel(h, f, b, &at_panel);
      civue_dl_pop_clip(&h->c->list);
    }
  }

  civue_dl_pop_clip(&h->c->list);
}

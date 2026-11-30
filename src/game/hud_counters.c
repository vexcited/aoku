#include "hud_parts.h"
#include "ranks.h"

#include <math.h>
#include <stdcountof.h>
#include <stdio.h>
#include <string.h>

// lazer's OsuColour.BlueLighter, YellowLighter, PurpleLight and
// PurpleLighter.
static constexpr uint32_t BLUE_LIGHTER = 0xddffff, YELLOW_LIGHTER = 0xffffdd;
static constexpr uint32_t PURPLE_LIGHT = 0xaa88ff, PURPLE_LIGHTER = 0xeeeeff;
// what a counter shows of itself before it has anything to count.
static constexpr float INVALID = 0.3f;

// lazer's JudgementCountController for osu!, in the order of its results:
// their names, as argon writes them, and their colors.
static const struct {
  const char *name, *upper;
  uint32_t rgb;
} JUDGEMENTS[] = {
  {"Great", "GREAT", 0x66ccff},
  {"OK", "OK", 0x88b300},
  {"Meh", "MEH", 0xffcc22},
  {"Miss", "MISS", 0xed1121},
  {"slider tick", "SLIDER TICK", PURPLE_LIGHT},
  {"slider end", "SLIDER END", PURPLE_LIGHT},
  {"spinner bonus", "SPINNER BONUS", PURPLE_LIGHTER},
  {"spinner spin", "SPINNER SPIN", PURPLE_LIGHTER},
};

static constexpr uint32_t NJUDGEMENTS = countof(JUDGEMENTS);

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

// lazer fades a counter in over a second once it has something to count.
static float validated(bool valid, double since) {
  return valid
           ? lerp(INVALID, 1,
                  eased(EASE_OUT_QUINT, clampf((float)(since / 1000), 0, 1)))
           : INVALID;
}

void counters_restart(hud *h) {
  h->ur_count = 0;
  h->ur_mean = h->ur_squares = 0;
  h->ur_valid_at = INFINITY;
  h->nclicks = 0;
  memset(h->ranks, 0, sizeof h->ranks);
  h->rank_heard = -INFINITY;
}

// lazer's CalculateUnstableRate, one hit at a time: the hits of what has a
// window to be hit in, each offset as long as it really took.
void counters_judged(hud *h, const aoku_play *p, const aoku_judgement *j) {
  const aoku_object *o = &p->map->objects[j->object];
  bool timed =
    j->part == AOKU_PART_HEAD ||
    (j->part == AOKU_PART_OBJECT && !j->whole && o->kind == AOKU_CIRCLE);

  if (!timed || j->result < AOKU_RESULT_MEH || j->result > AOKU_RESULT_GREAT) {
    return;
  }

  double value = j->offset / (h->rate > 0 ? h->rate : 1);
  double mean = h->ur_mean + (value - h->ur_mean) / ++h->ur_count;

  h->ur_squares += (value - h->ur_mean) * (value - mean);
  h->ur_mean = mean;

  if (h->ur_count == 1) {
    h->ur_valid_at = j->time;
  }
}

// lazer rounds the unstable rate half to even.
static double unstable_rate(const hud *h) {
  return h->ur_count ? rint(10 * sqrt(h->ur_squares / h->ur_count)) : 0;
}

/* ========================================================================== */
/* the counters of the default skin.                                          */
/* ========================================================================== */

// a number in venera and what it counts written small after it, 2 apart,
// as lazer's TextComponents: both stand on its bottom, the last word on
// `bottom` more.
static void suffixed(hud *h, const hud_frame *f, const placed *at,
                     const char *number, float size, bool fixed,
                     const char *const *words, uint32_t nwords, float word_size,
                     bool words_fixed, float bottom, civue_color color) {
  float k = hud_unit(f) * fabsf(at->sy);
  canvas_style big = venera(size * k, fixed);
  canvas_style small = venera(word_size * k, words_fixed);
  float nw = measure(h, number, big) / k;
  float ww = 0;

  for (uint32_t i = 0; i < nwords; i++) {
    ww = fmaxf(ww, measure(h, words[i], small) / k);
  }

  float stack = (float)nwords * word_size + bottom;
  float tall = fmaxf(size, stack);
  spot s = hud_put(f, at, nw + 2 + ww, tall, 0, 0, 0, 0);

  hud_text_in(h, s, 0, tall - size, number, big, color);

  for (uint32_t i = 0; i < nwords; i++) {
    hud_text_in(h, s, nw + 2, tall - stack + (float)i * word_size, words[i],
                small, color);
  }
}

static void triangles_ur(hud *h, const hud_frame *f, const placed *at) {
  char text[16];
  double shown = hud_rolled(h, at, f->time, unstable_rate(h), 375, EASE_OUT);
  float alpha = validated(h->ur_count > 0, f->time - h->ur_valid_at);

  snprintf(text, sizeof text, "%lld", (long long)llround(shown));
  suffixed(h, f, at, text, 16, true, (const char *const[]){"UR"}, 1, 8, true,
           1.5f, rgb(BLUE_LIGHTER, alpha));
}

// lazer's BPMCounter: the tempo where the play is, as fast as the song
// goes.
static void bpm(hud *h, const hud_frame *f, const placed *at) {
  char text[16];
  double now = 0;

  if (h->map) {
    const aoku_timing *t = aoku_timing_at(h->map, f->time);

    now = t && t->beat_length > 0 ? 60000 / t->beat_length * h->rate : 0;
  }

  snprintf(text, sizeof text, "%.0f",
           round(hud_rolled(h, at, f->time, now, 375, EASE_OUT)));
  suffixed(h, f, at, text, 16, true, (const char *const[]){"BPM"}, 1, 8, false,
           2, rgb(BLUE_LIGHTER, 1));
}

// lazer's ClicksPerSecondCounter: the presses of the last second, as long
// as the song took to play it.
static void cps(hud *h, const hud_frame *f, const placed *at) {
  char text[16];
  double from = f->time - 1000 * h->rate;
  uint32_t count = 0;

  // presses past now were rewound.
  while (h->nclicks && h->clicks[h->nclicks - 1] > f->time) {
    h->nclicks--;
  }

  for (uint32_t i = 0; i < h->nclicks; i++) {
    count += h->clicks[i] >= from;
  }

  snprintf(
    text, sizeof text, "%lld",
    (long long)llround(hud_rolled(h, at, f->time, count, 175, EASE_OUT)));
  suffixed(h, f, at, text, 16, true, (const char *const[]){"clicks", "/sec"}, 2,
           6, false, 3, rgb(BLUE_LIGHTER, 1));
}

static void longest_combo(hud *h, const aoku_play *p, const hud_frame *f,
                          const placed *at) {
  char text[16];

  snprintf(text, sizeof text, "%ux", p->highest_combo);
  suffixed(h, f, at, text, 20, false, (const char *const[]){"longest", "combo"},
           2, 8, false, 3, rgb(YELLOW_LIGHTER, 1));
}

/* ========================================================================== */
/* argon's unstable rate and the legacy performance.                          */
/* ========================================================================== */

static void argon_ur(hud *h, const hud_frame *f, const placed *at) {
  char text[16], wires[16];
  int64_t shown =
    llround(hud_rolled(h, at, f->time, unstable_rate(h), 250, EASE_OUT));
  uint32_t count = hud_digit_count((uint64_t)(shown > 0 ? shown : 0));
  float alpha = validated(h->ur_count > 0, f->time - h->ur_valid_at);

  snprintf(text, sizeof text, "%lld", (long long)shown);
  hud_wire(wires, sizeof wires, count > 3 ? count : 3);

  argon_counter c = {
    .label = "UR",
    .text = text,
    .wire = wires,
    .right = true,
    .labelled = at->set.show_label,
    .wire_alpha = at->set.wireframe_opacity,
    .color = fade(CANVAS_WHITE, alpha),
    .grown = 1,
  };
  float k = hud_unit(f) * fabsf(at->sy);
  aoku_vec2 size = argon_counter_size(h, &c, k);
  spot s = hud_put(f, at, size.x, size.y, 0, 0, 0, 0);

  argon_counter_draw(h, s, 0, 0, size.x, &c);
}

// lazer's LegacyPerformancePointsCounter, in the font of the score with
// the skin's pp after it.
static void legacy_pp(hud *h, const hud_frame *f, const placed *at) {
  char text[32];
  double shown =
    hud_rolled(h, at, f->time, h->pp.valid ? h->pp.total : 0, 1000, EASE_OUT);
  float alpha = validated(h->pp.valid, f->time - h->pp.valid_at);

  snprintf(text, sizeof text, "%lldp", (long long)llround(shown));

  aoku_vec2 size = skin_text_size(&h->font.score, text, false);
  spot s = hud_put(f, at, size.x, size.y, 0, 0, 0, 0);

  skin_text(h->c, &h->font.score, text, (aoku_vec2){s.x, s.y}, 0, 0,
            fabsf(s.kx), CANVAS_WHITE, alpha, false, false);
}

/* ========================================================================== */
/* the ranks.                                                                 */
/* ========================================================================== */

// lazer's rank displays show a new rank once a second and a half passed
// since the last, at once when the play fails or is over. a rank up or
// down is heard, never the first.
static void rank_follow(hud *h, const aoku_play *p, const hud_frame *f,
                        const placed *at, rank_shown *r) {
  aoku_rank now = aoku_play_rank(p);

  if (!r->has) {
    *r = (rank_shown){.shown = now, .has = true, .changed = f->time};
    return;
  }

  if (now == r->shown || (f->time - r->changed < 1500 && !aoku_play_over(p) &&
                          now != AOKU_RANK_F)) {
    return;
  }

  // lazer's SAMPLE_DEBOUNCE_TIME: two displays play one sound.
  if (now > AOKU_RANK_F && at->set.play_samples &&
      f->time - h->rank_heard >= 20) {
    h->sounds |= now > r->shown ? HUD_SOUND_RANK_UP : HUD_SOUND_RANK_DOWN;
    h->rank_heard = f->time;
  }

  r->before = r->shown;
  r->had = true;
  r->shown = now;
  r->changed = f->time;
}

// lazer's DrawableRank fitted in `w` by `tall` of the piece, grown about
// its middle: its letters on its color, 64 by 32 at its own size.
static void badge(hud *h, spot s, float w, float tall, aoku_rank rank,
                  float grown, float alpha) {
  if (alpha <= 0) {
    return;
  }

  float bw = fminf(w, tall * 2) * grown;
  float bh = bw / 2;
  float k = bw / 64;
  float x = (w - bw) / 2;
  float y = (tall - bh) / 2;
  float px = fabsf(s.ky);
  canvas_style letters = venera(25 * k * px, false);

  letters.spacing = -3 * k * px;
  letters.shadow = false;
  hud_round(h, hud_rect(s, x, y, bw, bh), bh / 2 * px,
            rgb(rank_color(rank), alpha));

  // centred, under a padding of 5 and with its shadow 2 lower.
  aoku_vec2 middle = {s.x + (x + bw / 2) * s.kx, s.y + (y + 18.5f * k) * s.ky};

  hud_text(h, rank_letters(rank),
           (aoku_vec2){middle.x, middle.y + 2 * k * s.ky}, 0.5f, 0.5f, letters,
           rgb(0x000000, 0.3f * alpha));
  hud_text(h, rank_letters(rank), middle, 0.5f, 0.5f, letters,
           rgb(rank_letter_color(rank), alpha));
}

static void default_rank(hud *h, const aoku_play *p, const hud_frame *f,
                         const placed *at) {
  rank_shown *r = &h->ranks[0];

  rank_follow(h, p, f, at, r);

  float w = at->width > 0 ? at->width : 70;
  float tall = at->height > 0 ? at->height : 35;
  spot s = hud_put(f, at, w, tall, 0, 0, 0, 0);
  float part = r->had ? clampf((float)((f->time - r->changed) / 600), 0, 1) : 1;

  // lazer's UpdateableRank: the rank before grows away as the new one
  // fades in over it.
  if (part < 1) {
    badge(h, s, w, tall, r->before, lerp(1, 1.8f, eased(EASE_OUT, part)),
          1 - eased(EASE_OUT_QUINT, part));
  }

  badge(h, s, w, tall, r->shown, 1, eased(EASE_OUT_QUINT, part));
}

// lazer's LegacyRankDisplay: the skin's small picture of the rank, and a
// copy of a new one growing out of it, added to what is under it.
static void legacy_rank(hud *h, const aoku_play *p, const hud_frame *f,
                        const placed *at) {
  rank_shown *r = &h->ranks[1];
  char name[32];

  rank_follow(h, p, f, at, r);
  snprintf(name, sizeof name, "ranking-%s-small", aoku_rank_name(r->shown));

  const skin_texture *t = skin_image(h->s, name, SKIN_ANY);

  if (!t) {
    return;
  }

  spot s = hud_put(f, at, t->width, t->height, 0, 0, 0, 0);
  aoku_vec2 middle = {s.x + t->width / 2 * s.kx, s.y + t->height / 2 * s.ky};
  float part = clampf((float)((f->time - r->changed) / 500), 0, 1);

  skin_put(h->c, t, middle, 0.5f, 0.5f, s.kx, s.ky, CANVAS_WHITE, 1, false);

  if (r->had && part < 1) {
    float out = eased(EASE_OUT, part);
    float grown = lerp(1, 1.625f, out);

    skin_put(h->c, t, middle, 0.5f, 0.5f, s.kx * grown, s.ky * grown,
             CANVAS_WHITE, 1 - out, true);
  }
}

/* ========================================================================== */
/* the judgement counters.                                                    */
/* ========================================================================== */

static uint32_t judgement_count(const aoku_play *p, uint32_t i) {
  switch (i) {
    case 0:
      return p->counts[AOKU_RESULT_GREAT];

    case 1:
      return p->counts[AOKU_RESULT_OK];

    case 2:
      return p->counts[AOKU_RESULT_MEH];

    case 3:
      return p->counts[AOKU_RESULT_MISS];

    case 4:
      return p->counts[AOKU_RESULT_TICK_HIT];

    // lazer names both "slider end".
    case 5:
      return p->counts[AOKU_RESULT_SMALL_TICK_HIT] +
             p->counts[AOKU_RESULT_TAIL_HIT];

    case 6:
      return p->counts[AOKU_RESULT_SPIN_BONUS];

    default:
      return p->counts[AOKU_RESULT_SPIN];
  }
}

// lazer's DisplayMode: simple, normal, all, then misses only.
static bool judgement_shown(const placed *at, uint32_t i) {
  if (i == 0 && !at->set.show_max_judgement) {
    return false;
  }

  switch (at->set.mode) {
    case 0:
      return i < 4;

    case 1:
      return i < 6;

    case 3:
      return i == 3;

    default:
      return true;
  }
}

// lazer's JudgementCounterDisplay: each count in venera with its name after
// it, or under it when they flow down, 10 apart.
static void judgements(hud *h, const aoku_play *p, const hud_frame *f,
                       const placed *at) {
  float k = hud_unit(f) * fabsf(at->sy);
  bool down = at->set.flow_direction == 1;
  bool named = at->set.show_judgement_names;
  canvas_style big = venera(16 * k, true);
  canvas_style small = venera(8 * k, false);
  char texts[NJUDGEMENTS][16];
  float counts[NJUDGEMENTS], wide[NJUDGEMENTS];
  float w = 0, tall = 0;
  uint32_t n = 0;

  for (uint32_t i = 0; i < NJUDGEMENTS; i++) {
    if (!judgement_shown(at, i)) {
      continue;
    }

    snprintf(texts[i], sizeof texts[i], "%u", judgement_count(p, i));
    counts[i] = measure(h, texts[i], big) / k;

    float names = named ? measure(h, JUDGEMENTS[i].name, small) / k : 0;

    if (down) {
      wide[i] = fmaxf(counts[i], names);
      w = fmaxf(w, wide[i]);
      tall += (n ? 10 : 0) + 16 + (named ? 8 : 0);
    }
    else {
      wide[i] = counts[i] + names;
      w += (n ? 10 : 0) + wide[i];
      tall = 16;
    }

    n++;
  }

  if (!n) {
    return;
  }

  spot s = hud_put(f, at, w, tall, 0, 0, 0, 0);
  float x = 0, y = 0;

  for (uint32_t i = 0; i < NJUDGEMENTS; i++) {
    if (!judgement_shown(at, i)) {
      continue;
    }

    civue_color c = rgb(JUDGEMENTS[i].rgb, 1);

    hud_text_in(h, s, x, y, texts[i], big, c);

    if (named) {
      hud_text_in(h, s, down ? x : x + counts[i], down ? y + 16 : y + 8,
                  JUDGEMENTS[i].name, small, c);
    }

    if (down) {
      y += 16 + (named ? 8 : 0) + 10;
    }
    else {
      x += wide[i] + 10;
    }
  }
}

// lazer's ArgonJudgementCounterDisplay: argon's counters 16 apart, named
// in the color of their results. flowing down, all have the wireframes of
// the longest.
static void argon_judgements(hud *h, const aoku_play *p, const hud_frame *f,
                             const placed *at) {
  float k = hud_unit(f) * fabsf(at->sy);
  bool down = at->set.flow_direction == 1;
  char texts[NJUDGEMENTS][16], wires[NJUDGEMENTS][16];
  argon_counter counters[NJUDGEMENTS];
  aoku_vec2 sizes[NJUDGEMENTS];
  uint32_t most = 0;
  float w = 0, tall = 0;
  uint32_t n = 0;

  for (uint32_t i = 0; i < NJUDGEMENTS; i++) {
    if (judgement_shown(at, i) && judgement_count(p, i) > most) {
      most = judgement_count(p, i);
    }
  }

  uint32_t longest = hud_digit_count(most);

  for (uint32_t i = 0; i < NJUDGEMENTS; i++) {
    if (!judgement_shown(at, i)) {
      continue;
    }

    civue_color own = rgb(JUDGEMENTS[i].rgb, 1);
    uint32_t digits = (uint32_t)snprintf(texts[i], sizeof texts[i], "%u",
                                         judgement_count(p, i));

    digits = down ? longest : digits;
    hud_wire(wires[i], sizeof wires[i], digits > 2 ? digits : 2);
    counters[i] = (argon_counter){
      .label = JUDGEMENTS[i].upper,
      .text = texts[i],
      .wire = wires[i],
      .labelled = at->set.show_label,
      .wire_alpha = at->set.wireframe_opacity,
      .color = at->set.show_label ? CANVAS_WHITE : own,
      .label_color = own,
      .grown = 1,
    };
    sizes[i] = argon_counter_size(h, &counters[i], k);

    if (down) {
      w = fmaxf(w, sizes[i].x);
      tall += (n ? 16 : 0) + sizes[i].y;
    }
    else {
      w += (n ? 16 : 0) + sizes[i].x;
      tall = fmaxf(tall, sizes[i].y);
    }

    n++;
  }

  if (!n) {
    return;
  }

  spot s = hud_put(f, at, w, tall, 0, 0, 0, 0);
  float x = 0, y = 0;

  for (uint32_t i = 0; i < NJUDGEMENTS; i++) {
    if (!judgement_shown(at, i)) {
      continue;
    }

    argon_counter_draw(h, s, x, y, sizes[i].x, &counters[i]);

    if (down) {
      y += sizes[i].y + 16;
    }
    else {
      x += sizes[i].x + 16;
    }
  }
}

void counters_draw(hud *h, const aoku_play *p, const hud_frame *f,
                   const placed *at) {
  switch (at->kind) {
    case PIECE_ARGON_UR:
      argon_ur(h, f, at);
      break;

    case PIECE_ARGON_JUDGEMENTS:
      argon_judgements(h, p, f, at);
      break;

    case PIECE_TRIANGLES_UR:
      triangles_ur(h, f, at);
      break;

    case PIECE_LEGACY_PP:
      legacy_pp(h, f, at);
      break;

    case PIECE_LEGACY_RANK:
      legacy_rank(h, p, f, at);
      break;

    case PIECE_DEFAULT_RANK:
      default_rank(h, p, f, at);
      break;

    case PIECE_BPM:
      bpm(h, f, at);
      break;

    case PIECE_CPS:
      cps(h, f, at);
      break;

    case PIECE_LONGEST_COMBO:
      longest_combo(h, p, f, at);
      break;

    case PIECE_JUDGEMENTS:
      judgements(h, p, f, at);
      break;

    default:
      break;
  }
}

#include "results.h"

#include "scroll.h"
#include "select.h"
#include "shapes.h"

#include <aoku/beatmap.h>
#include <aoku/difficulty.h>
#include <aoku/performance.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdcountof.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static constexpr float SCREEN_WIDTH = 1024;
static constexpr float SCREEN_HEIGHT = 768;
// lazer's TwoLayerButton.SIZE_EXTENDED, the height of the bottom panel.
static constexpr float BOTTOM = 50;

// lazer's ScorePanel.
static constexpr float CONTRACTED_WIDTH = 130;
static constexpr float CONTRACTED_HEIGHT = 385;
static constexpr float EXPANDED_WIDTH = 360;
static constexpr float EXPANDED_HEIGHT = 586;
static constexpr float EXPANDED_TOP = 53;
static constexpr float CONTRACTED_TOP = 30;
static constexpr double RESIZE = 200;
static constexpr double TOP_DELAY = 100;
static constexpr double TOP_EXPAND = 200;
static constexpr double CONTENT_FADE = 50;
// its content is this far under its middle, lazer's vertical_fudge.
static constexpr float FUDGE = 20;
// lazer's ScorePanelList.
static constexpr float PANEL_SPACING = 5;
static constexpr float EXPANDED_SPACING = 15;
// lazer's StatisticsPanel.SIDE_PADDING.
static constexpr float SIDE = 20;

// lazer's AccuracyCircle.
static constexpr double APPEAR = 200;
static constexpr double RANK_DELAY = 150;
static constexpr double RANK_DURATION = 800;
static constexpr double ACCURACY_DELAY = 450;
static constexpr double ACCURACY_DURATION = 3000;
static constexpr double TEXT_DELAY = 1500;
static constexpr double VIRTUAL_SS = 0.01;
static constexpr double GRADE_SPACING = 2.0 / 360;

// the scores shown at most, lazer's leaderboard keeps fifty.
static constexpr uint32_t MOST = 51;
// pixels a press moves before it is a drag, osu!framework's.
static constexpr float DRAG = 10;

static constexpr uint32_t YELLOW = 0xffcc22;
static constexpr uint32_t GREEN = 0x88b300;
static constexpr uint32_t PINK = 0xff66aa;
static constexpr uint32_t PINK_DARK = 0xcc5288;
static constexpr uint32_t ROSE = 0xffc0cb;
static constexpr uint32_t AQUA = 0x66ffcc;
static constexpr uint32_t RED = 0xff6666;

// lazer's ScoreRank, as the library keeps it.
enum {
  RANK_F = -1,
  RANK_D,
  RANK_C,
  RANK_B,
  RANK_A,
  RANK_S,
  RANK_SH,
  RANK_X,
  RANK_XH,
};

// what the pointer can be on.
enum {
  HIT_NONE = -1,
  // a panel, by its place in the list.
  HIT_PANEL = 0,
  HIT_USER = HIT_PANEL + (int32_t)MOST,
  HIT_METADATA,
  HIT_STATISTICS,
  HIT_REPLAY,
  HIT_RETRY,
  HIT_COLLECTION,
  HIT_FAVOURITE,
  // the replay button of the statistics, and lazer's back button.
  HIT_REPLAY_BIG,
  HIT_BACK,
  // the bottom panel, which takes the pointer from what is under it.
  HIT_BOTTOM,
  // the popover of the collections, and its rows.
  HIT_POPOVER,
  HIT_ROW,
};

// lazer's OsuAnimatedButton, each of the bottom panel.
enum {
  BUTTON_REPLAY,
  BUTTON_RETRY,
  BUTTON_COLLECTION,
  BUTTON_FAVOURITE,
  BUTTON_BIG,
  BUTTON_COUNT,
};

typedef struct {
  int32_t id;
  civue_rect r;
} hit;

typedef struct {
  float u, top, w, h;
  // how wide and how high the screen is under the toolbar, in units.
  float sw, sh;
} view;

// a score of the list, and what is worked out of it on the thread.
typedef struct {
  library_play p;
  aoku_mods mods;
  // played by lazer's autoplay.
  bool autoplay;
  // the stars with its mods, its pp and those of a perfect play of the
  // beatmap with them, known once `ready`. `failed` when none can be.
  _Atomic bool ready;
  bool failed;
  double stars;
  aoku_performance pp, perfect;
  // when the screen first saw them ready.
  double known_at;
} score;

// lazer's OsuAnimatedButton.
typedef struct {
  bool over, down, shown;
  tween hover, flash, flash_alpha, scale, dim, green;
} button;

// an expanded content of a panel, from when it was made.
typedef struct {
  double at;
  bool flair;
  // what of its sounds was heard, a bit each, and when the score last
  // ticked.
  uint32_t heard;
  uint32_t dinks;
  double ticked;
} expanded;

// lazer's ScorePanel.
typedef struct {
  uint32_t score;
  int32_t position;
  bool expanded;
  // the next expanded display is with flair.
  bool flair;
  bool loaded;
  // the content of now fades in from `in_at`, the one before it out from
  // `out_at`, of a state each.
  double in_at, out_at;
  bool was_expanded, had;
  expanded now, before;
  // the top layer: how far it is lifted, from when it is there.
  tween lift;
  double top_at;
  // how expanded its colours are, and how large its content.
  tween look, w, h;
  // how much of it is there, which the statistics fade.
  tween alpha;
  // where it is, the left of its place in the flow, in units.
  float x;
  bool over;
} panel;

// lazer's HitEventTimingDistributionGraph of the statistics, and the
// points a side of its AccuracyHeatmap.
static constexpr int32_t BINS = 50;
static constexpr int32_t HEAT = 33;

struct results {
  canvas *c;
  mod_select *icons;
  library *l;
  const storage *store;
  collections *manage;
  dialog *dialog;
  results_settings set;
  view v;

  bool opened_once, played, autoplay, leaving;
  double opened, left_at;
  const library_map *map;
  uint32_t index;

  score scores[MOST];
  uint32_t nscores;
  // the score shown first.
  uint32_t presented;
  panel panels[MOST];
  uint32_t npanels;
  // the panel of the score selected, by its place.
  int32_t selected;
  // how far the list is scrolled, in units, and where it goes.
  float scroll, scroll_to;
  scroll_motion motion;

  // the hits of the play shown first.
  results_hit *hits;
  uint32_t nhits;

  // the beatmap, read on a thread with what it is worth for each score.
  pthread_t worker;
  bool working;
  _Atomic bool stop;
  aoku_beatmap beatmap;
  bool read;

  // lazer's StatisticsPanel, and the panel it detaches: where it is in
  // units, moving between its place in the list and beside the panel.
  bool statistics, opened_statistics;
  tween statistics_alpha, detached_x;
  int32_t detached;
  // the score its content is of, when the content came and when it was
  // first seen.
  int32_t shown_score;
  double content_at, seen_at;

  // what the statistics make of the hits of the play: lazer's timing
  // distribution of great, ok and meh with its average error and unstable
  // rate, and its heatmap.
  uint32_t bins[2 * BINS + 1][3];
  uint32_t most_bin, ntimed;
  double bin_size, average, unstable;
  uint16_t heat[HEAT][HEAT];
  uint16_t peak;

  // the scroll bar of the list: whether it is there, under the pointer and
  // held.
  bool bar_shown, bar_over, bar_drag;
  tween bar_alpha, bar_hover;

  // the bottom panel and its buttons, the top middle of the collection
  // button in units, and whether the beatmap is in a collection.
  tween bottom;
  button buttons[BUTTON_COUNT];
  bool retry_shown, favourite_shown;
  aoku_vec2 collection_at;
  bool collected;

  // the popover of the collections, and its rows.
  bool popover;
  double popover_at;
  tween pop_scale, pop_alpha;
  bool row_over[64];
  tween rows[64];

  // the username of the expanded panel and the metadata, under the
  // pointer.
  bool user_over, metadata_over;
  tween user_hover, metadata_hover;

  // lazer's HotkeyRetryOverlay.
  bool holding;
  tween hold;
  double hold_since;

  // lazer's BackButton.
  bool back_shown, back_over;
  tween back_x, back_alpha, back_wide, back_hover, back_flash, back_icon;
  tween bounce[2];
  int64_t bounced;

  // lazer's look of what is behind the screen.
  float gray;
  double gray_length;
  ease gray_kind;

  hit hits_at[192];
  uint32_t nhits_at;
  aoku_vec2 pointer;
  int32_t over, pressed;
  aoku_vec2 press_at;
  // the left button is held, on the list, and moved far enough to drag it.
  bool held, grabbed, moved, dragging;
  float drag_from;
  double drawn;

  // lazer's tooltip.
  int32_t tip_of, tip_last;
  double tip_since;
  aoku_vec2 tip_still;
  bool tip_shown;
  tween tip_alpha;
  char tip[96];

  // when a hover was last heard, which lazer keeps that many apart.
  double hover_heard;
  results_sound sounds[48];
  uint32_t nsounds;
  results_request asks[8];
  uint32_t nasks;
};

/* ========================================================================== */
/* colours and drawing in units of the screen.                                */
/* ========================================================================== */

static civue_color mix(civue_color a, civue_color b, float t) {
  return (civue_color){lerp(a.r, b.r, t), lerp(a.g, b.g, t), lerp(a.b, b.b, t),
                       lerp(a.a, b.a, t)};
}

// osu!framework's Lighten.
static civue_color lighten(civue_color c, float by) {
  return (civue_color){fminf(c.r * (1 + by), 1), fminf(c.g * (1 + by), 1),
                       fminf(c.b * (1 + by), 1), c.a};
}

static civue_color gray(float level, float alpha) {
  return (civue_color){level, level, level, alpha};
}

static view view_of(const results *r, float top) {
  view v = {.top = top, .w = (float)r->c->width, .h = (float)r->c->height};

  v.u = fminf(v.w / SCREEN_WIDTH, (v.h - top) / SCREEN_HEIGHT);
  v.sw = v.w / v.u;
  v.sh = (v.h - top) / v.u;
  return v;
}

static civue_rect box(const view *v, float x0, float y0, float x1, float y1) {
  return (civue_rect){x0 * v->u, v->top + y0 * v->u, x1 * v->u,
                      v->top + y1 * v->u};
}

static aoku_vec2 point(const view *v, float x, float y) {
  return (aoku_vec2){x * v->u, v->top + y * v->u};
}

static civue_vec2 vec(aoku_vec2 p) {
  return (civue_vec2){p.x, p.y};
}

static canvas_style style_of(const view *v, float size, float weight,
                             float anchor) {
  return (canvas_style){
    .size = size * v->u,
    .weight = weight,
    .anchor = anchor,
    .font = FONT_TORUS,
  };
}

// text whose line starts `y` units under the top of the screen, from `x`
// as `anchor` says. returns its width in units, and draws nothing of a
// clear colour.
static float say(results *r, const view *v, const char *text, float x, float y,
                 float size, float weight, civue_color color, float anchor) {
  return canvas_text(r->c, text, point(v, x, y + size / 2),
                     style_of(v, size, weight, anchor), color) /
         v->u;
}

static float measure(results *r, const view *v, const char *text, float size,
                     float weight) {
  return say(r, v, text, 0, 0, size, weight, (civue_color){}, 0);
}

// the same in any style, which is in units.
static float write(results *r, const view *v, const char *text, float x,
                   float y, canvas_style s, civue_color color) {
  float size = s.size;

  s.size *= v->u;
  s.spacing *= v->u;
  return canvas_text(r->c, text, point(v, x, y + size / 2), s, color) / v->u;
}

static float width_of(results *r, const view *v, const char *text,
                      canvas_style s) {
  return write(r, v, text, 0, 0, s, (civue_color){});
}

// lazer's TruncatingSpriteText: what is wider than `most` is cut, with an
// ellipsis. the style and `most` are in pixels.
static void truncate(results *r, const char *text, char *out, size_t size,
                     canvas_style s, float most) {
  snprintf(out, size, "%s", text);

  if (canvas_text(r->c, out, (aoku_vec2){}, s, (civue_color){}) <= most) {
    return;
  }

  size_t len = strlen(out);

  while (len > 0) {
    // a character is cut whole, never the bytes of one.
    do {
      len--;
    } while (len > 0 && ((uint8_t)out[len] & 0xc0) == 0x80);

    snprintf(out + len, size - len, "\xe2\x80\xa6");

    if (canvas_text(r->c, out, (aoku_vec2){}, s, (civue_color){}) <= most) {
      return;
    }
  }
}

static void icon(results *r, const view *v, canvas_icon_kind kind, float x,
                 float y, float size, civue_color color) {
  canvas_icon(r->c, kind, point(v, x, y), size * v->u, color);
}

static void fill(results *r, const view *v, float x0, float y0, float x1,
                 float y1, float radius, civue_color color) {
  civue_dl_fill(&r->c->list, box(v, x0, y0, x1, y1), radius * v->u, color);
}

// `rect` going from one colour to the other downwards, its corners round.
static void gradient(results *r, civue_rect rect, float radius, civue_color top,
                     civue_color bottom) {
  civue_draw_list *d = &r->c->list;

  if (radius > 0) {
    civue_dl_push_round(d, rect, (float[4]){radius, radius, radius, radius});
  }

  shape_blend(r->c, rect, top, bottom, true);

  if (radius > 0) {
    civue_dl_pop_round(d);
  }
}

static void add_hit(results *r, int32_t id, civue_rect rect) {
  if (r->nhits_at < countof(r->hits_at) && rect.x1 > rect.x0 &&
      rect.y1 > rect.y0) {
    r->hits_at[r->nhits_at++] = (hit){id, rect};
  }
}

// what is under `p`, the last added being on top.
static int32_t hit_at(const results *r, aoku_vec2 p) {
  for (uint32_t i = r->nhits_at; i-- > 0;) {
    const civue_rect *rect = &r->hits_at[i].r;

    if (p.x >= rect->x0 && p.x < rect->x1 && p.y >= rect->y0 &&
        p.y < rect->y1) {
      return r->hits_at[i].id;
    }
  }

  return HIT_NONE;
}

static bool turned(bool *was, bool now) {
  if (*was == now) {
    return false;
  }

  *was = now;
  return true;
}

static void hear(results *r, uint8_t sound, float gain, float rate, float pan) {
  if (r->nsounds < countof(r->sounds)) {
    r->sounds[r->nsounds++] = (results_sound){sound, sound, gain, rate, pan};
  }
}

static void ask(results *r, results_ask what, bool quick) {
  if (r->nasks < countof(r->asks)) {
    r->asks[r->nasks++] = (results_request){what, quick};
  }
}

// what is drawn of a text blurred by a gaussian of `sigma` units, as
// osu!framework's BufferedContainer: copies of it around where it is, as
// much of them as the gaussian has there.
static void blurred(results *r, const view *v, const char *text, aoku_vec2 at,
                    canvas_style s, civue_color color, float sigma) {
  static constexpr uint32_t RINGS = 3;
  static constexpr uint32_t AROUND = 10;
  static const float REACH[RINGS] = {0.6f, 1.4f, 2.4f};
  float weights[RINGS], total = 1;

  for (uint32_t i = 0; i < RINGS; i++) {
    weights[i] = expf(-REACH[i] * REACH[i] / 2) * AROUND * REACH[i];
    total += weights[i];
  }

  s.size *= v->u;
  s.spacing *= v->u;
  canvas_text(r->c, text, at, s, fade(color, color.a / total));

  for (uint32_t i = 0; i < RINGS; i++) {
    float each = weights[i] / AROUND / total;

    for (uint32_t n = 0; n < AROUND; n++) {
      float angle = (float)(n + 0.5f * (float)i) * 2 * (float)M_PI / AROUND;
      float reach = REACH[i] * sigma * v->u;

      canvas_text(
        r->c, text,
        (aoku_vec2){at.x + cosf(angle) * reach, at.y + sinf(angle) * reach}, s,
        fade(color, color.a * each));
    }
  }
}

// lazer's FormatAccuracy, "0.00%", floored.
static void accuracy_text(char *out, size_t size, double accuracy) {
  snprintf(out, size, "%.2f%%", floor(accuracy * 10000) / 100);
}

// a number grouped by thousands, as .NET's "N0".
static void grouped(char *out, size_t size, uint64_t value) {
  char digits[32];
  size_t len =
    (size_t)snprintf(digits, sizeof digits, "%llu", (unsigned long long)value);
  size_t at = 0;

  for (size_t i = 0; i < len && at + 1 < size; i++) {
    if (i > 0 && (len - i) % 3 == 0 && at + 2 < size) {
      out[at++] = ',';
    }

    out[at++] = digits[i];
  }

  out[at] = 0;
}

// rounded half away from zero, as .NET's Math.Round with AwayFromZero.
static double away(double x) {
  return x < 0 ? -floor(-x + 0.5) : floor(x + 0.5);
}

// lazer's GetDisplayScore: the classic one grows with the square of how
// many basic judgements there are.
static uint64_t shown_total(const results *r, const library_play *p) {
  if (!r->set.classic) {
    return p->total;
  }

  double basic = 0;

  for (uint32_t k = LIBRARY_HIT_MISS; k <= LIBRARY_HIT_PERFECT; k++) {
    basic += p->maximum[k];
  }

  return (uint64_t)rint((basic * basic * 32.57 + 100000) * (double)p->total /
                        1000000);
}

/* ========================================================================== */
/* ranks.                                                                     */
/* ========================================================================== */

// lazer's OsuColour.ForRank.
static uint32_t rank_color(int32_t rank) {
  switch (rank) {
    case RANK_XH:
    case RANK_X:
      return 0xde31ae;

    case RANK_SH:
    case RANK_S:
      return 0x02b5c3;

    case RANK_A:
      return 0x88da20;

    case RANK_B:
      return 0xe3b130;

    case RANK_C:
      return 0xff8e5d;

    case RANK_D:
      return 0xff5a5a;

    default:
      return 0x3f3f3f;
  }
}

// lazer's GetRankLetter.
static const char *rank_letter(int32_t rank) {
  static const char *const LETTERS[] = {"D", "C", "B",  "A",
                                        "S", "S", "SS", "SS"};

  return rank >= RANK_D && rank <= RANK_XH ? LETTERS[rank] : "F";
}

// lazer's DrawableRank: its colour on a pill of 2 by 1, its letters in a
// gradient for the S ranks, at `h` units high with its middle at `cx`,
// `cy`.
static void draw_rank(results *r, const view *v, int32_t rank, float cx,
                      float cy, float h, float alpha) {
  static constexpr uint32_t BANDS = 8;
  float k = h / 32;
  float w = 64 * k;
  civue_draw_list *d = &r->c->list;
  canvas_style s = {
    .size = 25 * k,
    .weight = 700,
    .spacing = -3 * k,
    .anchor = 0.5f,
    .font = FONT_VENERA,
  };
  const char *letter = rank_letter(rank);
  civue_color top, bottom;

  fill(r, v, cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2, h / 2,
       rgb(rank_color(rank), alpha));

  switch (rank) {
    case RANK_XH:
    case RANK_SH:
      top = rgb(0xffffff, alpha);
      bottom = rgb(0xafdff0, alpha);
      break;

    case RANK_X:
    case RANK_S:
      top = rgb(0xffe7a8, alpha);
      bottom = rgb(0xffb800, alpha);
      break;

    case RANK_A:
      top = bottom = rgb(0x275227, alpha);
      break;

    case RANK_B:
      top = bottom = rgb(0x553a2b, alpha);
      break;

    case RANK_C:
      top = bottom = rgb(0x473625, alpha);
      break;

    default:
      top = bottom = rgb(0x512525, alpha);
      break;
  }

  // the line of its letters starts 6 under its top, their shadow 2 lower.
  float y = cy - h / 2 + 6 * k;

  write(r, v, letter, cx, y + 2 * k, s, rgb(0, 0.3f * alpha));

  if (top.r == bottom.r && top.g == bottom.g && top.b == bottom.b) {
    write(r, v, letter, cx, y, s, top);
    return;
  }

  // a vertical gradient over the letters, in bands of the height of their
  // line.
  for (uint32_t i = 0; i < BANDS; i++) {
    float y0 = y + 25 * k * (float)i / BANDS;
    float y1 = y + 25 * k * (float)(i + 1) / BANDS;

    civue_dl_push_clip(d, box(v, cx - w, y0, cx + w, y1));
    write(r, v, letter, cx, y, s, mix(top, bottom, ((float)i + 0.5f) / BANDS));
    civue_dl_pop_clip(d);
  }
}

/* ========================================================================== */
/* the scores, and what each is worth.                                        */
/* ========================================================================== */

// the mods of a play of the library, from their json or their acronyms.
static void mods_of(const library_play *p, aoku_mods *out) {
  aoku_mods_init(out);

  if (p->mods_json &&
      aoku_mods_parse(out, p->mods_json, strlen(p->mods_json))) {
    return;
  }

  aoku_mods_init(out);

  for (uint32_t i = 0; i < p->nmods; i++) {
    aoku_mod mod = aoku_mod_of(p->mods[i], strnlen(p->mods[i], 4));

    if (mod != AOKU_MOD_COUNT) {
      aoku_mod_toggle(out, mod, true);
    }
  }
}

static void take(score *s, const library_play *p) {
  s->p = *p;
  s->p.mods_json = nullptr;
  mods_of(p, &s->mods);
  s->autoplay = !strcmp(p->user, "Autoplay");
  atomic_store(&s->ready, false);
  s->failed = false;
  s->stars = NAN;
  // pp kept with the score are known from the start.
  s->known_at = isfinite(p->pp) ? -INFINITY : NAN;
}

// the same play: of the same replay, or of the same id.
static bool same(const library_play *a, const library_play *b) {
  if (a->replay[0] && !strcmp(a->replay, b->replay)) {
    return true;
  }

  static const uint8_t NONE[16] = {};

  return memcmp(a->id, NONE, 16) && !memcmp(a->id, b->id, 16);
}

// lazer's GetMaximumAchievableCombo: what each of its results that break a
// combo could have been.
static uint32_t most_combo(const library_play *p) {
  static const uint8_t COUNTED[] = {
    LIBRARY_HIT_MISS,
    LIBRARY_HIT_MEH,
    LIBRARY_HIT_OK,
    LIBRARY_HIT_GOOD,
    LIBRARY_HIT_GREAT,
    LIBRARY_HIT_PERFECT,
    LIBRARY_HIT_LARGE_TICK_HIT,
    LIBRARY_HIT_LARGE_TICK_MISS,
    LIBRARY_HIT_COMBO_BREAK,
    LIBRARY_HIT_SLIDER_TAIL_HIT,
  };
  uint32_t most = 0;

  for (uint32_t i = 0; i < countof(COUNTED); i++) {
    most += p->maximum[COUNTED[i]];
  }

  return most;
}

static aoku_score_state state_of(const library_play *p) {
  const uint32_t *s = p->statistics;

  return (aoku_score_state){
    .accuracy = p->accuracy,
    .max_combo = p->max_combo,
    .great = s[LIBRARY_HIT_GREAT],
    .ok = s[LIBRARY_HIT_OK],
    .meh = s[LIBRARY_HIT_MEH],
    .miss = s[LIBRARY_HIT_MISS],
    .slider_tail_hit = s[LIBRARY_HIT_SLIDER_TAIL_HIT],
    .large_tick_miss = s[LIBRARY_HIT_LARGE_TICK_MISS],
    .legacy_total_score = p->legacy_total,
  };
}

// what each score is worth, the one shown first first. scores of the same
// mods are rated once.
static void *work(void *ctx) {
  results *r = ctx;
  char path[2048];
  bool read = r->map &&
              storage_file(r->store, r->map->map, path, sizeof path) &&
              aoku_beatmap_load(&r->beatmap, path) == AOKU_OK;

  r->read = read;

  for (uint32_t n = 0; n < r->nscores; n++) {
    uint32_t i = n == 0 ? r->presented : n <= r->presented ? n - 1 : n;
    score *s = &r->scores[i];
    aoku_difficulty_attributes a;
    const score *rated = nullptr;

    if (atomic_load(&r->stop)) {
      break;
    }

    for (uint32_t k = 0; k < n; k++) {
      uint32_t j = k == 0 ? r->presented : k <= r->presented ? k - 1 : k;
      const score *other = &r->scores[j];

      if (!memcmp(&other->mods, &s->mods, sizeof s->mods)) {
        rated = other;
        break;
      }
    }

    if (!read || !aoku_difficulty(&r->beatmap, &s->mods, &a)) {
      s->failed = true;
      atomic_store(&s->ready, true);
      continue;
    }

    aoku_score_state st = state_of(&s->p);
    aoku_score_state best = {
      .accuracy = 1,
      .max_combo = a.max_combo,
      .great = r->beatmap.nobjects,
      .slider_tail_hit = r->beatmap.nsliders,
    };

    s->stars = a.stars;
    aoku_performance_of(&r->beatmap, &s->mods, &a, &st, &s->pp);

    if (rated) {
      s->perfect = rated->perfect;
    }
    else {
      aoku_performance_of(&r->beatmap, &s->mods, &a, &best, &s->perfect);
    }

    atomic_store(&s->ready, true);
  }

  return nullptr;
}

static void stop_work(results *r) {
  if (!r->working) {
    return;
  }

  atomic_store(&r->stop, true);
  pthread_join(r->worker, nullptr);
  r->working = false;

  if (r->read) {
    aoku_beatmap_free(&r->beatmap);
    r->read = false;
  }
}

// lazer's ScorePanelList sorts by the total, then by the id online.
static const results *sorting;

static int by_total(const void *a, const void *b) {
  const score *x = &sorting->scores[((const panel *)a)->score];
  const score *y = &sorting->scores[((const panel *)b)->score];

  if (x->p.total != y->p.total) {
    return x->p.total > y->p.total ? -1 : 1;
  }

  return (x->p.online_id > y->p.online_id) - (x->p.online_id < y->p.online_id);
}

/* ========================================================================== */
/* the panels.                                                                */
/* ========================================================================== */

// lazer's OsuGameBase.SFX_STEREO_STRENGTH.
static constexpr float STEREO = 0.75f;

static float content_alpha(double from, double time) {
  return clampf((float)((time - from) / CONTENT_FADE), 0, 1);
}

// lazer's updateState: the content of its state comes once the top layer is
// out, the one before goes at once.
static void update_state(results *r, panel *pn, double time) {
  if (pn->loaded) {
    pn->had = true;
    pn->was_expanded = !pn->expanded;
    pn->before = pn->now;
    pn->out_at = time;
  }

  bool first = !pn->loaded;
  float w = pn->expanded ? EXPANDED_WIDTH : CONTRACTED_WIDTH;
  float h = pn->expanded ? EXPANDED_HEIGHT : CONTRACTED_HEIGHT;

  tween_to(&pn->look, time, pn->expanded ? 1 : 0, 0, RESIZE, EASE_OUT_QUINT);

  if (first) {
    tween_set(&pn->look, pn->expanded ? 1 : 0);
  }

  if (pn->expanded) {
    pn->now = (expanded){.at = time, .flair = pn->flair};
    pn->flair = false;

    if (first) {
      hear(r, RESULTS_SOUND_TOP_APPEAR, 1, 1, 0);
    }
  }

  tween_to(&pn->w, time, w, 0, RESIZE, EASE_OUT_QUINT);
  tween_to(&pn->h, time, h, 0, RESIZE, EASE_OUT_QUINT);

  bool lifted = tween_at(&pn->lift, time) > 0;
  double delay = lifted ? 0 : RESIZE + TOP_DELAY;
  float lift = (pn->expanded ? EXPANDED_TOP : CONTRACTED_TOP) / 2;

  pn->top_at = fmin(pn->top_at, time + delay);
  pn->lift = (tween){tween_at(&pn->lift, time + delay), lift, time + delay,
                     TOP_EXPAND, EASE_OUT_QUINT};
  pn->in_at = time + delay;
  pn->loaded = true;
}

// where the middle of a panel is across the screen, in units.
static float panel_middle(const results *r, uint32_t i, double time);

static void set_panel(results *r, uint32_t i, bool expanded, double time) {
  panel *pn = &r->panels[i];

  if (pn->expanded == expanded) {
    return;
  }

  pn->expanded = expanded;
  update_state(r, pn, time);

  if (expanded) {
    float at = panel_middle(r, i, time) / r->v.sw;
    float pan = (clampf(at, -1, 1) * 2 - 1) * STEREO;
    float rate =
      0.99f + (float)arc4random_uniform(1u << 20) / (1u << 20) * 0.2f;

    hear(r, RESULTS_SOUND_FOCUS, 1, rate, pan);
  }
}

// lazer's SelectedScore changed: the panel before contracts and the one of
// the score expands, and the list scrolls to it.
static void select_panel(results *r, int32_t i, double time) {
  if (i == r->selected || i < 0 || i >= (int32_t)r->npanels) {
    return;
  }

  if (r->selected >= 0) {
    set_panel(r, (uint32_t)r->selected, false, time);
  }

  r->selected = i;
  set_panel(r, (uint32_t)i, true, time);
  r->scroll_to = (float)i * (CONTRACTED_WIDTH + PANEL_SPACING);
}

// where each panel's place starts in the flow, from the left of the list.
static float panel_x(const results *r, uint32_t i) {
  float x = r->v.sw / 2 - (EXPANDED_WIDTH / 2 + EXPANDED_SPACING);

  for (uint32_t k = 0; k < i; k++) {
    bool open = (int32_t)k == r->selected;

    x += (open ? EXPANDED_WIDTH + 2 * EXPANDED_SPACING : CONTRACTED_WIDTH) +
         PANEL_SPACING;
  }

  return x + ((int32_t)i == r->selected ? EXPANDED_SPACING : 0);
}

static float extent(const results *r) {
  return r->npanels
           ? (float)(r->npanels - 1) * (CONTRACTED_WIDTH + PANEL_SPACING)
           : 0;
}

// the left of a panel on the screen, in units: in the list, or beside the
// statistics once detached.
static float panel_left(const results *r, uint32_t i, double time) {
  float x = panel_x(r, i) - r->scroll;

  if ((int32_t)i != r->detached) {
    return x;
  }

  return r->statistics ? tween_at(&r->detached_x, time)
                       : x + tween_at(&r->detached_x, time);
}

static float panel_middle(const results *r, uint32_t i, double time) {
  float w = (int32_t)i == r->selected ? EXPANDED_WIDTH : CONTRACTED_WIDTH;

  return panel_left(r, i, time) + w / 2;
}

/* ========================================================================== */
/* opening and leaving.                                                       */
/* ========================================================================== */

static void show_back(results *r, bool shown, double time) {
  if (r->back_shown == shown) {
    return;
  }

  r->back_shown = shown;
  tween_to(&r->back_x, time, shown ? 0 : -70, 0, 400, EASE_OUT_QUINT);
  tween_to(&r->back_alpha, time, shown ? 1 : 0, 0, shown ? 150 : 400,
           EASE_OUT_QUINT);
}

static void look(results *r, float gray, double length, ease kind) {
  r->gray = gray;
  r->gray_length = length;
  r->gray_kind = kind;
}

static void show_popover(results *r, bool shown, double time);
static void count_hits(results *r);
static bool in_any(const results *r);

void results_open(results *r, const results_entry *e, double time) {
  stop_work(r);
  free(r->hits);
  r->hits = nullptr;
  r->nhits = 0;

  r->opened_once = true;
  r->leaving = false;
  r->opened = time;
  r->left_at = INFINITY;
  r->map = e->map;
  r->index = e->index;
  r->played = e->played;
  r->autoplay = e->autoplay;

  r->nscores = 0;
  take(&r->scores[r->nscores++], e->score);
  r->presented = 0;

  for (uint32_t i = 0; i < e->nboard && r->nscores < MOST; i++) {
    if (!same(e->board[i], e->score)) {
      take(&r->scores[r->nscores++], e->board[i]);
    }
  }

  r->npanels = r->nscores;

  for (uint32_t i = 0; i < r->npanels; i++) {
    r->panels[i] = (panel){.score = i, .top_at = INFINITY};
    tween_set(&r->panels[i].w, 40);
    tween_set(&r->panels[i].h, 40);
    tween_set(&r->panels[i].alpha, 1);
  }

  sorting = r;
  qsort(r->panels, r->npanels, sizeof *r->panels, by_total);
  r->selected = -1;

  for (uint32_t i = 0; i < r->npanels; i++) {
    panel *pn = &r->panels[i];

    pn->position = (int32_t)i + 1;

    if (pn->score == r->presented) {
      // lazer's player shows its own score with flair, not autoplay's.
      pn->flair = e->played && !e->autoplay;
      pn->expanded = true;
      r->selected = (int32_t)i;
    }

    update_state(r, pn, time);
  }

  r->scroll = r->scroll_to =
    (float)r->selected * (CONTRACTED_WIDTH + PANEL_SPACING);
  r->motion = (scroll_motion){};

  if (e->nhits) {
    r->hits = malloc(e->nhits * sizeof *r->hits);

    if (r->hits) {
      memcpy(r->hits, e->hits, e->nhits * sizeof *r->hits);
      r->nhits = e->nhits;
    }
  }

  atomic_store(&r->stop, false);
  r->working = !pthread_create(&r->worker, nullptr, work, r);

  if (!r->working) {
    for (uint32_t i = 0; i < r->nscores; i++) {
      r->scores[i].failed = true;
      atomic_store(&r->scores[i].ready, true);
    }
  }

  r->statistics = r->opened_statistics = false;
  r->detached = -1;
  r->shown_score = -1;
  tween_set(&r->statistics_alpha, 0);
  tween_set(&r->detached_x, 0);
  tween_set(&r->bottom, 0);
  tween_to(&r->bottom, time, 1, 0, 250, EASE_NONE);

  r->content_at = r->seen_at = NAN;
  count_hits(r);

  r->retry_shown = e->played;
  r->favourite_shown = e->map && e->map->set_online_id > 0;
  r->collected = in_any(r);

  for (uint32_t i = 0; i < BUTTON_COUNT; i++) {
    button *b = &r->buttons[i];

    *b = (button){};
    tween_set(&b->scale, 1);
    tween_set(&b->flash, 0.1f);
    tween_set(&b->dim, i == BUTTON_FAVOURITE ? 1 : 0);
  }

  tween_set(&r->buttons[BUTTON_COLLECTION].green, r->collected ? 1 : 0);
  r->bar_shown = r->bar_over = r->bar_drag = false;
  tween_set(&r->bar_alpha, 0);
  tween_set(&r->bar_hover, 0);

  r->popover = false;
  tween_set(&r->pop_alpha, 0);
  r->holding = false;
  tween_set(&r->hold, 0);
  r->over = r->pressed = HIT_NONE;
  r->held = r->grabbed = r->moved = r->dragging = false;
  r->user_over = r->metadata_over = false;
  tween_set(&r->user_hover, 0);
  tween_set(&r->metadata_hover, 0);
  r->tip_of = r->tip_last = HIT_NONE;
  r->tip_shown = false;
  tween_set(&r->tip_alpha, 0);

  look(r, 0.5f, 250, EASE_NONE);
  show_back(r, true, time);
  hear(r, RESULTS_SOUND_POP_IN, 1, 1, 0);
}

// lazer's OnExiting: the screen fades, unless it goes for a quick retry.
static void leave(results *r, double time, bool quick) {
  if (r->leaving) {
    return;
  }

  r->leaving = true;
  r->left_at = quick ? time - 100 : time;
  r->over = r->pressed = HIT_NONE;
  r->held = r->grabbed = r->dragging = r->bar_drag = false;
  r->holding = false;
  show_popover(r, false, time);
  show_back(r, false, time);
  ask(r, RESULTS_QUIET, false);
}

static void show_statistics(results *r, bool shown, double time);
static bool covered(const results *r);

void results_back(results *r, double time) {
  if (!results_live(r) || covered(r)) {
    return;
  }

  // the popover takes it first, then lazer's OnBackButton hides the
  // statistics.
  if (r->popover) {
    show_popover(r, false, time);
    return;
  }

  if (r->statistics) {
    show_statistics(r, false, time);
    return;
  }

  // the song select hears the screen go, a play does not.
  if (!r->played) {
    hear(r, RESULTS_SOUND_BACK, 1, 1, 0);
  }

  leave(r, time, false);
  ask(r, RESULTS_BACK, false);
}

/* ========================================================================== */
/* lazer's AccuracyCircle.                                                    */
/* ========================================================================== */

// lazer's rank cutoffs of osu!.
static const double CUTOFFS[] = {0, 0.7, 0.8, 0.9, 0.95, 1};

// lazer's getRank: hidden and flashlight make an S and an SS silver.
static int32_t silver(const score *s, int32_t rank) {
  bool hidden =
    s->mods.on & (AOKU_MOD_BIT(AOKU_MOD_HD) | AOKU_MOD_BIT(AOKU_MOD_FL));

  if (hidden && rank == RANK_S) {
    return RANK_SH;
  }

  return hidden && rank == RANK_X ? RANK_XH : rank;
}

// where the accuracy ring stops, as lazer's targetAccuracy.
static double target_of(const score *s) {
  static constexpr double HALF = GRADE_SPACING / 2;
  double target = s->p.accuracy;

  for (int32_t i = 4; i >= 1; i--) {
    if (fabs(CUTOFFS[i] - target) <= HALF) {
      target = CUTOFFS[i] + (target - CUTOFFS[i] >= 0 ? HALF : -HALF);
      break;
    }
  }

  if (s->p.rank == RANK_X || s->p.rank == RANK_XH) {
    target = 1;
  }
  else {
    target = fmin(1 - VIRTUAL_SS - HALF, target);
  }

  return target < 1 && target >= 0.001 ? target - 0.001 : target;
}

// lazer's inverseEasing of OutPow10, as it searches for it.
static double inverse_ease(double target) {
  double test = 0, result = 0;

  for (int32_t count = 2; fabs(result - target) > 0.005 && count < 4096;
       count++) {
    test += (result < target ? 1.0 : -1.0) / count;
    result = 1 - pow(1 - test, 11);
  }

  return test;
}

// an S lost to misses: an S of accuracy ranked A.
static bool failed_s(const score *s) {
  return s->p.accuracy >= CUTOFFS[4] && s->p.rank == RANK_A;
}

// where a badge is along the ring, and from what accuracy it comes.
static void badge_of(uint32_t i, double *position, double *from) {
  static const double ALONG[] = {0.5, 0.5, 0.5, 0.25, 0.25};
  double next = i == 4 ? 1 - VIRTUAL_SS : CUTOFFS[i + 1];

  *from = CUTOFFS[i];
  *position = i == 5 ? 1 : lerp((float)CUTOFFS[i], (float)next, ALONG[i]);
}

// the milliseconds after it appears a badge comes, never before the play.
static double badge_at(const score *s, uint32_t i) {
  double position, from;

  badge_of(i, &position, &from);
  return ACCURACY_DELAY +
         inverse_ease(fmin(1 - VIRTUAL_SS, from) / target_of(s)) *
           ACCURACY_DURATION;
}

// the sounds of an expanded content with flair, `t` after it came.
static void circle_sounds(results *r, const score *s, expanded *x, double t,
                          float pan) {
  enum {
    HEARD_SWOOSH = 1 << 0,
    HEARD_IMPACT = 1 << 1,
    HEARD_APPLAUSE = 1 << 2,
    HEARD_BADGES = 1 << 3,
  };

  if (!x->flair) {
    return;
  }

  if (t >= 443 && !(x->heard & HEARD_SWOOSH)) {
    x->heard |= HEARD_SWOOSH;
    hear(r, RESULTS_SOUND_SWOOSH, 0.4f, 1, pan);
  }

  double target = target_of(s);
  double stop = ACCURACY_DELAY + TEXT_DELAY;

  // the score ticks faster at first, higher the further it goes.
  if (t >= ACCURACY_DELAY && t < stop) {
    float along =
      clampf((float)((t - ACCURACY_DELAY) / ACCURACY_DURATION), 0, 1);
    float k = eased(EASE_OUT_SINE, along);
    double every = lerp(18, 300, k);

    if (t - x->ticked >= every) {
      x->ticked = t;
      hear(r, RESULTS_SOUND_TICK, lerp(0.6f, 1, k),
           lerp(1, 1 + (float)target, k), pan);
    }
  }

  for (uint32_t i = 0; s->p.rank != RANK_F && i < 6; i++) {
    uint32_t bit = HEARD_BADGES << i;

    if (silver(s, (int32_t)(i == 5 ? RANK_X : i)) > s->p.rank ||
        x->heard & bit || t < badge_at(s, i)) {
      continue;
    }

    x->heard |= bit;
    hear(r, x->dinks < 5 ? RESULTS_SOUND_DINK : RESULTS_SOUND_DINK_MAX, 1,
         1 + (float)x->dinks * 0.05f, pan);
    x->dinks++;
  }

  if (t >= stop && !(x->heard & HEARD_IMPACT)) {
    x->heard |= HEARD_IMPACT;

    uint8_t impact = s->p.rank >= RANK_X   ? RESULTS_SOUND_IMPACT_SS
                     : s->p.rank >= RANK_A ? RESULTS_SOUND_IMPACT_PASS
                     : s->p.rank >= RANK_C ? RESULTS_SOUND_IMPACT_FAIL
                                           : RESULTS_SOUND_IMPACT_D;

    hear(r, impact, 1, 1, pan);
  }

  // lazer's PlayApplause, 545 after the impact, the skin's first from a B.
  if (t >= stop + 545 && !(x->heard & HEARD_APPLAUSE)) {
    x->heard |= HEARD_APPLAUSE;

    uint8_t applause = s->p.rank >= RANK_S   ? RESULTS_SOUND_APPLAUSE_S
                       : s->p.rank == RANK_A ? RESULTS_SOUND_APPLAUSE_A
                       : s->p.rank == RANK_B ? RESULTS_SOUND_APPLAUSE_B
                       : s->p.rank == RANK_C ? RESULTS_SOUND_APPLAUSE_C
                                             : RESULTS_SOUND_APPLAUSE_D;

    hear(r, applause, 0.8f, 1, 0);

    if (s->p.rank >= RANK_B && !r->leaving) {
      r->sounds[r->nsounds - 1].sound = RESULTS_SOUND_APPLAUSE;
    }
  }
}

// lazer's RankText of `rank`, its middle at `cx`, `cy`, `t` after it
// appeared.
static void draw_rank_text(results *r, const view *v, int32_t rank, float cx,
                           float cy, double t, float alpha, bool failing) {
  civue_draw_list *d = &r->c->list;
  canvas_style s = {
    .size = 76,
    .weight = 700,
    .spacing = -15,
    .anchor = 0.5f,
    .font = FONT_VENERA,
  };
  const char *letters = rank_letter(rank);
  float shown = alpha;
  float dy = 0, turn = 0, scale = 1;
  civue_color ink = CANVAS_WHITE;

  if (t < 0) {
    return;
  }

  // lazer's failed S fades in, then reddens, turns and falls.
  if (failing) {
    double after = t - 200;

    shown *= clampf((float)(t / 200), 0, 1);

    if (after > 0) {
      float red = eased(EASE_OUT, clampf((float)(after / 800), 0, 1));

      ink = mix(CANVAS_WHITE, rgb(0xff0000, 1), red);
      turn = 10 * eased(EASE_OUT, clampf((float)(after / 1000), 0, 1));
      dy = 100 * eased(EASE_IN, clampf((float)(after / 1000), 0, 1));
      shown *= 1 - eased(EASE_OUT, clampf((float)(after / 800), 0, 1));
    }
  }
  else if (rank < RANK_A) {
    dy = -20 + 20 * eased(EASE_OUT_BOUNCE, clampf((float)(t / 200), 0, 1));
    shown *= eased(EASE_OUT_QUINT, clampf((float)(t / 200), 0, 1));

    if (rank <= RANK_D && t > 700) {
      float k = eased(EASE_IN, clampf((float)((t - 700) / 150), 0, 1));

      turn = 5 * k;
      dy += 3 * k;
    }
  }
  else if (rank >= RANK_S) {
    scale =
      lerp(1.05f, 1, eased(EASE_OUT_QUINT, clampf((float)(t / 3000), 0, 1)));
  }

  if (shown <= 0) {
    return;
  }

  // centred on what its glyphs cover, not on its line.
  canvas_style px = s;

  px.size *= v->u;
  px.spacing *= v->u;

  civue_rect ink_box = canvas_ink(r->c, letters, (aoku_vec2){}, px);
  float y = cy + dy - (float)(ink_box.y0 + ink_box.y1) / 2 / v->u;
  aoku_vec2 middle = point(v, cx, cy + dy);
  aoku_vec2 at = point(v, cx, y);
  uint32_t first = d->quads.len;

  // its glow, added under it.
  uint32_t glow = d->quads.len;

  blurred(r, v, letters, at, s, rgb(rank_color(rank), shown), 3);
  canvas_added_since(r->c, glow);
  write(r, v, letters, cx, y - 38, s, fade(ink, shown));

  if (scale != 1) {
    canvas_scale_since(r->c, first, middle, scale);
  }

  // the flashes of a rank from an A up.
  if (!failing && rank >= RANK_A) {
    float flash = rank >= RANK_X ? 1 - clampf((float)(t / 3000), 0, 1)
                                 : 1 - eased(EASE_OUT_QUINT,
                                             clampf((float)(t / 1200), 0, 1));
    float super = rank >= RANK_X
                    ? 1 - eased(EASE_OUT_QUINT, clampf((float)(t / 800), 0, 1))
                    : 0;

    if (flash > 0) {
      uint32_t lit = d->quads.len;

      blurred(r, v, letters, at, s, rgb(rank_color(rank), flash * alpha), 35);
      canvas_scale_since(r->c, lit, middle, 1.8f);
      canvas_added_since(r->c, lit);
    }

    if (super > 0) {
      uint32_t lit = d->quads.len;
      float half = 75 * v->u;

      civue_dl_shadow(d,
                      (civue_rect){middle.x - half, middle.y - half,
                                   middle.x + half, middle.y + half},
                      0, 85 * v->u, rgb(0xffffff, super * alpha));
      canvas_added_since(r->c, lit);
    }
  }

  if (turn != 0) {
    canvas_turn_since(r->c, first, middle, turn * (float)M_PI / 180);
  }
}

// lazer's AccuracyCircle of `s` 230 across, its middle at `cx`, `cy`, `t`
// after it came.
static void draw_circle(results *r, const view *v, const score *s, float cx,
                        float cy, double t, float alpha) {
  static constexpr float SIZE = 230;
  civue_draw_list *d = &r->c->list;
  uint32_t first = d->quads.len;
  civue_vec2 middle = vec(point(v, cx, cy));
  float radius = SIZE / 2 * v->u;
  double target = target_of(s);
  bool failing = failed_s(s);
  double stop = ACCURACY_DELAY + TEXT_DELAY;
  double progress = 0;

  if (t >= ACCURACY_DELAY) {
    float along =
      clampf((float)((t - ACCURACY_DELAY) / ACCURACY_DURATION), 0, 1);

    progress = target * eased(EASE_OUT_POW10, along);
  }

  // an S lost to misses goes back under it.
  if (failing && t >= stop) {
    double at =
      target * eased(EASE_OUT_POW10, (float)(TEXT_DELAY / ACCURACY_DURATION));
    float along = eased(EASE_OUT_QUINT, clampf((float)((t - stop) / 70), 0, 1));

    progress =
      lerp((float)at, (float)(CUTOFFS[4] - GRADE_SPACING / 2 - 0.001), along);
  }

  civue_dl_arc(d, middle, radius, 0.21f, 0, 1, gray(47 / 255.0f, 0.5f * alpha),
               gray(47 / 255.0f, 0.5f * alpha));

  if (progress > 0) {
    civue_dl_arc(d, middle, radius, 0.2f, 0, (float)progress,
                 rgb(0x7cf6ff, alpha), rgb(0xbaffa9, alpha));
  }

  // lazer's GradedCircles, inside it.
  float graded =
    t < RANK_DELAY
      ? 0
      : eased(EASE_OUT_POW10,
              clampf((float)((t - RANK_DELAY) / RANK_DURATION), 0, 1));
  static const double FROM[] = {0, 0.7, 0.8, 0.9, 0.95, 1 - VIRTUAL_SS};
  static const double TO[] = {0.7, 0.8, 0.9, 0.95, 1 - VIRTUAL_SS, 1};
  static const int32_t RANKS[] = {RANK_D, RANK_C, RANK_B,
                                  RANK_A, RANK_S, RANK_X};

  for (uint32_t i = 0; i < 6; i++) {
    double from = FROM[i] + GRADE_SPACING / 2;
    double to = TO[i] - GRADE_SPACING / 2;
    double sweep = fmin(fmax(graded, from), to) - from;

    if (sweep > 0) {
      civue_dl_arc(d, middle, (SIZE * 0.4f - 2.5f) * v->u, 0.05f, (float)from,
                   (float)sweep, rgb(rank_color(RANKS[i]), alpha),
                   rgb(rank_color(RANKS[i]), alpha));
    }
  }

  // lazer's RankBadges, on an ellipse around it.
  for (uint32_t i = 0; s->p.rank != RANK_F && i < 6; i++) {
    int32_t rank = silver(s, i == 5 ? RANK_X : (int32_t)i);
    double came = badge_at(s, i);
    double position, from;

    if (rank > s->p.rank || t < came) {
      continue;
    }

    badge_of(i, &position, &from);

    float shown = clampf((float)((t - came) / 50), 0, 1) * alpha;
    float glow = 1 - eased(EASE_IN, clampf((float)((t - came) / 500), 0, 1));

    // the S of a play that lost it goes with the ring.
    if (failing && rank == silver(s, RANK_S) && t >= stop) {
      shown *=
        1 - eased(EASE_OUT_QUINT, clampf((float)((t - stop) / 70), 0, 1));
    }

    if (shown <= 0) {
      continue;
    }

    float angle = -(float)M_PI / 2 - (1 - (float)position) * 2 * (float)M_PI;
    float bx = cx - SIZE / 2 - 20 + 135 + cosf(angle) * 135;
    float by = cy - SIZE / 2 - 15 + 130 + sinf(angle) * 130;

    if (glow > 0) {
      uint32_t lit = d->quads.len;

      shape_shadow(r->c, box(v, bx - 14, by - 7, bx + 14, by + 7), 0, 7 * v->u,
                   10 * v->u, false,
                   rgb(rank_color(rank), 0.2f * glow * shown));
      canvas_added_since(r->c, lit);
    }

    draw_rank(r, v, rank, bx, by, 14, shown);
  }

  if (t >= stop) {
    draw_rank_text(r, v, s->p.rank, cx, cy, t - stop, alpha, false);
  }

  if (failing && t >= stop - 200) {
    draw_rank_text(r, v, RANK_S, cx, cy, t - (stop - 200), alpha, true);
  }

  // it grows in as it comes.
  float grown = eased(EASE_OUT_QUINT, clampf((float)(t / APPEAR), 0, 1));

  if (grown < 1) {
    canvas_scale_since(r->c, first, (aoku_vec2){middle.x, middle.y}, grown);
  }
}

/* ========================================================================== */
/* the panels.                                                                */
/* ========================================================================== */

// what the pointer rests on for the tooltip of the pp, after the rows.
static constexpr int32_t HIT_PP = HIT_ROW + 64;

static void draw_avatar(results *r, const view *v, float x, float y, float size,
                        float alpha) {
  const canvas_image *a = r->set.avatar;
  civue_rect at = box(v, x, y, x + size, y + size);

  if (!a || !a->texture) {
    civue_dl_fill(&r->c->list, at, 20 * v->u, gray(0.2f, alpha));
    return;
  }

  civue_dl_image(&r->c->list, a->texture, at, (float[4]){0, 0, 1, 1}, alpha,
                 20 * v->u, false);
}

// lazer's DifficultyIcon: the colour of the stars of the beatmap, and its
// ruleset over it.
static void draw_difficulty(results *r, const view *v, float x, float y,
                            float alpha) {
  double stars = r->map ? r->map->stars : 0;
  civue_rect at = box(v, x, y, x + 20, y + 20);

  shape_shadow(r->c, at, 0, 10 * v->u, 3 * v->u, true, rgb(0, 0.06f * alpha));
  civue_dl_fill(&r->c->list, at, 10 * v->u,
                fade(select_star_color(stars), alpha));
  icon(r, v, ICON_OSU, x + 10, y + 10, 20, fade(CANVAS_WHITE, alpha));
}

// lazer's StarRatingDisplay with its left at `x`, returning its width. it
// draws nothing at no alpha.
static float star_pill(results *r, const view *v, float x, float y,
                       double stars, float alpha) {
  char text[16];
  float h = 14.4f + 1.5f + 4;
  canvas_style s = {
    .size = 14.4f,
    .weight = 700,
    .anchor = 0.5f,
    .font = FONT_TORUS,
    .fixed = true,
    .spacing = -1.4f,
  };

  snprintf(text, sizeof text, "%.2f", floor(stars * 100) / 100);

  float wide = fmaxf(width_of(r, v, text, s), 25);
  float width = 16 + 8 + 3 + wide;

  if (alpha <= 0) {
    return width;
  }

  civue_color ink = fade(select_star_text(stars), alpha);

  fill(r, v, x, y, x + width, y + h, h / 2,
       fade(select_star_color(stars), alpha));
  icon(r, v, ICON_STAR, x + 12, y + h / 2, 8, ink);
  write(r, v, text, x + 19 + wide / 2, y + h / 2 - 0.75f - 7.2f, s, ink);
  return width;
}

static double stars_of(const score *s, const results *r) {
  return atomic_load(&s->ready) && isfinite(s->stars)
           ? s->stars
           : (r->map ? r->map->stars : 0);
}

typedef struct {
  const char *header, *label;
  uint8_t hit;
  uint32_t color;
} kind;

// lazer's GetHitResultsForDisplay of osu!, the basic ones then the others.
static const kind KINDS[] = {
  {"GREAT", "Great", LIBRARY_HIT_GREAT, 0x66ccff},
  {"OK", "Ok", LIBRARY_HIT_OK, 0x88b300},
  {"MEH", "Meh", LIBRARY_HIT_MEH, 0xffcc22},
  {"MISS", "Miss", LIBRARY_HIT_MISS, 0xed1121},
  {"SLIDER TICK", "Slider Tick", LIBRARY_HIT_LARGE_TICK_HIT, 0x66ccff},
  {"SLIDER END", "Slider End", LIBRARY_HIT_SMALL_TICK_HIT, 0x66ccff},
  {"SLIDER END", "Slider End", LIBRARY_HIT_SLIDER_TAIL_HIT, 0x66ccff},
  {"SPINNER BONUS", "Spinner Bonus", LIBRARY_HIT_LARGE_BONUS, 0x99eeff},
  {"SPINNER SPIN", "Spinner Spin", LIBRARY_HIT_SMALL_BONUS, 0x99eeff},
};

// whether a result is shown for the score: the basic ones always, the
// others when there were any to get.
static bool shown_kind(const score *s, uint32_t k) {
  return k < 4 || s->p.maximum[KINDS[k].hit] > 0;
}

// the bonus ones are not in the contracted panel.
static bool bonus_kind(uint32_t k) {
  return KINDS[k].hit == LIBRARY_HIT_LARGE_BONUS ||
         KINDS[k].hit == LIBRARY_HIT_SMALL_BONUS;
}

// why the pp of a score are not granted, nullptr when they are.
static const char *no_pp(const results *r, const score *s) {
  if (!r->map || (r->map->status != 1 && r->map->status != 2)) {
    return "Performance points are not granted for this score because the "
           "beatmap is not ranked.";
  }

  for (uint32_t i = 0; i < AOKU_MOD_COUNT; i++) {
    bool classic = i == AOKU_MOD_CL && s->p.legacy;

    if (s->mods.on & AOKU_MOD_BIT(i) && !aoku_mod_infos[i].ranked && !classic) {
      return "Performance points are not granted for this score because of "
             "unranked mods.";
    }
  }

  return s->p.rank == RANK_F
           ? "Performance points are not granted for failed scores."
           : nullptr;
}

// how far along a roll of `length` is that started at `from`.
static float rolled(double from, double time, double length, ease kind) {
  return eased(kind, clampf((float)((time - from) / length), 0, 1));
}

// lazer's StatisticDisplay: its header in a pill and what it counts under
// it, `alpha` of it there.
static void draw_header(results *r, const view *v, float x, float y, float w,
                        const char *header, civue_color color, float alpha) {
  fill(r, v, x, y, x + w, y + 12, 6, rgb(0x222222, alpha));
  say(r, v, header, x + w / 2, y, 12, 600, fade(color, alpha), 0.5f);
}

static canvas_style counter_style(float size) {
  return (canvas_style){
    .size = size,
    .weight = 400,
    .spacing = -2,
    .font = FONT_TORUS,
    .fixed = true,
  };
}

// a count with what it could have been, its middle at `cx`.
static void draw_count(results *r, const view *v, float cx, float y,
                       const char *text, const char *most, float alpha) {
  canvas_style big = counter_style(20);
  canvas_style small = counter_style(12);
  float w = width_of(r, v, text, big);
  float extra = most ? width_of(r, v, most, small) : 0;
  float x = cx - (w + extra) / 2;

  write(r, v, text, x, y, big, fade(CANVAS_WHITE, alpha));

  if (most) {
    write(r, v, most, x + w, y + 20 - 12, small, fade(CANVAS_WHITE, alpha));
  }
}

// lazer's ExpandedPanelMiddleContent, over the middle layer from `x`, `y`.
static void draw_expanded(results *r, const view *v, panel *pn, expanded *x,
                          float x0, float y0, float w, float h, float alpha,
                          double time, bool current, bool live) {
  score *s = &r->scores[pn->score];
  const library_map *m = r->map;
  double base = x->flair ? x->at : -1e12;
  double t = time - base;
  float cx = x0 + w / 2;
  float most = EXPANDED_WIDTH - 20;
  char text[256];
  float y = y0 + 10;

  // its title and artist, which lazer links to the beatmap online.
  if (m) {
    float hover = live ? tween_at(&r->metadata_hover, time) : 0;
    civue_color ink = fade(mix(CANVAS_WHITE, rgb(YELLOW, 1), hover), alpha);
    float tw, aw;

    truncate(r, m->title ? m->title : "", text, sizeof text,
             style_of(v, 20, 600, 0.5f), most * v->u);
    tw = say(r, v, text, cx, y, 20, 600, ink, 0.5f);
    truncate(r, m->artist ? m->artist : "", text, sizeof text,
             style_of(v, 14, 600, 0.5f), most * v->u);
    aw = say(r, v, text, cx, y + 20, 14, 600, ink, 0.5f);

    float wide = fmaxf(tw, aw);

    if (live && m->online_id > 0) {
      add_hit(r, HIT_METADATA, box(v, cx - wide / 2, y, cx + wide / 2, y + 34));
    }
  }

  y += 34 + 40;
  draw_circle(r, v, s, cx, y + 115, t, alpha);
  y += 230;

  // the total, from when the ring starts.
  double counted = base + ACCURACY_DELAY;

  if (time >= counted) {
    canvas_style big = {
      .size = 60,
      .weight = 300,
      .spacing = -5,
      .anchor = 0.5f,
      .font = FONT_TORUS,
      .fixed = true,
    };
    double k = rolled(counted, time, ACCURACY_DURATION, EASE_OUT_POW10);

    grouped(text, sizeof text,
            (uint64_t)llround((double)shown_total(r, &s->p) * k));
    write(r, v, text, cx, y, big, fade(CANVAS_WHITE, alpha));
  }

  y += 65;

  // the stars, the difficulty and the mods, side by side.
  double stars = stars_of(s, r);
  float pill = star_pill(r, v, 0, 0, stars, 0);
  float mods =
    mod_display_draw(r->icons, &s->mods, (aoku_vec2){}, v->u * 0.5f, 1, 0) /
    v->u;
  float row = pill + 5 + 20 + 5 + mods;
  float rx = cx - row / 2;

  star_pill(r, v, rx, y + 12 - 9.95f, stars, alpha);
  draw_difficulty(r, v, rx + pill + 5, y + 2, alpha);
  mod_display_draw(r->icons, &s->mods, point(v, rx + pill + 30, y), v->u * 0.5f,
                   1, alpha);
  y += 24;

  if (m) {
    truncate(r, m->difficulty ? m->difficulty : "", text, sizeof text,
             style_of(v, 16, 600, 0.5f), most * v->u);
    say(r, v, text, cx, y, 16, 600, fade(CANVAS_WHITE, alpha), 0.5f);

    if (m->mapper && m->mapper[0]) {
      float by = measure(r, v, "mapped by ", 12, 400);
      float who = measure(r, v, m->mapper, 12, 600);
      float left = cx - (by + who) / 2;

      say(r, v, "mapped by ", left, y + 16, 12, 400, fade(CANVAS_WHITE, alpha),
          0);
      say(r, v, m->mapper, left + by, y + 16, 12, 600,
          fade(CANVAS_WHITE, alpha), 0);
    }
  }

  y += 28 + 20;

  // lazer's statistics, each appearing 200 after the one before it.
  uint32_t order = 0;
  float inner = w - 20;
  float sx = x0 + 10;

  // accuracy, the most combo and the pp.
  for (uint32_t i = 0; i < 3; i++) {
    static const char *const HEADERS[] = {"ACCURACY", "MAX COMBO", "PP"};
    float cw = inner / 3;
    float c = sx + cw * ((float)i + 0.5f);
    double came = counted + 200.0 * order++;
    float shown = rolled(came, time, 100, EASE_NONE) * alpha;
    const char *why = i == 2 ? no_pp(r, s) : nullptr;
    float dim = why ? 0.5f : 1;

    draw_header(r, v, sx + cw * (float)i, y, cw, HEADERS[i], CANVAS_WHITE,
                alpha * dim);

    if (time < came || shown <= 0) {
      continue;
    }

    if (i == 0) {
      accuracy_text(text, sizeof text,
                    s->p.accuracy * rolled(came, time, 1500, EASE_OUT_QUAD));
      draw_count(r, v, c, y + 12, text, nullptr, shown);
      continue;
    }

    if (i == 1) {
      bool perfect = s->p.max_combo == most_combo(&s->p);
      double later = came + 1500;
      float lit = perfect ? rolled(later, time, 50, EASE_NONE) : 0;
      canvas_style big = counter_style(20);

      snprintf(text, sizeof text, "%llu",
               (unsigned long long)llround(
                 s->p.max_combo *
                 rolled(came, time, ACCURACY_DURATION, EASE_OUT_POW10)));

      float cwide = width_of(r, v, text, big);
      // lazer's PERFECT joins the row once it is there.
      float pwide = lit > 0 ? measure(r, v, "PERFECT", 11, 600) + 10 : 0;
      float left = c - (cwide + pwide) / 2;

      write(r, v, text, left, y + 12, big, fade(CANVAS_WHITE, shown));

      if (lit > 0) {
        float px = left + cwide + 10;
        float pw = pwide - 10;
        canvas_style p = style_of(v, 11, 600, 0);
        civue_rect ink = canvas_ink(r->c, "PERFECT", point(v, px, 0), p);
        float mid = (float)(ink.y0 + ink.y1) / 2 / v->u - v->top / v->u;
        float top = y + 12 + 10 - mid - 5.5f;
        civue_draw_list *d = &r->c->list;

        // a gradient across it, in bands.
        for (uint32_t b = 0; b < 8; b++) {
          float bx0 = px + pw * (float)b / 8;
          float bx1 = px + pw * (float)(b + 1) / 8;

          civue_dl_push_clip(d, box(v, bx0, top - 5, bx1, top + 16));
          say(r, v, "PERFECT", px, top, 11, 600,
              fade(mix(rgb(AQUA, 1), rgb(0xff9ad7, 1), ((float)b + 0.5f) / 8),
                   shown * lit),
              0);
          civue_dl_pop_clip(d);
        }
      }

      continue;
    }

    // the pp, rolled from nothing once they are known.
    double pp = isfinite(s->p.pp)                      ? s->p.pp
                : atomic_load(&s->ready) && !s->failed ? s->pp.total
                                                       : NAN;

    if (isnan(pp)) {
      continue;
    }

    if (isnan(s->known_at)) {
      s->known_at = time;
    }

    double from = fmax(came, s->known_at);

    double k = rolled(from, time, ACCURACY_DURATION, EASE_OUT_POW10);

    grouped(text, sizeof text, (uint64_t)llround(fmax(0, away(pp) * k)));
    draw_count(r, v, c, y + 12, text, nullptr, shown * dim);

    if (why && live) {
      add_hit(r, HIT_PP, box(v, sx + cw * 2, y, sx + inner, y + 32));
    }
  }

  y += 32 + 5;

  for (uint32_t line = 0; line < 2; line++) {
    uint32_t kinds[8], n = 0;

    for (uint32_t k = line ? 4 : 0; k < (line ? countof(KINDS) : 4); k++) {
      if (shown_kind(s, k)) {
        kinds[n++] = k;
      }
    }

    if (!n) {
      continue;
    }

    float cw = inner / (float)n;

    for (uint32_t i = 0; i < n; i++) {
      const kind *k = &KINDS[kinds[i]];
      double came = counted + 200.0 * order++;
      float shown = rolled(came, time, 100, EASE_NONE) * alpha;
      char most_text[32];

      draw_header(r, v, sx + cw * (float)i, y, cw, k->header, rgb(k->color, 1),
                  alpha);

      if (time < came || shown <= 0) {
        continue;
      }

      snprintf(text, sizeof text, "%llu",
               (unsigned long long)llround(
                 s->p.statistics[k->hit] *
                 rolled(came, time, ACCURACY_DURATION, EASE_OUT_POW10)));
      snprintf(most_text, sizeof most_text, "/%u", s->p.maximum[k->hit]);
      draw_count(r, v, sx + cw * ((float)i + 0.5f), y + 12, text,
                 kinds[i] >= 4 ? most_text : nullptr, shown);
    }

    y += 32 + 5;
  }

  // lazer's PlayedOnText, at the bottom.
  if (s->p.date > 0) {
    time_t when = (time_t)s->p.date;
    struct tm local;
    char date[64];

    localtime_r(&when, &local);
    strftime(date, sizeof date, "%B", &local);

    if (r->set.clock24) {
      snprintf(text, sizeof text, "Played on %d %s %d %02d:%02d", local.tm_mday,
               date, local.tm_year + 1900, local.tm_hour, local.tm_min);
    }
    else {
      snprintf(text, sizeof text, "Played on %d %s %d %d:%02d %s",
               local.tm_mday, date, local.tm_year + 1900,
               local.tm_hour % 12 ? local.tm_hour % 12 : 12, local.tm_min,
               local.tm_hour < 12 ? "AM" : "PM");
    }

    say(r, v, text, cx, y0 + h - 10 - 10, 10, 600, fade(CANVAS_WHITE, alpha),
        0.5f);
  }

  if (current && !r->leaving) {
    circle_sounds(r, s, x, t, (clampf(cx / v->sw, -1, 1) * 2 - 1) * STEREO);

    // a content without flair ticks its total once.
    if (!x->flair && !(x->heard & 1u << 31)) {
      x->heard |= 1u << 31;
      hear(r, RESULTS_SOUND_TICK_LESSER, 0.5f, 1, 0);
    }
  }
}

// lazer's ContractedPanelMiddleContent.
static void draw_contracted(results *r, const view *v, const panel *pn,
                            float x0, float y0, float w, float h, float alpha) {
  const score *s = &r->scores[pn->score];
  civue_draw_list *d = &r->c->list;
  float cx = x0 + w / 2;
  float bottom = y0 + h - 45;
  civue_rect card = box(v, x0, y0, x0 + w, bottom);
  civue_rect shade = card;
  char text[64];

  shade.y0 += 2 * v->u;
  shade.y1 += 2 * v->u;
  shape_shadow(r->c, shade, 0, 20 * v->u, 1 * v->u, true,
               rgb(0, 0.25f * alpha));
  civue_dl_fill(d, card, 20 * v->u, rgb(0x444444, alpha));

  float y = y0 + 10;
  civue_rect face = box(v, cx - 55, y + 1, cx + 55, y + 111);

  shape_shadow(r->c, face, 0, 20 * v->u, 8 * v->u, true, rgb(0, 0.15f * alpha));
  draw_avatar(r, v, cx - 55, y, 110, alpha);
  y += 120;

  truncate(r, s->p.user, text, sizeof text, style_of(v, 16, 600, 0.5f),
           (w - 20) * v->u);
  say(r, v, text, cx, y, 16, 600, fade(CANVAS_WHITE, alpha), 0.5f);
  y += 26;

  // a statistic: its name on the left, its value on the right.
  civue_color value = rgb(0xffdd55, alpha);

  for (uint32_t k = 0; k < countof(KINDS); k++) {
    if (!shown_kind(s, k) || bonus_kind(k)) {
      continue;
    }

    snprintf(text, sizeof text, "%u", s->p.statistics[KINDS[k].hit]);
    say(r, v, KINDS[k].label, x0 + 10, y, 12, 600, fade(CANVAS_WHITE, alpha),
        0);
    say(r, v, text, x0 + w - 10, y, 12, 600, value, 1);
    y += 17;
  }

  y += 5 + 10;
  snprintf(text, sizeof text, "x%u", s->p.max_combo);
  say(r, v, "Max Combo", x0 + 10, y, 12, 600, fade(CANVAS_WHITE, alpha), 0);
  say(r, v, text, x0 + w - 10, y, 12, 600, value, 1);
  y += 17;
  accuracy_text(text, sizeof text, s->p.accuracy);
  say(r, v, "Accuracy", x0 + 10, y, 12, 600, fade(CANVAS_WHITE, alpha), 0);
  say(r, v, text, x0 + w - 10, y, 12, 600, value, 1);
  y += 22;

  // the difficulty and the mods, extended, flowing in rows.
  float widths[AOKU_MOD_COUNT + 1];
  uint32_t n = 0;
  aoku_mod order[AOKU_MOD_COUNT];

  widths[n++] = 22;

  for (uint32_t i = 0; i < AOKU_MOD_COUNT; i++) {
    if (s->mods.on & AOKU_MOD_BIT(i)) {
      order[n - 1] = (aoku_mod)i;
      widths[n++] = mod_icon_draw(r->icons, (aoku_mod)i, &s->mods,
                                  (aoku_vec2){}, v->u * 0.3f, false, true, 0) /
                    v->u;
    }
  }

  for (uint32_t first = 0; first < n;) {
    uint32_t last = first;
    float wide = widths[first];

    while (last + 1 < n && wide + 3 + widths[last + 1] <= w - 20) {
      wide += 3 + widths[++last];
    }

    float rx = cx - wide / 2;

    for (uint32_t i = first; i <= last; i++) {
      if (i == 0) {
        draw_difficulty(r, v, rx, y, alpha);
      }
      else {
        mod_icon_draw(r->icons, order[i - 1], &s->mods, point(v, rx, y - 6),
                      v->u * 0.3f, false, true, alpha);
      }

      rx += widths[i] + 3;
    }

    y += 23;
    first = last + 1;
  }

  // the total and the rank, under the card.
  canvas_style total = {
    .size = 20,
    .weight = 500,
    .spacing = -1,
    .anchor = 0.5f,
    .font = FONT_TORUS,
    .fixed = true,
  };

  grouped(text, sizeof text, shown_total(r, &s->p));
  write(r, v, text, cx, bottom + 5, total, fade(CANVAS_WHITE, alpha));
  draw_rank(r, v, s->p.rank, cx, bottom + 5 + 20 + 2 + 6.5f, 13, alpha);
}

// lazer's CoverBackground of a player without a cover.
static void draw_cover(results *r, civue_rect at, double time, float alpha) {
  float shown = clampf((float)((time - r->opened - 300) / 400), 0, 1) * alpha;

  if (shown > 0) {
    gradient(r, at, 20 * r->v.u, rgb(0, 0.05f * shown), rgb(0, 0));
  }
}

// a panel of the list, `i` of them, where it is now.
static void draw_panel(results *r, const view *v, uint32_t i, double time) {
  panel *pn = &r->panels[i];
  score *s = &r->scores[pn->score];
  float alpha = tween_at(&pn->alpha, time);
  float w = tween_at(&pn->w, time);
  float h = tween_at(&pn->h, time);
  float lift = tween_at(&pn->lift, time);
  float look = tween_at(&pn->look, time);
  float full = pn->expanded ? EXPANDED_WIDTH : CONTRACTED_WIDTH;
  float cx = panel_left(r, i, time) + full / 2;
  float cy = (v->sh - BOTTOM) / 2 + FUDGE;
  float x0 = cx - w / 2;
  float top = cy - h / 2;
  bool live = results_live(r) && (!r->statistics || (int32_t)i == r->detached);
  civue_rect back;

  if (alpha <= 0 || cx + full < -100 || cx - full > v->sw + 100) {
    return;
  }

  // what is on it takes the pointer before it.
  if (live) {
    add_hit(r, HIT_PANEL + (int32_t)i,
            box(v, x0, top - lift, x0 + w, top + lift + h));
  }

  // the top layer, under the middle one.
  if (time >= pn->top_at) {
    float ty = top - lift;

    back = box(v, x0, ty, x0 + w, ty + 120);
    gradient(r, back, 20 * v->u,
             fade(mix(rgb(0x353535, 1), rgb(0x444444, 1), look), alpha),
             fade(mix(rgb(0x353535, 1), rgb(0x333333, 1), look), alpha));

    float in = content_alpha(pn->in_at, time);
    float out = pn->had ? 1 - content_alpha(pn->out_at, time) : 0;

    for (uint32_t k = 0; k < 2; k++) {
      bool wide = k ? pn->was_expanded : pn->expanded;
      float a = (k ? out : in) * alpha;

      if (a <= 0) {
        continue;
      }

      if (wide) {
        char name[64];
        float hover = !k && live ? tween_at(&r->user_hover, time) : 0;
        civue_color ink = fade(mix(CANVAS_WHITE, rgb(YELLOW, 1), hover), a);

        draw_avatar(r, v, cx - 40, ty - 48, 80, a);
        truncate(r, s->p.user, name, sizeof name, style_of(v, 16, 600, 0.5f),
                 (w - 20) * v->u);

        float nw = say(r, v, name, cx, ty + 32, 16, 600, ink, 0.5f);

        if (!k && live && s->p.user_id > 1) {
          add_hit(r, HIT_USER,
                  box(v, cx - nw / 2, ty + 32, cx + nw / 2, ty + 48));
        }
      }
      else if (pn->position > 0) {
        char rank[16];

        snprintf(rank, sizeof rank, "#%d", pn->position);
        say(r, v, rank, cx, ty + 6, 18, 700, fade(CANVAS_WHITE, a), 0.5f);
      }
    }
  }

  // the middle layer, with the cover of the player.
  float my = top + lift;

  back = box(v, x0, my, x0 + w, my + h);
  gradient(r, back, 20 * v->u,
           fade(mix(rgb(0x353535, 1), rgb(0x555555, 1), look), alpha),
           fade(mix(rgb(0x353535, 1), rgb(0x333333, 1), look), alpha));
  draw_cover(r, back, time, alpha);

  float in = content_alpha(pn->in_at, time) * alpha;
  float out = pn->had ? (1 - content_alpha(pn->out_at, time)) * alpha : 0;

  if (out > 0) {
    if (pn->was_expanded) {
      draw_expanded(r, v, pn, &pn->before, x0, my, w, h, out, time, false,
                    false);
    }
    else {
      draw_contracted(r, v, pn, x0, my, w, h, out);
    }
  }

  if (pn->expanded) {
    draw_expanded(r, v, pn, &pn->now, x0, my, w, h, in, time, true,
                  live && in > 0);
  }
  else if (in > 0) {
    draw_contracted(r, v, pn, x0, my, w, h, in);
  }
}

/* ========================================================================== */
/* lazer's StatisticsPanel.                                                   */
/* ========================================================================== */

// what the pointer rests on for the scroll bar of the list.
static constexpr int32_t HIT_BAR = HIT_PP + 1;

// lazer's StatisticsPanel: what it leaves on each side, and the height of
// the content of the timing distribution and the heatmap.
static constexpr float STATISTICS_LEFT = EXPANDED_WIDTH + SIDE * 2;
static constexpr float CHART = 150 + 15 + 13 * 2;

// the colour of what the timing distribution counts: great, ok and meh.
static const uint32_t TIMED[] = {0x66ccff, 0x88b300, 0xffcc22};

static int32_t timed_kind(uint8_t result) {
  switch (result) {
    case LIBRARY_HIT_GREAT:
      return 0;

    case LIBRARY_HIT_OK:
      return 1;

    case LIBRARY_HIT_MEH:
      return 2;

    default:
      return -1;
  }
}

// lazer's FindRelativeHitPosition: where a hit was against the way from
// the object before, turned by 45 degrees, in radii of the object.
static aoku_vec2 relative_hit(aoku_vec2 last, aoku_vec2 at, aoku_vec2 hit,
                              float radius) {
  double first = atan2(at.y - hit.y, hit.x - at.x);
  double second = atan2(at.y - last.y, last.x - at.x);
  double angle = second - first - M_PI / 4;
  float far = hypotf(hit.x - at.x, hit.y - at.y) / radius;

  return (aoku_vec2){-far * (float)cos(angle), -far * (float)sin(angle)};
}

// what the statistics make of the hits of the play: lazer's timing
// distribution, CalculateAverageHitError, CalculateUnstableRate and its
// heatmap.
static void count_hits(results *r) {
  const score *s = &r->scores[r->presented];
  double largest = 0, sum = 0, mean = 0, squares = 0;
  uint32_t n = 0;

  memset(r->bins, 0, sizeof r->bins);
  memset(r->heat, 0, sizeof r->heat);
  r->most_bin = r->ntimed = 0;
  r->peak = 0;
  r->bin_size = 1;
  r->average = r->unstable = NAN;

  for (uint32_t i = 0; i < r->nhits; i++) {
    const results_hit *h = &r->hits[i];

    if (timed_kind(h->result) < 0) {
      continue;
    }

    // the unstable rate takes the offsets as the song would go at 1.
    double value = h->offset / (h->rate > 0 ? h->rate : 1);
    double next = mean + (value - mean) / ++n;

    squares += (value - mean) * (value - next);
    mean = next;
    sum += h->offset;
    largest = fmax(largest, fabs(h->offset));
  }

  r->ntimed = n;

  if (n) {
    bool up = true;

    r->average = sum / n;
    r->unstable = 10 * sqrt(squares / n);
    r->bin_size = fmax(1, ceil(largest / BINS));

    for (uint32_t i = 0; i < r->nhits; i++) {
      const results_hit *h = &r->hits[i];
      int32_t kind = timed_kind(h->result);
      double at = h->offset / r->bin_size;

      if (kind < 0) {
        continue;
      }

      // a hit right between two bins goes to each in turn.
      if (fabs(at - trunc(at)) == 0.5) {
        at = trunc(at) + (at < 0 ? -1 : 1) * (up ? 1 : 0);
        up = !up;
      }

      int32_t bin = BINS + (int32_t)away(at);

      if (bin >= 0 && bin <= 2 * BINS) {
        r->bins[bin][kind]++;
      }
    }

    for (int32_t i = 0; i <= 2 * BINS; i++) {
      uint32_t all = r->bins[i][0] + r->bins[i][1] + r->bins[i][2];

      r->most_bin = all > r->most_bin ? all : r->most_bin;
    }
  }

  if (!r->map) {
    return;
  }

  const library_map *m = r->map;
  aoku_stats stats =
    aoku_mods_stats(&s->mods, (aoku_stats){m->circle_size, m->approach_rate,
                                           m->overall, m->drain});
  // lazer's CalculateScaleFromCircleSize with its fudge.
  float radius = 64 * (1 - 0.7f * (stats.cs - 5) / 5) / 2 * 1.00041f;
  float middle = (HEAT - 1) / 2.0f;
  float reach = middle * 0.8f;

  for (uint32_t i = 0; i < r->nhits; i++) {
    const results_hit *h = &r->hits[i];

    if (!h->positioned) {
      continue;
    }

    aoku_vec2 k = relative_hit(h->last, h->at, h->pressed, radius);
    int32_t row = (int32_t)rintf(middle + reach * k.y);
    int32_t col = (int32_t)rintf(middle + reach * k.x);

    if (row >= 0 && row < HEAT && col >= 0 && col < HEAT &&
        ++r->heat[row][col] > r->peak) {
      r->peak = r->heat[row][col];
    }
  }
}

// a number grouped by thousands with two decimals, as .NET's "N2".
static void grouped_decimals(char *out, size_t size, double value) {
  char whole[32];
  double cents = round(fabs(value) * 100);

  grouped(whole, sizeof whole, (uint64_t)(cents / 100));
  snprintf(out, size, "%s%s.%02u", value < 0 ? "-" : "", whole,
           (uint32_t)fmod(cents, 100));
}

// lazer's LoadingSpinner, without its box.
static void draw_spinner(results *r, const view *v, float cx, float cy,
                         float alpha, double time) {
  uint32_t first = r->c->list.quads.len;

  icon(r, v, ICON_NOTCH, cx, cy, 48, fade(CANVAS_WHITE, alpha));
  canvas_turn_since(r->c, first, point(v, cx, cy),
                    (float)fmod(time / 3150, 1) * 2 * (float)M_PI);
}

// lazer's StatisticItemContainer from `x0`, `y0` to `x1`, `y1`: its box,
// its fades and its header, inside its padding.
static void draw_item(results *r, const view *v, float x0, float y0, float x1,
                      float y1, const char *name, float alpha) {
  civue_draw_list *d = &r->c->list;
  float left = x0 + 5, top = y0 + 5, right = x1 - 5, bottom = y1 - 5;
  civue_rect at = box(v, left, top, right, bottom);
  float radius = 20 * v->u;

  shape_shadow(r->c, at, 0, radius, 2 * v->u, true, gray(0.18f, alpha));
  civue_dl_push_round(d, at, (float[4]){radius, radius, radius, radius});
  shape_blend(r->c, at, gray(0.25f, 0.8f * alpha), gray(0.18f, 0.95f * alpha),
              true);
  shape_blend(r->c, box(v, left, top, right, top + 30), gray(0.25f, alpha),
              gray(0.25f, 0), true);
  shape_blend(r->c, box(v, left, bottom - 20, right, bottom), gray(0.18f, 0),
              gray(0.18f, alpha), true);
  civue_dl_pop_round(d);

  float wide =
    say(r, v, name, left + 12, top + 8, 16, 700, fade(CANVAS_WHITE, alpha), 0);

  fill(r, v, left + 12, top + 28, left + 12 + wide, top + 30, 0,
       rgb(AQUA, alpha));
}

typedef struct {
  const char *name;
  double got, best;
} skill;

// what lazer's PerformanceBreakdownChart has a row of: what a perfect play
// gives something of.
static uint32_t skills_of(const score *s, skill out[5]) {
  const aoku_performance *a = &s->pp, *b = &s->perfect;
  const skill all[] = {
    {"Aim", a->aim, b->aim},
    {"Speed", a->speed, b->speed},
    {"Accuracy", a->accuracy, b->accuracy},
    {"Flashlight Bonus", a->flashlight, b->flashlight},
    {"Reading", a->reading, b->reading},
  };
  uint32_t n = 0;

  for (uint32_t i = 0; i < countof(all); i++) {
    if (fabs(all[i].best) > 1e-3) {
      out[n++] = all[i];
    }
  }

  return n;
}

static float breakdown_height(const score *s) {
  skill skills[5];

  return s->failed ? 60 : fmaxf(13 * (float)skills_of(s, skills), 26);
}

// lazer's PerformanceBreakdownChart, `w` wide and `h` high from `x0`,
// `y0`.
static void draw_breakdown(results *r, const view *v, const score *s, float x0,
                           float y0, float w, float h, float alpha,
                           double time) {
  float cell = (w - 50) / 2;
  skill skills[5];
  uint32_t n = skills_of(s, skills);
  char text[32];

  if (s->failed) {
    draw_spinner(r, v, x0 + w / 2, y0 + h / 2, alpha, time);
    return;
  }

  fill(r, v, x0 + cell + 25 - 1.5f, y0, x0 + cell + 25 + 1.5f, y0 + h, 1.5f,
       rgb(0x222222, alpha));

  float names = 0, percents = 0;

  for (uint32_t i = 0; i < n; i++) {
    snprintf(text, sizeof text, "%.0f%%",
             away(skills[i].got / skills[i].best * 100));
    names = fmaxf(names, measure(r, v, skills[i].name, 13, 400));
    percents = fmaxf(percents, measure(r, v, text, 13, 600));
  }

  float top = y0 + (h - 13 * (float)n) / 2;
  float bx0 = x0 + names + 10;
  float bx1 = x0 + cell - percents - 10;

  for (uint32_t i = 0; i < n; i++) {
    float y = top + 13 * (float)i;
    double k = skills[i].got / skills[i].best;

    snprintf(text, sizeof text, "%.0f%%", away(k * 100));
    say(r, v, skills[i].name, x0, y, 13, 400, fade(CANVAS_WHITE, alpha), 0);
    say(r, v, text, x0 + cell, y, 13, 600, fade(CANVAS_WHITE, alpha), 1);

    if (bx1 <= bx0) {
      continue;
    }

    civue_rect bar = box(v, bx0, y + 4, bx1, y + 9);
    float round = 2.5f * v->u;

    civue_dl_push_round(&r->c->list, bar,
                        (float[4]){round, round, round, round});
    civue_dl_fill(&r->c->list, bar, 0, rgb(0xffffff, 0.5f * alpha));
    fill(r, v, bx0, y + 4, bx0 + (bx1 - bx0) * clampf((float)k, 0, 1), y + 9, 0,
         rgb(AQUA, alpha));
    civue_dl_pop_round(&r->c->list);
  }

  char achieved[32], best[32];
  float rx = x0 + cell + 50;
  float ry = y0 + (h - 26) / 2;
  civue_color dim = gray(0.7f, alpha);

  snprintf(achieved, sizeof achieved, "%.0f", away(s->pp.total));
  snprintf(best, sizeof best, "%.0f", away(s->perfect.total));

  float values =
    fmaxf(measure(r, v, achieved, 13, 400), measure(r, v, best, 13, 400));

  say(r, v, "Achieved PP", rx, ry, 13, 400, rgb(AQUA, alpha), 0);
  say(r, v, achieved, x0 + w, ry, 13, 400, rgb(AQUA, alpha), 1);
  // lazer puts the most on the left of its column, the achieved on the
  // right.
  say(r, v, "Maximum", rx, ry + 13, 13, 400, dim, 0);
  say(r, v, best, x0 + w - values, ry + 13, 13, 400, dim, 0);
}

// lazer's HitEventTimingDistributionGraph with its SimpleStatisticTable
// under it, `w` wide from `x0`, `y0`.
static void draw_timing(results *r, const view *v, float x0, float y0, float w,
                        float alpha, double time) {
  float gx = x0 + 5;
  float gw = w - 10;
  float gh = 150 - 13;
  float bottom = y0 + gh;
  char text[64];

  if (r->ntimed > 0) {
    float bw = gw / (2 * BINS + 1);
    float grown = rolled(r->seen_at, time, 300, EASE_OUT_QUINT);

    for (int32_t i = 0; i <= 2 * BINS; i++) {
      float bx = gx + bw * (float)i;
      bool centre = i == BINS;
      uint32_t kinds[3], n = 0;

      for (uint32_t k = 0; k < 3; k++) {
        if (r->bins[i][k]) {
          kinds[n++] = k;
        }
      }

      // a bin of nothing is the least of a bar.
      if (!n) {
        float bh = 0.02f * gh * grown;

        if (bh > 0) {
          fill(r, v, bx, bottom - bh, bx + bw, bottom, fminf(bw, bh) / 2,
               centre ? fade(CANVAS_WHITE, alpha) : gray(0.502f, alpha));
        }
      }

      // each result on the ones before it, the first drawn last.
      for (uint32_t j = n; j-- > 0;) {
        float below = 0;

        for (uint32_t k = 0; k < j; k++) {
          below += (float)r->bins[i][kinds[k]];
        }

        float most = (float)r->most_bin;
        float lift = (1 - 0.02f) * below / most * gh * grown;
        float bh = (0.02f + (1 - 0.02f) * (float)r->bins[i][kinds[j]] / most) *
                   gh * grown;
        civue_color color = centre && j == 0 ? fade(CANVAS_WHITE, alpha)
                                             : rgb(TIMED[kinds[j]], alpha);

        if (bh > 0) {
          fill(r, v, bx, bottom - lift - bh, bx + bw, bottom - lift,
               fminf(bw, bh) / 2, color);
        }
      }

      if (centre) {
        float round = fminf(bw, 4) / 2;

        fill(r, v, bx, y0 - 5, bx + bw, y0 - 1, round, rgb(ROSE, alpha));
        fill(r, v, bx, bottom, bx + bw, bottom + 4, round, rgb(ROSE, alpha));
      }
    }

    // its axis, the middle a little lower.
    double most = BINS * r->bin_size;
    float mid = gx + gw / 2;

    say(r, v, "0", mid, bottom + 2, 13, 600, rgb(ROSE, alpha), 0.5f);

    for (int32_t i = 1; i <= 5; i++) {
      double value = i * most / 5;
      float along = (float)i / 5;
      float shown = (1 - along * 0.8f) * alpha;

      snprintf(text, sizeof text, "-%.0f", away(value));
      say(r, v, text, mid - along * gw / 2, bottom, 13, 600,
          fade(CANVAS_WHITE, shown), 0.5f);
      snprintf(text, sizeof text, "+%.0f", away(value));
      say(r, v, text, mid + along * gw / 2, bottom, 13, 600,
          fade(CANVAS_WHITE, shown), 0.5f);
    }
  }

  float ty = y0 + 150 + 15;
  char number[48];

  if (isnan(r->average)) {
    snprintf(text, sizeof text, "(not available)");
  }
  else {
    grouped_decimals(number, sizeof number, fabs(r->average));
    snprintf(text, sizeof text, "%s ms %s", number,
             r->average < 0 ? "early" : "late");
  }

  say(r, v, "Average Hit Error", x0, ty, 13, 500, fade(CANVAS_WHITE, alpha), 0);
  say(r, v, text, x0 + w, ty, 13, 700, fade(CANVAS_WHITE, alpha), 1);

  if (isnan(r->unstable)) {
    snprintf(text, sizeof text, "(not available)");
  }
  else {
    grouped_decimals(text, sizeof text, r->unstable);
  }

  say(r, v, "Unstable Rate", x0, ty + 13, 13, 500, fade(CANVAS_WHITE, alpha),
      0);
  say(r, v, text, x0 + w, ty + 13, 13, 700, fade(CANVAS_WHITE, alpha), 1);
}

// lazer's AccuracyHeatmap of osu!, `w` wide from `x0`, `y0`.
static void draw_heatmap(results *r, const view *v, float x0, float y0, float w,
                         float alpha) {
  civue_draw_list *d = &r->c->list;
  float size = fminf(w, CHART);
  float sx = x0 + (w - size) / 2;
  float sy = y0 + (CHART - size) / 2;
  float cx = sx + size / 2, cy = sy + size / 2;
  float rad = size * 0.8f / 2;
  float line = 2 * v->u;

  civue_dl_rect(d, box(v, cx - rad, cy - rad, cx + rad, cy + rad),
                (float[4]){rad * v->u, rad * v->u, rad * v->u, rad * v->u},
                rgb(0x202624, alpha), rgb(0xffffff, alpha), line);

  // its lines across, the one of how the play went aimed at its corner.
  float end = (size - 2) / 2 * (float)M_SQRT1_2;
  float cap = 1 * (float)M_SQRT1_2;

  civue_dl_line(d, vec(point(v, cx - end + cap, cy - end + cap)),
                vec(point(v, cx + end - cap, cy + end - cap)), line,
                rgb(0xffffff, 0.6f * alpha), false);
  civue_dl_line(d, vec(point(v, cx + end - cap, cy - end + cap)),
                vec(point(v, cx - end + cap, cy + end - cap)), line,
                rgb(0xffffff, alpha), false);

  float tx = cx + end, ty = cy - end;

  civue_dl_line(d, vec(point(v, tx - 1, ty)), vec(point(v, tx - 9, ty)), line,
                rgb(0xffffff, alpha), false);
  civue_dl_line(d, vec(point(v, tx, ty + 1)), vec(point(v, tx, ty + 9)), line,
                rgb(0xffffff, alpha), false);
  say(r, v, "Overshoot", tx + 2, ty - 2 - 12, 12, 500,
      fade(CANVAS_WHITE, alpha), 0);
  say(r, v, "Undershoot", cx - end - 2, cy + end + 2, 12, 500,
      fade(CANVAS_WHITE, alpha), 1);

  // its points: a hit inside the circle, a miss out of it.
  float cell = size / HEAT;
  float inside = HEAT / 2.0f * 0.8f;

  for (int32_t row = 0; row < HEAT; row++) {
    for (int32_t col = 0; col < HEAT; col++) {
      uint32_t count = r->heat[row][col];
      float px = sx + ((float)col + 0.5f) * cell;
      float py = sy + ((float)row + 0.5f) * cell;

      if (!count) {
        continue;
      }

      if (hypotf((float)col + 0.5f - HEAT / 2.0f,
                 (float)row + 0.5f - HEAT / 2.0f) > inside) {
        icon(r, v, ICON_TIMES, px, py, cell, rgb(RED, 0.8f * alpha));
        continue;
      }

      float amount = 0.2f * fminf(1, (float)count / 10) +
                     0.8f * (float)count / (float)r->peak;

      amount = eased(EASE_OUT_QUINT, fminf(1, amount));
      disc(d, point(v, px, py), cell / 2 * v->u,
           fade(lighten(rgb(AQUA, 1), fmaxf(0, amount - 0.95f)),
                fminf(amount / 0.95f, 1) * alpha),
           CIVUE_CLEAR, 0);
    }
  }
}

// lazer's MessagePlaceholder from `y`, its middle at `cx`.
static void draw_placeholder(results *r, const view *v, const char *text,
                             float cx, float y, float alpha) {
  float wide = 22 + 10 + measure(r, v, text, 22, 500);
  float x = cx - wide / 2;

  icon(r, v, ICON_WARNING, x + 11, y + 20 + 11, 22, fade(CANVAS_WHITE, alpha));
  say(r, v, text, x + 32, y + 20, 22, 500, fade(CANVAS_WHITE, alpha), 0);
}

static void draw_button(results *r, const view *v, uint32_t which, int32_t id,
                        float cx, float cy, float w, float h, float k,
                        float alpha, double time);

// the statistics of the score selected, while they are there.
static void draw_statistics(results *r, const view *v, double time) {
  float alpha = tween_at(&r->statistics_alpha, time);
  float room = v->sh - BOTTOM;

  if (alpha <= 0 || r->shown_score < 0) {
    return;
  }

  // what is not on them hides them.
  if (r->statistics && results_live(r)) {
    add_hit(r, HIT_STATISTICS, box(v, 0, 0, v->sw, room));
  }

  float left = STATISTICS_LEFT;
  float right = v->sw - SIDE;
  float w = right - left;
  float cx = left + w / 2;

  if (!isfinite(r->content_at)) {
    draw_spinner(r, v, cx, room / 2, alpha, time);
    return;
  }

  const score *s = &r->scores[r->panels[r->shown_score].score];
  bool hits = r->panels[r->shown_score].score == r->presented && r->nhits > 0;
  float shown = rolled(r->content_at, time, 250, EASE_OUT_QUINT) * alpha;
  float seen =
    isfinite(r->seen_at) ? rolled(r->seen_at, time, 200, EASE_NONE) : 0;
  float chart = breakdown_height(s);
  float first = 5 + 2 + 40 + chart + 15 + 2 + 5;
  float rest = hits ? 5 + 2 + 40 + CHART + 15 + 2 + 5 : 62 + 45;
  float y = fmaxf((room - first - rest) / 2, 0);

  draw_item(r, v, left, y, right, y + first, "Performance Breakdown", shown);
  draw_breakdown(r, v, s, left + 5 + 17, y + 5 + 42, w - 44, chart,
                 shown * seen, time);
  y += first;

  if (hits) {
    float half = left + w / 2;

    draw_item(r, v, left, y, half, y + rest, "Timing Distribution", shown);
    draw_timing(r, v, left + 22, y + 47, half - left - 44, shown, time);
    draw_item(r, v, half, y, right, y + rest, "Accuracy Heatmap", shown);
    draw_heatmap(r, v, half + 22, y + 47, right - half - 44, shown);
    return;
  }

  draw_placeholder(r, v, "More statistics available after watching a replay!",
                   cx, y, shown);
  draw_button(r, v, BUTTON_BIG, HIT_REPLAY_BIG, cx, y + 62 + 22.5f, 50, 30,
              1.5f, shown, time);
}

/* ========================================================================== */
/* the bottom panel and its buttons.                                          */
/* ========================================================================== */

static const score *selected_score(const results *r) {
  return r->selected >= 0 ? &r->scores[r->panels[r->selected].score] : nullptr;
}

// lazer's ReplayDownloadButton has a replay to watch when the score keeps
// one.
static bool replay_ready(const results *r) {
  const score *s = selected_score(r);

  return s && s->p.replay[0];
}

// lazer's CollectionButton is green with the beatmap in a collection.
static bool in_any(const results *r) {
  if (!r->map) {
    return false;
  }

  for (uint32_t i = 0; i < r->l->ncollections; i++) {
    if (library_collection_has(&r->l->collections[i], r->map->md5)) {
      return true;
    }
  }

  return false;
}

static int32_t button_hit(uint32_t which) {
  static const int32_t HITS[BUTTON_COUNT] = {
    [BUTTON_REPLAY] = HIT_REPLAY,         [BUTTON_RETRY] = HIT_RETRY,
    [BUTTON_COLLECTION] = HIT_COLLECTION, [BUTTON_FAVOURITE] = HIT_FAVOURITE,
    [BUTTON_BIG] = HIT_REPLAY_BIG,
  };

  return HITS[which];
}

static int32_t button_of(int32_t id) {
  for (uint32_t i = 0; i < BUTTON_COUNT; i++) {
    if (button_hit(i) == id) {
      return (int32_t)i;
    }
  }

  return -1;
}

// a guest cannot favourite, and a score without a replay has none to
// watch.
static bool enabled(const results *r, uint32_t which) {
  switch (which) {
    case BUTTON_REPLAY:
    case BUTTON_BIG:
      return replay_ready(r);

    case BUTTON_FAVOURITE:
      return false;

    default:
      return true;
  }
}

// osu!framework's random pitch of a sample, `by` either way.
static float jitter(float by) {
  return 1 + ((float)arc4random_uniform(1u << 20) / (1u << 20) * 2 - 1) * by;
}

// lazer's OsuAnimatedButton `w` by `h` about `cx`, `cy`, `k` times as
// large: lit under the pointer, flashed by a click and pressed in.
static void draw_button(results *r, const view *v, uint32_t which, int32_t id,
                        float cx, float cy, float w, float h, float k,
                        float alpha, double time) {
  button *b = &r->buttons[which];
  civue_draw_list *d = &r->c->list;
  float scale = tween_at(&b->scale, time) * k;
  float dim = lerp(1, 0x99 / 255.0f, tween_at(&b->dim, time));
  float green = tween_at(&b->green, time);
  float hw = w * scale / 2, hh = h * scale / 2;
  civue_rect at = box(v, cx - hw, cy - hh, cx + hw, cy + hh);
  float radius = 10 * scale * v->u;
  civue_color back = which == BUTTON_RETRY
                       ? rgb(GREEN, 1)
                       : mix(rgb(0x444444, 1), rgb(GREEN, 1), green);
  civue_color ink = gray(dim, alpha);

  if (alpha <= 0) {
    return;
  }

  if (results_live(r)) {
    add_hit(
      r, id,
      box(v, cx - w * k / 2, cy - h * k / 2, cx + w * k / 2, cy + h * k / 2));
  }

  shape_shadow(r->c, at, 0, radius, 5 * scale * v->u, false,
               rgb(0, 0.04f * alpha));
  civue_dl_fill(d, at, radius,
                (civue_color){back.r * dim, back.g * dim, back.b * dim, alpha});

  float lit = tween_at(&b->hover, time) * tween_at(&b->flash, time);

  if (lit > 0) {
    uint32_t first = d->quads.len;

    civue_dl_fill(d, at, radius, gray(dim, lit * alpha));
    canvas_added_since(r->c, first);
  }

  float size = 13 * scale;

  switch (which) {
    case BUTTON_REPLAY:
    case BUTTON_BIG:
      icon(r, v, ICON_DOWNLOAD, cx - 8 * green * scale, cy, size, ink);

      if (green > 0) {
        icon(r, v, ICON_CHECK, cx + 8 * scale, cy, size * green, ink);
      }

      break;

    case BUTTON_RETRY:
      icon(r, v, ICON_REDO, cx, cy, size, ink);
      break;

    case BUTTON_COLLECTION:
      icon(r, v, ICON_BOOK_SOLID, cx, cy, size, ink);
      break;

    default:
      icon(r, v, ICON_HEART_LINE, cx, cy, size, ink);
      break;
  }
}

// lazer's bottom panel: its buttons side by side in its middle.
static void draw_bottom(results *r, const view *v, double time) {
  float alpha = tween_at(&r->bottom, time);
  float y = v->sh - BOTTOM;
  uint32_t which[4], n = 0;
  float widths[4];

  if (alpha <= 0) {
    return;
  }

  add_hit(r, HIT_BOTTOM, box(v, 0, y, v->sw, v->sh));
  fill(r, v, 0, y, v->sw, v->sh, 0, rgb(0x333333, alpha));

  which[n] = BUTTON_REPLAY;
  widths[n++] = 300;

  if (r->retry_shown) {
    which[n] = BUTTON_RETRY;
    widths[n++] = 300;
  }

  if (r->map) {
    which[n] = BUTTON_COLLECTION;
    widths[n++] = 75;
  }

  if (r->favourite_shown) {
    which[n] = BUTTON_FAVOURITE;
    widths[n++] = 75;
  }

  float total = 5 * (float)(n - 1);

  for (uint32_t i = 0; i < n; i++) {
    total += widths[i];
  }

  float x = v->sw / 2 - total / 2;

  for (uint32_t i = 0; i < n; i++) {
    float cx = x + widths[i] / 2;

    draw_button(r, v, which[i], button_hit(which[i]), cx, y + BOTTOM / 2,
                widths[i], 30, 1, alpha, time);

    if (which[i] == BUTTON_COLLECTION) {
      r->collection_at = (aoku_vec2){cx, y + BOTTOM / 2 - 15};
    }

    x += widths[i] + 5;
  }
}

// lazer's scroll bar of the list, along its bottom.
static void draw_bar(results *r, const view *v, double time) {
  float alpha = tween_at(&r->bar_alpha, time);
  float most = extent(r);
  float room = v->sh - BOTTOM;

  if (alpha <= 0 || most <= 0) {
    return;
  }

  float length =
    clampf(v->sw / (v->sw + most), fminf(30 / v->sw, 1), 1) * v->sw;
  float x = (v->sw - length) * r->scroll / most;
  civue_color color = mix(rgb(0x888888, alpha), rgb(0xffffff, alpha),
                          tween_at(&r->bar_hover, time));

  // held, it is lazer's highlight.
  if (r->bar_drag) {
    civue_color held = rgb(GREEN, 1);

    color = (civue_color){color.r * held.r, color.g * held.g, color.b * held.b,
                          color.a};
  }

  fill(r, v, x, room - 13, x + length, room - 3, 5, color);

  if (results_live(r) && r->bar_shown) {
    add_hit(r, HIT_BAR, box(v, x, room - 13, x + length, room - 3));
  }
}

/* ========================================================================== */
/* lazer's CollectionPopover.                                                 */
/* ========================================================================== */

static uint32_t popover_rows(const results *r) {
  uint32_t n = r->l->ncollections + 1;

  return n < countof(r->rows) ? n : (uint32_t)countof(r->rows);
}

// a collection by its name, then the row to manage them.
static const char *row_text(const results *r, uint32_t i) {
  if (i + 1 == popover_rows(r)) {
    return "Manage...";
  }

  const char *name = r->l->collections[i].name;

  return name ? name : "";
}

static bool row_checked(const results *r, uint32_t i) {
  return i + 1 < popover_rows(r) && r->map &&
         library_collection_has(&r->l->collections[i], r->map->md5);
}

static void show_popover(results *r, bool shown, double time) {
  if (r->popover == shown) {
    return;
  }

  r->popover = shown;

  if (shown) {
    r->popover_at = time;
    tween_set(&r->pop_scale, 1);
    tween_set(&r->pop_alpha, 0);
    tween_to(&r->pop_alpha, time, 1, 0, 250, EASE_OUT_QUINT);

    for (uint32_t i = 0; i < countof(r->rows); i++) {
      r->row_over[i] = false;
      tween_set(&r->rows[i], 0);
    }

    hear(r, RESULTS_SOUND_POP_IN, 1, 1, 0);
    return;
  }

  tween_to(&r->pop_scale, time, 0.7f, 0, 500, EASE_OUT_QUINT);
  tween_to(&r->pop_alpha, time, 0, 0, 250, EASE_OUT_QUINT);
  hear(r, RESULTS_SOUND_POP_OUT, 1, 1, 0);
}

// above the collection button: lazer's OsuMenu, growing as it opens.
static void draw_popover(results *r, const view *v, double time) {
  civue_draw_list *d = &r->c->list;
  float alpha = tween_at(&r->pop_alpha, time);

  if (alpha <= 0 || !r->map) {
    return;
  }

  uint32_t n = popover_rows(r);
  bool checks = r->l->ncollections > 0;
  float wide = 0;

  for (uint32_t i = 0; i < n; i++) {
    wide = fmaxf(wide, 10 + (checks ? 20 : 0) +
                         measure(r, v, row_text(r, i), 17, 700) + 10);
  }

  float w = wide + 10;
  float h = fminf(10 + 25 * (float)n, 375) *
            rolled(r->popover_at, time, 300, EASE_OUT_QUINT);
  float shown = alpha * rolled(r->popover_at, time, 280, EASE_OUT_QUINT);
  aoku_vec2 a = r->collection_at;
  float x0 = clampf(a.x - w / 2, 0, fmaxf(v->sw - w, 0));
  float y1 = a.y - 10, y0 = y1 - h;
  civue_rect rect = box(v, x0, y0, x0 + w, y1);
  civue_rect shade = rect;
  float radius = 4 * v->u;
  uint32_t first = d->quads.len;
  bool live = results_live(r) && r->popover;

  shade.y0 += 2 * v->u;
  shade.y1 += 2 * v->u;
  shape_shadow(r->c, shade, 0, radius, 5 * v->u, false, rgb(0, 0.3f * alpha));
  civue_dl_fill(d, rect, radius, rgb(0x1e2422, alpha));
  civue_dl_fill(d, rect, radius, rgb(0, 0.5f * shown));

  if (live) {
    add_hit(r, HIT_POPOVER, rect);
  }

  civue_dl_push_clip(d, rect);

  for (uint32_t i = 0; i < n; i++) {
    float ry = y0 + 5 + 25 * (float)i;
    float bold = tween_at(&r->rows[i], time);
    float tx = x0 + 15 + (checks ? 20 : 0);
    const char *text = row_text(r, i);

    if (ry >= y1) {
      break;
    }

    if (r->row_over[i]) {
      fill(r, v, x0 + 5, ry, x0 + w - 5, ry + 25, 0, rgb(0x172023, shown));
    }

    if (row_checked(r, i)) {
      icon(r, v, ICON_CHECK, x0 + 20, ry + 12.5f, 10,
           fade(CANVAS_WHITE, shown));
    }

    if (bold < 1) {
      say(r, v, text, tx, ry + 4, 17, 400,
          fade(CANVAS_WHITE, (1 - bold) * shown), 0);
    }

    if (bold > 0) {
      say(r, v, text, tx, ry + 4, 17, 700, fade(CANVAS_WHITE, bold * shown), 0);
    }

    if (live) {
      add_hit(r, HIT_ROW + (int32_t)i,
              box(v, x0 + 5, fmaxf(ry, y0), x0 + w - 5, fminf(ry + 25, y1)));
    }
  }

  civue_dl_pop_clip(d);

  float scale = tween_at(&r->pop_scale, time);

  if (scale != 1) {
    canvas_scale_since(r->c, first, point(v, a.x, a.y), scale);
  }
}

// a row of the popover clicked: a collection takes the beatmap or gives it
// back and the menu stays, the last opens lazer's ManageCollectionsDialog.
static void click_row(results *r, uint32_t i, double time) {
  hear(r, RESULTS_SOUND_SELECT, 1, jitter(0.02f), 0);

  if (i + 1 == popover_rows(r)) {
    show_popover(r, false, time);

    if (r->manage) {
      collections_show(r->manage, true, time);
    }

    return;
  }

  if (r->map && library_collection_hold(r->l, r->store, i, r->map->md5,
                                        !row_checked(r, i))) {
    ask(r, RESULTS_COLLECTIONS, false);
  }
}

/* ========================================================================== */
/* lazer's back button, in the corner.                                        */
/* ========================================================================== */

static void draw_back(results *r, const view *v, double time,
                      const results_place *p) {
  // lazer's TwoLayerButton leans by 5 over its 50.
  static constexpr float LEAN = 0.1f;
  static constexpr float HEIGHT = 50;
  float alpha = tween_at(&r->back_alpha, time);
  float x = tween_at(&r->back_x, time);
  float y = v->sh - HEIGHT;
  float w = tween_at(&r->back_wide, time);
  float hover = tween_at(&r->back_hover, time);
  float lit = tween_at(&r->back_flash, time);
  float split = x + 0.4f * w;

  // its icon follows the beat.
  if (p->beat != r->bounced) {
    r->bounced = p->beat;

    if (p->beat >= 0 && p->length > 0) {
      float to = 1 - 0.1f * fminf(1, 0.4f + p->level);

      r->bounce[0] = (tween){chain_at(r->bounce, time), to, time, 60, EASE_OUT};
      r->bounce[1] = (tween){to, 1, time + 60, p->length * 2, EASE_OUT_QUINT};
    }
  }

  if (alpha <= 0) {
    return;
  }

  // both layers are drawn as wide as they ever get, the one of the text
  // under the one of the icon and the one of the icon past the edge: a shape
  // of another size at every frame would fill the atlas.
  civue_rect words = box(v, x + w - 100, y, x + w, y + HEIGHT);
  civue_rect mark = box(v, split - 70, y, split, y + HEIGHT);
  civue_rect shade_of_words = words;
  civue_rect shade_of_mark = mark;
  float off = 2 * v->u;

  shade_of_words.x0 += off;
  shade_of_words.x1 += off;
  shade_of_mark.x0 += off;
  shade_of_mark.x1 += off;
  shape_shadow(r->c, shade_of_words, LEAN, 0, 4 * v->u, true,
               rgb(0, 0.2f * alpha));
  shape_lean(r->c, words, LEAN, 0, SHAPE_BOTH, rgb(PINK, alpha));
  shape_shadow(r->c, shade_of_mark, LEAN, 0, 4 * v->u, true,
               rgb(0, 0.2f * alpha));
  shape_lean(r->c, mark, LEAN, 0, SHAPE_BOTH,
             fade(mix(rgb(PINK, 1), rgb(PINK_DARK, 1), hover), alpha));
  icon(r, v, ICON_LEFT_CIRCLE, x + 0.2f * w - LEAN * HEIGHT / 2, y + HEIGHT / 2,
       25 * tween_at(&r->back_icon, time) * chain_at(r->bounce, time),
       fade(CANVAS_WHITE, alpha));
  say(r, v, "back", x + 0.7f * w - LEAN * HEIGHT / 2, y + HEIGHT / 2 - 8, 16,
      500, fade(CANVAS_WHITE, alpha), 0.5f);

  if (lit > 0) {
    shape_lean(r->c, box(v, x + w - 170, y, x + w, y + HEIGHT), LEAN, 0,
               SHAPE_BOTH, rgb(0xffffff, 0.5f * lit * alpha));
  }

  if (r->back_shown) {
    add_hit(r, HIT_BACK, box(v, x - 5, y, x + w, y + HEIGHT));
  }
}

/* ========================================================================== */
/* lazer's tooltip.                                                           */
/* ========================================================================== */

static int32_t tip_target(const results *r) {
  if (r->held) {
    return HIT_NONE;
  }

  switch (r->over) {
    case HIT_REPLAY:
    case HIT_REPLAY_BIG:
    case HIT_RETRY:
    case HIT_COLLECTION:
    case HIT_FAVOURITE:
    case HIT_USER:
    case HIT_PP:
      return r->over;

    default:
      return HIT_NONE;
  }
}

static void tip_text(const results *r, int32_t id, char *out, size_t size) {
  const score *s = selected_score(r);
  const char *why = s ? no_pp(r, s) : nullptr;

  switch (id) {
    case HIT_REPLAY:
    case HIT_REPLAY_BIG:
      snprintf(out, size, "%s",
               replay_ready(r) ? "watch replay" : "replay unavailable");
      break;

    case HIT_RETRY:
      snprintf(out, size, "retry");
      break;

    case HIT_COLLECTION:
      snprintf(out, size, "collections");
      break;

    case HIT_FAVOURITE:
      snprintf(out, size, "Sign in to favourite this beatmap");
      break;

    case HIT_USER:
      snprintf(out, size, "view profile");
      break;

    default:
      snprintf(out, size, "%s", why ? why : "");
      break;
  }
}

// lazer's TooltipContainer: shown once the pointer stayed 220 ms within 20
// of where it stopped, and going 150 ms after it left.
static void follow_tip(results *r, double time) {
  int32_t target = tip_target(r);

  if (target != r->tip_of) {
    r->tip_of = target;
    r->tip_since = time;
    r->tip_still = r->pointer;

    if (r->tip_shown && target == HIT_NONE) {
      r->tip_shown = false;
      tween_to(&r->tip_alpha, time, 0, 150, 300, EASE_OUT_QUINT);
    }
    else if (r->tip_shown) {
      r->tip_last = target;
    }
  }

  if (target == HIT_NONE || r->tip_shown) {
    return;
  }

  float dx = (r->pointer.x - r->tip_still.x) / r->v.u;
  float dy = (r->pointer.y - r->tip_still.y) / r->v.u;

  if (dx * dx + dy * dy > 20 * 20) {
    r->tip_still = r->pointer;
    r->tip_since = time;
  }

  if (time - r->tip_since >= 220) {
    r->tip_shown = true;
    r->tip_last = target;
    tween_to(&r->tip_alpha, time, 1, 0, 300, EASE_OUT_QUINT);
  }
}

// under and right of the pointer, above it when there is no room under.
static void draw_tip(results *r, const view *v, double time) {
  static constexpr float RADIUS = 14;
  float alpha = tween_at(&r->tip_alpha, time);

  if (alpha <= 0 || r->tip_last == HIT_NONE) {
    return;
  }

  tip_text(r, r->tip_last, r->tip, sizeof r->tip);

  if (!r->tip[0]) {
    return;
  }

  float w = measure(r, v, r->tip, 16, 400) + 10;
  float h = 16 + 10;
  float cx = r->pointer.x / v->u;
  float cy = (r->pointer.y - v->top) / v->u;
  float x = fminf(cx + RADIUS * 0.7071f, v->sw - w - 5);
  float across = fmaxf(0, x - cx);
  float down = sqrtf(fmaxf(0, RADIUS * RADIUS - across * across));
  float y = cy + RADIUS * 0.7071f > v->sh - h - 5 ? cy - down - h : cy + down;
  civue_rect at = box(v, x, y, x + w, y + h);

  civue_dl_shadow(&r->c->list, at, 5 * v->u, 5 * v->u, rgb(0, 0.25f * alpha));
  civue_dl_fill(&r->c->list, at, 5 * v->u, rgb(0x333333, 0.9f * alpha));
  say(r, v, r->tip, x + 5, y + 5, 16, 400, fade(CANVAS_WHITE, alpha), 0);
}

/* ========================================================================== */
/* the statistics shown and hidden, and the retries.                          */
/* ========================================================================== */

// lazer's onStatisticsStateChanged: the panel of the score leaves the list
// for the side of the statistics, the others fade, and back.
static void show_statistics(results *r, bool shown, double time) {
  if (r->statistics == shown || r->selected < 0) {
    return;
  }

  float left = panel_left(r, (uint32_t)r->selected, time);

  r->statistics = shown;
  tween_to(&r->statistics_alpha, time, shown ? 1 : 0, 0, shown ? 350 : 250,
           EASE_OUT_QUINT);

  for (uint32_t i = 0; i < r->npanels; i++) {
    if ((int32_t)i != r->selected) {
      tween_to(&r->panels[i].alpha, time, shown ? 0 : 1, 0, 150,
               EASE_OUT_QUINT);
    }
  }

  if (shown) {
    r->opened_statistics = true;
    r->detached = r->selected;
    r->detached_x = (tween){left, SIDE, time, 400, EASE_OUT_ELASTIC_QUARTER};
    look(r, 0.4f, 400, EASE_OUT_QUINT);
    hear(r, RESULTS_SOUND_STATISTICS_IN, 1, 1, 0);
    return;
  }

  float list = panel_x(r, (uint32_t)r->detached) - r->scroll;

  r->detached_x = (tween){left - list, 0, time, 250, EASE_OUT_ELASTIC_QUARTER};
  look(r, 0.5f, 250, EASE_OUT_QUINT);

  if (r->opened_statistics) {
    hear(r, RESULTS_SOUND_STATISTICS_OUT, 1, 1, 0);
  }
}

// lazer's player restarts, at once for the quick retry, which leaves the
// screen without fading it.
static void retry(results *r, bool quick, double time) {
  ask(r, RESULTS_RETRY, quick);
  leave(r, time, quick);
}

static void press_button(results *r, uint32_t which, double time) {
  button *b = &r->buttons[which];

  b->flash = (tween){0.3f, 0.1f, time, 800, EASE_OUT_QUINT};

  if (!enabled(r, which)) {
    hear(r, RESULTS_SOUND_DISABLED, 1, jitter(0.02f), 0);
    return;
  }

  hear(r, RESULTS_SOUND_BUTTON_SELECT, 1, jitter(0.02f), 0);

  switch (which) {
    case BUTTON_REPLAY:
    case BUTTON_BIG:
      ask(r, RESULTS_WATCH, false);
      break;

    case BUTTON_RETRY:
      retry(r, false, time);
      break;

    case BUTTON_COLLECTION:
      show_popover(r, true, time);
      break;

    default:
      break;
  }
}

/* ========================================================================== */
/* the pointer.                                                               */
/* ========================================================================== */

// lazer's HoverSampleDebounceComponent: none while a button is held, and
// none closer than 20 ms to the last.
static void hover_sound(results *r, uint8_t sound, double time) {
  if (r->held || time - r->hover_heard < 20) {
    return;
  }

  r->hover_heard = time;
  hear(r, sound, 1, jitter(0.02f), 0);
}

static bool covered(const results *r) {
  return (r->dialog && dialog_shown(r->dialog)) ||
         (r->manage && collections_shown(r->manage));
}

// what is under the pointer lights up, and is heard as it starts to.
static void follow_pointer(results *r, double time) {
  int32_t over =
    results_live(r) && !covered(r) ? hit_at(r, r->pointer) : HIT_NONE;

  r->over = over;

  for (uint32_t i = 0; i < BUTTON_COUNT; i++) {
    button *b = &r->buttons[i];
    bool here = over == button_hit(i);

    if (turned(&b->over, here)) {
      tween_to(&b->hover, time, here ? 1 : 0, 0, 500, EASE_OUT_QUINT);

      if (here && enabled(r, i)) {
        hover_sound(r, RESULTS_SOUND_BUTTON_HOVER, time);
      }
    }
  }

  // lazer's OsuHoverContainer of the username and of the metadata.
  if (turned(&r->user_over, over == HIT_USER)) {
    tween_to(&r->user_hover, time, r->user_over ? 1 : 0, 0, 500,
             EASE_OUT_QUINT);

    if (r->user_over) {
      hover_sound(r, RESULTS_SOUND_HOVER, time);
    }
  }

  if (turned(&r->metadata_over, over == HIT_METADATA)) {
    tween_to(&r->metadata_hover, time, r->metadata_over ? 1 : 0, 0, 500,
             EASE_OUT_QUINT);

    if (r->metadata_over) {
      hover_sound(r, RESULTS_SOUND_HOVER, time);
    }
  }

  for (uint32_t i = 0; i < countof(r->rows); i++) {
    bool here = over == HIT_ROW + (int32_t)i;

    if (turned(&r->row_over[i], here)) {
      tween_to(&r->rows[i], time, here ? 1 : 0, 0, 80, EASE_OUT_QUINT);

      if (here) {
        hover_sound(r, RESULTS_SOUND_HOVER, time);
      }
    }
  }

  if (turned(&r->bar_over, over == HIT_BAR || r->bar_drag)) {
    tween_to(&r->bar_hover, time, r->bar_over ? 1 : 0, 0, 100, EASE_NONE);
  }

  // lazer's TwoLayerButton grows under the pointer, and springs as it does.
  if (turned(&r->back_over, over == HIT_BACK)) {
    bool now = r->back_over;
    ease kind = now ? EASE_OUT_ELASTIC : EASE_OUT;

    tween_to(&r->back_wide, time, now ? 140 : 100, 0, 600, kind);
    tween_to(&r->back_icon, time, now ? 1.1f : 1, 0, 600, kind);
    tween_to(&r->back_hover, time, now ? 1 : 0, 0, now ? 300 : 600,
             now ? EASE_OUT_QUINT : EASE_OUT);

    if (now) {
      hover_sound(r, RESULTS_SOUND_HOVER, time);
    }
  }
}

// what a click does.
static void activate(results *r, int32_t id, double time) {
  if (id >= HIT_PANEL && id < HIT_PANEL + (int32_t)r->npanels) {
    int32_t i = id - HIT_PANEL;

    // lazer's ScorePanel expands, or opens its statistics once expanded.
    if (i != r->selected) {
      select_panel(r, i, time);
    }
    else {
      show_statistics(r, !r->statistics, time);
    }

    return;
  }

  if (id >= HIT_ROW && id < HIT_ROW + (int32_t)popover_rows(r)) {
    click_row(r, (uint32_t)(id - HIT_ROW), time);
    return;
  }

  int32_t which = button_of(id);

  if (which >= 0) {
    press_button(r, (uint32_t)which, time);
    return;
  }

  switch (id) {
    // what is on the panel of the score is of the panel.
    case HIT_PP:
      show_statistics(r, !r->statistics, time);
      break;

    case HIT_STATISTICS:
      show_statistics(r, false, time);
      break;

    // lazer shows the profile or the beatmap online, which aoku cannot.
    case HIT_USER:
    case HIT_METADATA:
      hear(r, RESULTS_SOUND_SELECT, 1, jitter(0.02f), 0);
      break;

    case HIT_BACK:
      r->back_flash = (tween){1, 0, time, 500, EASE_OUT_QUINT};
      hear(r, RESULTS_SOUND_SELECT, 1, 1, 0);
      results_back(r, time);
      break;

    default:
      break;
  }
}

// where the list takes a drag: what is not of the bottom panel, the
// statistics, the popover or the back button.
static bool in_list(const results *r, int32_t id) {
  if (r->statistics || r->pointer.y >= r->v.top + (r->v.sh - BOTTOM) * r->v.u) {
    return false;
  }

  return id == HIT_NONE || (id >= HIT_PANEL && id < HIT_USER) ||
         id == HIT_USER || id == HIT_METADATA || id == HIT_PP;
}

bool results_event(results *r, const cirface_event *e, double time) {
  const view *v = &r->v;

  if (e->kind == CIRFACE_EVENT_POINTER ||
      e->kind == CIRFACE_EVENT_BUTTON_DOWN ||
      e->kind == CIRFACE_EVENT_BUTTON_UP) {
    r->pointer = (aoku_vec2){e->x, e->y};
  }

  if (!results_live(r)) {
    return false;
  }

  dialog_place at = {.unit = v->u, .top = v->top};

  // what is over the screen takes the input first.
  if (r->dialog && dialog_shown(r->dialog)) {
    dialog_event(r->dialog, e, &at, time);
    return true;
  }

  if (r->manage && collections_shown(r->manage)) {
    collections_event(r->manage, e, &at, time);
    return true;
  }

  switch (e->kind) {
    case CIRFACE_EVENT_POINTER: {
      float dx = r->pointer.x - r->press_at.x;
      float dy = r->pointer.y - r->press_at.y;

      if (r->held && !r->moved &&
          dx * dx + dy * dy > DRAG * DRAG * v->u * v->u) {
        r->moved = true;

        if (r->grabbed) {
          r->dragging = true;
          r->drag_from = r->scroll;
        }
      }

      if (r->dragging) {
        float to = r->drag_from - dx / v->u;

        scroll_follow(&r->motion, r->pointer.x / v->u, time);
        r->scroll = r->scroll_to = scroll_dragged(&r->motion, to, extent(r));
      }

      // osu!framework's scroll bar follows the pointer along the list.
      if (r->bar_drag) {
        float most = extent(r);
        float length =
          clampf(v->sw / (v->sw + most), fminf(30 / v->sw, 1), 1) * v->sw;

        if (v->sw > length) {
          r->scroll = r->scroll_to =
            clampf(r->drag_from + dx / v->u / (v->sw - length) * most, 0, most);
        }
      }

      return false;
    }

    case CIRFACE_EVENT_BUTTON_DOWN: {
      int32_t id = hit_at(r, r->pointer);

      if (e->button != 0) {
        return id != HIT_NONE;
      }

      // a press anywhere else closes the popover.
      if (r->popover && id != HIT_POPOVER &&
          !(id >= HIT_ROW && id < HIT_ROW + (int32_t)countof(r->rows))) {
        show_popover(r, false, time);
      }

      r->held = true;
      r->pressed = id;
      r->press_at = r->pointer;
      r->moved = false;
      r->grabbed = in_list(r, id);

      int32_t which = button_of(id);

      if (which >= 0) {
        tween_to(&r->buttons[which].scale, time, 0.75f, 0, 2000,
                 EASE_OUT_QUINT);
      }

      if (id == HIT_BAR) {
        r->bar_drag = true;
        r->drag_from = r->scroll;
      }
      else if (r->grabbed) {
        scroll_grab(&r->motion, r->scroll, &r->scroll_to, r->pointer.x / v->u,
                    time);
      }

      return id != HIT_NONE || r->grabbed;
    }

    case CIRFACE_EVENT_BUTTON_UP: {
      int32_t id = r->pressed;
      bool dragged = r->dragging || r->bar_drag;

      if (e->button != 0 || !r->held) {
        return false;
      }

      if (r->dragging) {
        scroll_fling(&r->motion, r->scroll, &r->scroll_to, extent(r), time);
      }

      r->held = r->dragging = r->grabbed = r->bar_drag = false;
      r->pressed = HIT_NONE;

      int32_t which = button_of(id);

      if (which >= 0) {
        tween_to(&r->buttons[which].scale, time, 1, 0, 1000, EASE_OUT_ELASTIC);
      }

      if (!dragged && id != HIT_NONE && hit_at(r, r->pointer) == id) {
        activate(r, id, time);
      }

      return true;
    }

    case CIRFACE_EVENT_SCROLL: {
      int32_t id = hit_at(r, r->pointer);

      if (!in_list(r, id)) {
        return id != HIT_NONE;
      }

      // a list across scrolls across when it can, down otherwise.
      float d = e->dx != 0 ? e->dx : e->dy;

      scroll_wheel(&r->motion, &r->scroll_to, extent(r), scroll_lines(r->c, d),
                   e->precise);
      return true;
    }

    case CIRFACE_EVENT_KEY_DOWN: {
      bool left = e->key == CIRFACE_KEY_LEFT;

      // lazer's ScorePanelList moves to the score beside.
      if (r->statistics || r->popover || r->selected < 0 ||
          (!left && e->key != CIRFACE_KEY_RIGHT)) {
        return false;
      }

      select_panel(r, r->selected + (left ? -1 : 1), time);
      return true;
    }

    default:
      return false;
  }
}

/* ========================================================================== */
/* every frame, and the rest.                                                 */
/* ========================================================================== */

static void advance(results *r, double time, float dt) {
  scroll_step(&r->motion, &r->scroll, &r->scroll_to, extent(r),
              r->dragging || r->bar_drag, dt);

  // the statistics and the replay button follow the score selected.
  if (r->shown_score != r->selected) {
    bool first = r->shown_score < 0;
    float ready = replay_ready(r) ? 1 : 0;
    button *b = &r->buttons[BUTTON_REPLAY];

    r->shown_score = r->selected;
    r->content_at = r->seen_at = NAN;

    if (first) {
      tween_set(&b->green, ready);
      tween_set(&b->dim, 1 - ready);
    }
    else {
      tween_to(&b->green, time, ready, 0, 500, EASE_IN_OUT_EXPO);
      tween_to(&b->dim, time, 1 - ready, 0, 200, EASE_OUT_QUINT);
    }

    tween_set(&r->buttons[BUTTON_BIG].green, ready);
    tween_set(&r->buttons[BUTTON_BIG].dim, 1 - ready);
  }

  const score *s = selected_score(r);

  if (s && isnan(r->content_at) && atomic_load(&s->ready)) {
    r->content_at = time;
  }

  if (isfinite(r->content_at) && isnan(r->seen_at) && r->statistics) {
    r->seen_at = time;
  }

  if (r->manage && !r->leaving && collections_changed(r->manage)) {
    ask(r, RESULTS_COLLECTIONS, false);
  }

  if (turned(&r->collected, in_any(r))) {
    tween_to(&r->buttons[BUTTON_COLLECTION].green, time, r->collected ? 1 : 0,
             0, 500, EASE_IN_OUT_EXPO);
  }

  if (turned(&r->bar_shown, extent(r) > 1 && !r->statistics)) {
    tween_to(&r->bar_alpha, time, r->bar_shown ? 1 : 0, 0, 200, EASE_NONE);
  }

  // lazer's HotkeyRetryOverlay fires once held through.
  if (r->holding && tween_at(&r->hold, time) >= 1) {
    r->holding = false;
    retry(r, true, time);
  }
}

void results_draw(results *r, double time, const results_place *p) {
  view v = view_of(r, p->top);
  float dt = r->drawn > 0 ? clampf((float)(time - r->drawn), 0, 100) : 0;

  r->v = v;
  r->drawn = time;
  r->nhits_at = 0;

  if (!results_shown(r, time)) {
    return;
  }

  advance(r, time, dt);

  civue_draw_list *d = &r->c->list;
  uint32_t first = d->quads.len;

  draw_statistics(r, &v, time);

  for (uint32_t i = 0; i < r->npanels; i++) {
    if ((int32_t)i != r->detached) {
      draw_panel(r, &v, i, time);
    }
  }

  // the panel of the statistics is over the others.
  if (r->detached >= 0) {
    draw_panel(r, &v, (uint32_t)r->detached, time);
  }

  draw_bar(r, &v, time);
  draw_bottom(r, &v, time);
  draw_popover(r, &v, time);

  float black = tween_at(&r->hold, time);

  if (black > 0) {
    civue_dl_fill(d, box(&v, 0, 0, v.sw, v.sh), 0, rgb(0, black));
  }

  // lazer's OnExiting fades the screen.
  if (time > r->left_at) {
    canvas_fade_since(r->c, first,
                      1 - clampf((float)((time - r->left_at) / 100), 0, 1));
  }

  draw_back(r, &v, time, p);

  if (!r->leaving) {
    dialog_place at = {.unit = v.u, .top = v.top};

    if (r->manage) {
      collections_draw(r->manage, &at, time);
    }

    if (r->dialog) {
      dialog_draw(r->dialog, &at, time);
    }
  }

  follow_pointer(r, time);
  follow_tip(r, time);
  draw_tip(r, &v, time);
}

void results_select(results *r, double time) {
  if (results_live(r) && !covered(r) && !r->popover && r->selected >= 0) {
    show_statistics(r, !r->statistics, time);
  }
}

// lazer's HoldToConfirmContainer: the hold fills up, and drains again 200
// ms after it is let go.
void results_retry(results *r, bool down, double time) {
  if (!results_live(r) || !r->retry_shown || covered(r)) {
    return;
  }

  float k = tween_at(&r->hold, time);

  if (down && !r->holding) {
    r->holding = true;

    if (r->set.hold_delay <= 0) {
      r->holding = false;
      retry(r, true, time);
      return;
    }

    r->hold = (tween){k, 1, time, r->set.hold_delay * (1 - k), EASE_OUT};
  }
  else if (!down && r->holding) {
    r->holding = false;
    r->hold = (tween){k, 0, time + 200, 200, EASE_IN_SINE};
  }
}

bool results_shown(const results *r, double time) {
  return r->opened_once && time < r->left_at + 100;
}

bool results_live(const results *r) {
  return r->opened_once && !r->leaving;
}

void results_look(const results *r, float *gray, double *length, ease *kind) {
  *gray = r->gray;
  *length = r->gray_length;
  *kind = r->gray_kind;
}

float results_volume(const results *r, double time) {
  return results_live(r) ? 1 - tween_at(&r->hold, time) : 1;
}

bool results_asked(results *r, results_request *out) {
  if (!r->nasks) {
    return false;
  }

  *out = r->asks[0];
  r->nasks--;
  memmove(r->asks, r->asks + 1, r->nasks * sizeof *r->asks);
  return true;
}

uint32_t results_sounds(results *r, results_sound *out, uint32_t max) {
  uint32_t n = r->nsounds < max ? r->nsounds : max;

  memcpy(out, r->sounds, n * sizeof *out);
  r->nsounds = 0;
  return n;
}

results *results_new(canvas *c, mod_select *icons, library *l,
                     const storage *s) {
  results *r = calloc(1, sizeof *r);

  if (!r) {
    return nullptr;
  }

  r->c = c;
  r->icons = icons;
  r->l = l;
  r->store = s;
  r->selected = r->detached = r->shown_score = -1;
  r->over = r->pressed = r->tip_of = r->tip_last = HIT_NONE;
  r->left_at = INFINITY;
  r->hover_heard = -INFINITY;
  r->bounced = -1;
  r->set.hold_delay = 200;
  tween_set(&r->back_x, -70);
  tween_set(&r->back_wide, 100);
  tween_set(&r->back_icon, 1);
  tween_set(&r->bounce[0], 1);
  return r;
}

void results_free(results *r) {
  if (!r) {
    return;
  }

  stop_work(r);
  free(r->hits);
  free(r);
}

void results_set(results *r, const results_settings *set) {
  r->set = *set;
}

void results_set_dialogs(results *r, collections *manage, dialog *d) {
  r->manage = manage;
  r->dialog = d;
}

#include "loader.h"

#include "scroll.h"
#include "select.h"
#include "shapes.h"
#include "tween.h"

#include <aoku/play.h>
#include <math.h>
#include <stdcountof.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static constexpr float SCREEN_WIDTH = 1024;
static constexpr float SCREEN_HEIGHT = 768;
// lazer's PlayerLoader: what is on its sides is this far from the edges, and
// a group of settings is as wide as its SettingsToolboxGroup.
static constexpr float PADDING = 25;
static constexpr float GROUP_WIDTH = 270;
static constexpr float SIDE = GROUP_WIDTH + 2 * PADDING;
// its footer, and the row of the button held to leave under the settings:
// lazer keeps its room when it is not shown.
static constexpr float FOOTER = 50;
static constexpr float HOLD = 105;
static constexpr float HEADER = 30;
// lazer's SettingsPanel.CONTENT_MARGINS.
static constexpr float MARGINS = 20;
static constexpr float NUB_WIDTH = 50;
static constexpr float NUB_HEIGHT = 15;
// lazer's CONTENT_OUT_DURATION, and how long it waits before a play: more
// for each thing it warns of.
static constexpr double CONTENT_OUT = 300;
// lazer's AudioFilter has no low pass from this cutoff on.
static constexpr float CUTOFF_MAX = 22049;
static constexpr double PUSH_DELAY = 1800;
static constexpr double PUSH_DELAY_NOTE = 500;
// how long nothing is done before lazer starts under a pointer that is on
// a panel.
static constexpr double IDLE = 1500;
// the logo is this wide in the flow: 512 at 0.15 of its size.
static constexpr float LOGO_ROOM = 76.8f;
// lazer's HitEventTimingDistributionGraph: bins on each side of its middle,
// and the hits a play needs to be told from.
static constexpr int32_t BINS = 50;
static constexpr uint32_t ENOUGH = 50;
// pixels a press moves before it is a drag, osu!framework's.
static constexpr float DRAG = 10;
// the least a bar of the graph is of its height.
static constexpr float LEAST = 0.02f;

static constexpr uint32_t YELLOW = 0xffcc22;
static constexpr uint32_t YELLOW_LIGHTER = 0xffffdd;
static constexpr uint32_t YELLOW_DARK = 0xeeaa00;
static constexpr uint32_t PINK = 0xff66aa;
static constexpr uint32_t PINK_DARK = 0xcc5288;
static constexpr uint32_t PINK_DARKER = 0xbb1177;
static constexpr uint32_t ORANGE1 = 0xffd966;
static constexpr uint32_t RED1 = 0xff6666;
// osuTK's Pink, which the middle of the graph is of.
static constexpr uint32_t ROSE = 0xffc0cb;

enum {
  GROUP_VISUAL,
  GROUP_AUDIO,
  GROUP_INPUT,
  GROUP_COUNT,
};

static const char *const GROUPS[GROUP_COUNT] = {
  "VISUAL SETTINGS",
  "AUDIO SETTINGS",
  "INPUT SETTINGS",
};

typedef struct {
  const char *label;
  uint8_t group;
  bool slider, percent;
  double min, max, step;
  // what an arrow moves it by, a twentieth of its range when 0.
  double key_step;
  double initial;
} control_kind;

// in the order lazer has them in each group.
static const control_kind KINDS[LOADER_SETTING_COUNT] = {
  [LOADER_DIM] = {.label = "Background dim",
                  .group = GROUP_VISUAL,
                  .slider = true,
                  .percent = true,
                  .max = 1,
                  .step = 0.01,
                  .initial = 0.7},
  [LOADER_BLUR] = {.label = "Background blur",
                   .group = GROUP_VISUAL,
                   .slider = true,
                   .percent = true,
                   .max = 1,
                   .step = 0.01},
  [LOADER_STORYBOARD] = {.label = "Storyboard / video",
                         .group = GROUP_VISUAL,
                         .initial = 1},
  [LOADER_SKINS] = {.label = "Beatmap skins",
                    .group = GROUP_VISUAL,
                    .initial = 1},
  [LOADER_COLOURS] = {.label = "Beatmap colours",
                      .group = GROUP_VISUAL,
                      .initial = 1},
  [LOADER_NORMALISATION] = {.label = "Combo colour normalisation",
                            .group = GROUP_VISUAL,
                            .slider = true,
                            .percent = true,
                            .max = 1,
                            .step = 0.01,
                            .initial = 0.2},
  [LOADER_HITSOUNDS] = {.label = "Beatmap hitsounds",
                        .group = GROUP_AUDIO,
                        .initial = 1},
  [LOADER_HITSOUND_VOLUME] = {.label = "Hitsound volume",
                              .group = GROUP_AUDIO,
                              .slider = true,
                              .percent = true,
                              .max = 1,
                              .step = 0.01,
                              .key_step = 0.01,
                              .initial = 0.6},
  [LOADER_OFFSET] = {.label = "Audio offset (this beatmap)",
                     .group = GROUP_AUDIO,
                     .slider = true,
                     .min = -50,
                     .max = 50,
                     .step = 0.1,
                     .key_step = 5},
  [LOADER_NO_CLICKS] = {.label = "Disable clicks during gameplay",
                        .group = GROUP_INPUT},
};

// what the pointer can be on. HIT_MODS takes nothing from the screen under
// it.
enum {
  HIT_NONE = -1,
  // the background of a group, which keeps the pointer from the screen.
  HIT_GROUP = 0,
  HIT_EXPAND = HIT_GROUP + GROUP_COUNT,
  // the row of a checkbox or the bar of a slider, its nub, and its button
  // back to what lazer sets by itself.
  HIT_ITEM = HIT_EXPAND + GROUP_COUNT,
  HIT_NUB = HIT_ITEM + LOADER_SETTING_COUNT,
  HIT_REVERT = HIT_NUB + LOADER_SETTING_COUNT,
  HIT_CALIBRATE = HIT_REVERT + LOADER_SETTING_COUNT,
  HIT_LINK,
  HIT_NOTE,
  HIT_BACK = HIT_NOTE + 3,
  HIT_MODS,
};

typedef struct {
  int32_t id;
  civue_rect r;
} hit;

typedef struct {
  // where it is: a checkbox is 0 or 1.
  double value;
  // where the nub of a slider is drawn, from 0 to 1 of its way.
  tween at;
  // lazer's Nub: how much of its width it is, how thick its border, and
  // how full.
  tween wide, border, fill;
  // how much it glows, and the light it takes as it starts to.
  bool glowing;
  tween glow, flash[2];
  // its RevertToDefaultButton: how much of it is there, how far its arrow
  // is turned in degrees and how large, and the pointer on it.
  bool changed;
  tween revert, revert_turn, revert_size, revert_hover;
  // when its nub was last clicked, twice in a row is back to what lazer sets.
  double clicked;
  // where its bar was last drawn, in pixels.
  float bar_x, bar_width;
  bool over, revert_over;
} control;

typedef struct {
  bool expanded;
  // how much of its content is out, of the light of its background, of
  // the white of its title, and the pointer on its button.
  tween open, hover, title, button;
  // the pointer is within it, and on its button. where it was last drawn.
  bool inside, opened, button_over;
  civue_rect at;
} group;

typedef struct {
  const char *title, *text;
  // lazer's warning of flashing colours, which goes with the storyboards.
  bool flashing;
} note;

typedef struct {
  float u, top, w, h;
  // how wide and how high the screen is under the toolbar, in units.
  float sw, sh;
} view;

struct loader {
  canvas *c;
  mod_select *icons;
  loader_entry entry;
  view v;
  bool opened_once;

  // when it was shown, when lazer first lets a play start, when its player
  // is ready, when the play starts once nothing holds it, and when the
  // screen was told to go. NAN and INFINITY for never.
  double opened, earliest, loaded_at, push_at, out_at;
  bool quick, pushed, leaving;
  // the middle: how much of it is there and how large, its lines, and the
  // dark a quick retry starts from.
  tween content, grown, meta, black;
  // the cutoffs of lazer's filters over the song, in hertz.
  tween low, high;
  // the settings on the right and the warnings on the left: how much of
  // each is there, and how far aside, from 0 in place to 1 away.
  tween side, side_x, notes, notes_x;
  // lazer's LoadingLayer over the picture: how much of it is there and how
  // large its spinner is. whether the player is still made ready.
  tween loading[2], spinner;
  bool busy;
  // lazer turns it a quarter on a beat: the beat it last did at, and how
  // far it is turned, in degrees.
  int64_t turned_at;
  tween turn;
  // the stars, the room they take once known, and how much of them is
  // there.
  double stars;
  tween star_room, star_alpha;
  // the pointer keeps the play from starting: since when it shows, and
  // what of it was there when it stopped.
  bool blocked;
  double blocked_at, freed_at;
  float blocked_from, freed_from;
  // the mods under the pointer are apart.
  bool mods_over;
  tween mods_apart;

  note notes_of[3];
  uint32_t nnotes;
  tween note_hover[3], flashing;
  bool note_over[3];

  control controls[LOADER_SETTING_COUNT];
  group groups[GROUP_COUNT];
  bool automatic;
  // how far the settings are scrolled, and how high they are, in units.
  float scroll, scroll_to, extent, room;
  double drawn;

  // the last play of the beatmap `played`, lazer's reference score: its
  // hits, whether they tell enough, their middle and how unstable they are,
  // and the offset they were looked at with. `fresh` until a screen showed
  // them, `applied` once the offset was set from them.
  loader_hit *hits;
  uint32_t nhits, played;
  bool has_play, fresh, applied, shown_play, enough;
  double median, mean, unstable, base;
  double bin_size;
  // what each bar of the graph is, from 0 to 1 of its height: the hits of
  // each result, then the ones moved by the offset. where they go from and
  // to since `binned`, and the results each bar has, a bit each.
  float bars[BINS * 2 + 1][4], bars_from[BINS * 2 + 1][4];
  float bars_to[BINS * 2 + 1][4];
  uint8_t has[BINS * 2 + 1];
  double binned;
  bool shifted;
  tween shift;
  // the button that sets the offset from them.
  bool calibrate_over, calibrate_shown, calibrate_enabled, link_over;
  tween calibrate_hover, calibrate_flash, calibrate_press, calibrate_on;
  // what lazer says it did when it sets the offset by itself.
  char adjusted[64];

  // lazer's BackButton: how much of it is out and there, how wide it is,
  // the pointer on it, and the light of a click.
  bool back_shown, back_over;
  double back_at;
  tween back_x, back_alpha, back_wide, back_hover, back_flash, back_icon;
  tween bounce[2];
  int64_t bounced;

  hit hits_at[96];
  uint32_t nhits_at;
  civue_rect clip;
  bool clipped;
  aoku_vec2 pointer;
  int32_t over, pressed;
  // a press that moved: on the slider `drag`, or scrolling the settings.
  aoku_vec2 press_at;
  bool moved, scrolling, relative;
  int32_t drag;
  double drag_from;
  float scroll_from;
  scroll_motion motion;
  double touched;
  bool ready;

  // lazer's tooltip: what it is of, since when the pointer rests there,
  // and how much of it is there.
  int32_t tip_of, tip_last;
  double tip_since;
  aoku_vec2 tip_still;
  bool tip_shown;
  tween tip_alpha;

  aoku_vec2 facade;
  uint32_t sounds;
  float notch_rate;
  double notched;
  loader_request asks[16];
  uint32_t nasks;
};

/* ========================================================================== */
/* colours and drawing in units of the screen.                                */
/* ========================================================================== */

// a colour of lazer's OverlayColourProvider in its purple scheme, a hue of
// 255 degrees.
static civue_color shade(float saturation, float lightness, float alpha) {
  static constexpr float HUE = 255.0f / 360;
  float q = lightness < 0.5f ? lightness * (1 + saturation)
                             : lightness + saturation - lightness * saturation;
  float p = 2 * lightness - q;
  float out[3];

  for (int32_t i = 0; i < 3; i++) {
    float t = HUE + (float)(1 - i) / 3;

    t -= floorf(t);
    out[i] = t < 1.0f / 6   ? p + (q - p) * 6 * t
             : t < 0.5f     ? q
             : t < 2.0f / 3 ? p + (q - p) * (2.0f / 3 - t) * 6
                            : p;
  }

  return (civue_color){out[0], out[1], out[2], alpha};
}

static civue_color mix(civue_color a, civue_color b, float t) {
  return (civue_color){lerp(a.r, b.r, t), lerp(a.g, b.g, t), lerp(a.b, b.b, t),
                       lerp(a.a, b.a, t)};
}

// osu!framework's Lighten.
static civue_color lighten(civue_color c, float by) {
  return (civue_color){fminf(c.r * (1 + by), 1), fminf(c.g * (1 + by), 1),
                       fminf(c.b * (1 + by), 1), c.a};
}

static view view_of(const loader *l, float top) {
  view v = {.top = top, .w = (float)l->c->width, .h = (float)l->c->height};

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

// text whose line starts `y` units under the top of the screen, from `x`
// as `anchor` says, with lazer's shadow. returns its width in units.
static float say(loader *l, const view *v, const char *text, float x, float y,
                 float size, float weight, civue_color color, float anchor) {
  canvas_style style = {
    .size = size * v->u,
    .weight = weight,
    .anchor = anchor,
    .font = FONT_TORUS,
    .shadow = color.a > 0,
  };

  return canvas_text(l->c, text, point(v, x, y + size / 2), style, color) /
         v->u;
}

static float measure(loader *l, const view *v, const char *text, float size,
                     float weight) {
  return say(l, v, text, 0, 0, size, weight, (civue_color){}, 0);
}

static void add_hit(loader *l, int32_t id, civue_rect r) {
  if (l->clipped) {
    r.x0 = fmax(r.x0, l->clip.x0);
    r.y0 = fmax(r.y0, l->clip.y0);
    r.x1 = fmin(r.x1, l->clip.x1);
    r.y1 = fmin(r.y1, l->clip.y1);
  }

  if (l->nhits_at < countof(l->hits_at) && r.x1 > r.x0 && r.y1 > r.y0) {
    l->hits_at[l->nhits_at++] = (hit){id, r};
  }
}

// text flowing in lines no wider than `width`, as lazer's text flows do.
// the bytes from `from` to `to` are written in `other`.
typedef struct {
  float x, y, width, size, weight;
  civue_color color, other;
  uint32_t from, to;
  // what the pointer is on over those bytes, HIT_NONE for nothing.
  int32_t hit;
} passage;

// returns how high it is, in units. nothing is drawn of a clear colour.
static float flow(loader *l, const view *v, const char *text,
                  const passage *p) {
  float gap = measure(l, v, "a a", p->size, p->weight) -
              measure(l, v, "aa", p->size, p->weight);
  float pen = 0;
  uint32_t line = 0;
  char word[128];

  for (const char *at = text; *at;) {
    if (*at == '\n') {
      line++;
      pen = 0;
      at++;
      continue;
    }

    if (*at == ' ') {
      at++;
      continue;
    }

    size_t len = strcspn(at, " \n");

    snprintf(word, sizeof word, "%.*s", (int)len, at);

    float wide = measure(l, v, word, p->size, p->weight);

    if (pen > 0 && pen + gap + wide > p->width) {
      line++;
      pen = 0;
    }

    pen += pen > 0 ? gap : 0;

    uint32_t byte = (uint32_t)(at - text);
    bool marked = byte >= p->from && byte < p->to;
    float top = p->y + (float)line * p->size;

    say(l, v, word, p->x + pen, top, p->size, p->weight,
        marked ? p->other : p->color, 0);

    if (marked && p->hit != HIT_NONE && p->color.a > 0) {
      add_hit(l, p->hit,
              box(v, p->x + pen, top, p->x + pen + wide + gap, top + p->size));
    }

    pen += wide;
    at += len;
  }

  return (float)(line + 1) * p->size;
}

// what is under `p`, the last added being on top.
static int32_t hit_at(const loader *l, aoku_vec2 p) {
  for (uint32_t i = l->nhits_at; i-- > 0;) {
    const civue_rect *r = &l->hits_at[i].r;

    if (p.x >= r->x0 && p.x < r->x1 && p.y >= r->y0 && p.y < r->y1) {
      return l->hits_at[i].id;
    }
  }

  return HIT_NONE;
}

// what lazer writes of a value: at most `digits` after the point, none of
// them a trailing zero.
static void standard(char *out, size_t size, double value, int digits) {
  snprintf(out, size, "%.*f", digits, value);

  char *dot = strchr(out, '.');

  if (dot) {
    char *end = out + strlen(out);

    while (end > dot + 1 && end[-1] == '0') {
      *--end = 0;
    }

    if (end == dot + 1) {
      *dot = 0;
    }
  }

  if (!strcmp(out, "-0")) {
    snprintf(out, size, "0");
  }
}

static void request(loader *l, loader_ask ask, loader_setting setting) {
  if (l->nasks < countof(l->asks)) {
    l->asks[l->nasks++] = (loader_request){ask, setting};
  }
}

/* ========================================================================== */
/* the settings.                                                              */
/* ========================================================================== */

static float normal(const control_kind *k, double value) {
  return (float)((value - k->min) / (k->max - k->min));
}

static bool is_initial(const loader *l, uint32_t which) {
  return fabs(l->controls[which].value - KINDS[which].initial) < 1e-9;
}

// lazer's Nub: full it is as wide as it gets and all border, empty it is
// narrower and hollow.
static void fill_nub(control *k, bool full, double time, bool now) {
  tween_to(&k->wide, time, full ? 1 : 0.75f, 0, now ? 0 : 200,
           full ? EASE_OUT_ELASTIC_HALF : EASE_OUT_QUINT);
  tween_to(&k->border, time, full ? 8.5f : 3, 0, now ? 0 : 200,
           full ? EASE_OUT_ELASTIC_HALF : EASE_OUT_QUINT);
  tween_to(&k->fill, time, full ? 1 : 0, 0, now ? 0 : 200, EASE_OUT_QUINT);
}

static void glow_nub(control *k, bool on, double time) {
  if (k->glowing == on) {
    return;
  }

  k->glowing = on;

  if (on) {
    float lit = chain_at(k->flash, time);

    tween_to(&k->glow, time, 1, 0, 40, EASE_OUT_QUINT);
    k->flash[0] = (tween){lit, 1, time, 40, EASE_OUT_QUINT};
    k->flash[1] = (tween){1, 0, time + 40, 800, EASE_OUT_QUINT};
  }
  else {
    tween_to(&k->glow, time, 0, 0, 800, EASE_OUT_QUINT);
    chain_end(k->flash, time, 0, 800, EASE_OUT_QUINT);
  }
}

// lazer's RevertToDefaultButton comes when the setting is no longer what
// lazer sets by itself, its arrow turning in.
static void follow_revert(loader *l, uint32_t which, double time) {
  control *k = &l->controls[which];
  bool changed = !is_initial(l, which);

  if (changed == k->changed) {
    return;
  }

  k->changed = changed;
  tween_to(&k->revert, time, changed ? 1 : 0, 0, 200, EASE_OUT_QUINT);

  if (changed) {
    tween_set(&k->revert_turn, 150);
    tween_to(&k->revert_turn, time, 0, 0, 400, EASE_OUT_QUINT);
    tween_set(&k->revert_size, 0.7f);
    tween_to(&k->revert_size, time, 1, 0, 400, EASE_OUT_QUINT);
  }
}

static void rebin(loader *l, double time);

// a setting is `value` from now on, as close as its steps let it be.
// `heard` when the player moved it.
static void set_value(loader *l, uint32_t which, double value, double time,
                      bool heard) {
  const control_kind *kind = &KINDS[which];
  control *k = &l->controls[which];

  if (kind->slider) {
    value = kind->min + round((value - kind->min) / kind->step) * kind->step;
    value = fmin(fmax(value, kind->min), kind->max);
  }
  else {
    value = value != 0;
  }

  if (value == k->value) {
    return;
  }

  k->value = value;

  if (kind->slider) {
    float at = normal(kind, value);

    tween_to(&k->at, time, at, 0, 250, EASE_OUT_QUINT);

    // lazer's OsuSliderBar ticks higher the further it is, and lower at
    // either end.
    if (heard && time - l->notched > 30) {
      l->notched = time;
      l->notch_rate = 0.99f + (float)arc4random_uniform(2000) / 100000 +
                      at * 0.2f - (at <= 0 || at >= 1 ? 0.5f : 0);
      l->sounds |= LOADER_SOUND_NOTCH;
    }
  }
  else {
    fill_nub(k, value != 0, time, false);

    if (heard) {
      l->sounds |= value != 0 ? LOADER_SOUND_CHECK_ON : LOADER_SOUND_CHECK_OFF;
    }
  }

  follow_revert(l, which, time);
  request(l, LOADER_SET, (loader_setting)which);

  if (which == LOADER_OFFSET) {
    l->calibrate_shown = true;
    rebin(l, time);
  }

  if (which == LOADER_STORYBOARD) {
    tween_to(&l->flashing, time, value != 0 ? 1 : 0, 0, 250, EASE_OUT_QUINT);
  }
}

void loader_set(loader *l, loader_setting which, double value) {
  const control_kind *kind = &KINDS[which];
  control *k = &l->controls[which];

  k->value =
    kind->slider ? fmin(fmax(value, kind->min), kind->max) : value != 0;
  tween_set(&k->at, kind->slider ? normal(kind, k->value) : 0);
  fill_nub(k, kind->slider || k->value != 0, 0, true);
  k->changed = !is_initial(l, which);
  tween_set(&k->revert, k->changed ? 1 : 0);
  tween_set(&k->revert_size, 1);

  if (which == LOADER_STORYBOARD) {
    tween_set(&l->flashing, k->value != 0 ? 1 : 0);
  }
}

double loader_value(const loader *l, loader_setting which) {
  return l->controls[which].value;
}

void loader_set_automatic(loader *l, bool on) {
  l->automatic = on;
}

/* ========================================================================== */
/* the last play, lazer's reference score.                                    */
/* ========================================================================== */

static int by_offset(const void *a, const void *b) {
  float x = *(const float *)a;
  float y = *(const float *)b;

  return (x > y) - (x < y);
}

// lazer's computeSuggestedOffset: the offset that puts the middle of the
// hits on time, less sure of it the more unstable they are.
static double suggested(const loader *l) {
  double adjust = l->median;

  if (l->unstable >= 90) {
    adjust *= exp(-0.0116 * (l->unstable - 90));
  }

  return l->base - adjust;
}

static bool can_calibrate(const loader *l) {
  return fabs(suggested(l) - l->controls[LOADER_OFFSET].value) >
         KINDS[LOADER_OFFSET].step / 2;
}

// the bin of each hit, moved by `by` milliseconds: lazer rounds away from
// zero, and a hit halfway goes one way then the other.
static void bins_of(const loader *l, double by, uint32_t out[][3]) {
  bool up = true;

  for (uint32_t i = 0; i < l->nhits; i++) {
    double at = (l->hits[i].offset + by) / l->bin_size;

    if (fabs(at - trunc(at)) == 0.5) {
      at = trunc(at) + (at > 0 ? 1 : at < 0 ? -1 : 0) * (up ? 1 : 0);
      up = !up;
    }

    int32_t bin =
      BINS + (int32_t)(at < 0 ? -floor(-at + 0.5) : floor(at + 0.5));
    // great, then ok, then meh, as lazer stacks them.
    uint32_t kind = l->hits[i].result == AOKU_RESULT_GREAT ? 0
                    : l->hits[i].result == AOKU_RESULT_OK  ? 1
                                                           : 2;

    if (bin >= 0 && bin <= 2 * BINS) {
      out[bin][kind]++;
    }
  }
}

// how high each bar of the graph is from now on: the hits as they were,
// and in red where the offset moves them.
static void rebin(loader *l, double time) {
  uint32_t as_played[2 * BINS + 1][3] = {};
  uint32_t moved[2 * BINS + 1][3] = {};
  uint32_t most = 0;

  if (!l->shown_play || !l->enough) {
    return;
  }

  double by = l->controls[LOADER_OFFSET].value - l->base;

  bins_of(l, 0, as_played);
  bins_of(l, by, moved);

  for (uint32_t i = 0; i <= 2 * BINS; i++) {
    most =
      (uint32_t)fmax(most, as_played[i][0] + as_played[i][1] + as_played[i][2]);
  }

  for (uint32_t i = 0; i <= 2 * BINS; i++) {
    uint32_t sum = moved[i][0] + moved[i][1] + moved[i][2];

    l->has[i] = 0;

    for (uint32_t n = 0; n < 4; n++) {
      uint32_t count = n < 3 ? as_played[i][n] : sum;

      l->has[i] |= (uint8_t)(n < 3 && count ? 1 << n : 0);
      l->bars_from[i][n] = l->bars[i][n];
      l->bars_to[i][n] = most ? (1 - LEAST) * (float)count / (float)most : 0;
    }
  }

  l->binned = time;
  l->shifted = fabs(by) > 1e-3;
  tween_to(&l->shift, time, l->shifted ? 1 : 0, 0, 300, EASE_OUT_QUINT);
}

void loader_played(loader *l, uint32_t index, const loader_hit *hits,
                   uint32_t count, bool usable) {
  free(l->hits);
  l->hits = nullptr;
  l->nhits = 0;
  l->has_play = false;

  if (!usable || !count) {
    return;
  }

  l->hits = malloc(count * sizeof *hits);

  if (!l->hits) {
    return;
  }

  memcpy(l->hits, hits, count * sizeof *hits);
  l->nhits = count;
  l->played = index;
  l->has_play = true;
  l->fresh = true;
  l->applied = false;
}

// lazer's scoreChanged: the last play of this beatmap is looked at when it
// tells something. a screen that comes back from a play only looks at a
// new one, and keeps what it shows.
static void take_play(loader *l, double time, bool back) {
  bool was_shown = back && l->shown_play;

  l->shown_play = was_shown;

  if (!l->has_play || l->applied || l->played != l->entry.index ||
      (back && !l->fresh)) {
    return;
  }

  l->fresh = false;

  float *sorted = malloc(l->nhits * sizeof *sorted);
  double mean = 0;
  double squares = 0;
  double sum = 0;

  if (!sorted) {
    return;
  }

  // lazer's unstable rate counts each hit as it was heard, at the rate of
  // the song then.
  for (uint32_t i = 0; i < l->nhits; i++) {
    double heard = l->hits[i].offset / l->hits[i].rate;
    double next = mean + (heard - mean) / (i + 1);

    squares += (heard - mean) * (heard - next);
    mean = next;
    sum += l->hits[i].offset;
    sorted[i] = l->hits[i].offset;
  }

  qsort(sorted, l->nhits, sizeof *sorted, by_offset);

  bool enough = l->nhits >= ENOUGH;

  // a play too short says nothing over one that told enough.
  if (was_shown && l->enough && !enough) {
    free(sorted);
    return;
  }

  uint32_t middle = l->nhits / 2;
  float widest = fmaxf(fabsf(sorted[0]), fabsf(sorted[l->nhits - 1]));

  l->median =
    l->nhits % 2 ? sorted[middle] : (sorted[middle - 1] + sorted[middle]) / 2.0;
  l->mean = sum / l->nhits;
  l->unstable = 10 * sqrt(squares / l->nhits);
  l->bin_size = fmax(1, ceil(widest / BINS));
  l->enough = enough;
  l->shown_play = true;
  l->base = l->controls[LOADER_OFFSET].value;
  l->adjusted[0] = 0;
  free(sorted);
  memset(l->bars, 0, sizeof l->bars);
  tween_set(&l->shift, 0);
  l->calibrate_enabled = can_calibrate(l);
  tween_set(&l->calibrate_on, l->calibrate_enabled ? 1 : 0);
  l->calibrate_shown = true;
  rebin(l, time);

  if (enough && l->automatic) {
    double was = l->controls[LOADER_OFFSET].value;

    set_value(l, LOADER_OFFSET, suggested(l), time, false);
    l->applied = true;
    l->calibrate_shown = false;

    if (fabs(l->controls[LOADER_OFFSET].value - was) >
        KINDS[LOADER_OFFSET].step / 2) {
      char number[32];

      standard(number, sizeof number, l->controls[LOADER_OFFSET].value, 1);
      snprintf(l->adjusted, sizeof l->adjusted,
               "Beatmap offset was adjusted to %s ms.", number);
    }
  }
}

/* ========================================================================== */
/* coming and going.                                                          */
/* ========================================================================== */

// lazer's BackButton comes from the left, and goes back there.
static void show_back(loader *l, bool shown, double time) {
  if (l->back_shown == shown) {
    return;
  }

  l->back_shown = shown;
  tween_to(&l->back_x, time, shown ? 0 : -70, 0, 400, EASE_OUT_QUINT);
  tween_to(&l->back_alpha, time, shown ? 1 : 0, 0, shown ? 150 : 400,
           EASE_OUT_QUINT);
}

// lazer's contentIn: the middle comes and grows, then the play is made
// ready, and what is on the sides comes after `delay`. a quick retry stays
// dark and makes the play ready at once.
static void content_in(loader *l, double time, double delay) {
  l->busy = true;

  if (chain_at(l->loading, time) < 0.5f) {
    tween_set(&l->turn, 0);
  }

  l->loading[0] = (tween){chain_at(l->loading, time), 0.01f, time, 50, 0};
  l->loading[1] = (tween){0.01f, 1, time + 50, 500, EASE_OUT_QUINT};
  tween_to(&l->spinner, time, 1, 0, 500, EASE_OUT_QUINT);
  // the high pass ends as the metadata is in, 750 and 500 later.
  l->low = (tween){CUTOFF_MAX, 1000, time, 650, EASE_OUT_QUINT};
  l->high = (tween){300, 0, time, 1250, EASE_NONE};

  if (l->quick) {
    tween_set(&l->black, 1);
    tween_to(&l->black, time, 0, 50, 5000, EASE_OUT_QUINT);
    l->loaded_at = time;
    l->grown = (tween){tween_at(&l->grown, time), 1, time + 500, 0, 0};
    l->content = (tween){0, 1, time + 500, 500, EASE_OUT_QUINT};
    show_back(l, false, time);
    l->back_at = time + 500;
    return;
  }

  l->content = (tween){0, 1, time, 500, EASE_OUT_QUINT};
  tween_set(&l->grown, 0.7f);
  tween_to(&l->grown, time, 1, 0, 650, EASE_OUT_QUINT);
  l->loaded_at = time + 650;
  l->side = (tween){0, 1, time + delay, 500, EASE_OUT};
  l->notes = l->side;
  tween_to(&l->side_x, time, 0, delay, 500, EASE_OUT_QUINT);
  tween_to(&l->notes_x, time, 0, delay, 500, EASE_OUT_QUINT);
  show_back(l, true, time);
}

// lazer's ContentOut.
static void content_out(loader *l, double time) {
  l->out_at = time;
  l->pressed = HIT_NONE;
  l->drag = -1;
  l->scrolling = false;
  tween_to(&l->grown, time, 0.7f, 0, CONTENT_OUT * 2, EASE_OUT_QUINT);
  tween_to(&l->content, time, 0, 0, CONTENT_OUT, EASE_OUT_QUINT);
  tween_to(&l->notes, time, 0, 0, CONTENT_OUT, EASE_OUT);
  tween_to(&l->notes_x, time, 1, 0, CONTENT_OUT * 2, EASE_OUT_QUINT);
  tween_to(&l->side, time, 0, 0, CONTENT_OUT, EASE_OUT_QUINT);
  tween_to(&l->side_x, time, 1, 0, CONTENT_OUT * 2, EASE_OUT_QUINT);
  tween_to(&l->low, time, CUTOFF_MAX, 0, CONTENT_OUT, EASE_NONE);
  tween_to(&l->high, time, 0, 0, CONTENT_OUT, EASE_NONE);
  show_back(l, false, time);
}

static bool live(const loader *l) {
  return l->opened_once && !l->pushed && !l->leaving;
}

void loader_open(loader *l, const loader_entry *e, double time) {
  bool back = e->restart && l->opened_once;
  uint32_t n = 0;

  l->entry = *e;
  l->opened_once = true;
  l->quick = back && e->quick;
  l->pushed = false;
  l->leaving = false;
  l->out_at = INFINITY;
  l->push_at = NAN;
  l->back_at = INFINITY;
  l->blocked = false;
  l->freed_from = 0;
  l->touched = time;
  l->pressed = HIT_NONE;
  l->drag = -1;
  l->scrolling = false;

  if (e->flashes) {
    l->notes_of[n++] = (note){
      "This beatmap contains scenes with rapidly flashing colours",
      "Please take caution if you are affected by epilepsy.",
      true,
    };
  }

  if (e->map && e->map->status == 4) {
    l->notes_of[n++] = (note){
      "This beatmap is loved",
      "No performance points will be awarded.\nLeaderboards may be reset.",
      false,
    };
  }
  else if (e->map && e->map->status == 3) {
    l->notes_of[n++] = (note){
      "This beatmap is qualified",
      "No performance points will be awarded.\nLeaderboards will be reset "
      "when the beatmap is ranked.",
      false,
    };
  }

  l->nnotes = n;

  if (back) {
    l->sounds |= LOADER_SOUND_RESTART;
    content_in(l, time, 0);
    take_play(l, time, true);
    return;
  }

  l->opened = time;
  l->earliest = time + PUSH_DELAY + PUSH_DELAY_NOTE * n;
  l->stars = e->stars;
  l->scroll = l->scroll_to = 0;
  l->back_shown = false;
  tween_set(&l->back_x, -70);
  tween_set(&l->back_alpha, 0);
  tween_set(&l->star_room, isnan(e->stars) ? 0 : 1);
  tween_set(&l->star_alpha, isnan(e->stars) ? 0 : 1);
  tween_set(&l->black, 0);
  tween_set(&l->side_x, 1);
  tween_set(&l->notes_x, 1);
  l->meta = (tween){0, 1, time + 500, 500, EASE_OUT_QUINT};
  chain_end(l->loading, time, 0, 0, 0);
  tween_set(&l->spinner, 0.6f);
  content_in(l, time, 750);
  take_play(l, time, false);
}

void loader_stars(loader *l, double stars, double time) {
  if (isnan(stars)) {
    return;
  }

  // lazer's star rating comes once known, the lines under it making room.
  if (isnan(l->stars)) {
    tween_to(&l->star_room, time, 1, 0, 300, EASE_OUT_QUINT);
    tween_to(&l->star_alpha, time, 1, 0, 300, EASE_IN_QUINT);
  }

  l->stars = stars;
}

void loader_back(loader *l, double time) {
  if (!live(l)) {
    return;
  }

  l->leaving = true;
  content_out(l, time);
  tween_to(&l->black, time, 0, 0, 100, EASE_OUT_QUINT);
  l->sounds |= LOADER_SOUND_BACK;
  request(l, LOADER_BACK, 0);
}

void loader_nudge(loader *l, double by, double time) {
  if (live(l)) {
    set_value(l, LOADER_OFFSET, l->controls[LOADER_OFFSET].value + by, time,
              false);
  }
}

// lazer's ReadyForGameplay: the window is the one used, nothing is dragged,
// and the pointer is on the screen itself or on the logo, or nothing was
// done for a while.
static bool is_ready(const loader *l, const loader_place *p, double time) {
  const view *v = &l->v;
  bool inside = l->pointer.x >= 0 && l->pointer.x < v->w &&
                l->pointer.y >= v->top && l->pointer.y < v->h;
  bool on_screen = inside && (l->over == HIT_NONE || l->over == HIT_MODS);

  if (!p->focused || l->drag >= 0 || l->scrolling) {
    return false;
  }

  return on_screen || p->logo_over || p->logo_held || time - l->touched >= IDLE;
}

// how much of "Loading paused..." is there: lazer brings it in, then lets
// it breathe for as long as the pointer holds the play.
static float blocked_alpha(const loader *l, double time) {
  if (!l->blocked) {
    float along = clampf((float)((time - l->freed_at) / 500), 0, 1);

    return l->freed_from * (1 - eased(EASE_OUT_QUINT, along));
  }

  double since = time - l->blocked_at;
  float phase = (float)fmod(since, 1300);
  float from = since < 1300 ? l->blocked_from : 0.6f;

  if (phase < 300) {
    return lerp(from, 1, eased(EASE_OUT, phase / 300));
  }

  return lerp(1, 0.6f, eased(EASE_IN, (phase - 300) / 1000));
}

// lazer's pushWhenLoaded, at every frame: the play starts half a second
// after everything is ready, and waits again when anything is not.
static void advance(loader *l, double time, const loader_place *p) {
  if (!live(l)) {
    return;
  }

  if (l->busy && time >= l->loaded_at) {
    l->busy = false;
    tween_to(&l->spinner, time, 0.6f, 0, 500, EASE_OUT_QUINT);
    chain_end(l->loading, time, 0, 250, EASE_OUT_QUINT);
  }

  if (!l->back_shown && time >= l->back_at) {
    show_back(l, true, time);
  }

  bool ready = is_ready(l, p, time);
  bool blocked = !ready && !l->busy;

  if (blocked != l->blocked) {
    float was = blocked_alpha(l, time);

    l->blocked = blocked;
    l->blocked_at = l->freed_at = time;
    l->blocked_from = l->freed_from = was;
  }

  l->ready = ready;

  if (time < l->earliest) {
    return;
  }

  if (l->busy || !ready) {
    l->push_at = NAN;
    return;
  }

  if (isnan(l->push_at)) {
    bool dark = l->quick && tween_at(&l->content, time) <= 0;

    l->push_at = time + (dark ? 0 : 500);
  }

  if (time >= l->push_at) {
    l->pushed = true;
    content_out(l, time);
    tween_to(&l->black, time, 0, 0, 500, EASE_OUT_QUINT);
    // the filters go with the screen, the song stopped first.
    tween_set(&l->low, CUTOFF_MAX);
    tween_set(&l->high, 0);
    request(l, LOADER_PUSH, 0);
  }
}

/* ========================================================================== */
/* the middle: the beatmap about to be played.                                */
/* ========================================================================== */

static void icon(loader *l, const view *v, canvas_icon_kind kind, float x,
                 float y, float size, civue_color color) {
  canvas_icon(l->c, kind, point(v, x, y), size * v->u, color);
}

// lazer's StarRatingDisplay with its left at `x`. returns its width, and
// draws nothing at no alpha.
static float star_pill(loader *l, const view *v, float x, float y, double stars,
                       float alpha) {
  char text[16];
  float size = 14.4f;
  float h = size + 1.5f + 4;
  canvas_style style = {
    .size = size * v->u,
    .weight = 700,
    .anchor = 0.5f,
    .font = FONT_TORUS,
    .fixed = true,
    .spacing = -1.4f * v->u,
  };

  snprintf(text, sizeof text, "%.2f", floor(stars * 100) / 100);

  float wide = fmaxf(
    canvas_text(l->c, text, (aoku_vec2){}, style, (civue_color){}) / v->u, 25);
  float width = 16 + 8 + 3 + wide;

  if (alpha <= 0) {
    return width;
  }

  civue_color ink = fade(select_star_text(stars), alpha);

  civue_dl_fill(&l->c->list, box(v, x, y, x + width, y + h), h / 2 * v->u,
                fade(select_star_color(stars), alpha));
  icon(l, v, ICON_STAR, x + 12, y + h / 2, 8, ink);
  canvas_text(l->c, text, point(v, x + 19 + wide / 2, y + h / 2 - 0.75f), style,
              ink);
  return width;
}

static constexpr float STAR_HEIGHT = 14.4f + 1.5f + 4;

// lazer's LoadingLayer over the picture: a dark over it, and a spinner in
// a box that turns a quarter on a beat.
static void draw_loading(loader *l, const view *v, civue_rect r, float alpha,
                         double time, const loader_place *p) {
  civue_draw_list *d = &l->c->list;
  float shown = chain_at(l->loading, time) * alpha;
  double length = p->length;
  int64_t every = 1;

  // lazer turns it every beat of 600 ms or more, every other of a shorter.
  while (length > 0 && length < 600) {
    length *= 2;
    every *= 2;
  }

  if (p->beat != l->turned_at && length > 0) {
    l->turned_at = p->beat;

    if (p->beat % every == 0) {
      tween_to(&l->turn, time, l->turn.to + 90, 0, length, EASE_IN_OUT_QUART);
    }
  }

  if (shown <= 0) {
    return;
  }

  float side = 20 * tween_at(&l->spinner, time) * v->u;
  civue_vec2 at = {(r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2};
  float turned = tween_at(&l->turn, time) * (float)M_PI / 180;
  float spun = (float)fmod((time - l->opened) / 3150, 1) * 2 * (float)M_PI;

  civue_dl_fill(d, r, 0, rgb(0, 0.5f * shown));
  civue_dl_set_turn(d, turned, at);
  civue_dl_fill(d,
                (civue_rect){at.x - side / 2, at.y - side / 2, at.x + side / 2,
                             at.y + side / 2},
                side / 4, rgb(0, 0.7f * shown));
  civue_dl_set_turn(d, turned + spun, at);
  canvas_icon(l->c, ICON_NOTCH, (aoku_vec2){(float)at.x, (float)at.y},
              side * 0.6f, fade(CANVAS_WHITE, shown));
  civue_dl_set_turn(d, 0, at);
}

static void draw_middle(loader *l, const view *v, double time,
                        const loader_place *p) {
  static constexpr float PICTURE_WIDTH = 300;
  static constexpr float PICTURE_HEIGHT = 60;
  const library_map *map = l->entry.map;
  civue_draw_list *d = &l->c->list;
  float alpha = tween_at(&l->content, time) * tween_at(&l->meta, time);
  float grown = tween_at(&l->grown, time);
  float room = tween_at(&l->star_room, time);
  float apart = tween_at(&l->mods_apart, time);
  float cx = v->sw / 2;
  float mods_width = 0;

  if (l->entry.mods) {
    mods_width =
      mod_display_draw(l->icons, l->entry.mods, (aoku_vec2){}, v->u, apart, 0) /
      v->u;
  }

  // lazer's flow, each line under the one before, its middle in the middle
  // of the screen.
  float tall = LOGO_ROOM + 15 + 36 + 26 + PICTURE_HEIGHT + 20 + 26 +
               room * (5 + STAR_HEIGHT) + 40 + 32 + 20 +
               (mods_width > 0 ? 48 : 0);
  float y = v->sh / 2 - tall / 2;
  aoku_vec2 middle = point(v, cx, v->sh / 2);
  aoku_vec2 facade = point(v, cx, y + LOGO_ROOM / 2);

  l->facade = (aoku_vec2){
    middle.x + (facade.x - middle.x) * grown,
    middle.y + (facade.y - middle.y) * grown,
  };

  if (alpha <= 0 || !map) {
    return;
  }

  uint32_t first = d->quads.len;
  civue_color white = fade(CANVAS_WHITE, alpha);
  civue_color gray = rgb(0xcccccc, alpha);

  y += LOGO_ROOM + 15;
  say(l, v, map->title ? map->title : "", cx, y, 36, 500, white, 0.5f);
  y += 36;
  say(l, v, map->artist ? map->artist : "", cx, y, 26, 500, white, 0.5f);
  y += 26 + 10;

  civue_rect picture = box(v, cx - PICTURE_WIDTH / 2, y, cx + PICTURE_WIDTH / 2,
                           y + PICTURE_HEIGHT);
  float corner = 10 * v->u;
  const canvas_image *art = &l->c->backdrop;

  civue_dl_push_round(d, picture, (float[4]){corner, corner, corner, corner});

  if (art->texture) {
    float scale = fmaxf(PICTURE_WIDTH / (float)art->width,
                        PICTURE_HEIGHT / (float)art->height);
    float u0 = 0.5f - PICTURE_WIDTH / ((float)art->width * scale) / 2;
    float v0 = 0.5f - PICTURE_HEIGHT / ((float)art->height * scale) / 2;

    civue_dl_image(d, art->texture, picture, (float[4]){u0, v0, 1 - u0, 1 - v0},
                   alpha, 0, false);
  }

  draw_loading(l, v, picture, alpha, time, p);

  float held = blocked_alpha(l, time) * alpha;

  if (held > 0) {
    civue_dl_fill(d, picture, 0, rgb(PINK_DARKER, 0.5f * held));
    say(l, v, "Loading paused...", cx, y + PICTURE_HEIGHT / 2 - 9, 18, 600,
        fade(CANVAS_WHITE, held), 0.5f);
  }

  civue_dl_pop_round(d);
  y += PICTURE_HEIGHT + 10;
  say(l, v, map->difficulty ? map->difficulty : "", cx, y, 26, 500, white,
      0.5f);
  y += 26;

  if (!isnan(l->stars)) {
    float wide = star_pill(l, v, 0, 0, l->stars, 0);

    star_pill(l, v, cx - wide / 2, y + 5 * room, l->stars,
              tween_at(&l->star_alpha, time) * alpha);
  }

  y += room * (5 + STAR_HEIGHT) + 40;

  // lazer's grid: what each line is of on the left, against what it is.
  const char *source = map->source && map->source[0] ? map->source : "-";
  const char *mapper = map->mapper && map->mapper[0] ? map->mapper : "-";
  float names =
    fmaxf(measure(l, v, "Source", 16, 500), measure(l, v, "Mapper", 16, 500)) +
    5;
  float values =
    fmaxf(measure(l, v, source, 16, 500), measure(l, v, mapper, 16, 500)) + 5;
  float split = cx - (names + values) / 2 + names;

  say(l, v, "Source", split - 5, y, 16, 500, gray, 1);
  say(l, v, source, split + 5, y, 16, 500, white, 0);
  say(l, v, "Mapper", split - 5, y + 16, 16, 500, gray, 1);
  say(l, v, mapper, split + 5, y + 16, 16, 500, white, 0);
  y += 32 + 20;

  if (mods_width > 0) {
    mod_display_draw(l->icons, l->entry.mods, point(v, cx - mods_width / 2, y),
                     v->u, apart, alpha);
    add_hit(l, HIT_MODS,
            box(v, cx - mods_width / 2, y, cx + mods_width / 2, y + 48));
  }

  canvas_scale_since(l->c, first, middle, grown);
}

/* ========================================================================== */
/* the left: what lazer warns of.                                             */
/* ========================================================================== */

static void draw_notes(loader *l, const view *v, double time) {
  static constexpr float INNER = GROUP_WIDTH - 20 - 12;
  float alpha = tween_at(&l->notes, time);
  float x = PADDING - SIDE * tween_at(&l->notes_x, time);
  float y = PADDING;

  if (alpha <= 0) {
    return;
  }

  for (uint32_t i = 0; i < l->nnotes; i++) {
    const note *n = &l->notes_of[i];
    float a = alpha * (n->flashing ? tween_at(&l->flashing, time) : 1);

    if (a <= 0) {
      continue;
    }

    passage title = {.x = x + 22,
                     .y = y + 10,
                     .width = INNER,
                     .size = 17,
                     .weight = 700,
                     .hit = HIT_NONE};
    float title_height = flow(l, v, n->title, &title);
    passage text = {.x = x + 22,
                    .y = y + 10 + title_height + 2,
                    .width = INNER,
                    .size = 16,
                    .weight = 500,
                    .hit = HIT_NONE};
    float height = 10 + title_height + 2 + flow(l, v, n->text, &text) + 10;
    civue_rect r = box(v, x, y, x + GROUP_WIDTH, y + height);

    civue_dl_fill(
      &l->c->list, r, 5 * v->u,
      fade(shade(0.1f, 0.2f, 1), tween_at(&l->note_hover[i], time) * a));
    civue_dl_fill(&l->c->list, box(v, x + 10, y + 12, x + 17, y + 27),
                  3.5f * v->u, rgb(ORANGE1, a));
    title.color = text.color = fade(CANVAS_WHITE, a);
    flow(l, v, n->title, &title);
    flow(l, v, n->text, &text);
    add_hit(l, HIT_NOTE + (int32_t)i, r);
    y += height + 20;
  }
}

/* ========================================================================== */
/* the right: the settings of a play.                                         */
/* ========================================================================== */

// lazer's Nub with its middle at `cx`: hollow when off, full when on, and
// glowing under the pointer.
static void draw_nub(loader *l, const view *v, const control *k, float cx,
                     float cy, float alpha, double time) {
  float half = NUB_HEIGHT / 2;
  float w = NUB_WIDTH * tween_at(&k->wide, time);
  float border = fminf(tween_at(&k->border, time), half);
  float glow = tween_at(&k->glow, time);
  float lit = chain_at(k->flash, time);
  civue_color color = mix(rgb(YELLOW, 1), rgb(YELLOW_LIGHTER, 1), glow);
  civue_rect r = box(v, cx - w / 2, cy - half, cx + w / 2, cy + half);
  float radius = half * v->u;

  color = mix(color, lighten(rgb(YELLOW_LIGHTER, 1), 0.5f), lit);

  if (glow > 0) {
    civue_dl_shadow(
      &l->c->list, r, radius, 4 * v->u,
      fade(mix(rgb(YELLOW_DARK, 1), CANVAS_WHITE, lit), 0.1f * glow * alpha));
  }

  civue_dl_rect(&l->c->list, r, (float[4]){radius, radius, radius, radius},
                fade(color, tween_at(&k->fill, time) * alpha),
                fade(color, alpha), border * v->u);
}

// lazer's RevertToDefaultButton with its middle at `x` and `y`.
static void draw_revert(loader *l, const view *v, uint32_t which, float x,
                        float y, float alpha, double time) {
  const control *k = &l->controls[which];
  civue_draw_list *d = &l->c->list;
  float shown = tween_at(&k->revert, time) * alpha;
  float hover = tween_at(&k->revert_hover, time);
  float scale = lerp(1, 1.2f, hover);
  aoku_vec2 at = point(v, x, y);

  if (shown <= 0) {
    return;
  }

  disc(d, at, 7 * scale * v->u,
       fade(mix(shade(0.1f, 0.25f, 1), shade(0.1f, 0.3f, 1), hover), shown),
       (civue_color){}, 0);
  civue_dl_set_turn(d, tween_at(&k->revert_turn, time) * (float)M_PI / 180,
                    (civue_vec2){at.x, at.y});
  canvas_icon(l->c, ICON_UNDO, at,
              8 * scale * tween_at(&k->revert_size, time) * v->u,
              fade(mix(shade(1, 0.8f, 1), shade(0.4f, 0.8f, 1), hover), shown));
  civue_dl_set_turn(d, 0, (civue_vec2){});

  if (k->changed) {
    add_hit(l, HIT_REVERT + (int32_t)which, box(v, x - 7, y - 7, x + 7, y + 7));
  }
}

// how high a setting is in its group: a slider under its name, or a
// checkbox as high as its name is once it flows.
static float item_height(loader *l, const view *v, uint32_t which) {
  if (KINDS[which].slider) {
    return 16 + 5 + NUB_HEIGHT;
  }

  passage name = {.width = 250 - 2 * MARGINS - NUB_WIDTH - 10,
                  .size = 16,
                  .weight = 500,
                  .hit = HIT_NONE};

  return flow(l, v, KINDS[which].label, &name);
}

// a setting in the 250 units from `x`: lazer's SettingsItem, its button back
// to what lazer sets on the left of its name.
static void draw_item(loader *l, const view *v, uint32_t which, float x,
                      float y, float height, float alpha, double time) {
  const control_kind *kind = &KINDS[which];
  control *k = &l->controls[which];
  civue_draw_list *d = &l->c->list;
  float x0 = x + MARGINS;
  float x1 = x + 250 - MARGINS;
  civue_color white = fade(CANVAS_WHITE, alpha);

  if (!kind->slider) {
    passage name = {.x = x0,
                    .y = y,
                    .width = x1 - x0 - NUB_WIDTH - 10,
                    .size = 16,
                    .weight = 500,
                    .color = white,
                    .hit = HIT_NONE};

    flow(l, v, kind->label, &name);
    add_hit(l, HIT_ITEM + (int32_t)which, box(v, x0, y, x1, y + height));
    draw_revert(l, v, which, x + MARGINS / 2, y + height / 2, alpha, time);
    draw_nub(l, v, k, x1 - NUB_WIDTH / 2, y + height / 2, alpha, time);
    return;
  }

  // lazer's RoundedSliderBar: what is before the nub in its colour, what is
  // after in the dark.
  float top = y + 16 + 5;
  float cy = top + NUB_HEIGHT / 2;
  float at = x0 + tween_at(&k->at, time) * (x1 - x0 - NUB_WIDTH);

  say(l, v, kind->label, x0, y, 16, 500, white, 0);
  draw_revert(l, v, which, x + MARGINS / 2, y + 8, alpha, time);
  civue_dl_fill(d, box(v, x0 + 2, cy - 2.5f, at + NUB_WIDTH / 2, cy + 2.5f),
                2.5f * v->u, rgb(YELLOW, alpha));
  civue_dl_fill(d, box(v, at + NUB_WIDTH / 2, cy - 2.5f, x1 - 2, cy + 2.5f),
                2.5f * v->u, fade(shade(0.1f, 0.15f, 1), alpha));
  add_hit(l, HIT_ITEM + (int32_t)which, box(v, x0, top, x1, top + NUB_HEIGHT));
  add_hit(l, HIT_NUB + (int32_t)which,
          box(v, at, top, at + NUB_WIDTH, top + NUB_HEIGHT));
  k->bar_x = x0 * v->u;
  k->bar_width = (x1 - x0) * v->u;
  draw_nub(l, v, k, at + NUB_WIDTH / 2, cy, alpha, time);
}

// lazer's HitEventTimingDistributionGraph, 250 by 50: how late each hit of
// the last play was, and in red where the offset now puts them.
static void draw_graph(loader *l, const view *v, float x, float y, float alpha,
                       double time) {
  static const uint32_t COLORS[3] = {0x66ccff, 0x88b300, 0xffcc22};
  static constexpr float WIDTH = 240;
  static constexpr float HEIGHT = 50 - 13;
  static constexpr uint32_t COUNT = 2 * BINS + 1;
  civue_draw_list *d = &l->c->list;
  float left = x + 5;
  float wide = WIDTH / COUNT;
  float base = y + HEIGHT;
  float along =
    eased(EASE_OUT_QUINT, clampf((float)((time - l->binned) / 300), 0, 1));
  float shift = tween_at(&l->shift, time) * alpha;

  for (uint32_t i = 0; i < COUNT; i++) {
    float bx = left + (float)i * wide;
    float under = 0;
    bool centre = i == BINS;
    float tops[3], bottoms[3];

    for (uint32_t n = 0; n < 4; n++) {
      l->bars[i][n] = lerp(l->bars_from[i][n], l->bars_to[i][n], along);
    }

    if (!l->has[i]) {
      civue_dl_fill(d, box(v, bx, base - LEAST * HEIGHT, bx + wide, base),
                    wide / 2 * v->u, rgb(centre ? 0xffffff : 0x808080, alpha));
      continue;
    }

    for (uint32_t n = 0; n < 3; n++) {
      bottoms[n] = under;
      tops[n] = under + LEAST + l->bars[i][n];
      under += l->bars[i][n];
    }

    // the first of them is over the others.
    for (uint32_t n = 3; n-- > 0;) {
      if (!(l->has[i] & 1 << n)) {
        continue;
      }

      bool lowest = !(l->has[i] & ((1 << n) - 1));
      float tall = (tops[n] - bottoms[n]) * HEIGHT;

      civue_dl_fill(d,
                    box(v, bx, base - tops[n] * HEIGHT, bx + wide,
                        base - bottoms[n] * HEIGHT),
                    fminf(wide, tall) / 2 * v->u,
                    rgb(centre && lowest ? 0xffffff : COLORS[n], alpha));
    }
  }

  // the middle is marked over and under it.
  float mx = left + BINS * wide;

  civue_dl_fill(d, box(v, mx, y - 5, mx + wide, y - 1), wide / 2 * v->u,
                rgb(ROSE, alpha));
  civue_dl_fill(d, box(v, mx, base, mx + wide, base + 4), wide / 2 * v->u,
                rgb(ROSE, alpha));

  if (shift > 0) {
    uint32_t added = d->quads.len;

    for (uint32_t i = 0; i < COUNT; i++) {
      float bx = left + (float)i * wide;
      float tall = (LEAST + l->bars[i][3]) * HEIGHT;

      civue_dl_fill(d, box(v, bx, base - tall, bx + wide, base),
                    fminf(wide, tall) / 2 * v->u, rgb(0xff0000, shift));
    }

    canvas_added_since(l->c, added);
  }

  // lazer's axis: the middle, and five steps on each side of it, fainter
  // the further.
  float cx = left + WIDTH / 2;
  char text[16];

  say(l, v, "0", cx, base + 2, 13, 600, rgb(ROSE, alpha), 0.5f);

  for (int32_t i = 1; i <= 5; i++) {
    float along_axis = (float)i / 5;
    civue_color color = fade(CANVAS_WHITE, alpha * (1 - along_axis * 0.8f));
    double value = i * (BINS / 5) * l->bin_size;

    snprintf(text, sizeof text, "-%.0f", value);
    say(l, v, text, cx - along_axis / 2 * WIDTH, base, 13, 600, color, 0.5f);
    snprintf(text, sizeof text, "+%.0f", value);
    say(l, v, text, cx + along_axis / 2 * WIDTH, base, 13, 600, color, 0.5f);
  }
}

// lazer's SettingsButton that sets the offset from the last play.
static void draw_calibrate(loader *l, const view *v, float x, float y,
                           float alpha, double time) {
  static constexpr float WIDTH = 250 - 2 * MARGINS;
  civue_draw_list *d = &l->c->list;
  bool enabled = can_calibrate(l);
  civue_color base = shade(0.6f, 0.5f, 1);
  civue_rect r = box(v, x, y, x + WIDTH, y + 40);
  uint32_t first = d->quads.len;

  if (enabled != l->calibrate_enabled) {
    l->calibrate_enabled = enabled;
    tween_to(&l->calibrate_on, time, enabled ? 1 : 0, 0, 200, EASE_OUT_QUINT);
  }

  // lazer dims a button that does nothing by half.
  float dim = lerp(0.5f, 1, tween_at(&l->calibrate_on, time));
  float lit = tween_at(&l->calibrate_flash, time);
  civue_color color =
    mix(base, lighten(base, 0.2f), tween_at(&l->calibrate_hover, time));

  civue_dl_fill(d, r, 5 * v->u, fade(darken(color, dim), alpha));
  say(l, v, "Calibrate using last play", x + WIDTH / 2, y + 12, 16, 700,
      fade(darken(CANVAS_WHITE, dim), alpha), 0.5f);

  if (lit > 0) {
    uint32_t added = d->quads.len;

    civue_dl_fill(d, r, 5 * v->u, rgb(0xffffff, 0.5f * lit * dim * alpha));
    canvas_added_since(l->c, added);
  }

  canvas_scale_since(l->c, first, point(v, x + WIDTH / 2, y + 20),
                     tween_at(&l->calibrate_press, time));
  add_hit(l, HIT_CALIBRATE, r);
}

static const char LINK[] =
  "You can also adjust the global offset based off this play.";
static constexpr uint32_t LINK_FROM = 13;
static constexpr uint32_t LINK_TO = 37;

// how high what lazer tells of the last play is, under the offset.
static float reference_height(loader *l, const view *v) {
  if (!l->shown_play) {
    return 0;
  }

  if (!l->enough) {
    passage text = {.width = 250, .size = 16, .weight = 500, .hit = HIT_NONE};

    return 16 + 10 +
           flow(l, v, "Previous play too short to use for calibration", &text);
  }

  passage small = {.width = 250, .size = 12, .weight = 400, .hit = HIT_NONE};
  passage told = {.width = 250, .size = 14, .weight = 400, .hit = HIT_NONE};
  float height = 16 + 10 + 50 + 10 + 14 + 10;

  if (l->calibrate_shown) {
    height += 30 + 10;
  }

  if (l->adjusted[0]) {
    height += flow(l, v, l->adjusted, &told) + 7;
  }

  return height + flow(l, v, LINK, &small);
}

static void draw_reference(loader *l, const view *v, float x, float y,
                           float alpha, double time) {
  civue_color white = fade(CANVAS_WHITE, alpha);
  char text[48];

  if (!l->shown_play) {
    return;
  }

  say(l, v, "Previous play:", x, y, 16, 500, white, 0);
  y += 16 + 10;

  if (!l->enough) {
    passage red = {.x = x,
                   .y = y,
                   .width = 250,
                   .size = 16,
                   .weight = 500,
                   .color = rgb(RED1, alpha),
                   .hit = HIT_NONE};

    flow(l, v, "Previous play too short to use for calibration", &red);
    return;
  }

  draw_graph(l, v, x, y, alpha, time);
  y += 50 + 10;
  snprintf(text, sizeof text, "%.2f ms %s", fabs(l->mean),
           l->mean < 0 ? "early" : "late");
  say(l, v, "Average Hit Error", x, y, 14, 500, white, 0);
  say(l, v, text, x + 250, y, 14, 700, white, 1);
  y += 14 + 10;

  if (l->calibrate_shown) {
    draw_calibrate(l, v, x + MARGINS, y - 5, alpha, time);
    y += 30 + 10;
  }

  if (l->adjusted[0]) {
    passage told = {.x = x,
                    .y = y,
                    .width = 250,
                    .size = 14,
                    .weight = 400,
                    .color = white,
                    .hit = HIT_NONE};

    y += flow(l, v, l->adjusted, &told) + 7;
  }

  passage small = {
    .x = x,
    .y = y,
    .width = 250,
    .size = 12,
    .weight = 400,
    .color = white,
    .other = fade(shade(0.4f, l->link_over ? 0.8f : 0.75f, 1), alpha),
    .from = LINK_FROM,
    .to = LINK_TO,
    .hit = HIT_LINK,
  };

  flow(l, v, LINK, &small);
}

static civue_rect cut(civue_rect a, civue_rect b) {
  civue_rect r = {fmax(a.x0, b.x0), fmax(a.y0, b.y0), fmin(a.x1, b.x1),
                  fmin(a.y1, b.y1)};

  if (r.x1 < r.x0 || r.y1 < r.y0) {
    return (civue_rect){};
  }

  return r;
}

// lazer's SettingsToolboxGroup with its top left at `x` and `y`. returns
// how high it is.
static float draw_group(loader *l, const view *v, uint32_t which, float x,
                        float y, float alpha, double time) {
  group *g = &l->groups[which];
  civue_draw_list *d = &l->c->list;
  float inner = 5 + 10;
  bool any = false;

  for (uint32_t i = 0; i < LOADER_SETTING_COUNT; i++) {
    if (KINDS[i].group != which) {
      continue;
    }

    inner += (any ? 15 : 0) + item_height(l, v, i);
    any = true;

    if (i == LOADER_OFFSET) {
      inner += 10 + reference_height(l, v);
    }
  }

  float height = HEADER + inner * tween_at(&g->open, time);
  civue_rect r = box(v, x, y, x + GROUP_WIDTH, y + height);
  civue_rect content = box(v, x, y + HEADER, x + GROUP_WIDTH, y + height);
  civue_rect port = l->clip;
  float title = lerp(0.7f, 1, tween_at(&g->title, time));
  float hover = tween_at(&g->hover, time);
  float button = (hover - 0.1f) / 0.9f * alpha;

  g->at = cut(r, port);
  add_hit(l, HIT_GROUP + (int32_t)which, r);
  civue_dl_fill(d, r, 5 * v->u, fade(shade(0.1f, 0.2f, 1), hover * alpha));
  say(l, v, GROUPS[which], x + 10, y + (HEADER - 17) / 2, 17, 700,
      fade(darken(CANVAS_WHITE, title), alpha), 0);

  // lazer's button that folds it, there with the pointer.
  if (button > 0) {
    float bx = x + GROUP_WIDTH - 15;
    float by = y + HEADER / 2;
    civue_rect at = box(v, bx - 11.25f, by - 11.25f, bx + 11.25f, by + 11.25f);

    civue_dl_fill(d, at, 5 * 0.75f * v->u,
                  rgb(0xffffff, 0.1f * tween_at(&g->button, time) * button));
    icon(l, v, ICON_LINES, bx, by, 13.5f,
         fade(darken(CANVAS_WHITE, title), button));
    add_hit(l, HIT_EXPAND + (int32_t)which, at);
  }

  civue_dl_push_clip(d, content);
  l->clip = cut(port, content);

  float at = y + HEADER + 5;

  for (uint32_t i = 0; i < LOADER_SETTING_COUNT; i++) {
    if (KINDS[i].group != which) {
      continue;
    }

    float tall = item_height(l, v, i);

    draw_item(l, v, i, x + 10, at, tall, alpha, time);
    at += tall + 15;

    if (i == LOADER_OFFSET) {
      draw_reference(l, v, x + 10, at - 5, alpha, time);
    }
  }

  civue_dl_pop_clip(d);
  l->clip = port;
  return height;
}

static void draw_side(loader *l, const view *v, double time, float dt) {
  civue_draw_list *d = &l->c->list;
  float alpha = tween_at(&l->side, time);
  float x = v->sw - SIDE + SIDE * tween_at(&l->side_x, time);
  float room = fmaxf(v->sh - FOOTER - HOLD, 0);
  float most = fmaxf(l->extent - room, 0);

  l->room = room;

  for (uint32_t i = 0; i < GROUP_COUNT; i++) {
    l->groups[i].at = (civue_rect){};
  }

  if (alpha <= 0) {
    return;
  }

  scroll_step(&l->motion, &l->scroll, &l->scroll_to, most, l->scrolling, dt);

  civue_rect port = box(v, x, 0, x + SIDE, room);
  float y = PADDING - l->scroll;

  civue_dl_push_clip(d, port);
  l->clip = port;
  l->clipped = true;

  for (uint32_t i = 0; i < GROUP_COUNT; i++) {
    y += draw_group(l, v, i, x + PADDING, y, alpha, time) + 20;
  }

  civue_dl_pop_clip(d);
  l->clipped = false;
  l->extent = y - 20 + PADDING + l->scroll;

  // lazer's scroll bar, when there is more than it shows.
  if (most > 0) {
    float length = fmaxf(room * room / l->extent, 30);
    float at = (room - length) * clampf(l->scroll / most, 0, 1);

    civue_dl_fill(d, box(v, x + SIDE - 13, at, x + SIDE - 3, at + length),
                  5 * v->u, rgb(0x888888, 0.5f * alpha));
  }
}

/* ========================================================================== */
/* lazer's back button, in the corner.                                        */
/* ========================================================================== */

static void draw_back(loader *l, const view *v, double time,
                      const loader_place *p) {
  // lazer's TwoLayerButton leans by 5 over its 50.
  static constexpr float LEAN = 0.1f;
  static constexpr float HEIGHT = 50;
  float alpha = tween_at(&l->back_alpha, time);
  float x = tween_at(&l->back_x, time);
  float y = v->sh - HEIGHT;
  float w = tween_at(&l->back_wide, time);
  float hover = tween_at(&l->back_hover, time);
  float lit = tween_at(&l->back_flash, time);
  float split = x + 0.4f * w;

  // its icon follows the beat.
  if (p->beat != l->bounced) {
    l->bounced = p->beat;

    if (p->beat >= 0 && p->length > 0) {
      float to = 1 - 0.1f * fminf(1, 0.4f + p->level);

      l->bounce[0] = (tween){chain_at(l->bounce, time), to, time, 60, EASE_OUT};
      l->bounce[1] = (tween){to, 1, time + 60, p->length * 2, EASE_OUT_QUINT};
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
  shape_shadow(l->c, shade_of_words, LEAN, 0, 4 * v->u, true,
               rgb(0, 0.2f * alpha));
  shape_lean(l->c, words, LEAN, 0, SHAPE_BOTH, rgb(PINK, alpha));
  shape_shadow(l->c, shade_of_mark, LEAN, 0, 4 * v->u, true,
               rgb(0, 0.2f * alpha));
  shape_lean(l->c, mark, LEAN, 0, SHAPE_BOTH,
             fade(mix(rgb(PINK, 1), rgb(PINK_DARK, 1), hover), alpha));
  icon(l, v, ICON_LEFT_CIRCLE, x + 0.2f * w - LEAN * HEIGHT / 2, y + HEIGHT / 2,
       25 * tween_at(&l->back_icon, time) * chain_at(l->bounce, time),
       fade(CANVAS_WHITE, alpha));
  say(l, v, "back", x + 0.7f * w - LEAN * HEIGHT / 2, y + HEIGHT / 2 - 8, 16,
      500, fade(CANVAS_WHITE, alpha), 0.5f);

  if (lit > 0) {
    shape_lean(l->c, box(v, x + w - 170, y, x + w, y + HEIGHT), LEAN, 0,
               SHAPE_BOTH, rgb(0xffffff, 0.5f * lit * alpha));
  }

  if (l->back_shown) {
    add_hit(l, HIT_BACK, box(v, x - 5, y, x + w, y + HEIGHT));
  }
}

/* ========================================================================== */
/* the pointer.                                                               */
/* ========================================================================== */

static int32_t slider_of(int32_t id) {
  if (id >= HIT_ITEM && id < HIT_REVERT) {
    int32_t which = (id - HIT_ITEM) % LOADER_SETTING_COUNT;

    return KINDS[which].slider ? which : -1;
  }

  return -1;
}

static bool turned(bool *was, bool now) {
  if (*was == now) {
    return false;
  }

  *was = now;
  return true;
}

// what is under the pointer lights up, and is heard as it starts to.
static void follow_pointer(loader *l, double time) {
  bool on = live(l);
  int32_t over = on ? hit_at(l, l->pointer) : HIT_NONE;

  // what is dragged keeps the pointer.
  if (l->drag >= 0) {
    over = HIT_ITEM + l->drag;
  }

  l->over = over;

  for (uint32_t i = 0; i < LOADER_SETTING_COUNT; i++) {
    control *k = &l->controls[i];
    bool here = over == HIT_ITEM + (int32_t)i || over == HIT_NUB + (int32_t)i;

    if (turned(&k->over, here) && here) {
      l->sounds |= LOADER_SOUND_HOVER;
    }

    glow_nub(k, here, time);

    if (turned(&k->revert_over, over == HIT_REVERT + (int32_t)i)) {
      bool now = k->revert_over;

      tween_to(&k->revert_hover, time, now ? 1 : 0, 0, now ? 300 : 100,
               EASE_OUT_QUINT);
      tween_to(&k->revert_turn, time, now ? -40 : 0, 0, now ? 500 : 100,
               EASE_OUT_QUINT);
      l->sounds |= now ? LOADER_SOUND_HOVER : 0;
    }
  }

  for (uint32_t i = 0; i < GROUP_COUNT; i++) {
    group *g = &l->groups[i];
    bool inside = on && l->pointer.x >= g->at.x0 && l->pointer.x < g->at.x1 &&
                  l->pointer.y >= g->at.y0 && l->pointer.y < g->at.y1;
    bool held = l->drag >= 0 && KINDS[l->drag].group == i;

    if (turned(&g->inside, inside)) {
      tween_to(&g->hover, time, inside ? 1 : 0.1f, 0, 500, EASE_OUT_QUINT);
    }

    // one that is folded opens under the pointer.
    if (turned(&g->opened, g->expanded || inside || held)) {
      tween_to(&g->open, time, g->opened ? 1 : 0, 0, 250, EASE_OUT_QUINT);
    }

    if (turned(&g->button_over, over == HIT_EXPAND + (int32_t)i)) {
      tween_to(&g->button, time, g->button_over ? 1 : 0, 0, 500,
               EASE_OUT_QUINT);
      l->sounds |= g->button_over ? LOADER_SOUND_HOVER : 0;
    }
  }

  for (uint32_t i = 0; i < l->nnotes; i++) {
    if (turned(&l->note_over[i], over == HIT_NOTE + (int32_t)i)) {
      tween_to(&l->note_hover[i], time, l->note_over[i] ? 1 : 0.1f, 0, 500,
               EASE_OUT_QUINT);
    }
  }

  if (turned(&l->calibrate_over, over == HIT_CALIBRATE)) {
    tween_to(&l->calibrate_hover, time, l->calibrate_over ? 1 : 0, 0, 300,
             EASE_OUT_QUINT);
    l->sounds |= l->calibrate_over ? LOADER_SOUND_HOVER : 0;
  }

  if (turned(&l->link_over, over == HIT_LINK) && l->link_over) {
    l->sounds |= LOADER_SOUND_HOVER;
  }

  if (turned(&l->mods_over, over == HIT_MODS)) {
    tween_to(&l->mods_apart, time, l->mods_over ? 1 : 0, 0, 500,
             EASE_OUT_QUINT);
  }

  // lazer's TwoLayerButton grows under the pointer, and springs as it does.
  if (turned(&l->back_over, over == HIT_BACK)) {
    bool now = l->back_over;
    ease kind = now ? EASE_OUT_ELASTIC : EASE_OUT;

    tween_to(&l->back_wide, time, now ? 140 : 100, 0, 600, kind);
    tween_to(&l->back_icon, time, now ? 1.1f : 1, 0, 600, kind);
    tween_to(&l->back_hover, time, now ? 1 : 0, 0, now ? 300 : 600,
             now ? EASE_OUT_QUINT : EASE_OUT);
    l->sounds |= now ? LOADER_SOUND_HOVER : 0;
  }
}

// a slider goes where the pointer drags it: from where its nub was when
// the nub was taken, to under the pointer otherwise.
static void slide(loader *l, uint32_t which, bool relative, double time) {
  const control_kind *kind = &KINDS[which];
  const control *k = &l->controls[which];
  float usable = k->bar_width - NUB_WIDTH * l->v.u;

  if (usable <= 0) {
    return;
  }

  double at = relative
                ? l->drag_from + (l->pointer.x - l->press_at.x) / usable
                : (l->pointer.x - k->bar_x - NUB_WIDTH / 2 * l->v.u) / usable;

  at = fmin(fmax(at, 0), 1);
  set_value(l, which, kind->min + at * (kind->max - kind->min), time, true);
}

// what a click does.
static void activate(loader *l, int32_t id, double time) {
  if (id >= HIT_EXPAND && id < HIT_ITEM) {
    group *g = &l->groups[id - HIT_EXPAND];

    g->expanded = !g->expanded;
    tween_to(&g->title, time, g->expanded ? 1 : 0, 0, 200, EASE_OUT_QUINT);
    l->sounds |= LOADER_SOUND_SELECT;
    return;
  }

  if (id >= HIT_ITEM && id < HIT_NUB) {
    uint32_t which = (uint32_t)(id - HIT_ITEM);

    if (KINDS[which].slider) {
      slide(l, which, false, time);
      l->sounds |= LOADER_SOUND_SELECT;
    }
    else {
      set_value(l, which, l->controls[which].value == 0, time, true);
    }

    return;
  }

  // lazer's nub goes back to what lazer sets when clicked twice.
  if (id >= HIT_NUB && id < HIT_REVERT) {
    uint32_t which = (uint32_t)(id - HIT_NUB);
    control *k = &l->controls[which];

    if (time - k->clicked < 250) {
      set_value(l, which, KINDS[which].initial, time, true);
      k->clicked = -INFINITY;
    }
    else {
      k->clicked = time;
    }

    return;
  }

  if (id >= HIT_REVERT && id < HIT_CALIBRATE) {
    uint32_t which = (uint32_t)(id - HIT_REVERT);

    set_value(l, which, KINDS[which].initial, time, false);
    l->sounds |= LOADER_SOUND_SELECT;
    return;
  }

  switch (id) {
    case HIT_CALIBRATE:
      if (!can_calibrate(l)) {
        l->sounds |= LOADER_SOUND_DISABLED;
        break;
      }

      set_value(l, LOADER_OFFSET, suggested(l), time, false);
      l->applied = true;
      l->calibrate_flash = (tween){1, 0, time, 500, EASE_OUT_QUINT};
      l->sounds |= LOADER_SOUND_SELECT;
      break;

    // lazer opens its settings there, which aoku has none of.
    case HIT_LINK:
      l->sounds |= LOADER_SOUND_DISABLED;
      break;

    case HIT_BACK:
      l->back_flash = (tween){1, 0, time, 500, EASE_OUT_QUINT};
      l->sounds |= LOADER_SOUND_SELECT;
      loader_back(l, time);
      break;

    default:
      break;
  }
}

static bool in_side(int32_t id) {
  return id >= HIT_GROUP && id <= HIT_LINK;
}

bool loader_event(loader *l, const cirface_event *e, double time) {
  const view *v = &l->v;

  l->touched = time;

  if (e->kind == CIRFACE_EVENT_POINTER ||
      e->kind == CIRFACE_EVENT_BUTTON_DOWN ||
      e->kind == CIRFACE_EVENT_BUTTON_UP) {
    l->pointer = (aoku_vec2){e->x, e->y};
  }

  if (!live(l)) {
    return false;
  }

  switch (e->kind) {
    case CIRFACE_EVENT_POINTER: {
      float dx = l->pointer.x - l->press_at.x;
      float dy = l->pointer.y - l->press_at.y;

      // osu!framework drags a slider when the move is more along it than
      // across, and what scrolls otherwise.
      if (l->pressed != HIT_NONE && !l->moved &&
          dx * dx + dy * dy > DRAG * DRAG) {
        int32_t which = slider_of(l->pressed);

        l->moved = true;

        if (which >= 0 && fabsf(dx) > fabsf(dy)) {
          l->drag = which;
        }
        else if (in_side(l->pressed)) {
          l->scrolling = true;
          l->scroll_from = l->scroll;
        }
      }

      if (l->drag >= 0) {
        slide(l, (uint32_t)l->drag, l->relative, time);
      }

      if (l->scrolling) {
        float most = fmaxf(l->extent - l->room, 0);
        float to = l->scroll_from - dy / v->u;

        scroll_follow(&l->motion, l->pointer.y / v->u, time);
        l->scroll = l->scroll_to = scroll_dragged(&l->motion, to, most);
      }

      return false;
    }

    case CIRFACE_EVENT_BUTTON_DOWN: {
      int32_t id = hit_at(l, l->pointer);

      if (e->button != 0 || id == HIT_NONE || id == HIT_MODS) {
        return false;
      }

      l->pressed = id;
      l->press_at = l->pointer;
      l->moved = false;
      l->relative = id >= HIT_NUB && id < HIT_REVERT;

      if (in_side(id)) {
        scroll_grab(&l->motion, l->scroll, &l->scroll_to, l->pointer.y / v->u,
                    time);
      }

      if (slider_of(id) >= 0) {
        l->drag_from = tween_at(&l->controls[slider_of(id)].at, time);
      }

      if (id == HIT_CALIBRATE) {
        tween_to(&l->calibrate_press, time, 0.9f, 0, 4000, EASE_OUT_QUINT);
      }

      return true;
    }

    case CIRFACE_EVENT_BUTTON_UP: {
      int32_t id = l->pressed;
      bool dragged = l->drag >= 0 || l->scrolling;

      if (e->button != 0 || id == HIT_NONE) {
        return false;
      }

      if (l->scrolling) {
        scroll_fling(&l->motion, l->scroll, &l->scroll_to,
                     fmaxf(l->extent - l->room, 0), time);
      }

      l->pressed = HIT_NONE;
      l->drag = -1;
      l->scrolling = false;

      if (id == HIT_CALIBRATE) {
        tween_to(&l->calibrate_press, time, 1, 0, 1000, EASE_OUT_ELASTIC);
      }

      if (!dragged && hit_at(l, l->pointer) == id) {
        activate(l, id, time);
      }

      return true;
    }

    case CIRFACE_EVENT_SCROLL: {
      float x = v->w - SIDE * v->u;

      if (l->pointer.x < x || l->pointer.y < v->top ||
          l->pointer.y >= v->top + l->room * v->u ||
          tween_at(&l->side, time) <= 0) {
        return false;
      }

      scroll_wheel(&l->motion, &l->scroll_to, fmaxf(l->extent - l->room, 0),
                   scroll_lines(l->c, e->dy), e->precise);
      return true;
    }

    case CIRFACE_EVENT_KEY_DOWN: {
      int32_t which = slider_of(l->over);
      bool left = e->key == CIRFACE_KEY_LEFT;

      // osu!framework's SliderBar: the arrows move the one under the
      // pointer.
      if (which < 0 || (!left && e->key != CIRFACE_KEY_RIGHT)) {
        return false;
      }

      const control_kind *kind = &KINDS[which];
      double step =
        kind->key_step > 0 ? kind->key_step : (kind->max - kind->min) / 20;

      set_value(l, (uint32_t)which,
                l->controls[which].value + (left ? -step : step), time, true);
      return true;
    }

    default:
      return false;
  }
}

/* ========================================================================== */
/* lazer's tooltip.                                                           */
/* ========================================================================== */

// what the pointer can rest on for one: a slider, for what it is at, and a
// button back to what lazer sets.
static int32_t tip_target(const loader *l) {
  if (l->pressed != HIT_NONE) {
    return HIT_NONE;
  }

  if (slider_of(l->over) >= 0) {
    return HIT_ITEM + slider_of(l->over);
  }

  return l->over >= HIT_REVERT && l->over < HIT_CALIBRATE ? l->over : HIT_NONE;
}

static void tip_text(const loader *l, int32_t id, char *out, size_t size) {
  char number[32];

  if (id >= HIT_REVERT) {
    snprintf(out, size, "revert to default");
    return;
  }

  uint32_t which = (uint32_t)(id - HIT_ITEM);
  double value = l->controls[which].value;

  if (KINDS[which].percent) {
    standard(number, sizeof number, value * 100, 0);
    snprintf(out, size, "%s%%", number);
    return;
  }

  // lazer's GetOffsetExplanatoryText.
  standard(number, sizeof number, value, 1);

  if (!strcmp(number, "0")) {
    snprintf(out, size, "0 ms");
    return;
  }

  snprintf(out, size, "%s ms %s", number,
           value > 0 ? "(hit objects appear earlier)"
                     : "(hit objects appear later)");
}

// lazer's TooltipContainer: shown once the pointer stayed 220 ms within 20
// of where it stopped, and going 150 ms after it left.
static void follow_tip(loader *l, double time) {
  int32_t target = tip_target(l);

  if (target != l->tip_of) {
    l->tip_of = target;
    l->tip_since = time;
    l->tip_still = l->pointer;

    if (l->tip_shown && target == HIT_NONE) {
      l->tip_shown = false;
      tween_to(&l->tip_alpha, time, 0, 150, 300, EASE_OUT_QUINT);
    }
    else if (l->tip_shown) {
      l->tip_last = target;
    }
  }

  if (target == HIT_NONE || l->tip_shown) {
    return;
  }

  float dx = (l->pointer.x - l->tip_still.x) / l->v.u;
  float dy = (l->pointer.y - l->tip_still.y) / l->v.u;

  if (dx * dx + dy * dy > 20 * 20) {
    l->tip_still = l->pointer;
    l->tip_since = time;
  }

  if (time - l->tip_since >= 220) {
    l->tip_shown = true;
    l->tip_last = target;
    tween_to(&l->tip_alpha, time, 1, 0, 300, EASE_OUT_QUINT);
  }
}

// under and right of the pointer, above it when there is no room under.
static void draw_tip(loader *l, const view *v, double time) {
  static constexpr float RADIUS = 14;
  float alpha = tween_at(&l->tip_alpha, time);
  char text[96];

  if (alpha <= 0 || l->tip_last == HIT_NONE) {
    return;
  }

  tip_text(l, l->tip_last, text, sizeof text);

  float w = measure(l, v, text, 16, 400) + 10;
  float h = 16 + 10;
  float cx = l->pointer.x / v->u;
  float cy = (l->pointer.y - v->top) / v->u;
  float x = fminf(cx + RADIUS * 0.7071f, v->sw - w - 5);
  float across = fmaxf(0, x - cx);
  float down = sqrtf(fmaxf(0, RADIUS * RADIUS - across * across));
  float y = cy + RADIUS * 0.7071f > v->sh - h - 5 ? cy - down - h : cy + down;
  civue_rect r = box(v, x, y, x + w, y + h);

  civue_dl_shadow(&l->c->list, r, 5 * v->u, 5 * v->u, rgb(0, 0.25f * alpha));
  civue_dl_fill(&l->c->list, r, 5 * v->u, rgb(0x333333, 0.9f * alpha));
  say(l, v, text, x + 5, y + 5, 16, 400, fade(CANVAS_WHITE, alpha), 0);
}

/* ========================================================================== */
/* every frame, and the rest.                                                 */
/* ========================================================================== */

void loader_draw(loader *l, double time, const loader_place *p) {
  view v = view_of(l, p->top);
  float dt = l->drawn > 0 ? clampf((float)(time - l->drawn), 0, 100) : 0;

  l->v = v;
  l->drawn = time;
  l->nhits_at = 0;

  if (!l->opened_once) {
    return;
  }

  advance(l, time, p);

  // the dark a quick retry starts from, under everything of the screen.
  float black = tween_at(&l->black, time);

  if (black > 0) {
    civue_dl_fill(&l->c->list, (civue_rect){0, 0, v.w, v.h}, 0, rgb(0, black));
  }

  draw_middle(l, &v, time, p);
  draw_notes(l, &v, time);
  draw_side(l, &v, time, dt);
  draw_back(l, &v, time, p);
  follow_pointer(l, time);
  follow_tip(l, time);
  draw_tip(l, &v, time);
}

bool loader_shown(const loader *l, double time) {
  return l->opened_once && time < l->out_at + CONTENT_OUT * 2;
}

aoku_vec2 loader_facade(const loader *l) {
  return l->facade;
}

bool loader_tracks(const loader *l) {
  return live(l);
}

bool loader_previews(const loader *l) {
  bool held = l->drag >= 0 && KINDS[l->drag].group == GROUP_VISUAL;

  return live(l) && (l->groups[GROUP_VISUAL].inside || held || l->quick);
}

void loader_filters(const loader *l, double time, float *low_pass,
                    float *high_pass) {
  float low = tween_at(&l->low, time);

  *low_pass = low >= CUTOFF_MAX ? INFINITY : low;
  *high_pass = tween_at(&l->high, time);
}

bool loader_asked(loader *l, loader_request *out) {
  if (!l->nasks) {
    return false;
  }

  *out = l->asks[0];
  memmove(l->asks, l->asks + 1, --l->nasks * sizeof *l->asks);
  return true;
}

uint32_t loader_sounds(loader *l, float *notch_rate) {
  uint32_t sounds = l->sounds;

  l->sounds = 0;
  *notch_rate = l->notch_rate;
  return sounds;
}

loader *loader_new(canvas *c, mod_select *icons) {
  loader *l = calloc(1, sizeof *l);

  if (!l) {
    return nullptr;
  }

  l->c = c;
  l->icons = icons;
  l->over = l->pressed = HIT_NONE;
  l->tip_of = l->tip_last = HIT_NONE;
  l->drag = -1;
  l->stars = NAN;
  l->out_at = INFINITY;
  l->push_at = NAN;
  l->back_at = INFINITY;
  l->freed_at = -INFINITY;
  l->turned_at = l->bounced = INT64_MIN;
  tween_set(&l->back_x, -70);
  tween_set(&l->back_wide, 100);
  tween_set(&l->back_icon, 1);
  tween_set(&l->bounce[0], 1);
  tween_set(&l->calibrate_press, 1);
  tween_set(&l->grown, 1);
  tween_set(&l->low, CUTOFF_MAX);

  for (uint32_t i = 0; i < GROUP_COUNT; i++) {
    group *g = &l->groups[i];

    g->expanded = g->opened = true;
    tween_set(&g->open, 1);
    tween_set(&g->hover, 0.1f);
    tween_set(&g->title, 1);
  }

  for (uint32_t i = 0; i < countof(l->note_hover); i++) {
    tween_set(&l->note_hover[i], 0.1f);
  }

  for (uint32_t i = 0; i < LOADER_SETTING_COUNT; i++) {
    l->controls[i].clicked = -INFINITY;
    loader_set(l, (loader_setting)i, KINDS[i].initial);
  }

  return l;
}

void loader_free(loader *l) {
  if (!l) {
    return;
  }

  free(l->hits);
  free(l);
}

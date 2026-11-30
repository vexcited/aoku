#include "scene.h"

#include "gpu.h"
#include "shapes.h"
#include "tween.h"

#include <float.h>
#include <math.h>
#include <stdcountof.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// how long what was hit takes to fade, and what was missed.
static constexpr double HIT_FADE = 240;
static constexpr double MISS_FADE = 100;
static constexpr double POPUP_LIFE = 600;
// how many times its size an approach circle starts at.
static constexpr float APPROACH_SCALE = 4;
// how much of the height of the surface the playfield takes, and how much
// of it the playfield is moved down by.
static constexpr float FIELD_SHARE = 0.8f;
static constexpr float SHIFT = 0.02f;

static constexpr civue_color WHITE = CANVAS_WHITE;

// the colors of combos when the map names none, lazer's.
static const uint32_t DEFAULT_COLORS[] = {0xffc000, 0x00ca00, 0x127cff,
                                          0xf21839};
// synesthesia's colors, lazer's for each beat divisor: 1, 2, 4, 8, 16, 3, 6,
// 12, then 5, 7 and 9, then any other.
static const uint32_t TONES[] = {0xffffff, 0xed1121, 0x66ccff, 0xffcc22,
                                 0x6644cc, 0x8866ee, 0xeeaa00, 0xcc6600,
                                 0xb3d944, 0xff0000};
// how long lazer's fail animation is.
static constexpr double FALL = 2500;

// how long a tick of a slider takes to show and to go, and a frame of what
// osu! drew sixty times a second.
static constexpr double TICK_FADE = 150;
static constexpr double FRAME = 1000.0 / 60;

// the body of a slider, drawn again only as it snakes.
typedef struct {
  civue_texture texture;
  // id<MTLTexture>, what it is drawn into.
  void *target;
  uint32_t width, height;
  // where it goes in the playfield, osu! pixels, and where its texture
  // starts from the head of the slider.
  float x, y, w, h;
  aoku_vec2 lo;
  // how much of the path is drawn, from 0 to 1.
  double from, to;
  // too big to be drawn.
  bool failed;
  // where its ball last headed, radians.
  float heading;
} body;

// what lazer's LegacyMainCirclePiece draws.
typedef struct {
  skin_texture circle, overlay;
} piece_look;

// the images of the skin the scene draws with, found once.
typedef struct {
  // the skin is one of osu!'s, drawn the way lazer draws those.
  bool on;
  piece_look circle, head, end;
  skin_font digits;
  bool has_digits, overlay_above;
  skin_texture approach;
  skin_texture ball[32], ball_nd, ball_spec;
  uint32_t nball;
  civue_color ball_color;
  bool ball_tints;
  skin_texture follow[32];
  uint32_t nfollow;
  // what lazer strews between two objects of a combo, and how long a frame
  // of it lasts.
  skin_texture points[32];
  uint32_t npoints;
  double points_frame;
  // milliseconds a frame of the circle around the ball lasts.
  double follow_frame;
  skin_texture arrow, tick;
  bool arrow_classic;
  // a spinner as osu! first drew them, or as it did later.
  bool spinner_old, spinner_approaches, spinner_blinks;
  skin_texture spinner_background, spinner_circle, spinner_metre;
  skin_texture spinner_approach, spinner_glow, spinner_bottom, spinner_top;
  skin_texture spinner_middle, spinner_middle2, spinner_rpm, spinner_spin;
  skin_texture spinner_clear;
  civue_color spinner_tint;
  skin_font score;
  bool has_score;
  // a miss, a 50 and a 100.
  skin_texture hits[3];
  skin_texture trail;
  bool trail_disjoint, trail_centred, trail_turns;
} look;

// a node of a slider once judged: when, and 1 hit or 2 missed.
typedef struct {
  double time;
  uint8_t state;
} mark;

// the circle around the ball of a slider.
typedef struct {
  bool used;
  uint32_t object;
  // the last time the play said the slider was followed or let go.
  double seen;
  tween scale, alpha;
} follow;

// how fast a spinner was turned lately.
typedef struct {
  uint32_t object;
  double times[512], turned[512];
  uint32_t first, count;
  double last;
  float rate;
} spins;

typedef struct {
  aoku_judgement j;
} popup;

// a bubble of bubbles, where something was judged.
typedef struct {
  aoku_vec2 at;
  double time;
  civue_color color;
  float grow;
  bool hit;
} bubble;

// lazer's CursorTrail keeps this many parts, the oldest given up first.
static constexpr uint32_t TRAIL_PARTS = 2048;

// where a part is, when it was left and what a press grew of the pointer
// then.
typedef struct {
  aoku_vec2 at;
  double time;
  float grown;
} trail_part;

// lazer's CursorTrail, its parts in pixels of the surface: where the pointer
// was last seen and whether it moved since the trail began, where the last
// part was left, the time of its own clock and when a disjoint trail last
// added a part.
typedef struct {
  trail_part parts[TRAIL_PARTS];
  uint32_t next, count;
  aoku_vec2 seen, last;
  bool begun, moved;
  double time, added;
} trail;

// how a skin of lazer leaves its trail: the image of a part and how many
// pixels of the surface a pixel of it is, a part each `interval` of the
// width of one as the pointer goes, each fading for `fade` milliseconds to
// the power of `exponent`, at `alpha`, added to what is under when `added`.
// a disjoint trail leaves one where the pointer is 60 times a second, its
// top left there unless `centred`. `avoids` leaves none in the last
// interval before the pointer, and the parts of one that `turns` turn as
// the pointer turns.
typedef struct {
  const skin_texture *image;
  float k, interval, alpha, exponent;
  double fade;
  bool added, disjoint, centred, avoids, turns;
} trail_style;

struct scene {
  canvas *c;
  civue_draw_list body_list;
  scene_settings set;

  const aoku_beatmap *map;
  // map is rebuilt before the next load, so the bodies keep their own count.
  body *bodies;
  uint32_t nbodies;
  look look;
  // gpu_paths, which draws the bodies.
  void *paths;
  hud *hud;
  // how much the circles of a skin flash with the beat of a kiai.
  float kiai;
  // one for each node of each slider.
  mark *marks;
  follow follows[8];
  uint32_t nfollows;
  spins spins;

  // the spinner last turned: when it first was, and the bonus it last gave.
  struct {
    uint32_t object;
    bool turned, most;
    double first, bonus_time;
    uint32_t bonus;
  } spun;

  // the one of the pointer of the play, and the one of the local cursor of
  // the resume overlay, in the time of the overlay.
  trail play_trail, local_trail;
  // lazer's own part of a trail, for the skins that are not legacy.
  skin_texture plain_trail;
  // what a press grew of the pointer of the play, and the keys it saw held.
  tween cursor_expand;
  uint32_t cursor_keys;
  // the first object that may still show.
  uint32_t first;

  // the playfield in the surface: pixels an osu! pixel, and its top left.
  uint32_t width, height;
  float k, ox, oy;

  popup popups[64];
  uint32_t npopups;

  // what the mods of the play show, kept from a frame to the next. barrel
  // roll turns the playfield by `roll` radians and shows it `view` times
  // its size, and so does a play failing.
  double last;
  float roll, view;
  // synesthesia's color of each object.
  uint8_t *tones;
  // no scope's pointer, and bloom's.
  float cursor_alpha, cursor_grow;
  // flashlight's light, in the playfield, and its size.
  aoku_vec2 light;
  aoku_vec2 light_cursor;
  tween light_size;
  float light_target;
  bool light_resting;
  // blinds' closing, from the health.
  tween closed;
  double closed_health;
  canvas_image blinds;
  bubble bubbles[128];
  uint32_t nbubbles;
  // a failing play, the time of the map it failed at, and how much of its
  // objects shows.
  bool failing;
  double fail_time;
  float shown;
};

/* ========================================================================== */
/* drawing helpers. everything is in pixels of the surface.                   */
/* ========================================================================== */

static bool mod(const scene *s, aoku_mod m) {
  return s->map->mods.on & AOKU_MOD_BIT(m);
}

static float value(const scene *s, aoku_mod m, uint8_t setting) {
  return (float)s->map->mods.values[m][setting];
}

// the playfield turns about its middle, and grows or shrinks there.
static inline aoku_vec2 to_screen(const scene *s, aoku_vec2 at) {
  float x = (at.x - AOKU_FIELD_WIDTH / 2) * s->view;
  float y = (at.y - AOKU_FIELD_HEIGHT / 2) * s->view;
  float c = cosf(s->roll);
  float n = sinf(s->roll);

  return (aoku_vec2){s->ox + (AOKU_FIELD_WIDTH / 2 + x * c - y * n) * s->k,
                     s->oy + (AOKU_FIELD_HEIGHT / 2 + x * n + y * c) * s->k};
}

aoku_vec2 scene_to_screen(const scene *s, aoku_vec2 at) {
  return to_screen(s, at);
}

scene_box scene_box_of(const scene *s) {
  return (scene_box){s->ox, s->oy - (float)s->height * SHIFT, s->k};
}

aoku_vec2 scene_to_field(const scene *s, float x, float y) {
  float dx = (x - s->ox) / s->k - AOKU_FIELD_WIDTH / 2;
  float dy = (y - s->oy) / s->k - AOKU_FIELD_HEIGHT / 2;
  float c = cosf(-s->roll);
  float n = sinf(-s->roll);

  return (aoku_vec2){AOKU_FIELD_WIDTH / 2 + (dx * c - dy * n) / s->view,
                     AOKU_FIELD_HEIGHT / 2 + (dx * n + dy * c) / s->view};
}

// pixels of the surface an osu! pixel of an object is.
static inline float pixels(const scene *s) {
  return s->k * s->view;
}

// the colors combos go through: the beatmap's when the player wants them,
// else the skin's, else lazer's.
static const uint32_t *palette(const scene *s, uint32_t *count) {
  const skin *sk = s->set.skin;

  if (s->map->mods.on & AOKU_MOD_BIT(AOKU_MOD_SY)) {
    *count = countof(TONES);
    return TONES;
  }

  if (s->set.map_colors && s->map->ncolors) {
    *count = s->map->ncolors;
    return s->map->colors;
  }

  if (sk && sk->ncolors) {
    *count = sk->ncolors;
    return sk->colors;
  }

  *count = countof(DEFAULT_COLORS);
  return DEFAULT_COLORS;
}

static uint32_t combo_index(const scene *s, const aoku_object *o) {
  uint32_t count;

  palette(s, &count);

  if (s->tones) {
    return s->tones[o - s->map->objects];
  }

  return o->color % count;
}

// lazer's HSPAColour: `c` as bright to the eye as `p`, its hue and how
// vivid it is kept.
static civue_color brightened(civue_color c, float p) {
  static const float WEIGHTS[3] = {0.299f, 0.587f, 0.114f};
  // the channel that is most, the one between and the one that is least,
  // for each sixth of the wheel of hues.
  static const uint8_t ORDER[6][3] = {
    {0, 1, 2}, {1, 0, 2}, {1, 2, 0}, {2, 1, 0}, {2, 0, 1}, {0, 2, 1},
  };
  float out[3];
  float h = 0;
  float vivid = 0;

  if (c.r == c.g && c.r == c.b) {
    h = 0;
  }
  else if (c.r >= c.g && c.r >= c.b) {
    h = c.b >= c.g ? 1 - (c.b - c.g) / (c.r - c.g) / 6
                   : (c.g - c.b) / (c.r - c.b) / 6;
    vivid = 1 - fminf(c.g, c.b) / c.r;
  }
  else if (c.g >= c.r && c.g >= c.b) {
    h = c.r >= c.b ? 2.0f / 6 - (c.r - c.b) / (c.g - c.b) / 6
                   : 2.0f / 6 + (c.b - c.r) / (c.g - c.r) / 6;
    vivid = 1 - fminf(c.r, c.b) / c.g;
  }
  else {
    h = c.g >= c.r ? 4.0f / 6 - (c.g - c.r) / (c.b - c.r) / 6
                   : 4.0f / 6 + (c.r - c.g) / (c.b - c.g) / 6;
    vivid = 1 - fminf(c.r, c.g) / c.b;
  }

  uint32_t sixth = h < 1 ? (uint32_t)(h * 6) : 5;
  const uint8_t *o = ORDER[sixth];
  // how far into its sixth, counted back in every other one.
  float along = sixth % 2 ? (float)(sixth + 1) - h * 6 : h * 6 - (float)sixth;
  float least = 1 - vivid;

  if (least > 0) {
    float part = 1 + along * (1 / least - 1);

    out[o[2]] = p / sqrtf(WEIGHTS[o[0]] / least / least +
                          WEIGHTS[o[1]] * part * part + WEIGHTS[o[2]]);
    out[o[0]] = out[o[2]] / least;
    out[o[1]] = out[o[2]] + along * (out[o[0]] - out[o[2]]);
  }
  else {
    out[o[0]] = sqrtf(p * p / (WEIGHTS[o[0]] + WEIGHTS[o[1]] * along * along));
    out[o[1]] = out[o[0]] * along;
    out[o[2]] = 0;
  }

  return (civue_color){clampf(out[0], 0, 1), clampf(out[1], 0, 1),
                       clampf(out[2], 0, 1), c.a};
}

static float to_linear(float x) {
  return x <= 0.04045f ? x / 12.92f : powf((x + 0.055f) / 1.055f, 2.4f);
}

static float to_srgb(float x) {
  return x <= 0.0031308f ? x * 12.92f : 1.055f * powf(x, 1 / 2.4f) - 0.055f;
}

static civue_color combo_color(const scene *s, const aoku_object *o) {
  uint32_t count;
  const uint32_t *colors = palette(s, &count);
  civue_color color = rgb(colors[combo_index(s, o) % count], 1);
  float by = fabsf(s->set.normalise);

  // lazer's ComboColourNormalisationAmount: that much of the way to the
  // color as bright as 0.6, mixed in linear light.
  if (by > 0) {
    civue_color even = brightened(color, 0.6f);

    color = (civue_color){
      to_srgb(lerp(to_linear(color.r), to_linear(even.r), by)),
      to_srgb(lerp(to_linear(color.g), to_linear(even.g), by)),
      to_srgb(lerp(to_linear(color.b), to_linear(even.b), by)),
      1,
    };
  }

  return color;
}

// pixels of the surface a pixel of the skin is, for what is sized with the
// circles: a circle of the skin is 128 of its pixels across.
static float skin_scale(const scene *s) {
  return s->map->radius / 64 * pixels(s);
}

// the tempo at `time`, as lazer's TimingPointAt: the first one when before
// all of them, nullptr when the beatmap has none.
static const aoku_timing *tempo_at(const aoku_beatmap *b, double time) {
  const aoku_timing *red = nullptr;

  for (uint32_t i = 0; i < b->ntimings; i++) {
    if (!b->timings[i].uninherited) {
      continue;
    }

    if (red && b->timings[i].time > time) {
      break;
    }

    red = &b->timings[i];
  }

  return red;
}

// how much the circles of a skin of osu! flash at `time`, lazer's
// LegacyKiaiFlashingDrawable: lit on each beat of a kiai, gone by the next.
static float kiai_flash(const aoku_beatmap *b, double time) {
  const aoku_timing *red = tempo_at(b, time);

  if (!red || red->beat_length <= 0) {
    return 0;
  }

  double since = fmod(time - red->time, red->beat_length);

  since += since < 0 ? red->beat_length : 0;

  if (!aoku_timing_at(b, time - since)->kiai) {
    return 0;
  }

  double length = fmax(80, red->beat_length - 80);

  return since < length
           ? 0.3f * (1 - eased(EASE_OUT_SINE, (float)(since / length)))
           : 0;
}

// synesthesia's color of a time: lazer's of the beat divisor it is closest
// to, among those its editor offers.
static uint8_t tone(const aoku_beatmap *b, double time) {
  static const int32_t DIVISORS[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 12, 16};
  aoku_timing none = {.beat_length = 1000};
  const aoku_timing *red = tempo_at(b, time);

  red = red ? red : &none;

  if (time < 0) {
    time += ceil(-time / red->beat_length) * red->beat_length;
  }

  int32_t closest = 0;
  double best = DBL_MAX;

  for (uint32_t i = 0; i < countof(DIVISORS); i++) {
    double length = red->beat_length / DIVISORS[i];
    double beats = (fmax(time, 0) - red->time) / length;
    double snapped = red->time + (int32_t)round(beats) * length;

    snapped += snapped >= 0 ? 0 : length;

    if (best - fabs(time - snapped) > 1e-7) {
      closest = DIVISORS[i];
      best = fabs(time - snapped);
    }
  }

  switch (closest) {
    case 1:
      return 0;

    case 2:
      return 1;

    case 4:
      return 2;

    case 8:
      return 3;

    case 16:
      return 4;

    case 3:
      return 5;

    case 6:
      return 6;

    case 12:
      return 7;

    case 5:
    case 7:
    case 9:
      return 8;

    default:
      return 9;
  }
}

/* ========================================================================== */
/* the skin, as the scene draws it.                                           */
/* ========================================================================== */

static inline bool has(const skin_texture *t) {
  return t->image.texture != 0;
}

static skin_texture image(skin *sk, const char *name, skin_from from) {
  const skin_texture *t = skin_image(sk, name, from);

  return t ? *t : (skin_texture){};
}

// lazer's LegacyMainCirclePiece: the images named after `prefix` when the
// skin that has hitcircle has them, those of a circle otherwise.
static piece_look piece_of(skin *sk, const char *prefix) {
  skin_from provider =
    skin_image(sk, "hitcircle", SKIN_OWN) ? SKIN_OWN : SKIN_CLASSIC;
  const char *name =
    prefix && skin_image(sk, prefix, provider) ? prefix : "hitcircle";
  char overlay[64];
  piece_look p = {};

  snprintf(overlay, sizeof overlay, "%soverlay", name);
  p.circle = skin_fit(image(sk, name, SKIN_ANY), 256, 256);
  p.overlay = skin_fit(image(sk, overlay, SKIN_ANY), 256, 256);
  return p;
}

static bool flag(const char *value) {
  return value && (!strcasecmp(value, "true") || atoi(value) != 0);
}

// what lazer's OsuLegacySkinTransformer hands out for each thing drawn. it
// asks the skin of the player first, and its classic skin for what that one
// does not draw.
static void look_load(scene *s) {
  skin *sk = s->set.skin;
  look *l = &s->look;
  uint32_t named;

  *l = (look){};

  if (!sk || !sk->legacy) {
    return;
  }

  l->on = true;
  l->circle = piece_of(sk, nullptr);
  l->head = piece_of(sk, "sliderstartcircle");
  l->end = piece_of(sk, "sliderendcircle");

  const char *prefix = skin_set(sk, "HitCirclePrefix");
  const char *overlap = skin_set(sk, "HitCircleOverlap");
  const char *above = skin_set(sk, "HitCircleOverlayAboveNumber");

  // osu! read the name misspelt too.
  above = above ? above : skin_set(sk, "HitCircleOverlayAboveNumer");
  l->overlay_above = above ? flag(above) : true;
  l->has_digits =
    skin_font_load(sk, &l->digits, prefix ? prefix : "default",
                   overlap ? (float)atof(overlap) : -2, 256 / 0.8f, 256 / 0.8f);
  l->approach = skin_fit(image(sk, "approachcircle", SKIN_ANY), 256, 256);

  // the ball is of the first skin that has one, with its layers and its
  // color.
  skin_from ball =
    skin_image(sk, "sliderb", SKIN_OWN) || skin_image(sk, "sliderb0", SKIN_OWN)
      ? SKIN_OWN
      : SKIN_CLASSIC;

  l->npoints = skin_frames(sk, "followpoint", SKIN_ANY, true, "-", l->points,
                           countof(l->points), nullptr);

  for (uint32_t i = 0; i < l->npoints; i++) {
    l->points[i] = skin_fit(l->points[i], 128, 64);
  }

  const char *per_second = skin_set(sk, "AnimationFramerate");
  double frames = per_second ? strtod(per_second, nullptr) : 0;

  l->points_frame = 1000 / (frames > 0 ? frames : fmax(l->npoints, 1));

  l->nball = skin_frames(sk, "sliderb", ball, true, "", l->ball,
                         countof(l->ball), nullptr);
  l->ball_nd = skin_fit(image(sk, "sliderb-nd", ball), 384, 384);
  l->ball_spec = skin_fit(image(sk, "sliderb-spec", ball), 384, 384);
  l->ball_color = WHITE;

  if (ball == SKIN_CLASSIC) {
    l->ball_color = rgb(0x02aaff, 1);
    l->ball_tints = true;
  }
  else {
    if (skin_color(sk, "SliderBall", &named)) {
      l->ball_color = rgb(named, 1);
    }

    l->ball_tints = flag(skin_set(sk, "AllowSliderBallTint"));
  }

  for (uint32_t i = 0; i < l->nball; i++) {
    l->ball[i] = skin_fit(l->ball[i], 384, 384);
  }

  skin_from follow = skin_image(sk, "sliderfollowcircle", SKIN_OWN) ||
                         skin_image(sk, "sliderfollowcircle-0", SKIN_OWN)
                       ? SKIN_OWN
                       : SKIN_CLASSIC;
  const char *rate = skin_set(sk, "AnimationFramerate");

  l->nfollow = skin_frames(sk, "sliderfollowcircle", follow, true, "-",
                           l->follow, countof(l->follow), nullptr);

  for (uint32_t i = 0; i < l->nfollow; i++) {
    l->follow[i] = skin_fit(l->follow[i], 384, 384);
  }

  l->follow_frame = follow == SKIN_OWN && rate && atoi(rate) > 0
                      ? 1000.0 / atoi(rate)
                      : 1000.0 / (l->nfollow ? l->nfollow : 1);

  const skin_texture *arrow = skin_image(sk, "reversearrow", SKIN_ANY);

  if (arrow) {
    l->arrow = skin_fit(*arrow, 256, 256);
    l->arrow_classic = arrow->classic;
  }

  l->tick =
    skin_fit(image(sk, "sliderscorepoint",
                   skin_image(sk, "sliderscorepoint", SKIN_OWN) ? SKIN_OWN
                                                                : SKIN_CLASSIC),
             128, 128);

  // a spinner with a background is drawn the way osu! first drew them.
  bool background = skin_image(sk, "spinner-background", SKIN_OWN);

  l->spinner_old = background;
  l->spinner_approaches = background || skin_image(sk, "spinner-top", SKIN_OWN);
  l->spinner_background = image(sk, "spinner-background", SKIN_ANY);
  l->spinner_circle = image(sk, "spinner-circle", SKIN_ANY);
  l->spinner_metre = image(sk, "spinner-metre", SKIN_ANY);
  l->spinner_approach = image(sk, "spinner-approachcircle", SKIN_ANY);
  l->spinner_glow = image(sk, "spinner-glow", SKIN_ANY);
  l->spinner_bottom = image(sk, "spinner-bottom", SKIN_ANY);
  l->spinner_top = image(sk, "spinner-top", SKIN_ANY);
  l->spinner_middle = image(sk, "spinner-middle", SKIN_ANY);
  l->spinner_middle2 = image(sk, "spinner-middle2", SKIN_ANY);
  l->spinner_rpm = image(sk, "spinner-rpm", SKIN_ANY);
  l->spinner_spin = image(sk, "spinner-spin", SKIN_ANY);
  l->spinner_clear = image(sk, "spinner-clear", SKIN_ANY);
  l->spinner_tint = skin_color(sk, "SpinnerBackground", &named)
                      ? rgb(named, 1)
                      : rgb(0x646464, 1);
  l->spinner_blinks = !flag(skin_set(sk, "SpinnerNoBlink"));

  const char *score = skin_set(sk, "ScorePrefix");
  const char *score_overlap = skin_set(sk, "ScoreOverlap");

  l->has_score =
    skin_font_load(sk, &l->score, score ? score : "score",
                   score_overlap ? (float)atof(score_overlap) : 0, 0, 0);

  l->hits[0] = image(sk, "hit0", SKIN_ANY);
  l->hits[1] = image(sk, "hit50", SKIN_ANY);
  l->hits[2] = image(sk, "hit100", SKIN_ANY);
  l->trail = image(sk, "cursortrail", SKIN_ANY);

  // lazer's LegacyCursorTrail: disjoint when the skin with the cursor has no
  // middle to it, as stable chose.
  skin_from cursor = skin_image(sk, "cursor", SKIN_OWN)       ? SKIN_OWN
                     : skin_image(sk, "cursor", SKIN_CLASSIC) ? SKIN_CLASSIC
                                                              : 0;
  const char *centre =
    l->trail.classic ? nullptr : skin_set(sk, "CursorCentre");
  const char *turns =
    l->trail.classic ? nullptr : skin_set(sk, "CursorTrailRotate");

  l->trail_disjoint = !cursor || !skin_image(sk, "cursormiddle", cursor);
  l->trail_centred = !centre || flag(centre);
  l->trail_turns = !turns || flag(turns);
}

static inline bool legacy(const scene *s) {
  return s->look.on;
}

/* ========================================================================== */
/* slider bodies.                                                             */
/* ========================================================================== */

static void drop_body(scene *s, uint32_t slider) {
  body *b = &s->bodies[slider];

  if (b->texture) {
    civue_gfx_free_texture(s->c->gfx, b->texture);
  }

  if (b->target) {
    gpu_release(b->target);
  }

  *b = (body){};
}

static void drop_bodies(scene *s) {
  for (uint32_t i = 0; i < s->nbodies; i++) {
    drop_body(s, i);
  }
}

static uint32_t packed(civue_color c) {
  uint32_t r = (uint32_t)lroundf(clampf(c.r * c.a, 0, 1) * 255);
  uint32_t g = (uint32_t)lroundf(clampf(c.g * c.a, 0, 1) * 255);
  uint32_t b = (uint32_t)lroundf(clampf(c.b * c.a, 0, 1) * 255);
  uint32_t a = (uint32_t)lroundf(clampf(c.a, 0, 1) * 255);

  return r | g << 8 | b << 16 | a << 24;
}

static civue_color mixed(civue_color a, civue_color b, float t) {
  return (civue_color){a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t,
                       a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}

// lazer's LegacyDrawableSliderPath: the color of a body at `position` from
// its edge, 0, to its middle, 1. a shadow, the border, then the inside from
// darker to lighter.
static civue_color legacy_body(civue_color accent, civue_color border,
                               float position) {
  constexpr float SHADOW = 1 - 59.0f / 64;
  constexpr float BORDER = 0.1875f;

  if (position <= SHADOW) {
    return mixed((civue_color){}, (civue_color){0, 0, 0, 0.25f},
                 position / SHADOW);
  }

  if (position <= BORDER) {
    return border;
  }

  civue_color outer = {accent.r / 1.1f, accent.g / 1.1f, accent.b / 1.1f,
                       accent.a};
  civue_color inner = {fminf(1, accent.r * 1.125f + 0.25f),
                       fminf(1, accent.g * 1.125f + 0.25f),
                       fminf(1, accent.b * 1.125f + 0.25f), accent.a};

  return mixed(outer, inner, (position - BORDER) / (1 - BORDER));
}

// aoku's own body: a border around an inside darker than its combo.
static civue_color plain_body(civue_color accent, civue_color border,
                              float position, bool traceable) {
  if (position <= 0.14f) {
    return border;
  }

  if (traceable) {
    return (civue_color){};
  }

  return (civue_color){accent.r * 0.22f + 0.02f, accent.g * 0.22f + 0.02f,
                       accent.b * 0.22f + 0.03f, 1};
}

// the colors across a body, as lazer's SmoothPath makes its texture: two
// for each pixel of the radius, the first of them fading the edge.
static uint32_t body_colors(scene *s, const aoku_object *o, uint32_t *out,
                            uint32_t max) {
  const skin *sk = s->set.skin;
  uint32_t count = (uint32_t)fmaxf(s->map->radius, 1) * 2;
  bool traceable = mod(s, AOKU_MOD_TC);
  civue_color accent = combo_color(s, o);
  civue_color border = {0.96f, 0.96f, 0.96f, 1};

  count = count > max ? max : count < 2 ? 2 : count;

  if (legacy(s)) {
    border = sk->has_border ? rgb(sk->border, 1) : WHITE;
    accent = sk->has_track ? rgb(sk->track, 1) : accent;
    accent.a = 0.7f;
  }

  // traceable leaves the border alone, in the color of the combo.
  if (traceable) {
    border = combo_color(s, o);
  }

  for (uint32_t i = 0; i < count; i++) {
    float position = (float)i / (float)(count - 1);
    civue_color c = legacy(s) && !traceable
                      ? legacy_body(accent, border, position)
                      : plain_body(accent, border, position, traceable);

    c.a *= fminf(position / 0.02f, 1);
    out[i] = packed(c);
  }

  return count;
}

// draws the body of a slider from `from` to `to` of its path into a texture
// of its own, which has room for all of it.
static void build_body(scene *s, const aoku_object *o, uint32_t slider,
                       double from, double to) {
  const aoku_beatmap *map = s->map;
  const aoku_slider *sl = &map->sliders[slider];
  const aoku_vec2 *points = map->points + sl->points;
  const double *lengths = map->lengths + sl->points;
  body *b = &s->bodies[slider];
  float radius = map->radius;

  if (b->failed || (b->texture && b->from == from && b->to == to)) {
    return;
  }

  if (!b->target) {
    aoku_vec2 lo = points[0];
    aoku_vec2 hi = points[0];

    for (uint32_t i = 1; i < sl->npoints; i++) {
      lo.x = fminf(lo.x, points[i].x);
      lo.y = fminf(lo.y, points[i].y);
      hi.x = fmaxf(hi.x, points[i].x);
      hi.y = fmaxf(hi.y, points[i].y);
    }

    // room for the width of the line and a pixel around it.
    float pad = radius + 2 / s->k;
    float stack = aoku_stack_offset(map, o);

    b->lo = (aoku_vec2){lo.x - pad, lo.y - pad};
    b->x = o->at.x + stack + lo.x - pad;
    b->y = o->at.y + stack + lo.y - pad;
    b->w = hi.x - lo.x + pad * 2;
    b->h = hi.y - lo.y + pad * 2;
    b->width = (uint32_t)ceilf(b->w * s->k);
    b->height = (uint32_t)ceilf(b->h * s->k);

    // the gpu has a largest texture, a slider longer than that keeps no
    // body.
    if (!b->width || !b->height || b->width > 8192 || b->height > 8192 ||
        !s->paths) {
      b->failed = true;
      return;
    }

    b->target = gpu_target(s->c->device, b->width, b->height);
    b->texture = civue_gfx_register_texture(s->c->gfx, b->target);
  }

  // the points of the path between the two ends, and the ends themselves.
  uint32_t room = sl->npoints + 2;
  float *line = malloc(room * 2 * sizeof *line);
  uint32_t count = 0;
  aoku_vec2 first = aoku_slider_at(map, sl, from);
  aoku_vec2 last = aoku_slider_at(map, sl, to);

  if (!line) {
    return;
  }

  line[count * 2] = (first.x - b->lo.x) * s->k;
  line[count++ * 2 + 1] = (first.y - b->lo.y) * s->k;

  for (uint32_t i = 0; i < sl->npoints; i++) {
    if (lengths[i] > from * sl->distance && lengths[i] < to * sl->distance) {
      line[count * 2] = (points[i].x - b->lo.x) * s->k;
      line[count++ * 2 + 1] = (points[i].y - b->lo.y) * s->k;
    }
  }

  if (to > from) {
    line[count * 2] = (last.x - b->lo.x) * s->k;
    line[count++ * 2 + 1] = (last.y - b->lo.y) * s->k;
  }

  uint32_t colors[256];
  uint32_t ncolors = body_colors(s, o, colors, countof(colors));

  gpu_paths_draw(s->paths, s->c->queue, b->target, b->width, b->height, line,
                 count, radius * s->k, (const uint8_t *)colors, ncolors);
  free(line);
  b->from = from;
  b->to = to;
}

/* ========================================================================== */
/* objects.                                                                   */
/* ========================================================================== */

// the first object, which the mods that hide or move objects leave easier to
// see when the player asked lazer to. hidden and traceable pass spinners
// over.
static bool first_object(const aoku_play *p, uint32_t i) {
  return p->first_visible && i == 0;
}

static bool first_shown(const scene *s, const aoku_play *p, uint32_t i) {
  return p->first_visible && (int32_t)i == s->map->first_shown;
}

// hidden fades what shows, unless it only takes the approach circles.
static bool hiding(const scene *s) {
  return mod(s, AOKU_MOD_HD) && !value(s, AOKU_MOD_HD, AOKU_HD_ONLY_APPROACH);
}

// spin in shows an object whole from the start.
static bool spun_in(const scene *s, const aoku_play *p, uint32_t i) {
  return mod(s, AOKU_MOD_SI) && !first_object(p, i);
}

// how far an object of a failing play dropped: lazer drops each over the
// length of its fail animation in the time of the map, from when the play
// failed or from when the object came after it.
static float dropped(const scene *s, uint32_t i, double time) {
  if (!s->failing) {
    return 0;
  }

  const aoku_object *o = &s->map->objects[i];
  double from = fmax(s->fail_time, o->time - o->preempt);

  return clampf((float)((time - from) / FALL), 0, 1);
}

// where an object is drawn at `time` and how big, as the mods have it, and
// fallen as far as a failing play let it.
static aoku_place placed(const scene *s, const aoku_play *p, uint32_t i,
                         double time, bool head) {
  aoku_place place = aoku_play_place(p, i, time, head);
  float fall = dropped(s, i, time);

  place.at.y += 400 * fall;
  place.scale_x *= 1 - 0.5f * fall;
  place.scale_y *= 1 - 0.5f * fall;
  return place;
}

// the turn lazer gives an object as it drops, at random between -90 and 90
// degrees, in radians.
static float tumble_turn(const scene *s, uint32_t i) {
  uint64_t x =
    (uint64_t)i * 0x9e3779b97f4a7c15 ^ (uint64_t)(int64_t)s->fail_time;

  x ^= x >> 31;
  x *= 0xbf58476d1ce4e5b9;
  x ^= x >> 27;
  x *= 0x94d049bb133111eb;
  x ^= x >> 31;
  return ((float)(x >> 40) / (float)(1 << 24) * 180 - 90) * (float)M_PI / 180;
}

// where on a slider placed at `place` a point of its path is.
static aoku_vec2 along(const scene *s, aoku_place place, const aoku_slider *sl,
                       float progress) {
  aoku_vec2 on = aoku_slider_at(s->map, sl, progress);

  return (aoku_vec2){place.at.x + on.x * place.scale_x,
                     place.at.y + on.y * place.scale_y};
}

// how much of the circle of an object shows, or of the head of a slider,
// before it is judged: faded in, then as hidden, traceable and classic have
// it.
static float piece(const scene *s, const aoku_play *p, uint32_t i,
                   double time) {
  const aoku_beatmap *b = s->map;
  const aoku_object *o = &b->objects[i];
  // hidden fades the head of a slider in as quick as a circle.
  double fade_in = o->kind == AOKU_SLIDER && mod(s, AOKU_MOD_HD)
                     ? o->preempt * 0.4
                     : o->fade_in;
  double appear = o->time - o->preempt;
  float alpha =
    spun_in(s, p, i) ? 1 : clampf((float)((time - appear) / fade_in), 0, 1);

  if (hiding(s)) {
    alpha *=
      1 - clampf((float)((time - appear - fade_in) / (o->preempt * 0.3)), 0, 1);
  }

  // traceable leaves the approach circle alone.
  if (mod(s, AOKU_MOD_TC) && !first_shown(s, p, i)) {
    return 0;
  }

  // classic fades a circle out as soon as it can no longer be hit well.
  if (mod(s, AOKU_MOD_CL) && value(s, AOKU_MOD_CL, AOKU_CL_FADE_EARLY) &&
      !hiding(s)) {
    alpha *=
      1 - clampf((float)((time - o->time - b->ok) / (b->meh - b->ok)), 0, 1);
  }

  return alpha;
}

// how much of the body of a slider shows.
static float body_alpha(const scene *s, const aoku_play *p, uint32_t i,
                        double time) {
  const aoku_object *o = &s->map->objects[i];
  const aoku_state *st = &p->states[i];
  double appear = o->time - o->preempt;
  float alpha =
    spun_in(s, p, i) ? 1 : clampf((float)((time - appear) / o->fade_in), 0, 1);

  // hidden fades it out from once it faded in until it ends.
  if (hiding(s)) {
    double from = appear + o->fade_in;

    alpha *=
      1 - eased(EASE_OUT,
                clampf((float)((time - from) / (o->end_time - from)), 0, 1));
  }

  if (st->done) {
    alpha *= 1 - clampf((float)((time - st->done_time) / HIT_FADE), 0, 1);
  }

  return alpha;
}

// target practice's circles show grey until a beat before their time.
static float dimmed(const scene *s, const aoku_play *p, uint32_t i,
                    double time) {
  constexpr double UNDIM = 96;
  const aoku_beatmap *b = s->map;
  const aoku_object *o = &b->objects[i];
  const aoku_timing *red = nullptr;

  if (!mod(s, AOKU_MOD_TP) || first_object(p, i)) {
    return 1;
  }

  for (uint32_t n = 0; n < b->ntimings; n++) {
    if (!b->timings[n].uninherited) {
      continue;
    }

    if (red && b->timings[n].time > o->time) {
      break;
    }

    red = &b->timings[n];
  }

  double from = o->time - (red ? red->beat_length : 1000) - UNDIM;

  return 0.5f + 0.5f * clampf((float)((time - from) / UNDIM), 0, 1);
}

// a picture of the skin about its middle, turned by `turn` radians.
static void stamp(scene *s, const skin_texture *t, aoku_vec2 at, float kx,
                  float ky, float turn, civue_color tint, float alpha,
                  bool added) {
  if (!has(t) || alpha <= 0 || kx <= 0 || ky <= 0) {
    return;
  }

  civue_dl_set_turn(&s->c->list, turn, (civue_vec2){at.x, at.y});
  skin_put(s->c, t, at, 0.5f, 0.5f, kx, ky, tint, alpha, added);
  civue_dl_set_turn(&s->c->list, 0, (civue_vec2){});
}

// how a circle of the skin wears off once judged, as lazer's
// LegacyMainCirclePiece and DrawableHitCircle have it: all of it, its
// images and its number, and how much they grew.
typedef struct {
  float whole, sprite, grow, digits, digits_grow;
} wear;

static wear worn(const scene *s, bool judged, bool hit, double since) {
  wear w = {1, 1, 1, 1, 1};

  if (!judged) {
    return w;
  }

  if (!hit) {
    w.whole = 1 - clampf((float)(since / MISS_FADE), 0, 1);
    return w;
  }

  float t = clampf((float)(since / HIT_FADE), 0, 1);

  w.sprite = 1 - t;
  w.grow = 1 + 0.4f * eased(EASE_OUT, t);

  // skins made since the second version of osu!'s only fade the number,
  // and quickly.
  if (s->set.skin->version > 1) {
    w.digits = s->set.hit_animations
                 ? 1 - clampf((float)(since / (HIT_FADE / 4)), 0, 1)
                 : 1;
  }
  else {
    w.digits = w.sprite;
    w.digits_grow = w.grow;
  }

  if (!s->set.hit_animations) {
    w.whole = 1 - eased(EASE_OUT, clampf((float)(since / 60), 0, 1));
  }

  return w;
}

enum {
  LAYER_CIRCLE = 1,
  LAYER_OVER = 2,
};

// the number of an object in its combo, in the digits of the skin.
static void digits(scene *s, uint32_t n, aoku_vec2 at, float k, float alpha) {
  char text[12];

  snprintf(text, sizeof text, "%u", n);
  // lazer draws them at four fifths of their size.
  skin_text(s->c, &s->look.digits, text, at, 0.5f, 0.5f, k * 0.8f, WHITE, alpha,
            false, false);
}

// one of lazer's circle pieces at `at`: its circle in `accent`, and over it
// its overlay and its number, 0 for none.
static void piece_draw(scene *s, const piece_look *pl, aoku_vec2 at, float kx,
                       float ky, float turn, civue_color accent, float shade,
                       float alpha, wear w, uint32_t number, uint32_t layers) {
  alpha *= w.whole;

  if (alpha <= 0) {
    return;
  }

  civue_color grey = darken(WHITE, shade);

  if (layers & LAYER_CIRCLE) {
    stamp(s, &pl->circle, at, kx * w.grow, ky * w.grow, turn,
          darken(accent, shade), alpha * w.sprite, false);
    stamp(s, &pl->circle, at, kx * w.grow, ky * w.grow, turn,
          darken(accent, shade), alpha * w.sprite * s->kiai, true);
  }

  if (!(layers & LAYER_OVER)) {
    return;
  }

  // the overlay goes over the number unless the skin says otherwise.
  for (uint32_t pass = 0; pass < 2; pass++) {
    if ((pass == 1) == s->look.overlay_above) {
      stamp(s, &pl->overlay, at, kx * w.grow, ky * w.grow, turn, grey,
            alpha * w.sprite, false);
    }
    else if (number && s->look.has_digits) {
      civue_dl_set_turn(&s->c->list, turn, (civue_vec2){at.x, at.y});
      digits(s, number, at, kx * w.digits_grow, alpha * w.digits);
      civue_dl_set_turn(&s->c->list, 0, (civue_vec2){});
    }
  }
}

// a circle, or the head of a slider: its disc and its number, growing and
// fading once it was hit.
static void circle(scene *s, const aoku_play *p, uint32_t i, double time,
                   uint32_t layers) {
  const aoku_beatmap *b = s->map;
  const aoku_object *o = &b->objects[i];
  const aoku_state *st = &p->states[i];
  aoku_place place = placed(s, p, i, time, true);
  aoku_vec2 at = to_screen(s, place.at);
  float radius = b->radius * pixels(s);
  float alpha = piece(s, p, i, time);
  bool judged = st->result != AOKU_RESULT_NONE;
  bool missed =
    st->result == AOKU_RESULT_MISS || st->result == AOKU_RESULT_TICK_MISS;
  double since = time - st->result_time;

  if (judged) {
    if (since >= (missed ? MISS_FADE : HIT_FADE)) {
      return;
    }

    alpha = piece(s, p, i, st->result_time);
  }

  alpha *= s->shown;

  if (alpha <= 0 || place.scale_x <= 0 || place.scale_y <= 0) {
    return;
  }

  float dim = dimmed(s, p, i, time);

  if (legacy(s)) {
    float k = skin_scale(s);

    piece_draw(s, o->kind == AOKU_SLIDER ? &s->look.head : &s->look.circle, at,
               k * place.scale_x, k * place.scale_y, place.rotation + s->roll,
               combo_color(s, o), dim, alpha, worn(s, judged, !missed, since),
               o->number, layers);
    return;
  }

  if (!(layers & LAYER_CIRCLE)) {
    return;
  }

  float scale = 1;

  if (judged) {
    float t = (float)(since / (missed ? MISS_FADE : HIT_FADE));

    alpha *= 1 - t;
    // eases out.
    scale = missed ? 1 : 1 + 0.4f * (1 - (1 - t) * (1 - t));
  }

  float kx = place.scale_x * scale;
  float ky = place.scale_y * scale;
  float w = radius * kx;
  float h = radius * ky;
  float round = fminf(w, h);

  civue_dl_set_turn(&s->c->list, place.rotation, (civue_vec2){at.x, at.y});
  civue_dl_rect(&s->c->list,
                (civue_rect){at.x - w, at.y - h, at.x + w, at.y + h},
                (float[4]){round, round, round, round},
                fade(darken(combo_color(s, o), 0.85f * dim), alpha),
                fade(darken(WHITE, dim), alpha), round * 0.12f);

  if (!judged) {
    char text[12];

    snprintf(text, sizeof text, "%u", o->number);
    canvas_label_scaled(s->c, text, at, radius * 0.9f, ky, 700,
                        fade(WHITE, alpha), 0.5f);
  }

  civue_dl_set_turn(&s->c->list, 0, (civue_vec2){});
}

// what hides the approach circle of an object.
static bool approaches(const scene *s, const aoku_play *p, uint32_t i) {
  if (mod(s, AOKU_MOD_HD) && !first_shown(s, p, i)) {
    return false;
  }

  if ((mod(s, AOKU_MOD_GR) || mod(s, AOKU_MOD_DF) || mod(s, AOKU_MOD_SI) ||
       mod(s, AOKU_MOD_TP)) &&
      !first_object(p, i)) {
    return false;
  }

  return !mod(s, AOKU_MOD_DP) || value(s, AOKU_MOD_DP, AOKU_DP_APPROACH);
}

// approach different's ways for an approach circle to close.
static float closing(uint8_t style, float t) {
  constexpr float BACK = 1.70158f;

  switch (style) {
    case 1:
      return t * t * ((BACK + 1) * t - BACK);

    case 2:
      return eased(EASE_IN_OUT_CUBIC, t);

    case 3:
      return t < 0.5f ? 16 * powf(t, 5) : 1 - powf(2 - 2 * t, 5) / 2;

    case 4:
      return eased(EASE_IN, t);

    case 5:
      return t * t * t;

    case 6:
      return eased(EASE_IN_QUINT, t);

    case 7:
      return eased(EASE_OUT, t);

    case 8:
      return eased(EASE_OUT_CUBIC, t);

    case 9:
      return eased(EASE_OUT_QUINT, t);

    default:
      return t;
  }
}

static void approach(scene *s, const aoku_play *p, uint32_t i, double time) {
  const aoku_beatmap *b = s->map;
  const aoku_object *o = &b->objects[i];

  if (p->states[i].result != AOKU_RESULT_NONE || time >= o->time ||
      o->kind == AOKU_SPINNER || !approaches(s, p, i)) {
    return;
  }

  double shown = time - (o->time - o->preempt);
  double fade_in = fmin(o->fade_in * 2, o->preempt);
  float alpha = clampf((float)(shown / fade_in), 0, 1) * 0.9f * s->shown;
  float t = clampf((float)(shown / o->preempt), 0, 1);
  float from = APPROACH_SCALE;

  // approach different starts it at its own size and closes it its own way,
  // freeze frame from as far as its time was pushed back.
  if (mod(s, AOKU_MOD_AD)) {
    from = value(s, AOKU_MOD_AD, AOKU_AD_SCALE);
    t = closing((uint8_t)value(s, AOKU_MOD_AD, AOKU_AD_STYLE), t);
  }
  else if (mod(s, AOKU_MOD_FR)) {
    from = APPROACH_SCALE * (float)(o->preempt / b->preempt);
  }

  aoku_place place = placed(s, p, i, time, true);
  float grow = (from + (1 - from) * t) * place.scale_x;

  if (alpha <= 0) {
    return;
  }

  aoku_vec2 at = to_screen(s, place.at);

  if (legacy(s)) {
    stamp(s, &s->look.approach, at, skin_scale(s) * grow, skin_scale(s) * grow,
          0, combo_color(s, o), alpha, false);
    return;
  }

  ring(&s->c->list, at, b->radius * pixels(s) * grow,
       fade(combo_color(s, o), alpha),
       fmaxf(b->radius * pixels(s) * 0.07f, 1.5f));
}

/* ========================================================================== */
/* sliders.                                                                   */
/* ========================================================================== */

static bool landed(aoku_result r) {
  return r != AOKU_RESULT_MISS && r != AOKU_RESULT_TICK_MISS &&
         r != AOKU_RESULT_TAIL_MISS && r != AOKU_RESULT_SMALL_TICK_MISS &&
         r != AOKU_RESULT_IGNORE_MISS;
}

// the circle around the ball of a slider, which lazer moves by what happens
// to the slider. one is kept for each of the last sliders followed.
static follow *follow_of(scene *s, uint32_t object, bool make) {
  for (uint32_t i = 0; i < countof(s->follows); i++) {
    if (s->follows[i].used && s->follows[i].object == object) {
      return &s->follows[i];
    }
  }

  if (!make) {
    return nullptr;
  }

  follow *f = &s->follows[s->nfollows++ % countof(s->follows)];

  *f = (follow){.used = true, .object = object, .seen = NAN};
  tween_set(&f->scale, 1);
  tween_set(&f->alpha, 0);
  return f;
}

// lazer's LegacyFollowCircle, once the slider starts being followed: it
// grows to twice its size and shows.
static void follow_sync(scene *s, const aoku_play *p, uint32_t i) {
  const aoku_object *o = &s->map->objects[i];
  const aoku_state *st = &p->states[i];
  follow *f = follow_of(s, i, st->tracking);

  if (!f || f->seen == st->track_time) {
    return;
  }

  f->seen = st->track_time;

  if (st->tracking) {
    double from = fmax(st->track_time, o->time);
    double left = fmax(0, o->end_time - from);

    f->scale = (tween){1, 2, from, fmin(180, left), EASE_OUT};
    f->alpha = (tween){0, 1, from, fmin(60, left), EASE_NONE};
  }
}

// a node of a slider was judged: it wears off from then, and the circle
// around the ball answers.
static void node_judged(scene *s, const aoku_play *p, const aoku_judgement *j) {
  const aoku_object *o = &s->map->objects[j->object];
  const aoku_slider *sl = &s->map->sliders[o->slider];
  bool hit = landed(j->result);

  if (j->node >= sl->nnodes) {
    return;
  }

  s->marks[sl->nodes + j->node] = (mark){j->time, hit ? 1 : 2};
  follow_sync(s, p, j->object);

  follow *f = follow_of(s, j->object, false);

  if (!f) {
    return;
  }

  if (!hit) {
    tween_to(&f->scale, j->time, 4, 0, 100, EASE_NONE);
    tween_to(&f->alpha, j->time, 0, 0, 100, EASE_NONE);
  }
  else if (j->part == AOKU_PART_TAIL) {
    tween_to(&f->scale, o->end_time, 1.6f, 0, 200, EASE_OUT);
    tween_to(&f->alpha, o->end_time, 0, 0, 200, EASE_IN);
  }
  else if (tween_at(&f->scale, j->time) >= 2) {
    f->scale = (tween){2.2f, 2, j->time, 200, EASE_NONE};
  }
}

// how much of the end of a span shows, as lazer's ApplyRepeatFadeIn has it:
// the first one comes with the slider, once its body has snaked in, the
// others as the one before them on the same end is passed. `from` is when it
// starts.
static float end_alpha(const scene *s, const aoku_play *p, uint32_t i,
                       uint32_t index, double node_time, double fade,
                       double time, double *from) {
  const aoku_object *o = &s->map->objects[i];
  const aoku_slider *sl = &s->map->sliders[o->slider];
  double start = o->time - o->preempt;

  if (index > 0) {
    start = node_time - sl->span_duration * 2;
    fade = fmin(sl->span_duration, fade);
  }

  if (from) {
    *from = start;
  }

  if (!index && s->set.snake_in && !spun_in(s, p, i)) {
    start += o->preempt / 3;
  }

  if (time < start) {
    return 0;
  }

  return fade > 0 ? clampf((float)((time - start) / fade), 0, 1) : 1;
}

// where the ball of a slider is heading at `time`, in radians, as lazer's
// DrawableSliderBall turns it. false when it is too close to tell.
static bool heading(const scene *s, const aoku_object *o, const aoku_slider *sl,
                    double time, float *out) {
  double length = o->end_time - o->time;
  double done = length > 0 ? fmin(fmax((time - o->time) / length, 0), 1) : 1;
  double step = sl->distance > 0 ? 0.1 / sl->distance : 0;
  aoku_vec2 a = aoku_slider_at(
    s->map, sl,
    aoku_slider_progress(o, sl, o->time + fmin(1 - step, done) * length));
  aoku_vec2 b = aoku_slider_at(
    s->map, sl,
    aoku_slider_progress(o, sl, o->time + fmin(1, done + step) * length));

  if (hypotf(b.x - a.x, b.y - a.y) < 0.01f) {
    return false;
  }

  *out = atan2f(b.y - a.y, b.x - a.x);
  return true;
}

static void slider_body(scene *s, const aoku_object *o, aoku_place place,
                        float alpha) {
  const body *body = &s->bodies[o->slider];

  if (!body->texture || alpha <= 0) {
    return;
  }

  float stack = aoku_stack_offset(s->map, o);
  // its middle, from the head it was drawn about.
  aoku_vec2 middle = {
    place.at.x + (body->x - o->at.x - stack + body->w / 2) * place.scale_x,
    place.at.y + (body->y - o->at.y - stack + body->h / 2) * place.scale_y};
  aoku_vec2 c = to_screen(s, middle);
  float w = body->w * pixels(s) * place.scale_x / 2;
  float h = body->h * pixels(s) * place.scale_y / 2;

  civue_dl_set_turn(&s->c->list, s->roll, (civue_vec2){c.x, c.y});
  civue_dl_image(&s->c->list, body->texture,
                 (civue_rect){c.x - w, c.y - h, c.x + w, c.y + h},
                 (float[4]){0, 0, 1, 1}, alpha, 0, false);
  civue_dl_set_turn(&s->c->list, 0, (civue_vec2){});
}

// a slider as lazer draws one with a skin of osu!: its body snaking in and
// out, the ends of its spans, its ticks, its head, then its ball.
static void legacy_slider(scene *s, const aoku_play *p, uint32_t i,
                          double time) {
  const aoku_beatmap *b = s->map;
  const aoku_object *o = &b->objects[i];
  const aoku_slider *sl = &b->sliders[o->slider];
  const aoku_state *st = &p->states[i];
  const look *l = &s->look;
  aoku_place place = placed(s, p, i, time, false);
  double appear = o->time - o->preempt;
  // all of it fades once it is judged.
  float whole =
    s->shown * (st->done
                  ? 1 - clampf((float)((time - st->done_time) / HIT_FADE), 0, 1)
                  : 1);

  if (place.scale_x <= 0 || place.scale_y <= 0 || whole <= 0) {
    return;
  }

  bool head_hit = st->result != AOKU_RESULT_NONE && landed(st->result);
  bool snaking = s->set.snake_in && !spun_in(s, p, i);
  double length = o->end_time - o->time;
  double done = length > 0 ? fmin(fmax((time - o->time) / length, 0), 1) : 1;

  // lazer's SnakingSliderBody: the body grows from the head over a third of
  // the time it shows before, and shrinks behind the ball over its last
  // span, once the head was hit.
  double run = (head_hit ? done : 0) * sl->spans;
  uint32_t span = (uint32_t)run;
  double within = run - floor(run);
  double from = 0;
  double to =
    snaking ? fmin(fmax((time - appear) / (o->preempt / 3), 0), 1) : 1;

  if (span % 2) {
    within = 1 - within;
  }

  if (span + 1 >= sl->spans) {
    if ((span < sl->spans - 1 ? span : sl->spans - 1) % 2) {
      from = 0;
      to = s->set.snake_out ? within : 1;
    }
    else {
      from = s->set.snake_out ? within : 0;
    }
  }

  if (from > to) {
    double swap = from;

    from = to;
    to = swap;
  }

  // hidden fades it out from once it faded in until it ends.
  float veil = 1;

  if (hiding(s)) {
    double since = appear + o->fade_in;

    veil =
      1 - eased(EASE_OUT,
                clampf((float)((time - since) / (o->end_time - since)), 0, 1));
  }

  float fade =
    spun_in(s, p, i) ? 1 : clampf((float)((time - appear) / o->fade_in), 0, 1);
  float body_alpha = fade * veil * whole;

  // a body that snaked out goes quickly, for its color not to stay.
  if (st->done && head_hit && s->set.snake_out) {
    body_alpha *= 1 - clampf((float)((time - st->done_time) / 40), 0, 1);
  }

  if (body_alpha > 0) {
    build_body(s, o, o->slider, from, to);
    slider_body(s, o, place, body_alpha);
  }

  float k = skin_scale(s);
  float kx = k * place.scale_x;
  float ky = k * place.scale_y;
  float turn = place.rotation + s->roll;
  civue_color accent = combo_color(s, o);

  // the tail, under the ticks and the ends of the spans before it.
  for (uint32_t n = sl->nnodes; n-- > 0;) {
    const aoku_node *node = &b->nodes[sl->nodes + n];
    mark m = s->marks[sl->nodes + n];

    if (node->kind != AOKU_NODE_TAIL) {
      continue;
    }

    uint32_t index = sl->spans - 1;
    float alpha = end_alpha(s, p, i, index, o->end_time, index ? 0 : o->fade_in,
                            time, nullptr);

    piece_draw(s, &l->end, to_screen(s, along(s, place, sl, sl->spans % 2)), kx,
               ky, turn, accent, 1, alpha * veil * whole,
               worn(s, m.state != 0, m.state == 1, time - m.time), 0,
               LAYER_CIRCLE | LAYER_OVER);
    break;
  }

  for (uint32_t n = 0; n < sl->nnodes; n++) {
    const aoku_node *node = &b->nodes[sl->nodes + n];
    mark m = s->marks[sl->nodes + n];
    double since = time - m.time;

    if (node->kind != AOKU_NODE_TICK || (m.state && since >= TICK_FADE)) {
      continue;
    }

    // lazer shows a tick sooner the closer to the start of its span it is.
    double start = o->time + node->span * sl->span_duration;
    double early =
      (node->time - start) / 2 + (node->span ? 200 : o->preempt * 0.66);
    double shown = time - (node->time - early);

    if (shown < 0) {
      continue;
    }

    float alpha = clampf((float)(shown / TICK_FADE), 0, 1);
    float grow =
      0.5f + 0.5f * eased(EASE_OUT_ELASTIC_HALF,
                          clampf((float)(shown / (TICK_FADE * 4)), 0, 1));

    if (m.state) {
      float t = clampf((float)(since / TICK_FADE), 0, 1);

      alpha *= 1 - eased(EASE_OUT_QUINT, t);
      grow *= m.state == 1 ? 1 + 0.5f * eased(EASE_OUT, t) : 1;
    }

    // hidden fades a tick out before it is reached.
    if (hiding(s)) {
      double lead = fmin(o->preempt - 150, 1000);

      alpha *= 1 - clampf((float)((time - (node->time - lead)) / lead), 0, 1);
    }

    stamp(s, &l->tick, to_screen(s, along(s, place, sl, node->progress)),
          kx * grow, ky * grow, turn, WHITE, alpha * whole, false);
  }

  // the ends of the spans the ball comes back from, and their arrows, which
  // go over the head.
  struct {
    aoku_vec2 at;
    float turn, grow, alpha;
  } arrows[32];

  uint32_t narrows = 0;

  for (uint32_t n = sl->nnodes; n-- > 0;) {
    const aoku_node *node = &b->nodes[sl->nodes + n];
    mark m = s->marks[sl->nodes + n];
    double since = time - m.time;
    double life = fmin(300, sl->span_duration);

    if (node->kind != AOKU_NODE_REPEAT || (m.state && since >= life)) {
      continue;
    }

    bool far = node->span % 2 == 0;
    double started;
    float alpha = end_alpha(s, p, i, node->span, node->time,
                            node->span ? 0 : o->fade_in, time, &started);
    float pointed =
      end_alpha(s, p, i, node->span, node->time, 150, time, nullptr);
    float gone = 1;
    float grow = 1;
    // it sits where the body ends while that one snakes.
    double where = m.state ? (far ? 1 : 0) : far ? to : from;

    if (m.state) {
      float t = clampf((float)(since / life), 0, 1);

      gone = 1 - (m.state == 1 ? eased(EASE_OUT, t) : t);
      grow = m.state == 1 ? 1 + 0.4f * eased(EASE_OUT, t) : 1;
    }
    else {
      // the arrow beats, bigger then back.
      float beat = (float)(fmod(fmax(time - started, 0), 300) / 300);

      grow = s->set.skin->version > 1 ? 1.3f - 0.3f * eased(EASE_OUT, beat)
                                      : 1.3f - 0.3f * beat;
    }

    aoku_vec2 at = to_screen(s, along(s, place, sl, where));

    piece_draw(
      s, &l->end, at, kx, ky, turn, accent, 1, alpha * gone * veil * whole,
      worn(s, m.state != 0, m.state == 1, since), 0, LAYER_CIRCLE | LAYER_OVER);

    // it points along the body, to where the ball goes back.
    double step = sl->distance > 0 ? 1 / sl->distance : 0.01;
    aoku_vec2 here = aoku_slider_at(b, sl, where);
    aoku_vec2 next = here;

    for (uint32_t tries = 0; tries < 12; tries++, step *= 2) {
      next = aoku_slider_at(
        b, sl, far ? fmax(where - step, 0) : fmin(where + step, 1));

      if (hypotf(next.x - here.x, next.y - here.y) > 0.5f) {
        break;
      }
    }

    if (narrows < countof(arrows)) {
      arrows[narrows++] = (typeof(arrows[0])){
        .at = at,
        .turn = atan2f(next.y - here.y, next.x - here.x),
        .grow = grow,
        .alpha = pointed * gone * veil * whole,
      };
    }
  }

  circle(s, p, i, time, LAYER_CIRCLE);

  // lazer's classic arrow is black over a light combo.
  civue_color ink =
    l->arrow_classic && accent.r + accent.g + accent.b > 600 / 255.0f
      ? (civue_color){0, 0, 0, 1}
      : WHITE;

  for (uint32_t n = 0; n < narrows; n++) {
    stamp(s, &l->arrow, arrows[n].at, kx * arrows[n].grow, ky * arrows[n].grow,
          arrows[n].turn + turn, ink, arrows[n].alpha, false);
  }

  circle(s, p, i, time, LAYER_OVER);
  follow_sync(s, p, i);

  aoku_vec2 ball =
    to_screen(s, along(s, place, sl, aoku_slider_progress(o, sl, time)));
  const follow *f = follow_of(s, i, false);

  if (f && l->nfollow && time >= o->time) {
    uint32_t frame =
      (uint32_t)(fmax(time - o->time, 0) / l->follow_frame) % l->nfollow;
    // the circles of a skin are made twice the size of its circles.
    float grown = tween_at(&f->scale, time) * 0.5f;

    stamp(s, &l->follow[frame], ball, kx * grown, ky * grown, 0, WHITE,
          tween_at(&f->alpha, time) * whole, false);
  }

  if (time < o->time || st->done || !l->nball) {
    return;
  }

  body *kept = &s->bodies[o->slider];
  // its frames go by faster the faster it runs.
  double frame_time = fmax(0.15 / sl->velocity * FRAME, FRAME);
  uint32_t frame = (uint32_t)(fmax(time - appear, 0) / frame_time) % l->nball;

  heading(s, o, sl, time, &kept->heading);
  stamp(s, &l->ball_nd, ball, kx, ky, 0, rgb(0x050505, 1), s->shown, false);
  stamp(s, &l->ball[frame], ball, kx, ky, kept->heading + turn,
        l->ball_tints ? accent : l->ball_color, s->shown, false);
  stamp(s, &l->ball_spec, ball, kx, ky, 0, WHITE, s->shown, true);
}

static void slider(scene *s, const aoku_play *p, uint32_t i, double time) {
  const aoku_beatmap *b = s->map;
  const aoku_object *o = &b->objects[i];
  const aoku_slider *sl = &b->sliders[o->slider];
  const aoku_state *st = &p->states[i];
  float alpha = body_alpha(s, p, i, time) * s->shown;
  aoku_place place = placed(s, p, i, time, false);

  if (legacy(s)) {
    legacy_slider(s, p, i, time);
    return;
  }

  if (place.scale_x <= 0 || place.scale_y <= 0) {
    return;
  }

  if (alpha > 0) {
    build_body(s, o, o->slider, 0, 1);
    slider_body(s, o, place, alpha * 0.92f);
  }

  if (st->done) {
    return;
  }

  float radius = b->radius * pixels(s) * place.scale_x;
  float shown =
    clampf((float)((time - (o->time - o->preempt)) / o->fade_in), 0, 1) *
    s->shown;

  // what is still to be passed: ticks as dots, repeats as rings.
  for (uint32_t n = st->node; n < sl->nnodes; n++) {
    const aoku_node *node = &b->nodes[sl->nodes + n];
    aoku_vec2 at = to_screen(s, along(s, place, sl, node->progress));
    float faded = spun_in(s, p, i) ? s->shown : shown;
    bool next = n == st->node;

    // hidden fades a tick out before it is reached.
    if (hiding(s) && node->kind == AOKU_NODE_TICK) {
      double lead = fmin(o->preempt - 150, 1000);

      faded *= 1 - clampf((float)((time - (node->time - lead)) / lead), 0, 1);
    }

    if (node->kind == AOKU_NODE_TICK) {
      disc(&s->c->list, at, radius * 0.13f, fade(WHITE, faded * 0.85f),
           (civue_color){}, 0);
    }
    else if (node->kind == AOKU_NODE_REPEAT) {
      ring(&s->c->list, at, radius * 0.55f,
           fade(WHITE, next ? faded : faded * 0.5f),
           fmaxf(radius * 0.12f, 1.5f));
    }
  }

  circle(s, p, i, time, LAYER_CIRCLE);

  if (time >= o->time && time <= o->end_time) {
    aoku_vec2 ball =
      to_screen(s, along(s, place, sl, aoku_slider_progress(o, sl, time)));

    if (st->tracking) {
      ring(&s->c->list, ball, radius * 2, fade(WHITE, 0.55f * s->shown),
           fmaxf(radius * 0.1f, 1.5f));
    }

    disc(&s->c->list, ball, radius, fade(combo_color(s, o), s->shown),
         fade(WHITE, s->shown), radius * 0.12f);
  }
}

/* ========================================================================== */
/* spinners.                                                                  */
/* ========================================================================== */

// lazer's SpinnerSpmCalculator: the turns a minute over the last 595
// milliseconds.
static float spins_a_minute(scene *s, uint32_t object, double time,
                            double spin) {
  constexpr double OVER = 595;
  spins *m = &s->spins;

  if (m->object != object || (m->count && time < m->last)) {
    *m = (spins){.object = object};
  }

  if (m->count && time == m->last) {
    return m->rate;
  }

  if (m->count) {
    uint32_t oldest = m->first;

    while (m->count && time - m->times[m->first] > OVER) {
      oldest = m->first;
      m->first = (m->first + 1) % countof(m->times);
      m->count--;
    }

    if (time > m->times[oldest]) {
      m->rate = (float)((spin - m->turned[oldest]) / (2 * M_PI) /
                        (time - m->times[oldest]) * 60000);
    }
  }

  if (m->count == countof(m->times)) {
    m->first = (m->first + 1) % countof(m->times);
    m->count--;
  }

  uint32_t at = (m->first + m->count++) % countof(m->times);

  m->times[at] = m->last = time;
  m->turned[at] = spin;
  return m->rate;
}

// a spinner as lazer draws one with a skin of osu!, in a box of 640 by 480
// around the middle of the playfield, 8 pixels up.
static void legacy_spinner(scene *s, const aoku_play *p, uint32_t i,
                           double time) {
  // lazer's SPRITE_SCALE, and where in the box its pieces go.
  constexpr float SCALE = 0.625f;
  constexpr float TOP = 45 - 16;
  constexpr float CENTRE = TOP + 219;
  constexpr float METRE = 692 * SCALE;
  const aoku_object *o = &s->map->objects[i];
  const aoku_state *st = &p->states[i];
  const look *l = &s->look;
  double length = o->end_time - o->time;
  double start = o->time - o->fade_in;
  float alpha = clampf((float)((time - start) / o->fade_in), 0, 1) * s->shown;

  if (st->done) {
    alpha *= 1 - clampf((float)((time - st->done_time) / HIT_FADE), 0, 1);
  }

  if (alpha <= 0) {
    return;
  }

  aoku_place place = placed(s, p, i, time, false);
  float u = pixels(s) * place.scale_x;
  aoku_vec2 box = {place.at.x - 320, place.at.y - 240 - 8};
  float turn = (float)st->spin;
  float progress =
    st->spins_required
      ? clampf((float)(st->spin / (2 * M_PI) / st->spins_required), 0, 1)
      : 1;
  aoku_vec2 centre = to_screen(s, (aoku_vec2){box.x + 320, box.y + CENTRE});
  // the circle that closes on a spinner over its length.
  float closing =
    SCALE *
    (1.86f - (1.86f - 0.1f) * clampf((float)((time - o->time) / length), 0, 1));

  if (l->spinner_old) {
    stamp(s, &l->spinner_background, centre, SCALE * u, SCALE * u, s->roll,
          l->spinner_tint, alpha, false);
    stamp(s, &l->spinner_circle, centre, SCALE * u, SCALE * u, turn + s->roll,
          WHITE, alpha, false);

    // its metre fills by tenths, the next one blinking in.
    float filled = progress * 100;

    if (l->spinner_blinks) {
      filled = fminf(99, filled);
    }

    int32_t bars = (int32_t)filled / 10;

    if (l->spinner_blinks &&
        (float)rand() / (float)RAND_MAX < (float)((int32_t)filled % 10) / 10) {
      bars++;
    }

    float hidden = METRE - (float)bars / 10 * METRE;
    aoku_vec2 top = to_screen(s, (aoku_vec2){box.x, box.y + TOP});

    if (has(&l->spinner_metre)) {
      civue_dl_push_clip(
        &s->c->list, (civue_rect){top.x, top.y + hidden * u,
                                  top.x + l->spinner_metre.width * SCALE * u,
                                  top.y + l->spinner_metre.height * SCALE * u});
      skin_put(s->c, &l->spinner_metre, top, 0, 0, SCALE * u, SCALE * u, WHITE,
               alpha, false);
      civue_dl_pop_clip(&s->c->list);
    }

    stamp(s, &l->spinner_approach, centre, closing * u, closing * u, 0, WHITE,
          alpha, false);
  }
  else {
    float grown = SCALE * (0.8f + 0.2f * eased(EASE_OUT, progress)) * u;
    // the piece in its middle that does not turn reddens as time runs out.
    float late = clampf((float)((time - o->time) / length), 0, 1);
    float ratio = has(&l->spinner_middle2) ? 0.5f : 1;

    stamp(s, &l->spinner_glow, centre, grown, grown, s->roll, rgb(0x0397ff, 1),
          alpha * progress, true);
    stamp(s, &l->spinner_bottom, centre, grown, grown,
          turn * ratio / 3 + s->roll, WHITE, alpha, false);
    stamp(s, &l->spinner_top, centre, grown, grown, turn * ratio + s->roll,
          WHITE, alpha, false);
    stamp(s, &l->spinner_middle2, centre, grown, grown, turn + s->roll, WHITE,
          alpha, false);
    stamp(s, &l->spinner_middle, centre, grown, grown, s->roll,
          (civue_color){1, 1 - late, 1 - late, 1}, alpha, false);

    if (l->spinner_approaches) {
      stamp(s, &l->spinner_approach, centre, closing * u, closing * u, 0, WHITE,
            alpha, false);
    }
  }

  // how many turns a minute, in a frame that rises from under the screen.
  float rise =
    50 *
    (1 - eased(EASE_OUT, clampf((float)((time - start) / o->fade_in), 0, 1)));
  char text[32];

  skin_put(s->c, &l->spinner_rpm,
           to_screen(s, (aoku_vec2){box.x + 320 - 87, box.y + 445 + rise}), 0,
           0, SCALE * u, SCALE * u, WHITE, alpha, false);

  if (l->has_score) {
    snprintf(text, sizeof text, "%d",
             (int32_t)spins_a_minute(s, i, time, st->spin));
    skin_text(s->c, &l->score, text,
              to_screen(s, (aoku_vec2){box.x + 320 + 80, box.y + 448 + rise}),
              1, 0, SCALE * 0.9f * u, WHITE, alpha, false, false);
  }

  // "spin" shows until the first turn, or as the spinner ends.
  double leaving = fmin(400, length);
  float told = clampf(
    (float)((time - (o->time - o->fade_in / 2)) / (o->fade_in / 2)), 0, 1);

  if (time >= o->end_time - leaving) {
    told = fminf(
      told,
      1 - clampf((float)((time - (o->end_time - leaving)) / leaving), 0, 1));
  }

  if (s->spun.object == i && s->spun.turned) {
    told *= 1 - clampf((float)((time - s->spun.first) / 300), 0, 1);
  }

  stamp(s, &l->spinner_spin,
        to_screen(s, (aoku_vec2){box.x + 320, box.y + TOP + 335}), SCALE * u,
        SCALE * u, s->roll, WHITE, alpha * told, false);

  // "clear" drops in once the spinner made its turns.
  if (st->cleared || !st->spins_required) {
    double from =
      fmin(st->spins_required ? st->cleared_time : o->time, o->end_time - 400);
    double since = time - from;
    float shown = eased(EASE_OUT, clampf((float)(since / 400), 0, 1));
    float size =
      since < 240
        ? 2 - 1.2f * eased(EASE_OUT, clampf((float)(since / 240), 0, 1))
        : 0.8f + 0.2f * clampf((float)((since - 240) / 160), 0, 1);

    shown *= 1 - clampf((float)((time - (o->end_time - 50)) / 50), 0, 1);

    if (since >= 0) {
      stamp(s, &l->spinner_clear,
            to_screen(s, (aoku_vec2){box.x + 320, box.y + TOP + 115}),
            SCALE * size * u, SCALE * size * u, s->roll, WHITE, alpha * shown,
            false);
    }
  }

  // what the turns past the ones asked for are worth.
  if (s->spun.object == i && s->spun.bonus && l->has_score) {
    double since = time - s->spun.bonus_time;
    double life = s->spun.most ? 500 : 800;
    float t = clampf((float)(since / (s->spun.most ? 1000 : 800)), 0, 1);
    float size = s->spun.most ? 1.4f + 0.4f * eased(EASE_OUT, t)
                              : SCALE * (2 - 0.72f * eased(EASE_OUT, t));
    float shown = 1 - eased(EASE_OUT, clampf((float)(since / life), 0, 1));

    snprintf(text, sizeof text, "%u", s->spun.bonus);
    skin_text(s->c, &l->score, text,
              to_screen(s, (aoku_vec2){box.x + 320, box.y + TOP + 299}), 0.5f,
              0.5f, size * u, WHITE, alpha * shown, false, false);
  }
}

static void spinner(scene *s, const aoku_play *p, uint32_t i, double time) {
  const aoku_beatmap *b = s->map;
  const aoku_object *o = &b->objects[i];
  const aoku_state *st = &p->states[i];

  if (legacy(s)) {
    legacy_spinner(s, p, i, time);
    return;
  }

  float alpha =
    clampf((float)((time - (o->time - o->preempt)) / o->fade_in), 0, 1);

  if (st->done) {
    alpha = 1 - clampf((float)((time - st->done_time) / HIT_FADE), 0, 1);
  }

  alpha *= s->shown;

  if (alpha <= 0) {
    return;
  }

  aoku_place place = placed(s, p, i, time, false);
  aoku_vec2 at = to_screen(s, place.at);
  float reach = 150 * pixels(s) * place.scale_x;
  float progress =
    st->spins_required
      ? clampf((float)(st->spin / (2 * M_PI) / st->spins_required), 0, 1)
      : 1;
  civue_color color = progress >= 1 ? rgb(0x66ddff, alpha) : fade(WHITE, alpha);

  ring(&s->c->list, at, reach, fade(color, 0.8f), fmaxf(3 * s->k, 2));
  disc(&s->c->list, at, reach * 0.92f * progress, fade(color, 0.18f),
       (civue_color){}, 0);
  disc(&s->c->list, at, 6 * s->k, color, (civue_color){}, 0);

  // a dot that goes round as the spinner is turned.
  aoku_vec2 dot = {at.x + reach * (float)cos(st->spin + s->roll),
                   at.y + reach * (float)sin(st->spin + s->roll)};

  disc(&s->c->list, dot, 10 * s->k, color, (civue_color){}, 0);

  if (time >= o->time && !st->done) {
    canvas_label(s->c, progress >= 1 ? "clear" : "spin",
                 (aoku_vec2){at.x, at.y + reach * 0.55f}, 22 * s->k, 600,
                 fade(color, 0.9f), 0.5f);
  }
}

/* ========================================================================== */
/* what was judged, and the rest of the screen.                               */
/* ========================================================================== */

void scene_scores(scene *s, const hud_score *scores, uint32_t count,
                  const char *player, const char *country) {
  // aoku asks the internet for none, which lazer then knows to be all.
  hud_scores(s->hud, scores, count, false, player, country);
}

void scene_details(scene *s, const library_map *m) {
  hud_details(s->hud, m);
}

void scene_mod_icons(scene *s, mod_select *m) {
  hud_mod_icons(s->hud, m);
}

uint32_t scene_sounds(scene *s) {
  return hud_sounds(s->hud);
}

void scene_judged(scene *s, const aoku_play *p, const aoku_judgement *j) {
  const aoku_object *judged = &s->map->objects[j->object];

  hud_judged(s->hud, p, j);

  if (judged->kind == AOKU_SLIDER && !j->shake &&
      (j->part == AOKU_PART_TICK || j->part == AOKU_PART_REPEAT ||
       j->part == AOKU_PART_TAIL)) {
    node_judged(s, p, j);
  }

  // the turns of a spinner: the first hides what tells to spin, those past
  // what it asks show what they are worth.
  if (judged->kind == AOKU_SPINNER &&
      (j->result == AOKU_RESULT_SPIN || j->result == AOKU_RESULT_SPIN_BONUS)) {
    const aoku_state *st = &p->states[j->object];

    if (s->spun.object != j->object || !s->spun.turned) {
      s->spun = (typeof(s->spun)){
        .object = j->object, .turned = true, .first = j->time};
    }

    if (j->result == AOKU_RESULT_SPIN_BONUS) {
      // the play counts the turn once it is judged.
      int64_t past = (int64_t)st->spins + 1 - st->spins_required - 2;

      past = past < 0 ? 0 : past > st->spins_bonus ? st->spins_bonus : past;
      s->spun.bonus = (uint32_t)past * 50;
      s->spun.most = past == st->spins_bonus;
      s->spun.bonus_time = j->time;
    }
  }

  // bubbles leaves a bubble where anything but a slider itself or the turn
  // of a spinner was judged, and shows no judgement.
  if (mod(s, AOKU_MOD_BU)) {
    const aoku_object *o = &s->map->objects[j->object];

    if (!j->whole && !j->shake && j->result != AOKU_RESULT_SPIN &&
        j->result != AOKU_RESULT_SPIN_BONUS) {
      s->bubbles[s->nbubbles++ % countof(s->bubbles)] = (bubble){
        .at = j->at,
        .time = j->time,
        .color = combo_color(s, o),
        .grow = s->cursor_grow,
        .hit = j->result != AOKU_RESULT_MISS &&
               j->result != AOKU_RESULT_TICK_MISS &&
               j->result != AOKU_RESULT_TAIL_MISS &&
               j->result != AOKU_RESULT_SMALL_TICK_MISS,
      };
    }

    return;
  }

  // great needs no saying, and the points of a spinner show in the score.
  if (j->shake || j->result == AOKU_RESULT_GREAT ||
      j->result == AOKU_RESULT_TICK_HIT || j->result == AOKU_RESULT_TAIL_HIT ||
      j->result == AOKU_RESULT_SPIN || j->result == AOKU_RESULT_SPIN_BONUS ||
      j->result == AOKU_RESULT_TAIL_MISS) {
    return;
  }

  s->popups[s->npopups++ % countof(s->popups)].j = *j;
}

static void popups(scene *s, double time) {
  uint32_t count =
    s->npopups < countof(s->popups) ? s->npopups : countof(s->popups);

  for (uint32_t i = 0; i < count; i++) {
    const aoku_judgement *j = &s->popups[i].j;
    float t = (float)((time - j->time) / POPUP_LIFE);

    if (t < 0 || t >= 1) {
      continue;
    }

    aoku_vec2 at = to_screen(s, j->at);
    float alpha = t < 0.6f ? 1 : 1 - (t - 0.6f) / 0.4f;
    // grows into its size.
    float size = s->map->radius * s->k * 0.85f;
    float grown = (0.7f + 0.15f * fminf(t * 6, 1)) / 0.85f;

    const skin_texture *shown = j->result == AOKU_RESULT_MISS ? &s->look.hits[0]
                                : j->result == AOKU_RESULT_MEH
                                  ? &s->look.hits[1]
                                : j->result == AOKU_RESULT_OK ? &s->look.hits[2]
                                                              : nullptr;

    if (shown && has(shown)) {
      skin_stamp(s->c, shown, at,
                 skin_scale(s) * (0.85f + 0.15f * fminf(t * 6, 1)), alpha);
      continue;
    }

    switch (j->result) {
      case AOKU_RESULT_MISS:
        canvas_label_scaled(s->c, "miss", at, size, grown, 700,
                            rgb(0xff4455, alpha), 0.5f);
        break;

      case AOKU_RESULT_MEH:
        canvas_label_scaled(s->c, "50", at, size, grown, 700,
                            rgb(0xffb347, alpha), 0.5f);
        break;

      case AOKU_RESULT_OK:
        canvas_label_scaled(s->c, "100", at, size, grown, 700,
                            rgb(0x7be37b, alpha), 0.5f);
        break;

      case AOKU_RESULT_TICK_MISS:
        disc(&s->c->list, at, size * grown * 0.2f, rgb(0xff4455, alpha),
             (civue_color){}, 0);
        break;

      default:
        break;
    }
  }
}

// the trail lazer gives the skin, for a pointer `size` as big as it is made.
static trail_style trail_of(scene *s, float size) {
  const skin *sk = s->set.skin;
  float k = s->k * size;

  if (legacy(s)) {
    bool disjoint = s->look.trail_disjoint;

    // stable's images are 1.6 times as large as lazer's.
    return (trail_style){.image = &s->look.trail,
                         .k = k / 1.6f,
                         .interval = 1 / fmaxf(s->set.cursor_size, 1),
                         .alpha = 1,
                         .exponent = 1,
                         .fade = disjoint ? 150 : 500,
                         .added = !disjoint,
                         .disjoint = disjoint,
                         .centred = !disjoint || s->look.trail_centred,
                         .avoids = !disjoint,
                         .turns = s->look.trail_turns};
  }

  if (!has(&s->plain_trail)) {
    // the image is made for twice the size it is shown at.
    canvas_image built =
      canvas_image_built(s->c, "Textures/Cursor/cursortrail.png");

    s->plain_trail = (skin_texture){.image = built,
                                    .density = 2,
                                    .uv = {0, 0, 1, 1},
                                    .width = (float)built.width / 2,
                                    .height = (float)built.height / 2};
  }

  bool argon = !sk || !sk->l || sk->l->skin_kind == LIBRARY_SKIN_ARGON ||
               sk->l->skin_kind == LIBRARY_SKIN_ARGON_PRO;

  // lazer's ArgonCursorTrail, then the DefaultCursorTrail of the others.
  if (argon) {
    return (trail_style){.image = &s->plain_trail,
                         .k = 0.4f * k,
                         .interval = 0.4f,
                         .alpha = 0.8f,
                         .exponent = 4,
                         .fade = 300,
                         .added = true,
                         .centred = true};
  }

  return (trail_style){.image = &s->plain_trail,
                       .k = 0.5f * k,
                       .interval = 1,
                       .alpha = 1,
                       .exponent = 1.7f,
                       .fade = 300,
                       .centred = true};
}

// the trail made anew, nothing left of it.
static void trail_clear(trail *t) {
  t->begun = false;
  t->next = t->count = 0;
}

static void trail_add(trail *t, aoku_vec2 at, double time, float grown) {
  t->parts[t->next] = (trail_part){at, time, grown};
  t->next = (t->next + 1) % TRAIL_PARTS;
  t->count += t->count < TRAIL_PARTS;
}

// the parts lazer leaves on the way to `to`, every `interval` pixels from
// the last one.
static void trail_follow(trail *t, aoku_vec2 to, float interval, bool avoids,
                         double time, float grown) {
  aoku_vec2 from = t->last;
  float dx = to.x - from.x;
  float dy = to.y - from.y;
  float distance = hypotf(dx, dy);
  float stop = distance - (avoids ? interval : 0);

  if (!(interval > 0)) {
    return;
  }

  for (float d = interval; d < stop; d += interval) {
    t->last =
      (aoku_vec2){from.x + dx / distance * d, from.y + dy / distance * d};
    trail_add(t, t->last, time, grown);
  }
}

// lazer's CursorTrail as the pointer `p` leaves it, its clock at `now`
// unless `frozen`, when nothing of it moves.
static void draw_trail(scene *s, trail *t, const scene_cursor *p, double now,
                       bool frozen) {
  if (!s->set.trail) {
    return;
  }

  trail_style st = trail_of(s, p->size);
  float width = st.image->width * st.k;
  aoku_vec2 at = p->at;

  if (!has(st.image)) {
    return;
  }

  // lazer moves its parts as the pointer moves, before the frame updates
  // its clock: they start a frame old.
  if (!frozen) {
    if (!t->begun) {
      t->begun = true;
      t->moved = false;
      t->seen = at;
      t->time = now;
      t->added = -INFINITY;
    }

    double before = t->time;
    bool moved = at.x != t->seen.x || at.y != t->seen.y;

    t->time = now;

    // the first move only says where the pointer is.
    if (moved && t->moved && !st.disjoint) {
      trail_follow(t, at, width / 2.5f * st.interval, st.avoids, before,
                   p->grown);
    }
    else if (moved) {
      t->last = at;
    }

    t->moved = t->moved || moved;
    t->seen = at;

    if (st.disjoint && t->moved && now - t->added >= 1000.0 / 60) {
      t->added = now;
      trail_add(t, at, now, p->grown);
    }
  }

  float anchor = st.centred ? 0.5f : 0;
  float turn = st.turns ? p->turn : 0;

  for (uint32_t i = 0; i < t->count; i++) {
    const trail_part *part = &t->parts[i];
    double left = 1 - (t->time - part->time) / st.fade;

    if (left > 0) {
      float shown = powf((float)fmin(left, 1), st.exponent);

      civue_dl_set_turn(&s->c->list, turn,
                        (civue_vec2){part->at.x, part->at.y});
      skin_put(s->c, st.image, part->at, anchor, anchor, st.k * part->grown,
               st.k * part->grown, CANVAS_WHITE, p->alpha * st.alpha * shown,
               st.added);
    }
  }

  civue_dl_set_turn(&s->c->list, 0, (civue_vec2){});
}

// the pointer, and where it just was when it leaves a trail. lazer's resume
// overlay hides it but not its trail, which stays as it was: nothing of the
// play moves while it is stopped, but for a replay watched. its
// OsuCursorContainer grows it on a press of either button, and shrinks it
// back once neither is held, in the time of the play.
static void cursor(scene *s, const aoku_play *p, aoku_vec2 at, double time,
                   const scene_hud *h) {
  uint32_t keys = p->keys & (AOKU_KEY_LEFT | AOKU_KEY_RIGHT);
  float size = s->set.cursor_size * s->cursor_grow;

  // lazer makes it smaller as the circles get smaller.
  if (s->set.cursor_follows) {
    size *= 0.9f * (1 - 0.7f * (s->map->cs - 5) / 5);
  }

  if (keys & ~s->cursor_keys) {
    canvas_cursor_expand(s->c, &s->cursor_expand, time);
  }
  else if (!keys && s->cursor_keys) {
    canvas_cursor_contract(s->c, &s->cursor_expand, time);
  }

  s->cursor_keys = keys;

  scene_cursor shown = {.at = at,
                        .size = size,
                        .grown = tween_at(&s->cursor_expand, time),
                        .turn = canvas_cursor_turn(s->c, time),
                        .alpha = s->cursor_alpha};

  draw_trail(s, &s->play_trail, &shown, h->now, h->stopped && !h->watching);

  if (!h->resuming) {
    canvas_play_cursor(s->c, at, s->k, size, shown.grown, shown.turn,
                       fade(CANVAS_WHITE, shown.alpha));
  }
}

void scene_local_cursor(scene *s, const scene_cursor *p, double time) {
  draw_trail(s, &s->local_trail, p, time, false);
  canvas_play_cursor(s->c, p->at, s->k, p->size, p->grown, p->turn,
                     fade(CANVAS_WHITE, p->alpha));
}

/* ========================================================================== */
/* what the mods lay over the play.                                           */
/* ========================================================================== */

// lazer's break time: in a break long enough to have an effect, until the
// break overlay starts fading out, before the play starts and once it ended.
static bool resting(const scene *s, const aoku_play *p, double time) {
  const aoku_beatmap *b = s->map;

  for (uint32_t i = 0; i < b->nbreaks; i++) {
    const aoku_break *r = &b->breaks[i];

    if (r->end - r->start >= 650 && time >= r->start && time < r->end - 325) {
      return true;
    }
  }

  return (b->nobjects &&
          time < b->objects[0].time - fmax(2000, b->objects[0].preempt)) ||
         aoku_play_over(p);
}

// no scope fades the pointer out as the combo grows, and bloom grows it,
// each going a tenth of a second towards where it heads. breaks and
// spinners show it.
static void pointer(scene *s, const aoku_play *p, double time, double elapsed) {
  constexpr double TRANSITION = 100;
  float step = clampf((float)(elapsed / TRANSITION), 0, 1);
  bool rest = resting(s, p, time);

  if (mod(s, AOKU_MOD_NS)) {
    float combo = value(s, AOKU_MOD_NS, AOKU_NS_COMBO);
    float target = combo == 0 ? 0 : fmaxf(0.0002f, 1 - p->combo / combo);

    for (uint32_t i = 0; i < s->map->nobjects && !rest; i++) {
      const aoku_object *o = &s->map->objects[i];

      rest = o->kind == AOKU_SPINNER && time >= o->time - TRANSITION &&
             time < o->end_time;
    }

    s->cursor_alpha = lerp(s->cursor_alpha, rest ? 1 : target, step);
  }

  if (mod(s, AOKU_MOD_BM)) {
    float most = value(s, AOKU_MOD_BM, AOKU_BM_SIZE);
    float size =
      clampf(most * p->combo / value(s, AOKU_MOD_BM, AOKU_BM_COMBO), 1, most);

    s->cursor_grow = rest ? 1 : lerp(s->cursor_grow, size, step);
  }
}

// bubbles grow as long as the objects show, then pop.
static void bubbles(scene *s, const aoku_play *p, double time) {
  const aoku_object *first = &s->map->objects[0];
  float size = s->map->radius * 1.9f * pixels(s);
  double life = 1700 + pow(first->preempt * 2, 1.07f);
  uint32_t count =
    s->nbubbles < countof(s->bubbles) ? s->nbubbles : countof(s->bubbles);

  for (uint32_t i = 0; i < count; i++) {
    bubble *b = &s->bubbles[i];
    float t = (float)((time - b->time) / life);

    if (b->grow < 0) {
      b->grow = fminf(1.75f, 1.25f + 0.005f * p->combo);
    }

    if (t < 0 || t >= 1) {
      continue;
    }

    float scale =
      t < 0.8f
        ? 1 + (b->grow - 1) * t / 0.8f
        : b->grow * (1 + 0.5f * eased(EASE_OUT_QUINT, (t - 0.8f) / 0.2f));
    float alpha = t < 0.8f ? 1 : 1 - sqrtf(1 - powf(1 - (t - 0.8f) / 0.2f, 2));
    float radius = size * scale / 2;
    aoku_vec2 at = to_screen(s, b->at);

    if (!b->hit) {
      disc(&s->c->list, at, radius, (civue_color){0, 0, 0, alpha},
           (civue_color){}, 0);
      continue;
    }

    // a ripple of white goes in towards its edge.
    civue_color inside = darken(b->color, 1 / 1.1f);
    float ripple = eased(EASE_OUT_QUINT, clampf(t / 0.3f, 0, 1));
    float border = t < 0.3f   ? size / 3.5f + (2 - size / 3.5f) * ripple
                   : t < 0.8f ? 2
                              : 0;
    civue_color edge = {1 + (inside.r - 1) * ripple,
                        1 + (inside.g - 1) * ripple,
                        1 + (inside.b - 1) * ripple, 1};

    disc(&s->c->list, at, radius, fade(inside, alpha), fade(edge, alpha),
         border * scale);
  }
}

// flashlight: dark all over but a circle of light that follows the pointer,
// smaller as the combo grows, larger in breaks, darker while a slider is
// followed.
static void flashlight(scene *s, const aoku_play *p, double time,
                       double elapsed) {
  constexpr double SPEED = 1.875 / 1000;
  constexpr float BASE = 125;
  constexpr uint32_t BANDS = 12;
  double delay = value(s, AOKU_MOD_FL, AOKU_FL_FOLLOW_DELAY);
  bool rest = resting(s, p, time);
  float target = BASE * value(s, AOKU_MOD_FL, AOKU_FL_SIZE);

  if (rest) {
    target *= 2.5f;
  }
  else if (value(s, AOKU_MOD_FL, AOKU_FL_COMBO_SIZE)) {
    target *= p->combo >= 200 ? 0.625f : p->combo >= 100 ? 0.8125f : 1;
  }

  // lazer only moves it when the pointer moves.
  if (p->cursor.x != s->light_cursor.x || p->cursor.y != s->light_cursor.y) {
    float t = (float)(fmin(fabs(elapsed), delay) / delay);

    t = eased(EASE_OUT, t);
    s->light.x += (p->cursor.x - s->light.x) * t;
    s->light.y += (p->cursor.y - s->light.y) * t;
    s->light_cursor = p->cursor;
  }

  // it starts at its size, then heads for another at a steady speed,
  // leaving a break a little late.
  if (s->light_target == 0) {
    tween_set(&s->light_size, target);
    s->light_target = target;
  }

  if (target != s->light_target) {
    float now = tween_at(&s->light_size, time);
    double length = fabsf(now - target) / BASE / SPEED;
    double late = s->light_resting && !rest ? 325 : 0;

    tween_to(&s->light_size, time, target, late, length, EASE_NONE);
    s->light_target = target;
  }

  s->light_resting = rest;

  float dim = 0;

  for (uint32_t i = s->first; i < s->map->nobjects; i++) {
    const aoku_object *o = &s->map->objects[i];

    if (o->time - o->preempt > time) {
      break;
    }

    if (o->kind == AOKU_SLIDER && p->states[i].tracking && time >= o->time) {
      dim = 0.8f;
    }
  }

  aoku_vec2 at = to_screen(s, s->light);
  float radius = tween_at(&s->light_size, time) * pixels(s);
  float far = hypotf((float)s->width, (float)s->height) + radius * 2;
  float soft = radius * 1.4f;

  if (dim > 0) {
    disc(&s->c->list, at, radius, (civue_color){0, 0, 0, dim}, (civue_color){},
         0);
  }

  // the shader's smoothstep, a band at a time.
  for (uint32_t i = 0; i < BANDS; i++) {
    float from = radius + (soft - radius) * i / BANDS;
    float to = radius + (soft - radius) * (i + 1) / BANDS;
    float x = (i + 0.5f) / BANDS;
    float a = x * x * (3 - 2 * x);

    ring(&s->c->list, at, to, (civue_color){0, 0, 0, a + (1 - a) * dim},
         to - from);
  }

  ring(&s->c->list, at, soft + far, (civue_color){0, 0, 0, 1}, far);
}

// how open blinds are for breaks: shut from a while after the first object
// shows, opening before a break and shutting again after it, bouncing.
static float blinds_open(const scene *s, double time) {
  const aoku_beatmap *b = s->map;
  tween t = {};

  if (!b->nobjects) {
    return 0;
  }

  double first = b->objects[0].time - b->objects[0].preempt + 250;

  // in the order lazer starts them, each from where the one before got.
  if (time >= first) {
    t = (tween){0, 1, first, 2500, EASE_NONE};
  }

  for (uint32_t i = 0; i < b->nbreaks; i++) {
    const aoku_break *r = &b->breaks[i];

    if (r->end - r->start < 650 || time < r->start - 500) {
      continue;
    }

    tween_to(&t, r->start - 500, 0, 0, 1000, EASE_OUT_SINE);

    if (time >= r->end + 250) {
      tween_to(&t, r->end + 250, 1, 0, 2500, EASE_NONE);
    }
  }

  // lazer's OutBounce, which the tweens here do not have.
  if (t.to == 1 && t.length > 0 && time < t.start + t.length) {
    float x = (float)((time - t.start) / t.length);
    float y =
      x < 1 / 2.75f ? 7.5625f * x * x
      : x < 2 / 2.75f
        ? 7.5625f * (x - 1.5f / 2.75f) * (x - 1.5f / 2.75f) + 0.75f
      : x < 2.5f / 2.75f
        ? 7.5625f * (x - 2.25f / 2.75f) * (x - 2.25f / 2.75f) + 0.9375f
        : 7.5625f * (x - 2.625f / 2.75f) * (x - 2.625f / 2.75f) + 0.984375f;

    return t.from + (t.to - t.from) * y;
  }

  return tween_at(&t, time);
}

// blinds: two panels closing in on the playfield as the health is high.
static void blinds(scene *s, const aoku_play *p, double time) {
  float w = (float)s->width;
  float h = (float)s->height;
  float u = fminf(w / 1024, h / 768);
  float start, end;

  if (!s->blinds.texture) {
    s->blinds =
      canvas_image_built(s->c, "Textures/Gameplay/osu/blinds-panel.png");
  }

  if (p->health != s->closed_health) {
    tween_to(&s->closed, time, (float)p->health, 0, 200, EASE_OUT_QUINT);
    s->closed_health = p->health;
  }

  if (s->roll == 0) {
    start = to_screen(s, (aoku_vec2){0, 0}).x;
    end = to_screen(s, (aoku_vec2){AOKU_FIELD_WIDTH, 0}).x;
  }
  else {
    // lazer measures a turned playfield by its diagonal, in its own size.
    float middle =
      to_screen(s, (aoku_vec2){AOKU_FIELD_WIDTH / 2, AOKU_FIELD_HEIGHT / 2}).x;
    float half = hypotf(AOKU_FIELD_WIDTH, AOKU_FIELD_HEIGHT) / 2 * u;

    start = middle - half;
    end = middle + half;
  }

  float raw = end - start;

  start -= raw * 0.05f;
  end += raw * 0.05f;

  float gap = clampf(tween_at(&s->closed, time), 0, 1) * blinds_open(s, time);
  float width = (end - start) * 0.5f * (0.6f * gap * gap + 0.4f * gap);
  // the panel is twice the size it is shown at.
  float pw = (float)s->blinds.width / 2 * u;
  float ph = (float)s->blinds.height / 2 * u;
  civue_draw_list *d = &s->c->list;
  civue_color black = {0, 0, 0, 1};
  civue_rect panels[4] = {
    {start - pw, 0, start, ph},
    {start + width - pw, 0, start + width, ph},
    {end, 0, end + pw, ph},
    {end - width, 0, end - width + pw, ph},
  };

  civue_dl_fill(d, (civue_rect){0, 0, start + width, h}, 0, black);
  civue_dl_fill(d, (civue_rect){end - width, 0, w, h}, 0, black);

  for (uint32_t i = 0; i < countof(panels); i++) {
    if (!s->blinds.texture) {
      break;
    }

    civue_dl_image(d, s->blinds.texture, panels[i], (float[4]){0, 0, 1, 1}, 1,
                   0, false);

    // the panels behind are grey.
    if (i % 2 == 0) {
      civue_dl_fill(d, panels[i], 0, (civue_color){0, 0, 0, 0.5f});
    }
  }
}

/* ========================================================================== */
/* follow points.                                                             */
/* ========================================================================== */

// one of lazer's follow points where no skin of osu! draws it: argon's two
// chevrons, or the lit dot of its other skins.
static void plain_point(scene *s, aoku_vec2 at, float k, float turn,
                        float alpha) {
  const skin *sk = s->set.skin;
  bool argon = !sk || !sk->l || sk->l->skin_kind == LIBRARY_SKIN_ARGON ||
               sk->l->skin_kind == LIBRARY_SKIN_ARGON_PRO;

  if (!argon) {
    float half = 4 * k;
    civue_rect dot = {at.x - half, at.y - half, at.x + half, at.y + half};
    uint32_t first = s->c->list.quads.len;

    // the dot and the glow lazer gives it, both added.
    shape_shadow(s->c, dot, 0, half, 4 * k, false, fade(WHITE, 0.2f * alpha));
    civue_dl_fill(&s->c->list, dot, half, fade(WHITE, 0.5f * alpha));
    canvas_added_since(s->c, first);
    return;
  }

  // the first of the two is a fifth as bright.
  civue_dl_set_turn(&s->c->list, turn, (civue_vec2){at.x, at.y});
  canvas_icon(s->c, ICON_RIGHT, (aoku_vec2){at.x - 2 * k, at.y}, 8 * k,
              rgb(0xdc3e68, 0.2f * alpha));
  canvas_icon(s->c, ICON_RIGHT, (aoku_vec2){at.x + 2 * k, at.y}, 8 * k,
              rgb(0xdc3e68, alpha));
  civue_dl_set_turn(&s->c->list, 0, (civue_vec2){});
}

// lazer's FollowPointConnection: points every 32 pixels between an object
// and the next of its combo, each coming in ahead of the time its place on
// the way is reached.
static void follow_points(scene *s, const aoku_play *p, double time) {
  static constexpr int32_t SPACING = 32;
  static constexpr double MOVE = 400;
  const aoku_beatmap *b = s->map;
  const look *l = &s->look;

  for (uint32_t i = s->first ? s->first - 1 : 0; i + 1 < b->nobjects; i++) {
    const aoku_object *from = &b->objects[i];
    const aoku_object *to = &b->objects[i + 1];
    double preempt = 800 * fmin(1, from->preempt / 450);

    if (from->end_time - preempt > time) {
      break;
    }

    if (to->new_combo || from->kind == AOKU_SPINNER ||
        to->kind == AOKU_SPINNER || time >= to->time + MOVE) {
      continue;
    }

    aoku_vec2 a = aoku_play_position(p, i);
    aoku_vec2 e = aoku_play_position(p, i + 1);

    if (from->kind == AOKU_SLIDER) {
      float stacked = aoku_stack_offset(b, from);

      a = (aoku_vec2){from->end_at.x + stacked, from->end_at.y + stacked};
    }

    aoku_vec2 d = {e.x - a.x, e.y - a.y};
    int32_t far = (int32_t)hypotf(d.x, d.y);
    float turn = atan2f(d.y, d.x) + s->roll;

    for (int32_t at = SPACING * 3 / 2; at < far - SPACING; at += SPACING) {
      float part = (float)at / (float)far;
      double out = from->end_time + part * (to->time - from->end_time);
      double in = out - preempt;

      if (time < in || time >= out + MOVE) {
        continue;
      }

      float come = clampf((float)((time - in) / MOVE), 0, 1);
      float moved = eased(EASE_OUT, come);
      float alpha = time < out ? come : 1 - (float)((time - out) / MOVE);
      float k = pixels(s) * b->scale * (1.5f - 0.5f * moved);
      float along = part - 0.1f * (1 - moved);
      aoku_vec2 where =
        to_screen(s, (aoku_vec2){a.x + d.x * along, a.y + d.y * along});

      if (!legacy(s)) {
        plain_point(s, where, k, turn, alpha);
      }
      else if (l->npoints) {
        uint32_t frame = (uint32_t)((time - in) / l->points_frame);

        stamp(s, &l->points[frame % l->npoints], where, k, k, turn, WHITE,
              alpha, false);
      }
    }
  }
}

/* ========================================================================== */
/* the hud.                                                                   */
/* ========================================================================== */

// the score as the player set lazer to show it.
static uint64_t shown_score(const scene *s, const aoku_play *p) {
  uint64_t score = aoku_play_score(p);

  if (s->set.classic) {
    // lazer's way of making a score look like the ones osu! used to give:
    // it grows with the square of how many objects there are.
    double objects = s->map->nobjects;

    score = (uint64_t)llround((objects * objects * 32.57 + 100000) *
                              (double)score / 1000000);
  }

  return score;
}

static void labels(scene *s, const scene_hud *h) {
  float unit = (float)s->height / 720;
  float margin = 24 * unit;
  char text[96];

  if (h->fps > 0) {
    snprintf(text, sizeof text, "%.0f fps  %.2f ms", h->fps, h->frame_ms);
    canvas_label(s->c, text, (aoku_vec2){margin, margin + 8 * unit}, 14 * unit,
                 500, fade(WHITE, 0.6f), 0);
  }
}

/* ========================================================================== */
/* the frame.                                                                 */
/* ========================================================================== */

void scene_resize(scene *s, uint32_t width, uint32_t height) {
  if (width == s->width && height == s->height) {
    return;
  }

  s->width = width;
  s->height = height;
  s->k = fminf((float)height * FIELD_SHARE / AOKU_FIELD_HEIGHT,
               (float)width * 0.9f / AOKU_FIELD_WIDTH);
  s->ox = ((float)width - AOKU_FIELD_WIDTH * s->k) / 2;
  s->oy =
    ((float)height - AOKU_FIELD_HEIGHT * s->k) / 2 + (float)height * SHIFT;

  // the bodies were drawn for another size.
  drop_bodies(s);
}

// what lazer's FailAnimationContainer holds turns about the middle of the
// surface, as it drops an object about its own middle.
static void tumble(scene *s, const aoku_play *p, uint32_t i, double time,
                   uint32_t first) {
  float fall = dropped(s, i, time);

  if (fall > 0) {
    canvas_turn_since(s->c, first, to_screen(s, placed(s, p, i, time, true).at),
                      tumble_turn(s, i) * fall);
  }
}

void scene_draw(scene *s, const aoku_play *p, double time, const scene_hud *h) {
  const aoku_beatmap *b = s->map;
  canvas *c = s->c;
  civue_rect all = {0, 0, (float)s->width, (float)s->height};
  aoku_vec2 middle = {(float)s->width / 2, (float)s->height / 2};
  double elapsed = fmax(time - s->last, 0);
  // how far into lazer's fail animation the play is, in real time.
  float fell = h->failing ? clampf((float)(h->failed / FALL), 0, 1) : 0;

  s->last = time;
  s->failing = h->failing;
  s->fail_time = h->fail_time;

  // barrel roll turns the playfield and shrinks it to fit as it turns.
  s->roll = 0;
  s->view = 1;

  if (mod(s, AOKU_MOD_BR)) {
    float turns = (float)(time / 60000 * value(s, AOKU_MOD_BR, AOKU_BR_SPEED));

    s->roll = (value(s, AOKU_MOD_BR, AOKU_BR_DIRECTION) ? -1 : 1) * turns * 2 *
              (float)M_PI;
    s->view = AOKU_FIELD_HEIGHT / AOKU_FIELD_WIDTH;
  }

  s->kiai = kiai_flash(b, time);
  // the objects of a failing play fade out over half of the animation, in
  // the time of the map.
  s->shown = h->failing
               ? 1 - clampf((float)((time - h->fail_time) / (FALL / 2)), 0, 1)
               : 1;

  // what is behind goes to 0.3 of its light, and the play is masked over a
  // black box.
  uint32_t content = c->list.quads.len;

  if (h->failing) {
    civue_dl_fill(&c->list, all, 0,
                  rgb(0x000000, 0.7f * clampf((float)(h->failed / 60), 0, 1)));
    content = c->list.quads.len;
    civue_dl_push_clip(&c->list, all);
    civue_dl_fill(&c->list, all, 0, rgb(0x000000, 1));
  }

  // objects that are done and faded show no more, and free their body.
  while (s->first < b->nobjects) {
    const aoku_object *o = &b->objects[s->first];
    const aoku_state *st = &p->states[s->first];

    if (!st->done || time < st->done_time + HIT_FADE) {
      break;
    }

    if (o->kind == AOKU_SLIDER) {
      drop_body(s, o->slider);
    }

    s->first++;
  }

  uint32_t end = s->first;

  while (end < b->nobjects &&
         b->objects[end].time - b->objects[end].preempt <= time) {
    end++;
  }

  follow_points(s, p, time);

  // the earliest object is drawn last, over the ones that come after it.
  for (uint32_t i = end; i-- > s->first;) {
    const aoku_object *o = &b->objects[i];
    const aoku_state *st = &p->states[i];

    if (st->done && time >= st->done_time + HIT_FADE) {
      continue;
    }

    uint32_t first = c->list.quads.len;

    switch (o->kind) {
      case AOKU_CIRCLE:
        circle(s, p, i, time, LAYER_CIRCLE | LAYER_OVER);
        break;

      case AOKU_SLIDER:
        slider(s, p, i, time);
        break;

      case AOKU_SPINNER:
        spinner(s, p, i, time);
        break;
    }

    tumble(s, p, i, time, first);
  }

  for (uint32_t i = end; i-- > s->first;) {
    uint32_t first = c->list.quads.len;

    approach(s, p, i, time);
    tumble(s, p, i, time, first);
  }

  if (mod(s, AOKU_MOD_BU)) {
    bubbles(s, p, time);
  }
  else {
    popups(s, time);
  }

  pointer(s, p, time, elapsed);

  // lazer's resume overlay has a cursor of its own each time it shows.
  if (!h->resuming) {
    trail_clear(&s->local_trail);
  }

  cursor(s, p, to_screen(s, p->cursor), time, h);

  if (mod(s, AOKU_MOD_FL)) {
    flashlight(s, p, time, elapsed);
  }

  if (mod(s, AOKU_MOD_BL)) {
    blinds(s, p, time);
  }

  if (h->above) {
    h->above(h->above_ctx);
  }

  if (s->set.hud) {
    hud_draw(s->hud, p,
             &(hud_frame){
               .width = s->width,
               .height = s->height,
               .scale = s->set.ui_scale,
               .time = time,
               .elapsed = elapsed,
               .start = h->start,
               .score = shown_score(s, p),
               .digits = s->set.classic ? 8 : 6,
               .classic = s->set.classic,
               .keys = h->watching || h->keys,
               .watching = h->watching,
               .resting = resting(s, p, time),
               .board = s->set.leaderboard,
               .rate = h->rate,
               .pointer = h->pointer,
               .flagless = s->set.flagless,
             });
  }

  // what failed greys to half, shrinks and turns a degree, and a red flash
  // fades over it.
  if (h->failing) {
    float squeeze = eased(EASE_OUT_QUART, fell);

    civue_dl_fill(&c->list, all, 0, rgb(0x000000, 0.5f * fell));
    civue_dl_pop_clip(&c->list);
    canvas_scale_since(c, content, middle, 1 - 0.15f * squeeze);
    canvas_turn_since(c, content, middle, (float)M_PI / 180 * squeeze);

    if (s->set.fade_low) {
      uint32_t flash = c->list.quads.len;

      civue_dl_fill(
        &c->list, all, 0,
        rgb(0xff0000, 0.6f * (1 - clampf((float)(h->failed / 1000), 0, 1))));
      canvas_added_since(c, flash);
    }
  }

  labels(s, h);
}

void scene_load(scene *s, const aoku_beatmap *original, const aoku_mods *mods,
                const aoku_beatmap *b) {
  drop_bodies(s);

  free(s->bodies);
  free(s->tones);
  free(s->marks);
  s->map = b;
  hud_start(s->hud, original, mods, b);
  s->bodies = calloc(b->nsliders ? b->nsliders : 1, sizeof *s->bodies);
  s->nbodies = s->bodies ? b->nsliders : 0;
  s->marks = calloc(b->nnodes ? b->nnodes : 1, sizeof *s->marks);
  memset(s->follows, 0, sizeof s->follows);
  s->nfollows = 0;
  s->spins = (spins){};
  s->spun = (typeof(s->spun)){};
  s->tones = nullptr;
  s->first = 0;
  s->npopups = 0;
  trail_clear(&s->play_trail);
  trail_clear(&s->local_trail);
  tween_set(&s->cursor_expand, 1);
  s->cursor_keys = 0;
  s->nbubbles = 0;
  s->last = -INFINITY;
  s->cursor_alpha = 1;
  s->cursor_grow = 1;
  s->closed_health = 1;
  tween_set(&s->closed, 1);
  s->light = s->light_cursor = (aoku_vec2){};
  s->light_target = 0;
  s->light_resting = false;
  tween_set(&s->light_size, 0);
  s->failing = false;

  // no scope's pointer starts as hidden as its combo has it.
  if (mod(s, AOKU_MOD_NS) && !value(s, AOKU_MOD_NS, AOKU_NS_COMBO)) {
    s->cursor_alpha = 0;
  }

  if (mod(s, AOKU_MOD_SY) && b->nobjects) {
    s->tones = malloc(b->nobjects);

    for (uint32_t i = 0; s->tones && i < b->nobjects; i++) {
      s->tones[i] = tone(b, b->objects[i].time);
    }
  }
}

void scene_set(scene *s, const scene_settings *st) {
  s->set = *st;

  drop_bodies(s);

  look_load(s);
  hud_set(s->hud, st->skin);
}

scene *scene_new(canvas *c) {
  scene *s = calloc(1, sizeof *s);

  if (s) {
    s->c = c;
    s->hud = hud_new(c);
    s->paths = gpu_paths(c->device);
    s->set = (scene_settings){.cursor_size = 1,
                              .hud = true,
                              .map_colors = true,
                              .snake_in = true,
                              .snake_out = true,
                              .hit_animations = true,
                              .fade_low = true};
    s->view = 1;
    s->shown = 1;
    s->cursor_alpha = 1;
    s->cursor_grow = 1;
    tween_set(&s->cursor_expand, 1);
  }

  return s;
}

void scene_free(scene *s) {
  if (!s) {
    return;
  }

  drop_bodies(s);

  canvas_image_free(s->c, &s->blinds);
  canvas_image_free(s->c, &s->plain_trail.image);
  hud_free(s->hud);
  gpu_release(s->paths);
  free(s->bodies);
  free(s->tones);
  free(s->marks);
  civue_dl_free(&s->body_list);
  free(s);
}

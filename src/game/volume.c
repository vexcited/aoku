#include "volume.h"

#include "gpu.h"
#include "shapes.h"
#include "tween.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// sizes are in the units of lazer, as its VolumeOverlay lays itself out.
static constexpr float SIZES[VOLUME_COUNT] = {140, 100, 100, 100};
static constexpr float OFFSET = 10;
static constexpr float BACKDROP = 300;
// lazer's VolumeMeter: its number, its name beside it, and the reach of the
// glow of one chosen.
static constexpr float NUMBER = 0.16f;
static constexpr float LABEL_HEIGHT = 20;
static constexpr float LABEL_MARGIN = 32;
static constexpr float LABEL_SIZE = 16;
static constexpr float CHOSEN_SCALE = 1.04f;
static constexpr float GLOW = 10;
// lazer's MuteButton, its middle 0.23 of the meter under the middle of it.
static constexpr float BUTTON = 15;
static constexpr float BUTTON_BORDER = 3;
static constexpr float BUTTON_DOWN = 0.73f;
// how long lazer takes to fade it, to hide it, to show a level and to
// choose a meter.
static constexpr double FADE = 100;
static constexpr double STAY = 1000;
static constexpr double SHOW = 400;
static constexpr double CHOOSE = 500;
// lazer's acceleration of steps close to each other.
static constexpr double ACCELERATED = 150;
static constexpr float ACCELERATION = 1.8f;
static constexpr float FASTEST = 5;
static constexpr double STEP = 0.01;
// the milliseconds between two notches at least, and between two sounds of
// a button under the pointer.
static constexpr double NOTCHES = 30;
static constexpr double HOVERS = 20;
// lazer's mouse_drag_divisor, and the pixels osu!framework lets a pressed
// pointer move before it drags.
static constexpr float DRAG = 200;
static constexpr float DRAG_START = 10;

static const uint32_t COLORS[VOLUME_COUNT] = {0xbb1177, 0x2299bb, 0x2299bb,
                                              0x2299bb};
static const char *const NAMES[VOLUME_COUNT] = {"MASTER", "MUSIC", "EFFECT",
                                                "HITSOUND"};

static constexpr uint32_t GRAY = 0x111111;
static constexpr uint32_t PINK_LIGHT = 0xff99cc;

const char *const VOLUME_SAMPLES[VOLUME_SOUND_COUNT] = {
  "UI/button-hover",
  "UI/button-select",
  "UI/notch-tick",
};

typedef struct {
  // how loud it is, and the level shown on its way there.
  float level;
  tween shown;
  // the number shown, a notch heard each time it changes.
  int32_t number;
  double ticked;
  // lazer's accelerationModifier and until when it holds, and what a
  // trackpad moved it by under a hundredth.
  float acceleration;
  double accelerated;
  double gathered;
  tween scale, glow;
  // its body drawn on the gpu, and what of it was.
  void *target;
  civue_texture texture;
  uint32_t side;
  float drawn[6];
} meter;

struct volume {
  canvas *c;
  // the pipeline the bodies are drawn with, and the command buffer of the
  // frame they are drawn in, all in one.
  void *meters, *commands;
  float unit;
  meter m[VOLUME_COUNT];
  // how wide each name is with its margins, in units.
  float label[VOLUME_COUNT];
  int32_t chosen;
  bool muted;

  // lazer's Visibility, its fade, and when it hides.
  bool shown;
  tween alpha;
  double hide_at;

  aoku_vec2 pointer;
  bool hovered;
  int32_t over;

  // the mute button: under the pointer, its border going pink, its light,
  // its flash and how far it is pressed in.
  bool on_button;
  tween border, light[2], flash, press;
  double hover_heard;

  // what the button of the pointer went down on: a meter, VOLUME_COUNT for
  // the mute button, -1 for none. the buttons it took are let go of here.
  int32_t pressed;
  uint32_t button, held;
  aoku_vec2 grabbed;
  bool dragging;
  float dragged;

  uint32_t changed;
  uint32_t sounds;
  float rates[VOLUME_SOUND_COUNT];
};

// where each meter is: its top left and pixels to a unit of it, scaled as
// it is, and where the overlay ends on the right.
typedef struct {
  aoku_vec2 at[VOLUME_COUNT];
  float k[VOLUME_COUNT];
  float right;
} placed;

static float random_between(float low, float high) {
  return low + (high - low) * ((float)arc4random() / (float)UINT32_MAX);
}

static void ask(volume *v, uint32_t sound, float rate) {
  for (uint32_t i = 0; i < VOLUME_SOUND_COUNT; i++) {
    if (sound == 1u << i) {
      v->rates[i] = rate;
    }
  }

  v->sounds |= sound;
}

static placed lay(const volume *v, double time) {
  placed p = {.right = BACKDROP * v->unit};
  float tall = OFFSET * v->unit * (VOLUME_COUNT - 1);

  // lazer flows them down by the room each takes once scaled, about the
  // middle of the left of the screen.
  for (uint32_t i = 0; i < VOLUME_COUNT; i++) {
    p.k[i] = v->unit * tween_at(&v->m[i].scale, time);
    tall += SIZES[i] * p.k[i];
  }

  float y = ((float)v->c->height - tall) / 2;

  for (uint32_t i = 0; i < VOLUME_COUNT; i++) {
    float wide = (SIZES[i] + OFFSET + v->label[i]) * p.k[i];

    p.at[i] = (aoku_vec2){OFFSET * v->unit, y};
    p.right = fmaxf(p.right, p.at[i].x + wide);
    y += SIZES[i] * p.k[i] + OFFSET * v->unit;
  }

  return p;
}

static int32_t meter_at(const volume *v, const placed *p, aoku_vec2 at) {
  for (int32_t i = 0; i < VOLUME_COUNT; i++) {
    float wide = (SIZES[i] + OFFSET + v->label[i]) * p->k[i];
    float tall = SIZES[i] * p->k[i];

    if (at.x >= p->at[i].x && at.x < p->at[i].x + wide && at.y >= p->at[i].y &&
        at.y < p->at[i].y + tall) {
      return i;
    }
  }

  return -1;
}

static aoku_vec2 button_at(const placed *p) {
  float k = p->k[VOLUME_MASTER];

  return (aoku_vec2){p->at[VOLUME_MASTER].x + SIZES[VOLUME_MASTER] / 2 * k,
                     p->at[VOLUME_MASTER].y +
                       SIZES[VOLUME_MASTER] * BUTTON_DOWN * k};
}

// lazer's IsPresent: there while it is not all faded out.
static bool present(const volume *v, double time) {
  return v->shown || tween_at(&v->alpha, time) > 0;
}

static void schedule(volume *v, double time) {
  v->hide_at = time + STAY;
}

static void choose(volume *v, int32_t chosen, double time) {
  if (v->chosen == chosen) {
    return;
  }

  if (v->chosen >= 0) {
    meter *m = &v->m[v->chosen];

    tween_to(&m->scale, time, 1, 0, CHOOSE, EASE_OUT_EXPO);
    tween_to(&m->glow, time, 0, 0, CHOOSE, EASE_OUT_EXPO);
  }

  v->chosen = chosen;

  if (chosen >= 0) {
    meter *m = &v->m[chosen];

    tween_to(&m->scale, time, CHOSEN_SCALE, 0, CHOOSE, EASE_OUT_EXPO);
    tween_to(&m->glow, time, 1, 0, CHOOSE, EASE_OUT_EXPO);
    ask(v, VOLUME_SOUND_HOVER, 1);
  }
}

static void show(volume *v, double time) {
  if (!v->shown) {
    choose(v, VOLUME_MASTER, time);
    v->shown = true;
    tween_to(&v->alpha, time, 1, 0, FADE, EASE_NONE);
  }

  schedule(v, time);
}

// lazer's BindableDouble of a hundredth between 0 and 1. a change shows the
// overlay.
static void level_to(volume *v, uint32_t i, double level, double time) {
  meter *m = &v->m[i];
  float to = (float)(fmin(fmax(rint(level / STEP), 0), 100) * STEP);

  if (to == m->level) {
    return;
  }

  m->level = to;
  tween_to(&m->shown, time, to, 0, SHOW, EASE_OUT_QUINT);
  v->changed |= 1u << i;
  show(v, time);
}

// lazer's VolumeMeter.adjust: steps close to each other go faster, and a
// trackpad goes by hundredths once it moved by enough.
static void adjust(volume *v, uint32_t i, double delta, bool precise,
                   double time) {
  meter *m = &v->m[i];

  if (delta == 0) {
    return;
  }

  if (time >= m->accelerated) {
    m->acceleration = 1;
  }

  m->accelerated = time + ACCELERATED;
  delta *= m->acceleration;
  m->acceleration = fminf(FASTEST, m->acceleration * ACCELERATION);

  if (!precise) {
    level_to(v, i, m->level + copysign(fmax(STEP, fabs(delta * STEP)), delta),
             time);
    return;
  }

  m->gathered += delta * STEP;

  while (fabs(m->gathered) > STEP - 1e-7) {
    level_to(v, i, m->level + copysign(STEP, m->gathered), time);
    m->gathered = m->gathered < 0 ? fmin(0, m->gathered + STEP)
                                  : fmax(0, m->gathered - STEP);
  }
}

// lazer works out what is under the pointer every frame, moving or not.
static void hover(volume *v, const placed *p, double time, bool moved) {
  bool there = present(v, time);
  bool hovered = there && v->pointer.x >= 0 && v->pointer.x < p->right;
  int32_t over = there ? meter_at(v, p, v->pointer) : -1;
  aoku_vec2 b = button_at(p);
  float radius = BUTTON * p->k[VOLUME_MASTER] * tween_at(&v->press, time);
  bool on_button = over == VOLUME_MASTER &&
                   hypotf(v->pointer.x - b.x, v->pointer.y - b.y) <= radius;

  if (hovered != v->hovered || (hovered && moved)) {
    schedule(v, time);
  }

  // a meter dragged stays chosen whatever the pointer goes over.
  if (over >= 0 && v->pressed < 0 && (over != v->over || moved)) {
    choose(v, over, time);
  }

  v->hovered = hovered;
  v->over = over;

  if (on_button == v->on_button) {
    return;
  }

  v->on_button = on_button;

  if (on_button) {
    tween_to(&v->border, time, 1, 0, 500, EASE_OUT_QUINT);
    chain_to(v->light, time, 0.2f, 0.1f, 40, EASE_OUT_QUINT, EASE_OUT_QUINT);
    v->light[1].length = 800;

    // lazer is silent while a button is held, and hears one at a time.
    if (!v->held && time - v->hover_heard >= HOVERS) {
      ask(v, VOLUME_SOUND_HOVER, random_between(0.98f, 1.02f));
      v->hover_heard = time;
    }
  }
  else {
    tween_to(&v->border, time, 0, 0, 500, EASE_OUT_QUINT);
    chain_end(v->light, time, 0, 800, EASE_OUT_QUINT);
  }
}

// the pages of the faces it writes with are read now, not as it first
// shows, and what it drew to read them is taken back.
static void warm(canvas *c) {
  uint32_t quads = c->list.quads.len;
  uint32_t batches = c->list.batches.len;
  civue_color ink = {0, 0, 0, 1};

  canvas_text(c, "0123456789MAX", (aoku_vec2){},
              (canvas_style){.size = 16, .weight = 700, .font = FONT_VENERA},
              ink);
  canvas_text(c, "MASTERUSICFHDN", (aoku_vec2){},
              (canvas_style){.size = 16, .weight = 700}, ink);
  canvas_icon(c, ICON_VOLUME_UP, (aoku_vec2){}, 16, ink);
  canvas_icon(c, ICON_VOLUME_MUTE, (aoku_vec2){}, 16, ink);
  c->list.quads.len = quads;
  c->list.batches.len = batches;
}

volume *volume_new(canvas *c) {
  volume *v = calloc(1, sizeof *v);

  if (!v) {
    return nullptr;
  }

  v->c = c;
  // made now, not as it first shows: it takes a few frames.
  v->meters = gpu_meters(c->device);
  warm(c);
  v->chosen = -1;
  v->over = -1;
  v->pressed = -1;
  v->hide_at = INFINITY;
  v->hover_heard = -INFINITY;
  v->pointer = (aoku_vec2){-1, -1};
  tween_set(&v->press, 1);

  for (uint32_t i = 0; i < VOLUME_COUNT; i++) {
    tween_set(&v->m[i].scale, 1);
    v->m[i].acceleration = 1;
    v->m[i].ticked = -INFINITY;
  }

  return v;
}

void volume_free(volume *v) {
  if (!v) {
    return;
  }

  for (uint32_t i = 0; i < VOLUME_COUNT; i++) {
    if (v->m[i].texture) {
      civue_gfx_free_texture(v->c->gfx, v->m[i].texture);
    }

    gpu_release(v->m[i].target);
  }

  gpu_release(v->meters);
  free(v);
}

void volume_set(volume *v, volume_meter m, float level) {
  meter *it = &v->m[m];

  it->level = (float)(fmin(fmax(rint(level / STEP), 0), 100) * STEP);
  tween_set(&it->shown, it->level);
  it->number = (int32_t)rint(it->level * 100);
}

float volume_level(const volume *v, volume_meter m) {
  return v->m[m].level;
}

bool volume_muted(const volume *v) {
  return v->muted;
}

void volume_unit(volume *v, float unit) {
  if (unit == v->unit) {
    return;
  }

  v->unit = unit;

  for (uint32_t i = 0; i < VOLUME_COUNT; i++) {
    float wide =
      canvas_text(v->c, NAMES[i], (aoku_vec2){},
                  (canvas_style){.size = LABEL_SIZE * unit, .weight = 700},
                  (civue_color){});

    v->label[i] = wide / unit + 2 * LABEL_MARGIN;
  }
}

bool volume_adjust(volume *v, volume_action a, float amount, bool precise,
                   double time) {
  switch (a) {
    case VOLUME_UP:
    case VOLUME_DOWN:
      // the first press only shows it.
      if (!v->shown) {
        show(v, time);
      }
      else if (v->chosen >= 0) {
        adjust(v, (uint32_t)v->chosen, a == VOLUME_UP ? amount : -amount,
               precise, time);
      }

      return true;

    case VOLUME_NEXT:
    case VOLUME_PREVIOUS: {
      if (!v->shown) {
        return false;
      }

      int32_t by = a == VOLUME_NEXT ? 1 : VOLUME_COUNT - 1;

      choose(v,
             v->chosen < 0 ? (a == VOLUME_NEXT ? 0 : VOLUME_COUNT - 1)
                           : (v->chosen + by) % VOLUME_COUNT,
             time);
      show(v, time);
      return true;
    }

    case VOLUME_MUTE:
      show(v, time);
      v->muted = !v->muted;
      v->changed |= 1u << VOLUME_COUNT;
      return true;

    default:
      return false;
  }
}

void volume_focus(volume *v, double time) {
  choose(v, VOLUME_MASTER, time);
}

// lazer's adjustFromDrag, by `dy` pixels down.
static void drag(volume *v, const placed *p, float dy, double time) {
  uint32_t i =
    v->pressed == VOLUME_COUNT ? VOLUME_MASTER : (uint32_t)v->pressed;

  v->dragged += dy / p->k[i] / DRAG;

  if (fabsf(v->dragged) < STEP) {
    return;
  }

  level_to(v, i, v->m[i].level - v->dragged, time);
  v->dragged = 0;
}

bool volume_event(volume *v, const cirface_event *e, double time) {
  placed p = lay(v, time);
  uint32_t bit = 1u << (e->button & 31);

  switch (e->kind) {
    case CIRFACE_EVENT_POINTER: {
      aoku_vec2 was = v->pointer;

      v->pointer = (aoku_vec2){e->x, e->y};
      hover(v, &p, time, true);

      if (v->pressed < 0 || v->button != 0) {
        return false;
      }

      // osu!framework drags from where the button went down, once the
      // pointer is far enough from it.
      if (!v->dragging &&
          hypotf(e->x - v->grabbed.x, e->y - v->grabbed.y) > DRAG_START) {
        v->dragging = true;
        v->dragged = 0;
        drag(v, &p, e->y - v->grabbed.y, time);
      }
      else if (v->dragging) {
        drag(v, &p, e->y - was.y, time);
      }

      return false;
    }

    case CIRFACE_EVENT_BUTTON_DOWN:
      if (v->held) {
        v->held |= bit;
        return true;
      }

      if (!present(v, time) || (!v->on_button && v->over < 0)) {
        return false;
      }

      v->pressed = v->on_button ? VOLUME_COUNT : v->over;
      v->button = e->button;
      v->held = bit;
      v->grabbed = v->pointer;
      v->dragging = false;

      if (v->on_button) {
        tween_to(&v->press, time, 0.9f, 0, 4000, EASE_OUT_QUINT);
      }

      return true;

    case CIRFACE_EVENT_BUTTON_UP:
      if (!(v->held & bit)) {
        return false;
      }

      v->held &= ~bit;

      if (e->button != v->button) {
        return true;
      }

      if (v->pressed == VOLUME_COUNT) {
        tween_to(&v->press, time, 1, 0, 1000, EASE_OUT_ELASTIC);

        // a click toggles the mute, a drag does not.
        if (e->button == 0 && v->on_button && !v->dragging) {
          tween_set(&v->flash, 1);
          tween_to(&v->flash, time, 0, 0, 500, EASE_OUT_QUINT);
          ask(v, VOLUME_SOUND_SELECT, random_between(0.99f, 1.01f));
          v->muted = !v->muted;
          v->changed |= 1u << VOLUME_COUNT;
          show(v, time);
        }
      }

      v->pressed = -1;
      v->dragging = false;
      return true;

    default:
      return false;
  }
}

bool volume_scroll(volume *v, float amount, bool precise, double time) {
  placed p = lay(v, time);
  int32_t over = present(v, time) ? meter_at(v, &p, v->pointer) : -1;

  if (over < 0) {
    return false;
  }

  adjust(v, (uint32_t)over, amount, precise, time);
  return true;
}

uint32_t volume_changed(volume *v) {
  uint32_t changed = v->changed;

  v->changed = 0;
  return changed;
}

uint32_t volume_sounds(volume *v, float rates[VOLUME_SOUND_COUNT]) {
  uint32_t sounds = v->sounds;

  memcpy(rates, v->rates, sizeof v->rates);
  v->sounds = 0;
  return sounds;
}

/* ========================================================================== */
/* drawing.                                                                   */
/* ========================================================================== */

// lazer's playTickSound: a notch each time the number shown changes, higher
// the louder, and lower at either end.
static void tick(volume *v, uint32_t i, double time) {
  meter *m = &v->m[i];
  float shown = tween_at(&m->shown, time);
  int32_t number = (int32_t)rint(shown * 100);

  if (number == m->number) {
    return;
  }

  m->number = number;

  if (time - m->ticked <= NOTCHES) {
    return;
  }

  float rate = random_between(0.99f, 1.01f) + shown * 0.1f;

  ask(v, VOLUME_SOUND_NOTCH, number == 0 || number == 100 ? rate - 0.5f : rate);
  m->ticked = time;
}

// the body of meter `i`, drawn on the gpu again when it changed, with its
// middle at `middle`. its texture is as large as the meter chosen and its
// glow, the meter where it falls in it.
static void body(volume *v, uint32_t i, aoku_vec2 middle, float k, float alpha,
                 double time) {
  meter *m = &v->m[i];
  float radius = SIZES[i] / 2 * k;
  float most = (SIZES[i] / 2 + GLOW) * v->unit * CHOSEN_SCALE;
  uint32_t side = (uint32_t)ceilf(most * 2) + 4;
  float x0 = floorf(middle.x - (float)side / 2);
  float y0 = floorf(middle.y - (float)side / 2);
  civue_color color = rgb(COLORS[i], 1);
  gpu_meter drawn = {
    .center = {middle.x - x0, middle.y - y0},
    .radius = radius,
    .unit = k,
    .progress = tween_at(&m->shown, time) * 0.75f,
    .chosen = tween_at(&m->glow, time),
    .color = {color.r, color.g, color.b},
  };
  float key[6] = {
    drawn.center[0], drawn.center[1], drawn.radius,
    drawn.unit,      drawn.progress,  drawn.chosen,
  };

  if (!v->meters) {
    return;
  }

  if (!m->target || m->side != side) {
    if (m->texture) {
      civue_gfx_free_texture(v->c->gfx, m->texture);
    }

    gpu_release(m->target);
    m->target = gpu_target(v->c->device, side, side);
    m->texture =
      m->target ? civue_gfx_register_texture(v->c->gfx, m->target) : 0;
    m->side = side;
    memset(m->drawn, 0, sizeof m->drawn);
  }

  if (!m->texture) {
    return;
  }

  if (memcmp(key, m->drawn, sizeof key)) {
    if (!v->commands) {
      v->commands = gpu_begin(v->c->queue);
    }

    gpu_meters_draw(v->meters, v->commands, m->target, &drawn);
    memcpy(m->drawn, key, sizeof key);
  }

  civue_dl_image(&v->c->list, m->texture,
                 (civue_rect){x0, y0, x0 + (float)side, y0 + (float)side},
                 (float[4]){0, 0, 1, 1}, alpha, 0, false);
}

// lazer's MuteButton, added to what is under it: the disc of the meter,
// as gray as its own background.
static void mute_button(volume *v, const placed *p, float alpha, double time) {
  float k = p->k[VOLUME_MASTER] * tween_at(&v->press, time);
  aoku_vec2 at = button_at(p);
  float lit = chain_at(v->light, time) + 0.5f * tween_at(&v->flash, time);
  civue_color gray = rgb(GRAY, 1);
  civue_color pink = rgb(PINK_LIGHT, 1);
  float b = tween_at(&v->border, time);
  civue_color fill = {
    fminf(gray.r * 2 + lit, 1),
    fminf(gray.g * 2 + lit, 1),
    fminf(gray.b * 2 + lit, 1),
    alpha,
  };
  civue_color border = {
    fminf(fill.r + lerp(gray.r, pink.r, b), 1),
    fminf(fill.g + lerp(gray.g, pink.g, b), 1),
    fminf(fill.b + lerp(gray.b, pink.b, b), 1),
    alpha,
  };

  disc(&v->c->list, at, BUTTON * k, fill, border, BUTTON_BORDER * k);

  if (v->muted) {
    canvas_icon_scaled(v->c, ICON_VOLUME_MUTE, (aoku_vec2){at.x - k, at.y},
                       12 * v->unit, k / v->unit, fade(CANVAS_WHITE, alpha));
  }
  else {
    canvas_icon_scaled(v->c, ICON_VOLUME_UP, at, 16 * v->unit, k / v->unit,
                       fade(CANVAS_WHITE, alpha));
  }
}

static void draw_meter(volume *v, const placed *p, uint32_t i, float alpha,
                       double time) {
  meter *m = &v->m[i];
  float k = p->k[i];
  float scale = k / v->unit;
  float side = SIZES[i] * k;
  aoku_vec2 middle = {p->at[i].x + side / 2, p->at[i].y + side / 2};
  float shown = tween_at(&m->shown, time);
  civue_color color = rgb(COLORS[i], 1);
  canvas_style number = {
    .size = NUMBER * SIZES[i] * v->unit,
    .weight = 700,
    .anchor = 0.5f,
    .font = FONT_VENERA,
    .scale = scale,
  };
  char text[8];

  body(v, i, middle, k, alpha, time);

  // lazer's glow of a level at its most, a pixel around it.
  if (shown >= 0.995f) {
    static const aoku_vec2 AROUND[] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};

    snprintf(text, sizeof text, "MAX");

    for (uint32_t j = 0; j < 4; j++) {
      canvas_text(v->c, text,
                  (aoku_vec2){middle.x + AROUND[j].x, middle.y + AROUND[j].y},
                  number, fade(color, 0.2f * alpha));
    }
  }
  else {
    snprintf(text, sizeof text, "%d", (int)rint(shown * 100));
  }

  canvas_text(v->c, text, middle, number, fade(CANVAS_WHITE, alpha));

  // its name in a pill beside it.
  civue_rect pill = {
    p->at[i].x + (SIZES[i] + OFFSET) * k,
    middle.y - LABEL_HEIGHT / 2 * k,
    p->at[i].x + (SIZES[i] + OFFSET + v->label[i]) * k,
    middle.y + LABEL_HEIGHT / 2 * k,
  };

  civue_dl_fill(&v->c->list, pill, LABEL_HEIGHT / 2 * k, rgb(GRAY, alpha));
  canvas_text(v->c, NAMES[i], (aoku_vec2){(pill.x0 + pill.x1) / 2, middle.y},
              (canvas_style){.size = LABEL_SIZE * v->unit,
                             .weight = 700,
                             .anchor = 0.5f,
                             .scale = scale},
              fade(CANVAS_WHITE, alpha));

  if (i == VOLUME_MASTER) {
    mute_button(v, p, alpha, time);
  }
}

void volume_draw(volume *v, double time) {
  placed p = lay(v, time);

  hover(v, &p, time, false);

  // lazer hides it a second after it last moved, unless the pointer is on
  // it.
  if (time >= v->hide_at) {
    double at = v->hide_at;

    v->hide_at = INFINITY;

    if (!v->hovered) {
      v->shown = false;
      tween_to(&v->alpha, at, 0, 0, FADE, EASE_NONE);
    }
  }

  for (uint32_t i = 0; i < VOLUME_COUNT; i++) {
    tick(v, i, time);
  }

  float alpha = tween_at(&v->alpha, time);

  if (alpha <= 0) {
    return;
  }

  shape_fade(v->c, (civue_rect){0, 0, BACKDROP * v->unit, (float)v->c->height},
             rgb(0x000000, alpha), 0.75f, 0, false);

  for (uint32_t i = 0; i < VOLUME_COUNT; i++) {
    draw_meter(v, &p, i, alpha, time);
  }

  // committed before the frame is, which samples them.
  if (v->commands) {
    gpu_commit(v->commands, false);
    v->commands = nullptr;
  }
}

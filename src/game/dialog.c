#include "dialog.h"

#include "dialogbutton.h"
#include "shapes.h"
#include "tween.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

// sizes are in the units of lazer, as its PopupDialog lays itself out.
static constexpr float WIDTH = 500;
static constexpr float CORNER = 20;
static constexpr float SHADOW = 14;
// where the ring is, how high the header starts, the room for the texts
// between their paddings, and how high a button is.
static constexpr float RING_MIDDLE = 95;
static constexpr float RING = 100;
static constexpr float RING_SMALL = 20;
static constexpr float RING_BORDER = 5;
static constexpr float ICON = 50;
static constexpr float HEADER_TOP = 170;
static constexpr float HEADER_SIZE = 25;
static constexpr float BODY_SIZE = 18;
static constexpr float PADDING = 15;
static constexpr float ROOM = WIDTH - 2 * PADDING;
static constexpr float BUTTON_HEIGHT = 50;
static constexpr float BUTTON_SIZE = 18;
// lazer's ENTER_DURATION and EXIT_DURATION.
static constexpr double ENTER = 500;
static constexpr double EXIT = 500;
// lazer's HoldToConfirmContainer for a dangerous action, and how often it
// ticks.
static constexpr double HOLD = 500;
static constexpr double LET_GO = 200;
static constexpr double TICKS = 40;
// lazer's SAMPLE_DEBOUNCE_TIME.
static constexpr double DEBOUNCE = 20;
// lazer's triangles: how big one is, and how fast they go up.
static constexpr float TRIANGLE = 100;
static constexpr float RATIO = 0.866f;
static constexpr float VELOCITY = 50;
static constexpr float TRIANGLE_SCALE = 4;
static constexpr uint32_t SLOTS = 4;
static constexpr uint32_t BUTTONS = 9;
static constexpr uint32_t TRIANGLES = 128;
// the triangle kept in the atlas, a texel of nothing around it.
static constexpr uint32_t MASK_WIDTH = 258;
static constexpr uint32_t MASK_TRIANGLE = 222;
static constexpr uint32_t MASK_HEIGHT = MASK_TRIANGLE + 2;

static constexpr uint32_t BACKGROUND = 0x221a21;
static constexpr uint32_t TRIANGLE_LIGHT = 0x271e26;
static constexpr uint32_t TRIANGLE_DARK = 0x1e171e;
static constexpr uint32_t PINK = 0xff66aa;
static constexpr uint32_t BLUE = 0x66ccff;
static constexpr uint32_t RED3 = 0xcc3333;
static constexpr civue_color WHITE = {1, 1, 1, 1};

const char *const DIALOG_SAMPLES[DIALOG_SOUND_COUNT] = {
  "UI/dialog-pop-in",
  "UI/dialog-pop-out",
  "UI/default-hover",
  "UI/dialog-ok-select",
  "UI/dialog-dangerous-select",
  "UI/dialog-cancel-select",
  "UI/button-hover",
  "UI/dialog-dangerous-tick",
};

typedef struct {
  float x, y, scale;
  civue_color color;
} triangle;

typedef struct {
  char *text;
  dialog_kind kind;
  bool hovered;
  dialogbutton look;
  // lazer's HoldToConfirmContainer, `held` while the pointer presses it.
  bool held, confirming, fired;
  double fire_at, ticked;
  float last;
  tween progress;
} button;

// a row of a text, where it starts from the top left of the text.
typedef struct {
  char *text;
  float x, y;
} row;

typedef struct {
  bool used, leaving, acted;
  uint64_t order;
  double hidden_at, moved;
  canvas_icon_kind icon;
  // the rows of the header, then those of the body.
  row *rows;
  uint32_t nrows, nheader;
  float header, body, height;
  button buttons[BUTTONS];
  uint32_t nbuttons;
  dialog_done *done;
  void *ctx;
  tween alpha, scale, ring, icon_scale;
  triangle triangles[TRIANGLES];
  uint32_t ntriangles;
} popup;

struct dialog {
  canvas *c;
  popup popups[SLOTS];
  int32_t current;
  uint64_t pushes;
  // lazer's DialogOverlay is shown, and its dim.
  bool visible;
  tween dim;
  aoku_vec2 pointer;
  bool pointed;
  // the buttons of the mouse held, a bit each.
  uint32_t pressed;
  // lazer's closeOnMouseUp, and the button the mouse went down on.
  bool close_on_up;
  int32_t clicked;
  double hovered_at;
  uint64_t seed;
  uint32_t sounds;
  float tick;
  float triangle_uv[4];
  uint64_t generation;
  bool masked;
  dialogbutton_glow glow;
};

/* ========================================================================== */
/* drawing.                                                                   */
/* ========================================================================== */

static float to_linear(float c) {
  return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

static float to_srgb(float c) {
  return c <= 0.0031308f ? c * 12.92f : 1.055f * powf(c, 1 / 2.4f) - 0.055f;
}

// lazer mixes and multiplies colours in linear light.
static civue_color mix(civue_color a, civue_color b, float t) {
  return (civue_color){
    to_srgb(lerp(to_linear(a.r), to_linear(b.r), t)),
    to_srgb(lerp(to_linear(a.g), to_linear(b.g), t)),
    to_srgb(lerp(to_linear(a.b), to_linear(b.b), t)),
    lerp(a.a, b.a, t),
  };
}

static float next_random(dialog *d) {
  d->seed ^= d->seed << 13;
  d->seed ^= d->seed >> 7;
  d->seed ^= d->seed << 17;
  return (float)(d->seed >> 40) / (float)(1 << 24);
}

// lazer's random normal of a mean of 0.5 and a deviation of 0.16.
static float spread(dialog *d) {
  float u1 = 1 - next_random(d);
  float u2 = 1 - next_random(d);

  return 0.5f + 0.16f * sqrtf(-2 * logf(u1)) * sinf(2 * (float)M_PI * u2);
}

// the filled triangle of lazer's Triangles, kept in the atlas.
static bool masks(dialog *d) {
  civue_atlas *atlas = civue_gfx_atlas(d->c->gfx);

  if (d->masked && d->generation == atlas->generation) {
    return true;
  }

  uint8_t *pixels = calloc(MASK_WIDTH * MASK_HEIGHT, 1);

  if (!pixels) {
    return false;
  }

  float half = (MASK_WIDTH - 2) / 2.0f;

  for (uint32_t j = 0; j < MASK_TRIANGLE; j++) {
    for (uint32_t i = 0; i < MASK_WIDTH - 2; i++) {
      uint32_t inside = 0;

      for (uint32_t k = 0; k < 16; k++) {
        float x = (float)i + ((float)(k % 4) + 0.5f) / 4;
        float y = (float)j + ((float)(k / 4) + 0.5f) / 4;

        inside += fabsf(x - half) <= half * y / MASK_TRIANGLE;
      }

      pixels[(j + 1) * MASK_WIDTH + i + 1] = (uint8_t)(inside * 255 / 16);
    }
  }

  float uv[4];
  bool placed = civue_atlas_insert(atlas, MASK_WIDTH, MASK_HEIGHT, pixels, uv);

  // a full atlas starts over, like the shapes do.
  if (!placed) {
    civue_atlas_clear(atlas);
    placed = civue_atlas_insert(atlas, MASK_WIDTH, MASK_HEIGHT, pixels, uv);
  }

  free(pixels);
  d->masked = placed;
  d->generation = atlas->generation;

  if (!placed) {
    return false;
  }

  float du = (uv[2] - uv[0]) / MASK_WIDTH;
  float dv = (uv[3] - uv[1]) / MASK_HEIGHT;

  d->triangle_uv[0] = uv[0] + du;
  d->triangle_uv[1] = uv[1] + dv;
  d->triangle_uv[2] = uv[0] + du * (MASK_WIDTH - 1);
  d->triangle_uv[3] = uv[1] + dv * (MASK_TRIANGLE + 1);
  return true;
}

// lazer's edge effect of the dialog. one too tall for the atlas is blurred
// instead.
static void shadow(canvas *c, civue_rect r, float radius, float reach,
                   civue_color color) {
  if (r.y1 - r.y0 + 2 * reach + 2 < CIVUE_ATLAS_SIZE / 2) {
    shape_shadow(c, r, 0, radius, reach, false, color);
    return;
  }

  float grown = reach / 3;

  civue_dl_shadow(
    &c->list,
    (civue_rect){r.x0 - grown, r.y0 - grown, r.x1 + grown, r.y1 + grown},
    radius + grown, reach / 3, color);
}

/* ========================================================================== */
/* texts.                                                                     */
/* ========================================================================== */

// lazer's TextFlowContainer breaks a line after a space, a control, a dash
// or a slash.
static size_t word_length(const char *s) {
  size_t n = 0;

  while (s[n] && s[n] != '\n') {
    unsigned char ch = (unsigned char)s[n++];

    if (ch <= ' ' || ch == 0x7f || ch == '-' || ch == '/' || ch == '\\') {
      break;
    }
  }

  return n;
}

static void add_row(popup *p, char *line, size_t *used, float x, float y) {
  if (!*used) {
    return;
  }

  line[*used] = 0;
  *used = 0;

  row *rows = realloc(p->rows, sizeof *rows * (p->nrows + 1));

  if (!rows) {
    return;
  }

  p->rows = rows;
  p->rows[p->nrows++] = (row){strdup(line), x, y};
}

// lays `text` out in rows as lazer's TextFlowContainer does, ROOM units
// wide, centred or from the left. returns how high it is.
static float flow(dialog *d, popup *p, const char *text, float size,
                  bool centred) {
  size_t length = strlen(text);
  char *line = malloc(length + 1);
  char *word = malloc(length + 1);
  size_t used = 0;
  float x = 0, y = 0, tall = 0;
  bool placed = false;

  if (!line || !word) {
    free(line);
    free(word);
    return 0;
  }

  for (size_t i = 0; i < length;) {
    if (text[i] == '\n') {
      // a new paragraph, half a line further.
      if (placed) {
        add_row(p, line, &used, centred ? (ROOM - x) / 2 : 0, y);
        y += tall * 1.5f;
        tall = 0;
        x = 0;
      }

      i++;
      continue;
    }

    size_t n = word_length(text + i);

    memcpy(word, text + i, n);
    word[n] = 0;
    i += n;

    float w =
      canvas_text(d->c, word, (aoku_vec2){},
                  (canvas_style){.size = size, .weight = 500}, (civue_color){});

    if (x > 0 && x + w > ROOM) {
      add_row(p, line, &used, centred ? (ROOM - x) / 2 : 0, y);
      y += tall;
      x = 0;
    }

    memcpy(line + used, word, n);
    used += n;
    x += w;
    tall = size;
    placed = true;
  }

  add_row(p, line, &used, centred ? (ROOM - x) / 2 : 0, y);
  free(line);
  free(word);
  return placed ? y + tall : 0;
}

/* ========================================================================== */
/* the buttons.                                                               */
/* ========================================================================== */

static uint32_t colour_of(dialog_kind kind) {
  return kind == DIALOG_OK ? PINK : kind == DIALOG_CANCEL ? BLUE : RED3;
}

// lazer's BeginConfirm and AbortConfirm.
static void begin(button *b, double time) {
  if (b->confirming || b->fired) {
    return;
  }

  double length = HOLD * (1 - tween_at(&b->progress, time));

  b->confirming = true;
  b->fire_at = time + length;
  tween_to(&b->progress, time, 1, 0, length, EASE_OUT);
}

static void abort_hold(button *b, double time) {
  if (!b->confirming || b->fired) {
    return;
  }

  b->confirming = false;
  tween_to(&b->progress, time, 0, LET_GO, LET_GO, EASE_IN_SINE);
}

static void hover(dialog *d, button *b, bool on, double time) {
  if (b->hovered == on) {
    return;
  }

  b->hovered = on;

  if (on && !d->pressed && time - d->hovered_at >= DEBOUNCE) {
    d->sounds |= b->kind == DIALOG_DANGEROUS ? DIALOG_SOUND_HOVER_DANGEROUS
                                             : DIALOG_SOUND_HOVER;
    d->hovered_at = time;
  }

  dialogbutton_select(&b->look, on, time);

  if (b->kind == DIALOG_DANGEROUS && b->held) {
    if (on) {
      begin(b, time);
    }
    else {
      abort_hold(b, time);
    }
  }
}

/* ========================================================================== */
/* showing and hiding.                                                        */
/* ========================================================================== */

static void release(popup *p) {
  for (uint32_t i = 0; i < p->nrows; i++) {
    free(p->rows[i].text);
  }

  for (uint32_t i = 0; i < p->nbuttons; i++) {
    free(p->buttons[i].text);
  }

  free(p->rows);
  *p = (popup){};
}

static void hide(dialog *d, int32_t slot, double time);

// lazer's DialogOverlay PopIn and PopOut.
static void overlay_show(dialog *d, double time) {
  if (d->visible) {
    return;
  }

  d->visible = true;
  d->sounds |= DIALOG_SOUND_SHOW;
  tween_to(&d->dim, time, 0.5f, 0, ENTER, EASE_OUT_QUINT);
}

static void overlay_hide(dialog *d, double time) {
  if (!d->visible) {
    return;
  }

  d->visible = false;
  d->sounds |= DIALOG_SOUND_HIDE;

  if (d->current >= 0) {
    hide(d, d->current, time);
  }

  tween_to(&d->dim, time, 0, 0, EXIT, EASE_OUT_QUINT);
}

// a button's action as lazer's PopupDialog wraps it: the dialog hides
// first, then what was asked is done.
static void act(dialog *d, int32_t slot, uint32_t which, double time) {
  popup *p = &d->popups[slot];
  dialog_done *done = p->done;
  void *ctx = p->ctx;

  p->acted = true;
  hide(d, slot, time);

  if (done) {
    done(ctx, which);
  }
}

// lazer's DialogButton OnClick, then its action.
static void click(dialog *d, int32_t slot, uint32_t which, double time) {
  dialogbutton_click(&d->popups[slot].buttons[which].look, time);
  act(d, slot, which, time);
}

// lazer's PopupDialog PopOut, and the overlay dismissing the dialog it
// shows.
static void hide(dialog *d, int32_t slot, double time) {
  popup *p = &d->popups[slot];

  if (p->leaving) {
    return;
  }

  p->leaving = true;
  p->hidden_at = time;

  for (uint32_t i = 0; i < p->nbuttons; i++) {
    abort_hold(&p->buttons[i], time);
    p->buttons[i].held = false;
    hover(d, &p->buttons[i], false, time);
  }

  // without an answer the last cancel button is pressed.
  if (!p->acted) {
    for (uint32_t i = p->nbuttons; i-- > 0;) {
      if (p->buttons[i].kind == DIALOG_CANCEL) {
        click(d, slot, i, time);
        break;
      }
    }
  }

  tween_to(&p->scale, time, 0.7f, 0, EXIT, EASE_OUT);
  tween_to(&p->alpha, time, 0, 0, EXIT, EASE_OUT_QUINT);

  if (d->current == slot) {
    d->current = -1;
    overlay_hide(d, time);
  }
}

static int32_t free_slot(const dialog *d, double time) {
  int32_t oldest = 0;

  for (uint32_t i = 0; i < SLOTS; i++) {
    const popup *p = &d->popups[i];

    if (!p->used || (p->leaving && time >= p->hidden_at + EXIT)) {
      return (int32_t)i;
    }

    if (p->leaving &&
        (!d->popups[oldest].leaving || p->order < d->popups[oldest].order)) {
      oldest = (int32_t)i;
    }
  }

  return oldest;
}

static void layout(dialog *d, popup *p, const dialog_spec *spec) {
  const char *header = spec->header ? spec->header : "";
  const char *body = spec->body ? spec->body : "";

  p->header = flow(d, p, header, HEADER_SIZE, true);
  p->nheader = p->nrows;
  p->body = flow(d, p, body, BODY_SIZE, !strchr(body, '\n'));

  // the flow of the dialog: the ring, the header and its padding, the body
  // and the empty main content, ten units apart.
  p->height = 60 + RING + 10 + p->header + 10 + 10 + p->body + 10;

  if (p->nbuttons) {
    p->height += 10 + 30 + (BUTTON_HEIGHT + 5) * (float)p->nbuttons - 5;
  }

  p->height += 30;
}

static void init_triangles(dialog *d, popup *p) {
  float area = WIDTH * p->height * 0.002f / (TRIANGLE_SCALE * TRIANGLE_SCALE);

  p->ntriangles = (uint32_t)fminf(area, TRIANGLES);

  for (uint32_t i = 0; i < p->ntriangles; i++) {
    triangle *t = &p->triangles[i];
    float scale = fmaxf(TRIANGLE_SCALE * spread(d), 0.1f);
    float most = TRIANGLE * scale * RATIO / p->height;
    float y = lerp(-most, 1, next_random(d));

    float x = next_random(d);
    civue_color shade =
      mix(rgb(TRIANGLE_DARK, 1), rgb(TRIANGLE_LIGHT, 1), next_random(d));

    *t = (triangle){x, y, scale, shade};
  }

  // the largest are drawn first.
  for (uint32_t i = 1; i < p->ntriangles; i++) {
    triangle t = p->triangles[i];
    uint32_t j = i;

    for (; j > 0 && p->triangles[j - 1].scale < t.scale; j--) {
      p->triangles[j] = p->triangles[j - 1];
    }

    p->triangles[j] = t;
  }
}

dialog *dialog_new(canvas *c) {
  dialog *d = calloc(1, sizeof *d);

  if (!d) {
    return nullptr;
  }

  d->c = c;
  d->current = -1;
  d->clicked = -1;
  d->hovered_at = -INFINITY;
  d->seed = 0x9e3779b97f4a7c15;
  return d;
}

void dialog_free(dialog *d) {
  if (!d) {
    return;
  }

  for (uint32_t i = 0; i < SLOTS; i++) {
    release(&d->popups[i]);
  }

  free(d);
}

void dialog_push(dialog *d, const dialog_spec *spec, double time) {
  int32_t slot = free_slot(d, time);
  popup *p = &d->popups[slot];

  release(p);
  *p = (popup){
    .used = true,
    .order = ++d->pushes,
    .moved = time,
    .icon = spec->icon,
    .done = spec->done,
    .ctx = spec->ctx,
  };

  p->nbuttons = spec->nbuttons < BUTTONS ? spec->nbuttons : BUTTONS;

  for (uint32_t i = 0; i < p->nbuttons; i++) {
    button *b = &p->buttons[i];

    *b = (button){
      .text = strdup(spec->buttons[i].text ? spec->buttons[i].text : ""),
      .kind = spec->buttons[i].kind,
      .ticked = -INFINITY,
    };

    dialogbutton_init(&b->look, WIDTH, BUTTON_HEIGHT, d->seed + i, time);
    next_random(d);
  }

  layout(d, p, spec);
  init_triangles(d, p);

  // lazer's PopIn, from nothing.
  tween_set(&p->scale, 0.7f);
  tween_to(&p->scale, time, 1, 0, 750, EASE_OUT_ELASTIC_HALF);
  tween_to(&p->alpha, time, 1, 0, ENTER, EASE_OUT_QUINT);
  tween_set(&p->ring, RING_SMALL);
  tween_to(&p->ring, time, RING, 0, ENTER * 1.5, EASE_OUT_QUINT);
  tween_to(&p->icon_scale, time, 1, 100, ENTER * 1.5, EASE_OUT_QUINT);

  int32_t last = d->current;

  d->current = slot;

  if (last >= 0) {
    hide(d, last, time);
  }

  // what the last one did pushed another over this one.
  if (d->current != slot) {
    p->acted = true;
    hide(d, slot, time);
    return;
  }

  overlay_show(d, time);
}

bool dialog_shown(const dialog *d) {
  return d->current >= 0;
}

static void press(dialog *d, uint32_t which, double time);

void dialog_press(dialog *d, uint32_t button, double time) {
  if (d->current >= 0) {
    press(d, button, time);
  }
}

uint32_t dialog_sounds(dialog *d) {
  uint32_t sounds = d->sounds;

  d->sounds = 0;
  return sounds;
}

float dialog_tick(const dialog *d) {
  return d->tick;
}

/* ========================================================================== */
/* time.                                                                      */
/* ========================================================================== */

// what ends by `time`: clicks, holds that are done, dialogs gone.
static void settle(dialog *d, double time) {
  for (uint32_t s = 0; s < SLOTS; s++) {
    popup *p = &d->popups[s];

    if (!p->used) {
      continue;
    }

    for (uint32_t i = 0; i < p->nbuttons; i++) {
      dialogbutton_step(&p->buttons[i].look, WIDTH, time);
    }

    if (p->leaving && time >= p->hidden_at + EXIT) {
      release(p);
    }
  }

  if (d->current < 0) {
    return;
  }

  popup *p = &d->popups[d->current];

  for (uint32_t i = 0; i < p->nbuttons; i++) {
    button *b = &p->buttons[i];

    if (b->confirming && !b->fired && time >= b->fire_at) {
      b->fired = true;
      d->sounds |= DIALOG_SOUND_CONFIRM;
      act(d, d->current, i, b->fire_at);
      return;
    }
  }
}

// the triangles go up, the dangerous buttons tick.
static void step(dialog *d, double time) {
  for (uint32_t s = 0; s < SLOTS; s++) {
    popup *p = &d->popups[s];

    if (!p->used) {
      continue;
    }

    float seconds = (float)fmax(time - p->moved, 0) / 1000;
    float moved = -seconds * VELOCITY / (p->height * TRIANGLE_SCALE);

    p->moved = fmax(time, p->moved);

    for (uint32_t i = 0; i < p->ntriangles; i++) {
      triangle *t = &p->triangles[i];
      float y = t->y + fmaxf(0.5f, t->scale) * moved;

      if (y + TRIANGLE * t->scale * RATIO / p->height < 0) {
        t->x = next_random(d);
        t->y = 1;
      }
      else {
        t->y = y;
      }
    }

    for (uint32_t i = 0; i < p->nbuttons; i++) {
      button *b = &p->buttons[i];

      dialogbutton_step(&b->look, WIDTH, time);

      float v = tween_at(&b->progress, time);

      if (v > b->last && time - b->ticked >= TICKS) {
        d->sounds |= DIALOG_SOUND_TICK;
        d->tick = v;
        b->ticked = time;
      }

      b->last = v;
    }
  }
}

/* ========================================================================== */
/* the pointer.                                                               */
/* ========================================================================== */

static aoku_vec2 middle(const dialog *d) {
  return (aoku_vec2){(float)d->c->width / 2, (float)d->c->height / 2};
}

// where the content of the dialog is, as large as it is at `time`.
static bool over_content(const dialog *d, const popup *p,
                         const dialog_place *at, double time, aoku_vec2 pt) {
  aoku_vec2 m = middle(d);
  float half = p->height * at->unit * tween_at(&p->scale, time) / 2;

  return fabsf(pt.x - m.x) <= WIDTH * at->unit / 2 && fabsf(pt.y - m.y) <= half;
}

static int32_t button_at(const dialog *d, const popup *p,
                         const dialog_place *at, double time, aoku_vec2 pt) {
  aoku_vec2 m = middle(d);
  float k = tween_at(&p->scale, time);
  float u = at->unit * k;
  float top = m.y - p->height * u / 2 +
              (HEADER_TOP + p->header + 10 + 10 + p->body + 10 + 10 + 30) * u;

  if (fabsf(pt.x - m.x) > WIDTH * u / 2) {
    return -1;
  }

  for (uint32_t i = 0; i < p->nbuttons; i++) {
    float y = top + (BUTTON_HEIGHT + 5) * (float)i * u;

    if (pt.y >= y && pt.y < y + BUTTON_HEIGHT * u) {
      return (int32_t)i;
    }
  }

  return -1;
}

static void hover_all(dialog *d, const dialog_place *at, double time) {
  if (d->current < 0) {
    return;
  }

  popup *p = &d->popups[d->current];
  int32_t on = d->pointed ? button_at(d, p, at, time, d->pointer) : -1;

  for (uint32_t i = 0; i < p->nbuttons; i++) {
    hover(d, &p->buttons[i], (int32_t)i == on, time);
  }
}

static void press(dialog *d, uint32_t which, double time) {
  if (which < d->popups[d->current].nbuttons) {
    click(d, d->current, which, time);
  }
}

bool dialog_event(dialog *d, const cirface_event *e, const dialog_place *at,
                  double time) {
  if (d->current < 0) {
    return false;
  }

  settle(d, time);

  if (d->current < 0) {
    return true;
  }

  popup *p = &d->popups[d->current];

  switch (e->kind) {
    case CIRFACE_EVENT_POINTER:
      d->pointer = (aoku_vec2){e->x, e->y};
      d->pointed = true;
      hover_all(d, at, time);
      return true;

    case CIRFACE_EVENT_BUTTON_DOWN: {
      d->pointer = (aoku_vec2){e->x, e->y};
      d->pointed = true;
      hover_all(d, at, time);
      d->pressed |= 1u << e->button;
      d->close_on_up = !over_content(d, p, at, time, d->pointer);

      int32_t on = button_at(d, p, at, time, d->pointer);

      if (e->button != 0 || on < 0) {
        return true;
      }

      button *b = &p->buttons[on];

      // the dangerous one is held, the others squeeze.
      if (b->kind == DIALOG_DANGEROUS) {
        b->held = true;
        begin(b, time);
      }
      else {
        dialogbutton_press(&b->look, time);
        d->clicked = on;
      }

      return true;
    }

    case CIRFACE_EVENT_BUTTON_UP: {
      d->pointer = (aoku_vec2){e->x, e->y};
      d->pointed = true;
      d->pressed &= ~(1u << e->button);

      if (d->close_on_up && !over_content(d, p, at, time, d->pointer)) {
        d->close_on_up = false;
        overlay_hide(d, time);
        return true;
      }

      if (e->button == 0 && d->clicked >= 0) {
        int32_t which = d->clicked;
        button *b = &p->buttons[which];

        d->clicked = -1;

        dialogbutton_release(&b->look, time);

        if (button_at(d, p, at, time, d->pointer) == which) {
          d->sounds |=
            b->kind == DIALOG_OK ? DIALOG_SOUND_CLICK : DIALOG_SOUND_CANCEL;
          click(d, d->current, (uint32_t)which, time);
          return true;
        }
      }

      for (uint32_t i = 0; i < p->nbuttons && !d->pressed; i++) {
        if (p->buttons[i].held) {
          p->buttons[i].held = false;
          abort_hold(&p->buttons[i], time);
        }
      }

      hover_all(d, at, time);
      return true;
    }

    case CIRFACE_EVENT_SCROLL:
    case CIRFACE_EVENT_KEY_UP:
      return true;

    case CIRFACE_EVENT_KEY_DOWN:
      if (e->repeat) {
        return true;
      }

      if (e->key == CIRFACE_KEY_ESCAPE) {
        overlay_hide(d, time);
      }
      else if (e->key == CIRFACE_KEY_ENTER || e->key == CIRFACE_KEY_PAD_ENTER ||
               e->key == CIRFACE_KEY_SPACE) {
        // lazer's Select presses the first ok button, or the first one.
        uint32_t which = 0;

        for (uint32_t i = p->nbuttons; i-- > 0;) {
          which = p->buttons[i].kind == DIALOG_OK ? i : which;
        }

        press(d, which, time);
      }
      else if (e->key >= CIRFACE_KEY_1 && e->key <= CIRFACE_KEY_9) {
        press(d, e->key - CIRFACE_KEY_1, time);
      }
      else if (e->key >= CIRFACE_KEY_PAD_1 && e->key <= CIRFACE_KEY_PAD_9) {
        press(d, e->key - CIRFACE_KEY_PAD_1, time);
      }

      return true;

    default:
      return false;
  }
}

/* ========================================================================== */
/* the dialog.                                                                */
/* ========================================================================== */

static void draw_button(dialog *d, const button *b, float x0, float y0, float u,
                        double time) {
  civue_rect whole = {x0, y0, x0 + WIDTH * u, y0 + BUTTON_HEIGHT * u};

  dialogbutton_draw(d->c, &d->glow, &b->look, whole, u,
                    rgb(colour_of(b->kind), 1), b->text, BUTTON_SIZE,
                    tween_at(&b->progress, time), time);
}

static void draw_popup(dialog *d, popup *p, const dialog_place *at,
                       double time) {
  canvas *c = d->c;
  float alpha = tween_at(&p->alpha, time);

  if (alpha <= 0) {
    return;
  }

  float u = at->unit;
  aoku_vec2 m = middle(d);
  float x0 = m.x - WIDTH * u / 2, y0 = m.y - p->height * u / 2;
  civue_rect r = {x0, y0, x0 + WIDTH * u, y0 + p->height * u};
  uint32_t first = c->list.quads.len;
  float corner = CORNER * u;

  shadow(c, r, corner, SHADOW * u, rgb(0x000000, 0.2f));
  civue_dl_push_round(&c->list, r, (float[4]){corner, corner, corner, corner});
  civue_dl_push_clip(&c->list, r);
  civue_dl_fill(&c->list, r, 0, rgb(BACKGROUND, 1));

  // lazer's triangles fade as the cube of the alpha of what they are in.
  if (masks(d)) {
    for (uint32_t i = 0; i < p->ntriangles; i++) {
      const triangle *t = &p->triangles[i];
      float ax = x0 + t->x * WIDTH * u;
      float ay = y0 + t->y * p->height * u;
      float half = TRIANGLE * t->scale * u / 2;

      civue_dl_mask(&c->list,
                    (civue_rect){ax - half, ay, ax + half,
                                 ay + TRIANGLE * t->scale * RATIO * u},
                    d->triangle_uv, fade(t->color, alpha * alpha * alpha), 1);
    }
  }

  civue_dl_pop_clip(&c->list);
  civue_dl_pop_round(&c->list);

  // the icon in its ring, which cuts it.
  float ring_radius = tween_at(&p->ring, time) * u / 2;
  float icon_scale = tween_at(&p->icon_scale, time);
  aoku_vec2 ring_at = {m.x, y0 + RING_MIDDLE * u};

  if (icon_scale > 0) {
    civue_rect circle = {ring_at.x - ring_radius, ring_at.y - ring_radius,
                         ring_at.x + ring_radius, ring_at.y + ring_radius};

    civue_dl_push_round(
      &c->list, circle,
      (float[4]){ring_radius, ring_radius, ring_radius, ring_radius});
    civue_dl_push_clip(&c->list, circle);
    canvas_icon_scaled(c, p->icon, (aoku_vec2){ring_at.x, ring_at.y - 2 * u},
                       ICON * u, icon_scale, WHITE);
    civue_dl_pop_clip(&c->list);
    civue_dl_pop_round(&c->list);
  }

  ring(&c->list, ring_at, ring_radius, WHITE, RING_BORDER * u);

  for (uint32_t i = 0; i < p->nrows; i++) {
    bool header = i < p->nheader;
    float size = header ? HEADER_SIZE : BODY_SIZE;
    float top = header ? HEADER_TOP : HEADER_TOP + p->header + 20;
    const row *w = &p->rows[i];

    canvas_text(
      c, w->text,
      (aoku_vec2){x0 + (PADDING + w->x) * u, y0 + (top + w->y + size / 2) * u},
      (canvas_style){.size = size * u, .weight = 500, .shadow = true}, WHITE);
  }

  float buttons = HEADER_TOP + p->header + 10 + 10 + p->body + 10 + 10 + 30;

  for (uint32_t i = 0; i < p->nbuttons; i++) {
    float y = y0 + (buttons + (BUTTON_HEIGHT + 5) * (float)i) * u;

    draw_button(d, &p->buttons[i], x0, y, u, time);
  }

  canvas_scale_since(c, first, m, tween_at(&p->scale, time));
  canvas_fade_since(c, first, alpha);
}

void dialog_draw(dialog *d, const dialog_place *at, double time) {
  canvas *c = d->c;

  settle(d, time);
  hover_all(d, at, time);
  step(d, time);

  float dim = tween_at(&d->dim, time);

  if (dim > 0) {
    civue_dl_fill(&c->list, (civue_rect){0, 0, c->width, c->height}, 0,
                  rgb(0x000000, dim));
  }

  // the dialogs in the order they came, the last over the others.
  bool drawn[SLOTS] = {};

  for (uint32_t n = 0; n < SLOTS; n++) {
    int32_t next = -1;

    for (uint32_t i = 0; i < SLOTS; i++) {
      if (d->popups[i].used && !drawn[i] &&
          (next < 0 || d->popups[i].order < d->popups[next].order)) {
        next = (int32_t)i;
      }
    }

    if (next < 0) {
      break;
    }

    drawn[next] = true;
    draw_popup(d, &d->popups[next], at, time);
  }
}

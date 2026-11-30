#ifndef AOKU_SETTINGS_PARTS_H
#define AOKU_SETTINGS_PARTS_H

#include "canvas.h"
#include "scroll.h"
#include "shapes.h"
#include "textbox.h"
#include "tween.h"

#include <math.h>
#include <string.h>
#include <strings.h>

// what lazer's SettingsOverlay and its sub panels are both drawn with.

// lazer's SettingsPanel and SettingsSidebar, in its units.
static constexpr float SIDEBAR = 170;
static constexpr float SIDEBAR_CONTRACTED = 60;
static constexpr float PANEL = 400;
static constexpr float PAD_LEFT = 12;
static constexpr float PAD_RIGHT = 22;
static constexpr float INNER = PANEL - PAD_LEFT - PAD_RIGHT;
static constexpr double TRANSITION = 600;
static constexpr double FADE_IN = 500;

// its headers: SettingsHeader, the search box under it, SettingsFooter.
static constexpr float HEADER = 20 + 40 + 18 + 20;
static constexpr float SEARCH = 35;
static constexpr float FIXED = 6 + SEARCH + 6;
static constexpr float SCROLL_CENTRE = 0.1f;

// SettingsSection and SettingsSubsection.
static constexpr float SPACING = 4;
static constexpr float SECTION_TOP = 2 + 24 + 36;
static constexpr float SECTION_BOTTOM = 40;
static constexpr float SUB_HEADER = 11.5f + 20 + 11.5f;

// the form controls of UserInterfaceV2.
static constexpr float CORNER = 5;
static constexpr float BORDER = 2.5f;
static constexpr float CAPTION = 14;
static constexpr float BUTTON = 40;
static constexpr float REVERT = 28;
static constexpr float REVERT_SHOWN = 18;

static constexpr double HOVER_DEBOUNCE = 20;
static constexpr float DRAG_DISTANCE = 10;

static constexpr uint32_t ORANGE1 = 0xffd966;
static constexpr uint32_t RED1 = 0xff6666;
static constexpr uint32_t GREEN1 = 0x66ff73;
static constexpr uint32_t PINK3 = 0xcc3378;

/* ========================================================================== */
/* colours.                                                                   */
/* ========================================================================== */

// lazer's OverlayColourProvider of the purple scheme.
static inline civue_color shade(float saturation, float lightness) {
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

  return (civue_color){out[0], out[1], out[2], 1};
}

#define HIGHLIGHT1 shade(1, 0.7f)
#define COLOUR3 shade(0.6f, 0.5f)
#define CONTENT1 shade(0.4f, 1)
#define CONTENT2 shade(0.4f, 0.9f)
#define LIGHT1 shade(0.4f, 0.8f)
#define LIGHT3 shade(0.4f, 0.7f)
#define LIGHT4 shade(0.4f, 0.5f)
#define DARK1 shade(0.2f, 0.35f)
#define DARK2 shade(0.2f, 0.3f)
#define DARK3 shade(0.2f, 0.25f)
#define DARK4 shade(0.2f, 0.2f)
#define FOREGROUND1 shade(0.1f, 0.6f)
#define BACKGROUND1 shade(0.1f, 0.4f)
#define BACKGROUND2 shade(0.1f, 0.3f)
#define BACKGROUND3 shade(0.1f, 0.25f)
#define BACKGROUND4 shade(0.1f, 0.2f)
#define BACKGROUND5 shade(0.1f, 0.15f)
#define BACKGROUND6 shade(0.1f, 0.1f)

static inline float to_linear(float c) {
  return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

static inline float to_srgb(float c) {
  return c <= 0.0031308f ? c * 12.92f : 1.055f * powf(c, 1 / 2.4f) - 0.055f;
}

static inline civue_color mix(civue_color a, civue_color b, float t) {
  return (civue_color){
    to_srgb(lerp(to_linear(a.r), to_linear(b.r), t)),
    to_srgb(lerp(to_linear(a.g), to_linear(b.g), t)),
    to_srgb(lerp(to_linear(a.b), to_linear(b.b), t)),
    lerp(a.a, b.a, t),
  };
}

// osu!framework's Darken and Lighten.
static inline civue_color darker(civue_color c, float by) {
  return darken(c, 1 / (1 + by));
}

static inline civue_color lighter(civue_color c, float by) {
  return (civue_color){fminf(c.r * (1 + by), 1), fminf(c.g * (1 + by), 1),
                       fminf(c.b * (1 + by), 1), c.a};
}

// what was pushed since `first` times `k`, as osu!framework multiplies the
// colour of a drawable into its children.
static inline void tint_since(canvas *c, uint32_t first, float k) {
  for (uint32_t i = first; i < c->list.quads.len; i++) {
    for (uint32_t j = 0; j < 3; j++) {
      c->list.quads.v[i].color[j] *= k;
      c->list.quads.v[i].border[j] *= k;
    }
  }
}

// a colour on its way to another, as FadeColour moves one.
typedef struct {
  civue_color from, to;
  double start;
  float length;
  ease kind;
  bool set;
} paint;

static inline civue_color paint_at(const paint *p, double time) {
  if (p->length <= 0 || time >= p->start + p->length) {
    return p->to;
  }

  if (time <= p->start) {
    return p->from;
  }

  return mix(p->from, p->to,
             eased(p->kind, (float)((time - p->start) / p->length)));
}

static inline bool same(civue_color a, civue_color b) {
  return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

// heads for `to`, unless it already does. the first is there at once.
static inline void paint_to(paint *p, double time, civue_color to, float length,
                            ease kind) {
  if (!p->set) {
    *p = (paint){to, to, .set = true};
    return;
  }

  if (same(p->to, to)) {
    return;
  }

  *p = (paint){paint_at(p, time), to, time, length, kind, true};
}

// heads for `to`, the same.
static inline void tween_toward(tween *t, double time, float to, double length,
                                ease kind) {
  if (t->to != to) {
    tween_to(t, time, to, 0, length, kind);
  }
}

static inline bool in(civue_rect r, aoku_vec2 p) {
  return p.x >= r.x0 && p.x < r.x1 && p.y >= r.y0 && p.y < r.y1;
}

/* ========================================================================== */
/* text.                                                                      */
/* ========================================================================== */

// a caption cut into the lines it takes.
typedef struct {
  const char *of;
  float width, u;
  uint16_t start[8], len[8];
  uint8_t count;
} wrapped;

static inline float measure(canvas *c, const char *text, float size,
                            float weight, float u) {
  return canvas_text(c, text, (aoku_vec2){},
                     (canvas_style){.size = size * u, .weight = weight},
                     (civue_color){}) /
         u;
}

// writes `text` with the top of its line at `y` pixels, `size` units high,
// `anchor` of its width at `x`. returns its width in units.
static inline float say(canvas *c, const char *text, float x, float y,
                        float size, float weight, canvas_font font,
                        civue_color color, float anchor, float u) {
  return canvas_text(c, text, (aoku_vec2){x, y + size * u / 2},
                     (canvas_style){.size = size * u,
                                    .weight = weight,
                                    .anchor = anchor,
                                    .font = font},
                     color) /
         u;
}

// the same cut where it goes past `width` units, its end left out.
static inline void say_cut(canvas *c, const char *text, float x, float y,
                           float size, float weight, civue_color color,
                           float width, float u) {
  civue_dl_push_clip(
    &c->list, (civue_rect){x, y - size * u, x + width * u, y + 2 * size * u});
  say(c, text, x, y, size, weight, FONT_TORUS, color, 0, u);
  civue_dl_pop_clip(&c->list);
}

// lazer's TextFlowContainer: words put on a line while it has room.
static inline const wrapped *wrap(canvas *c, wrapped *w, const char *text,
                                  float size, float weight, float width,
                                  float u) {
  if (w->of == text && w->width == width && w->u == u) {
    return w;
  }

  *w = (wrapped){.of = text, .width = width, .u = u};

  if (!text || !*text) {
    return w;
  }

  char line[512];
  size_t start = 0, len = strlen(text);

  while (start < len && w->count < 8) {
    size_t end = start, fit = start;

    while (end < len) {
      size_t next = end;

      while (next < len && text[next] == ' ') {
        next++;
      }

      while (next < len && text[next] != ' ') {
        next++;
      }

      size_t n = next - start;

      if (n >= sizeof line) {
        break;
      }

      memcpy(line, text + start, n);
      line[n] = 0;

      if (fit > start && measure(c, line, size, weight, u) > width) {
        break;
      }

      fit = next;
      end = next;
    }

    if (fit == start) {
      fit = len;
    }

    w->start[w->count] = (uint16_t)start;
    w->len[w->count] = (uint16_t)(fit - start);
    w->count++;
    start = fit;

    while (start < len && text[start] == ' ') {
      start++;
    }
  }

  return w;
}

// the lines of `w` from the top of the first at `y`, `anchor` of each at
// `x`. returns where the last ends, in units from the left of `x`.
static inline float say_lines(canvas *c, const wrapped *w, float x, float y,
                              float size, float weight, civue_color color,
                              float anchor, float u) {
  char line[512];
  float last = 0;

  for (uint32_t i = 0; i < w->count; i++) {
    size_t n = w->len[i] < sizeof line ? w->len[i] : sizeof line - 1;

    memcpy(line, w->of + w->start[i], n);
    line[n] = 0;
    last = say(c, line, x, y + (float)i * size * u, size, weight, FONT_TORUS,
               color, anchor, u);
  }

  return last;
}

static inline bool contains(const char *text, const char *term) {
  if (!text) {
    return false;
  }

  size_t n = strlen(term);

  for (const char *at = text; *at; at++) {
    if (!strncasecmp(at, term, n)) {
      return true;
    }
  }

  return false;
}

/* ========================================================================== */
/* the form controls.                                                         */
/* ========================================================================== */

enum {
  STYLE_NORMAL,
  STYLE_DISABLED,
  STYLE_HOVERED,
  STYLE_FOCUSED,
};

// lazer's FormControlBackground.
typedef struct {
  paint top, bottom, border;
  double flash;
  civue_color flash_color;
  float flash_length;
} form_back;

static inline void back_style(form_back *b, uint32_t style, double time) {
  civue_color top, bottom, border;

  switch (style) {
    case STYLE_DISABLED:
      top = bottom = BACKGROUND4;
      border = top;
      break;

    case STYLE_HOVERED:
      top = BACKGROUND5;
      bottom = DARK4;
      border = LIGHT4;
      break;

    case STYLE_FOCUSED:
      top = BACKGROUND5;
      bottom = DARK3;
      border = HIGHLIGHT1;
      break;

    default:
      top = bottom = darker(BACKGROUND4, 0.1f);
      border = top;
      break;
  }

  paint_to(&b->top, time, top, 250, EASE_OUT_QUINT);
  paint_to(&b->bottom, time, bottom, 250, EASE_OUT_QUINT);
  paint_to(&b->border, time, border, 250, EASE_OUT_QUINT);
}

static inline void back_draw(canvas *c, form_back *b, civue_rect r, float u,
                             double time) {
  float radius = CORNER * u;
  const float radii[4] = {radius, radius, radius, radius};

  civue_dl_push_round(&c->list, r, radii);
  shape_blend(c, r, paint_at(&b->top, time), paint_at(&b->bottom, time), true);

  float flash =
    b->flash_length > 0
      ? 1 - eased(EASE_OUT_QUINT,
                  clampf((float)((time - b->flash) / b->flash_length), 0, 1))
      : 0;

  if (flash > 0 && time >= b->flash) {
    shape_blend(c, r, fade(b->flash_color, 0),
                fade(b->flash_color, flash * b->flash_color.a), true);
  }

  civue_dl_pop_round(&c->list);
  civue_dl_rect(&c->list, r, radii, (civue_color){}, paint_at(&b->border, time),
                BORDER * u);
}

// lazer's RoundedButton.
static inline void draw_rounded(canvas *c, civue_rect r, const char *text,
                                civue_color color, bool lit, bool enabled,
                                tween *scale, paint *now, double flashed,
                                float u, double time) {
  civue_color base = enabled ? color : darken(color, 0.5f);

  paint_to(now, time, lit && enabled ? lighter(base, 0.2f) : base, 300,
           EASE_NONE);

  uint32_t first = c->list.quads.len;
  float k = tween_at(scale, time);
  aoku_vec2 mid = {(float)(r.x0 + r.x1) / 2, (float)(r.y0 + r.y1) / 2};

  civue_dl_fill(&c->list, r, CORNER * u, paint_at(now, time));

  float flash = (float)((time - flashed) / 800);

  if (flash >= 0 && flash < 1) {
    uint32_t light = c->list.quads.len;

    civue_dl_fill(&c->list, r, CORNER * u,
                  rgb(0xffffff, 0.25f * (1 - eased(EASE_OUT_QUINT, flash))));
    canvas_added_since(c, light);
  }

  canvas_text(c, text, mid,
              (canvas_style){.size = 16 * u, .weight = 700, .anchor = 0.5f},
              enabled ? CANVAS_WHITE : rgb(0x808080, 1));
  canvas_scale_since(c, first, mid, k);
}

// lazer's SettingsRevertToDefaultButton, out of the right of a control.
typedef struct {
  tween x, alpha;
  bool shown, hovered;
  paint back, icon;
} revert_button;

static inline civue_rect revert_box(const revert_button *b, civue_rect control,
                                    float u, double time) {
  float x = tween_at(&b->x, time) * u;

  return (civue_rect){(float)control.x1 - REVERT * u + x, control.y0,
                      (float)control.x1 + x, control.y1};
}

// shown or hidden as `show` asks, by its Show and Hide.
static inline void revert_draw(canvas *c, revert_button *b, bool show,
                               civue_rect control, float u, double time) {
  if (show != b->shown) {
    b->shown = show;

    if (show) {
      tween_to(&b->x, time, REVERT_SHOWN, 0, 200, EASE_OUT_ELASTIC_QUARTER);
      tween_to(&b->alpha, time, 1, 0, 0, EASE_NONE);
    }
    else {
      tween_to(&b->x, time, 0, 0, 120, EASE_OUT_EXPO);
      tween_to(&b->alpha, time, 0, 120, 0, EASE_NONE);
    }
  }

  float alpha = tween_at(&b->alpha, time);

  if (alpha <= 0) {
    return;
  }

  paint_to(&b->back, time, b->hovered ? BACKGROUND2 : BACKGROUND3, 300,
           EASE_OUT_QUINT);
  paint_to(&b->icon, time, b->hovered ? CONTENT2 : LIGHT1, 300, EASE_OUT_QUINT);

  civue_rect r = revert_box(b, control, u, time);

  civue_dl_fill(&c->list, r, CORNER * u, fade(paint_at(&b->back, time), alpha));
  canvas_icon(c, ICON_UNDO,
              (aoku_vec2){(float)r.x0 + 17.5f * u, (float)(r.y0 + r.y1) / 2},
              10 * u, fade(paint_at(&b->icon, time), alpha));
}

/* ========================================================================== */
/* the panel.                                                                 */
/* ========================================================================== */

// lazer's SidebarIconButton.
typedef struct {
  paint color;
  tween hover, indicator_h, indicator_alpha, alpha;
  bool hovered;
} side_button;

static inline float side_height(bool small) {
  return 46 * (small ? 0.8f : 1);
}

// one of a sidebar `width` units wide, from `y` pixels down.
static inline void side_draw(canvas *c, side_button *b, canvas_icon_kind icon,
                             const char *header, bool small, bool selected,
                             float x, float y, float width, float u,
                             double time) {
  float k = small ? 0.8f : 1;
  float h = side_height(small) * u;
  float pad = 5 + (small ? 20 : 0);
  uint32_t first = c->list.quads.len;

  paint_to(&b->color, time,
           selected     ? CONTENT1
           : b->hovered ? LIGHT1
                        : LIGHT3,
           500, EASE_OUT_QUINT);
  tween_toward(&b->hover, time, b->hovered ? 0.1f : 0, 500, EASE_OUT_QUINT);

  if (selected) {
    tween_toward(&b->indicator_h, time, 18, 500, EASE_OUT_ELASTIC_HALF);
    tween_toward(&b->indicator_alpha, time, 1, 500, EASE_OUT_QUINT);
  }
  else {
    tween_toward(&b->indicator_h, time, 4, 500, EASE_OUT_QUINT);
    tween_toward(&b->indicator_alpha, time, 0, 500, EASE_OUT_QUINT);
  }

  civue_rect inner = {x + pad * u, y + 2.5f * k * u, x + (width - pad) * u,
                      y + h - 2.5f * k * u};
  float hover = tween_at(&b->hover, time);

  if (hover > 0) {
    civue_dl_fill(&c->list, inner, CORNER * u, fade(LIGHT4, hover));
  }

  civue_color color = paint_at(&b->color, time);
  float mid = y + h / 2;
  float size = 20 * k;

  canvas_icon(c, icon,
              (aoku_vec2){(float)inner.x0 + (32.5f + (small ? 2 : 0)) * u, mid},
              size * u, color);
  say(c, header, (float)inner.x0 + 50 * u, mid - 16 * k * u / 2, 16 * k, 400,
      FONT_TORUS, color, 0, u);

  float ih = tween_at(&b->indicator_h, time) * u;
  float ia = tween_at(&b->indicator_alpha, time);

  if (ia > 0) {
    float ix = (float)inner.x0 + 9 * u;

    civue_dl_fill(&c->list,
                  (civue_rect){ix, mid - ih / 2, ix + 4 * u, mid + ih / 2},
                  1.5f * u, fade(HIGHLIGHT1, ia));
  }

  canvas_fade_since(c, first, tween_at(&b->alpha, time));
}

// where the search box is, under a header scrolled `scroll` units away.
static inline civue_rect search_box(float x0, float top, float scroll,
                                    float u) {
  float y = top + (HEADER - fminf(HEADER, scroll) + 6) * u;

  return (civue_rect){x0 + PAD_LEFT * u, y, x0 + (PAD_LEFT + INNER) * u,
                      y + SEARCH * u};
}

// lazer's SettingsHeader with the search box under it, on top of what
// scrolls.
static inline void header_draw(canvas *c, textbox *search, const char *title,
                               const char *description, float x0, float top,
                               float scroll, float u, double time) {
  float offset = fminf(HEADER, scroll);
  float y = top - offset * u;

  civue_dl_fill(&c->list,
                (civue_rect){x0, y, x0 + PANEL * u, y + (HEADER + FIXED) * u},
                0, BACKGROUND5);
  say(c, title, x0 + PAD_LEFT * u, y + 20 * u, 40, 400, FONT_ALTERNATE,
      CANVAS_WHITE, 0, u);
  say(c, description, x0 + PAD_LEFT * u, y + 60 * u, 18, 400, FONT_TORUS,
      CONTENT2, 0, u);
  textbox_draw(search,
               &(textbox_look){.unfocused = BACKGROUND5,
                               .focused = BACKGROUND5,
                               .text = CANVAS_WHITE,
                               .placeholder_color = FOREGROUND1,
                               .selection = BACKGROUND1,
                               .border_color = HIGHLIGHT1,
                               .corner = CORNER,
                               .middle = SEARCH / 2,
                               .border = true,
                               .icon = true,
                               .placeholder = "type to search"},
               search_box(x0, top, scroll, u), u, time);
}

#endif

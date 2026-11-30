#include "modselect.h"

#include "scroll.h"
#include "shapes.h"
#include "tween.h"

#include <math.h>
#include <stdcountof.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// ShearedOverlayContainer and ShearedOverlayHeader.
static constexpr float PADDING = 14;
static constexpr float HEADER = 98;
static constexpr float FOOTER = 50;
static constexpr float EDGE = 12;
// how far columns come from, and go to.
static constexpr float DISTANCE = 700;
// ModSelectColumn, ModSelectPanel and ShearedButton.
static constexpr float COLUMN = 320;
static constexpr float COLUMN_HEADER = 42;
static constexpr float PANEL = 42;
static constexpr float CORNER = 7;
static constexpr float BUTTON = 50;
// ModCustomisationPanel.
static constexpr float CUSTOMISE = 400;
// SettingsPanel.CONTENT_MARGINS.
static constexpr float MARGINS = 20;
// lazer's scroll bars, 10 wide 3 off their side.
static constexpr float BAR = 10;

static constexpr uint32_t HITS = 512;
static constexpr uint32_t ASKS = 16;
static constexpr uint32_t TEXT = 128;
static constexpr uint32_t CONTROLS = 64;
static constexpr uint32_t WRAP = 8;

// the icons of mods it loads, after those of the song select.
static constexpr uint32_t ICON_HEXAGON = ICON_COUNT + 64;
static constexpr uint32_t ICON_EXTENDER = ICON_HEXAGON + 1;
static constexpr uint32_t ICON_MODS = ICON_EXTENDER + 1;

// lazer's OverlayColourProvider of the green scheme, which its mod select
// uses.
static constexpr uint32_t COLOUR0 = 0x99ffa2;
static constexpr uint32_t HIGHLIGHT1 = 0x66ff73;
static constexpr uint32_t CONTENT1 = 0xffffff;
static constexpr uint32_t CONTENT2 = 0xdbf0dd;
static constexpr uint32_t LIGHT1 = 0xb8e0bb;
static constexpr uint32_t LIGHT4 = 0x4db255;
static constexpr uint32_t DARK1 = 0x476b4a;
static constexpr uint32_t DARK3 = 0x334c35;
static constexpr uint32_t DARK4 = 0x293d2b;
static constexpr uint32_t FOREGROUND1 = 0x8fa391;
static constexpr uint32_t BACKGROUND1 = 0x5c705e;
static constexpr uint32_t BACKGROUND2 = 0x455446;
static constexpr uint32_t BACKGROUND3 = 0x39463a;
static constexpr uint32_t BACKGROUND4 = 0x2e382f;
static constexpr uint32_t BACKGROUND5 = 0x222a23;
static constexpr uint32_t BACKGROUND6 = 0x171c17;

// OsuColour.
static constexpr uint32_t RED1 = 0xff6666;
static constexpr uint32_t LIME1 = 0xb2ff66;
static constexpr uint32_t BLUE0 = 0x99ddff;
static constexpr uint32_t BLUE1 = 0x66ccff;
static constexpr uint32_t PURPLE1 = 0x8c66ff;
static constexpr uint32_t PINK1 = 0xff66ab;
static constexpr uint32_t YELLOW = 0xffcc22;
static constexpr uint32_t ORANGE0 = 0xffe699;
static constexpr uint32_t ORANGE1 = 0xffd966;
static constexpr uint32_t GRAY3 = 0x333333;
static constexpr uint32_t GRAY4 = 0x444444;
static constexpr uint32_t GRAY8 = 0x888888;
static constexpr uint32_t MENU = 0x223034;
static constexpr uint32_t MENU_HOVER = 0x172023;
static constexpr civue_color WHITE = {1, 1, 1, 1};
static constexpr civue_color BLACK = {0, 0, 0, 1};

// OsuColour.ForModType, by aoku_mod_type.
static const uint32_t TYPE_COLOURS[AOKU_MOD_TYPE_COUNT] = {
  LIME1, RED1, PURPLE1, BLUE1, PINK1, YELLOW,
};

// the columns as lazer shows them, after the one of the presets.
static const aoku_mod_type COLUMN_TYPES[] = {
  AOKU_MOD_REDUCTION,  AOKU_MOD_INCREASE, AOKU_MOD_AUTOMATION,
  AOKU_MOD_CONVERSION, AOKU_MOD_FUN,
};

static constexpr uint32_t COLUMNS = countof(COLUMN_TYPES) + 1;

static const char *const COLUMN_NAMES[] = {
  "Personal Presets", "Difficulty Reduction", "Difficulty Increase",
  "Automation",       "Conversion",           "Fun",
};

// the names of the icons of osu-resources, by aoku_mod.
static const char *const ICON_NAMES[AOKU_MOD_COUNT] = {
  "easy",
  "no-fail",
  "half-time",
  "daycore",
  "hard-rock",
  "sudden-death",
  "perfect",
  "double-time",
  "nightcore",
  "hidden",
  "traceable",
  "flashlight",
  "blinds",
  "strict-tracking",
  "accuracy-challenge",
  "target-practice",
  "difficulty-adjust",
  "classic",
  "random",
  "mirror",
  "alternate",
  "single-tap",
  "autoplay",
  "cinema",
  "relax",
  "autopilot",
  "spun-out",
  "transform",
  "wiggle",
  "spin-in",
  "grow",
  "deflate",
  "wind-up",
  "wind-down",
  "barrel-roll",
  "approach-different",
  "muted",
  "no-scope",
  "magnetised",
  "repel",
  "adaptive-speed",
  "freeze-frame",
  "bubbles",
  "synesthesia",
  "depth",
  "bloom",
  "touch-device",
  "score-v2",
};

// the keys of lazer's sequential hotkeys, by column.
static const uint16_t SEQUENTIAL[3][10] = {
  {CIRFACE_KEY_Q, CIRFACE_KEY_W, CIRFACE_KEY_E, CIRFACE_KEY_R, CIRFACE_KEY_T,
   CIRFACE_KEY_Y, CIRFACE_KEY_U, CIRFACE_KEY_I, CIRFACE_KEY_O, CIRFACE_KEY_P},
  {CIRFACE_KEY_A, CIRFACE_KEY_S, CIRFACE_KEY_D, CIRFACE_KEY_F, CIRFACE_KEY_G,
   CIRFACE_KEY_H, CIRFACE_KEY_J, CIRFACE_KEY_K, CIRFACE_KEY_L},
  {CIRFACE_KEY_Z, CIRFACE_KEY_X, CIRFACE_KEY_C, CIRFACE_KEY_V, CIRFACE_KEY_B,
   CIRFACE_KEY_N, CIRFACE_KEY_M},
};

#define BIT(mod) AOKU_MOD_BIT(AOKU_MOD_##mod)

// lazer's classic hotkeys, and the mods each goes through.
typedef struct {
  uint16_t key;
  uint64_t mods;
} classic_key;

static const classic_key CLASSIC[] = {
  {CIRFACE_KEY_Q, BIT(EZ)},           {CIRFACE_KEY_W, BIT(NF)},
  {CIRFACE_KEY_E, BIT(HT) | BIT(DC)}, {CIRFACE_KEY_A, BIT(HR)},
  {CIRFACE_KEY_S, BIT(SD) | BIT(PF)}, {CIRFACE_KEY_D, BIT(DT) | BIT(NC)},
  {CIRFACE_KEY_F, BIT(HD) | BIT(TC)}, {CIRFACE_KEY_G, BIT(FL) | BIT(BL)},
  {CIRFACE_KEY_Z, BIT(RX)},           {CIRFACE_KEY_V, BIT(AT) | BIT(CN)},
};

static const uint16_t PRESET_KEYS[] = {
  CIRFACE_KEY_1, CIRFACE_KEY_2, CIRFACE_KEY_3, CIRFACE_KEY_4, CIRFACE_KEY_5,
  CIRFACE_KEY_6, CIRFACE_KEY_7, CIRFACE_KEY_8, CIRFACE_KEY_9, CIRFACE_KEY_0,
};

static constexpr uint64_t RATE_MODS = BIT(HT) | BIT(DC) | BIT(DT) | BIT(NC);

// a list a press drags once it moved: the menu of the drop down open or
// the mods of the preset to save.
typedef enum : uint8_t {
  HELD_NONE,
  HELD_DROP,
  HELD_SAVEABLE,
} held_list;

// what the pointer can be on, a kind and which of them.
enum {
  HIT_NONE = -1,
  KIND_BACKDROP = 1,
  KIND_HEADER,
  KIND_CLOSE,
  KIND_SEARCH,
  KIND_COLUMN,
  KIND_MOD,
  KIND_PRESET,
  KIND_ADD,
  KIND_BLOCK,
  KIND_CUSTOMISE,
  KIND_CONTENT,
  KIND_CONTROL,
  KIND_REVERT,
  KIND_DROP_ITEM,
  KIND_POPOVER,
  KIND_FIELD,
  KIND_POPOVER_BUTTON,
  KIND_MENU,
  KIND_MENU_ITEM,
  KIND_DESELECT,
  KIND_RANKING,
  KIND_ATTRIBUTES,
};

#define HIT(kind, index) ((int32_t)((kind) << 16 | (index)))

static inline int32_t kind_of(int32_t id) {
  return id < 0 ? HIT_NONE : id >> 16;
}

static inline int32_t index_of(int32_t id) {
  return id & 0xffff;
}

// what a click finds: the last drawn is on top.
typedef struct {
  int32_t id;
  civue_rect r;
  float lean;
} hit;

typedef struct {
  // pixels to a unit, and where the screen starts under the toolbar.
  float u, top;
  // the screen in units.
  float sw, sh;
  // pixels the left of the screen is moved by, and pixels to a unit of
  // text when it is not scaled with the rest, as a popover growing.
  float ox, glyph;
} view;

// a line of text being typed, the caret at `caret` bytes and the
// selection from `anchor` to it.
typedef struct {
  char text[TEXT];
  uint32_t caret, anchor;
  // when it was last focused or typed in, for the caret.
  double since;
  tween placeholder;
} field;

// a panel of a mod, as ModPanel is.
typedef struct {
  tween hover, active, lit, width, incompatible;
  bool down;
} mod_panel;

typedef struct {
  float x, y, w, h;
} area;

typedef struct {
  tween hover, active, width;
  bool down;
  // where it was drawn last: its top left, leaning from there.
  area at;
} preset_panel;

typedef struct {
  // ColumnDimContainer: how lit it is, 1 white, GrayC hovered, Gray8.
  tween dim;
  // its TopLevelContent coming in and going.
  tween y, alpha;
  bool active, hovered, filtered;
  // where it is along the columns, and its scroll.
  float x, width;
  float scroll, scroll_to, extent, room;
  scroll_motion motion;
  // lazer's queue of selections of a column, one after the other.
  uint64_t pending;
  bool pending_on;
  double delay, last;
} column;

typedef enum : uint8_t {
  COLLAPSED,
  EXPANDED,
  EXPANDED_BY_MOD,
} custom_state;

// a setting of a mod on, in the customisation panel.
typedef struct {
  aoku_mod mod;
  uint8_t setting;
  // its top in the sections, laid out last frame.
  float y, height;
  tween hover, glow, revert, nub, chevron, menu;
  bool open;
  // the number typed in a number box.
  field typed;
  // the drop down's scroll.
  float scroll, scroll_to;
  scroll_motion motion;
  // the item hovered in the open drop down.
  int32_t item;
  tween item_hover;
  // the revert button.
  tween revert_hover;
  double ticked;
  double ticked_value;
} control;

typedef enum : uint8_t {
  POPOVER_NONE,
  POPOVER_ADD,
  POPOVER_EDIT,
} popover_kind;

struct mod_select {
  canvas *c;
  library *l;
  const storage *store;
  mod_select_settings set;
  bool classic;

  aoku_mods mods;
  // the mods that want configuring since their panel turned them on.
  uint64_t pending_config;
  // lazer's lastActiveRateAdjustMod, AOKU_MOD_COUNT for none.
  aoku_mod last_rate;
  double last_rate_values[AOKU_MOD_SETTINGS];

  bool has_map;
  mod_select_map map;
  double stars;
  tween stars_shown;

  bool shown;
  double shown_at, hidden_at;
  tween presence, header_y, above_y, above_alpha;
  column columns[COLUMNS];
  mod_panel panels[AOKU_MOD_COUNT];
  preset_panel *presets;
  uint32_t npresets, presets_room;
  tween preset_width;
  float column_scroll, column_scroll_to, column_most;
  scroll_motion column_motion;
  bool scrolled_once;
  // the column pop ins still to be heard, and when.
  double pops[COLUMNS];
  uint32_t npops, pops_done;
  float pop_volume[COLUMNS], pop_balance[COLUMNS];
  float last_volume, last_balance;

  field search;
  bool search_focused;
  tween search_dim;
  // the mod the search would turn on.
  int32_t preselected;

  custom_state state;
  bool enabled;
  tween custom_bg, custom_chevron, custom_hover, custom_gray, custom_height,
    custom_alpha, custom_dim;
  tween flash[2];
  double outside_since;
  bool outside;
  float custom_scroll, custom_scroll_to, custom_extent, custom_most;
  scroll_motion custom_motion;
  control controls[CONTROLS];
  uint32_t ncontrols;
  // the control dragged, the one typed into, and the drop down open.
  int32_t dragging, typing, dropped;
  tween add_hover, add_active;
  bool add_down;

  popover_kind popover;
  uint32_t popover_preset;
  tween popover_scale, popover_alpha;
  bool popover_closing;
  field name, description;
  // the field typed into, -1 for none.
  int32_t focused_field;
  // what the add button and the preset edited are, leaning from their top
  // left.
  area add_area;
  // where the body of the popover is, and what it grows from.
  area popover_body;
  aoku_vec2 popover_pivot;
  // the mods the edited preset will keep, and their list's scroll.
  aoku_mods saveable;
  float saveable_scroll, saveable_scroll_to, saveable_extent;
  scroll_motion saveable_motion;
  tween button_hover[2], button_squeeze[2], button_flash[2];

  // the context menu of a preset.
  bool menu;
  uint32_t menu_preset;
  aoku_vec2 menu_at;
  tween menu_alpha, menu_height;
  tween menu_bold[2];
  int32_t menu_over;

  // what the footer shows.
  double footer_at;
  tween footer_y, footer_alpha;
  tween deselect_hover, deselect_squeeze, deselect_flash, deselect_enabled;
  bool ranked;
  double multiplier;
  tween multiplier_shown, multiplier_y, multiplier_colour, ranked_colour;
  tween ranking_flash[2];
  tween attributes_right;
  // the footer is too narrow for both side by side, and the attributes
  // fold away while it is.
  bool attributes_hovered, collapsed, stacked;
  tween bpm_shown, stat_shown[4];

  // the tooltip of what the pointer rests on, and where it started to
  // rest.
  int32_t tip_of, tip_last;
  double tip_since;
  aoku_vec2 tip_still;
  tween tip_alpha;
  bool tip_shown;

  hit hits[HITS];
  uint32_t nhits;
  int32_t over, pressed;
  aoku_vec2 pointer;
  // where the left button went down, and whether what it went down on is
  // dragged since: the columns sideways, or one of them up and down.
  aoku_vec2 down_at;
  float down_scroll;
  bool dragging_columns, dragging_column;
  held_list held;
  bool held_moved;
  uint32_t dragged_column;
  double hovered_at, checked_at;
  tween close_hover, close_squeeze;

  uint8_t icons[AOKU_MOD_COUNT];
  bool icon_back, icon_extender;

  mod_select_request asks[ASKS];
  uint32_t nasks;
  uint32_t sounds;
  view v;
  double drawn;
  bool shift;
};

/* ========================================================================== */
/* colours.                                                                   */
/* ========================================================================== */

static float to_linear(float c) {
  return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

static float to_srgb(float c) {
  return c <= 0.0031308f ? c * 12.92f : 1.055f * powf(c, 1 / 2.4f) - 0.055f;
}

// lazer's Interpolation.ValueAt of two colours, which mixes in linear
// light.
static civue_color mix(civue_color a, civue_color b, float t) {
  t = clampf(t, 0, 1);
  return (civue_color){
    to_srgb(lerp(to_linear(a.r), to_linear(b.r), t)),
    to_srgb(lerp(to_linear(a.g), to_linear(b.g), t)),
    to_srgb(lerp(to_linear(a.b), to_linear(b.b), t)),
    lerp(a.a, b.a, t),
  };
}

static civue_color mix_hex(uint32_t a, uint32_t b, float t) {
  return mix(rgb(a, 1), rgb(b, 1), t);
}

// Colour4.Lighten and Darken.
static civue_color lighter(civue_color c, float by) {
  float k = fmaxf(1, 1 + by);

  return (civue_color){fminf(c.r * k, 1), fminf(c.g * k, 1), fminf(c.b * k, 1),
                       c.a};
}

static civue_color darker(civue_color c, float by) {
  float k = fmaxf(1, 1 + by);

  return (civue_color){c.r / k, c.g / k, c.b / k, c.a};
}

// what a colour is under a dim of `dim` and with `alpha` of it there.
static civue_color ink(civue_color c, float dim, float alpha) {
  return (civue_color){c.r * dim, c.g * dim, c.b * dim, c.a * alpha};
}

static civue_color hex(uint32_t rgb_hex, float dim, float alpha) {
  return ink(rgb(rgb_hex, 1), dim, alpha);
}

typedef struct {
  float at;
  uint32_t rgb;
} stop;

// lazer's ColourUtils.SampleFromLinearGradient.
static civue_color sample(const stop *stops, uint32_t count, float at) {
  if (at < stops[0].at) {
    return rgb(stops[0].rgb, 1);
  }

  for (uint32_t i = 0; i + 1 < count; i++) {
    if (at >= stops[i].at && at < stops[i + 1].at) {
      float t = (at - stops[i].at) / (stops[i + 1].at - stops[i].at);

      return mix_hex(stops[i].rgb, stops[i + 1].rgb, t);
    }
  }

  return rgb(stops[count - 1].rgb, 1);
}

static const stop SPECTRUM[] = {
  {0.1f, 0xaaaaaa}, {0.1f, 0x4290fb}, {1.25f, 0x4fc0ff}, {2.0f, 0x4fffd5},
  {2.5f, 0x7cff4f}, {3.3f, 0xf6f05c}, {4.2f, 0xff8068},  {4.9f, 0xff4e6f},
  {5.8f, 0xc645b8}, {6.7f, 0x6563de}, {7.7f, 0x18158e},  {9.0f, 0x000000},
};

static const stop TEXT_SPECTRUM[] = {
  {9.0f, 0xf6f05c},  {9.9f, 0xff8068},  {10.6f, 0xff4e6f},
  {11.5f, 0xc645b8}, {12.4f, 0x6563de},
};

static civue_color star_color(double stars) {
  return sample(SPECTRUM, countof(SPECTRUM), roundf((float)stars * 100) / 100);
}

static civue_color star_text(double stars) {
  if (stars < 6.5) {
    return rgb(0x000000, 0.75f);
  }

  if (stars < 9) {
    return rgb(0xffd966, 1);
  }

  return sample(TEXT_SPECTRUM, countof(TEXT_SPECTRUM), (float)stars);
}

static civue_color type_colour(aoku_mod mod) {
  return rgb(TYPE_COLOURS[aoku_mod_infos[mod].type], 1);
}

/* ========================================================================== */
/* drawing in units of the screen.                                            */
/* ========================================================================== */

static float px(const view *v, float x) {
  return v->ox + x * v->u;
}

static float glyph(const view *v) {
  return v->glyph > 0 ? v->glyph : v->u;
}

static float py(const view *v, float y) {
  return v->top + y * v->u;
}

static civue_rect box(const view *v, float x0, float y0, float x1, float y1) {
  return (civue_rect){px(v, x0), py(v, y0), px(v, x1), py(v, y1)};
}

// where a point at `x` and `y` goes when what it is in leans about
// `pivot`, as lazer shears its columns about their bottom.
static float lean_x(float x, float y, float pivot) {
  return x + SHEAR * (pivot - y);
}

// the box of `x0` to `x1` and `y0` to `y1` leaning about `pivot`, the top
// of it where shape_lean wants it.
static civue_rect lean_box(const view *v, float x0, float y0, float x1,
                           float y1, float pivot) {
  float moved = SHEAR * (pivot - y0);

  return box(v, x0 + moved, y0, x1 + moved, y1);
}

// text whose line starts `y` units under the top of the screen, from `x`
// as `anchor` says, with lazer's shadow. returns its width in units.
static float say(mod_select *m, const char *text, float x, float y, float size,
                 float weight, canvas_font font, civue_color color,
                 float anchor) {
  const view *v = &m->v;
  canvas_style style = {
    .size = size * glyph(v),
    .weight = weight,
    .anchor = anchor,
    .font = font,
    .shadow = color.a > 0,
  };

  return canvas_text(m->c, text, (aoku_vec2){px(v, x), py(v, y + size / 2)},
                     style, color) /
         glyph(v);
}

// the same without it.
static float plain(mod_select *m, const char *text, float x, float y,
                   float size, float weight, canvas_font font,
                   civue_color color, float anchor) {
  const view *v = &m->v;
  canvas_style style = {
    .size = size * glyph(v),
    .weight = weight,
    .anchor = anchor,
    .font = font,
  };

  return canvas_text(m->c, text, (aoku_vec2){px(v, x), py(v, y + size / 2)},
                     style, color) /
         glyph(v);
}

static float measure(mod_select *m, const char *text, float size, float weight,
                     canvas_font font) {
  return plain(m, text, 0, 0, size, weight, font, (civue_color){}, 0);
}

static void icon(mod_select *m, canvas_icon_kind kind, float x, float y,
                 float size, civue_color color) {
  const view *v = &m->v;

  canvas_icon(m->c, kind, (aoku_vec2){px(v, x), py(v, y)}, size * glyph(v),
              color);
}

// lazer's TruncatingSpriteText: what of `text` fits in `width` units, with
// an ellipsis when it does not all.
static const char *truncated(mod_select *m, const char *text, float width,
                             float size, float weight, canvas_font font,
                             char *out, size_t out_size) {
  if (measure(m, text, size, weight, font) <= width) {
    return text;
  }

  size_t len = strlen(text);

  while (len > 0) {
    do {
      len--;
    } while (len > 0 && ((uint8_t)text[len] & 0xc0) == 0x80);

    snprintf(out, out_size, "%.*s\xe2\x80\xa6", (int)len, text);

    if (measure(m, out, size, weight, font) <= width) {
      return out;
    }
  }

  return "";
}

// where lines of `text` break to fit `width` units, as lazer's text flows
// break between words. returns how many lines there are, each `starts` at
// a byte of it.
static uint32_t wrap(mod_select *m, const char *text, float width, float size,
                     float weight, canvas_font font, uint32_t starts[WRAP]) {
  char line[512];
  uint32_t count = 0;
  size_t at = 0;
  size_t len = strlen(text);

  while (at < len && count < WRAP) {
    size_t end = at;
    size_t fits = at;

    starts[count++] = (uint32_t)at;

    while (end < len) {
      size_t next = end;

      while (next < len && text[next] == ' ') {
        next++;
      }

      while (next < len && text[next] != ' ') {
        next++;
      }

      snprintf(line, sizeof line, "%.*s", (int)(next - at), text + at);

      if (fits > at && measure(m, line, size, weight, font) > width) {
        break;
      }

      fits = end = next;
    }

    at = fits;

    while (at < len && text[at] == ' ') {
      at++;
    }
  }

  return count;
}

// writes what wrap found, `line` units apart. returns how high it is.
static float say_wrapped(mod_select *m, const char *text, float x, float y,
                         float width, float size, float line, float weight,
                         canvas_font font, civue_color color) {
  uint32_t starts[WRAP];
  uint32_t count = wrap(m, text, width, size, weight, font, starts);
  char part[512];

  for (uint32_t i = 0; i < count; i++) {
    size_t end = i + 1 < count ? starts[i + 1] : strlen(text);

    while (end > starts[i] && text[end - 1] == ' ') {
      end--;
    }

    snprintf(part, sizeof part, "%.*s", (int)(end - starts[i]),
             text + starts[i]);
    say(m, part, x, y + line * (float)i, size, weight, font, color, 0);
  }

  return line * (float)count;
}

// lazer's masked box with a border going from `top` to `bottom` down it,
// over what fills it. `r` is where its top is, in pixels.
static void bordered(mod_select *m, civue_rect r, float lean, float radius,
                     float border, civue_color fill, civue_color top,
                     civue_color bottom) {
  shape_lean(m->c, r, lean, radius, SHAPE_BOTH, bottom);
  shape_lean_fade(m->c, r, lean, radius, SHAPE_BOTH, top, 1, 0);
  shape_lean(m->c, shape_inset(r, lean, border), lean,
             fmaxf(radius - border, 0), SHAPE_BOTH, fill);
}

/* ========================================================================== */
/* what the pointer is on.                                                    */
/* ========================================================================== */

static void add_hit(mod_select *m, int32_t id, civue_rect r, float lean) {
  if (m->nhits < HITS && r.y1 > r.y0) {
    m->hits[m->nhits++] = (hit){id, r, lean};
  }
}

// the same, only what of it is between `y0` and `y1` pixels.
static void add_hit_between(mod_select *m, int32_t id, civue_rect r, float lean,
                            float y0, float y1) {
  if (r.y0 < y0) {
    float cut = y0 - (float)r.y0;

    r.x0 -= lean * cut;
    r.x1 -= lean * cut;
    r.y0 = y0;
  }

  r.y1 = fmin(r.y1, y1);
  add_hit(m, id, r, lean);
}

static bool inside(const hit *h, aoku_vec2 p) {
  if (p.y < h->r.y0 || p.y >= h->r.y1) {
    return false;
  }

  float in = h->lean * (p.y - (float)h->r.y0);

  return p.x >= h->r.x0 - in && p.x < h->r.x1 - in;
}

static int32_t hit_at(const mod_select *m, aoku_vec2 p) {
  for (uint32_t i = m->nhits; i-- > 0;) {
    if (inside(&m->hits[i], p)) {
      return m->hits[i].id;
    }
  }

  return HIT_NONE;
}

static const hit *hit_of(const mod_select *m, int32_t id) {
  for (uint32_t i = m->nhits; i-- > 0;) {
    if (m->hits[i].id == id) {
      return &m->hits[i];
    }
  }

  return nullptr;
}

static void request(mod_select *m, mod_select_ask ask, uint32_t preset,
                    double speed) {
  if (m->nasks < ASKS) {
    m->asks[m->nasks++] = (mod_select_request){ask, preset, speed};
  }
}

// lazer's HoverSounds, heard once in 20 ms whatever is hovered.
static void hover_sound(mod_select *m, double time) {
  if (time - m->hovered_at > 20) {
    m->sounds |= MOD_SELECT_SOUND_HOVER;
    m->hovered_at = time;
  }
}

// ModSelectPanel's samples, once in 30 ms for all of them.
static void check_sound(mod_select *m, bool on, double time) {
  if (m->shown && time - m->checked_at >= 30) {
    m->sounds |= on ? MOD_SELECT_SOUND_CHECK_ON : MOD_SELECT_SOUND_CHECK_OFF;
    m->checked_at = time;
  }
}

static void flash(tween *t, double time, double length) {
  tween_set(t, 1);
  tween_to(t, time, 0, 0, length, EASE_OUT_QUINT);
}

/* ========================================================================== */
/* text being typed, as lazer's text boxes take it.                           */
/* ========================================================================== */

static bool field_selecting(const field *f) {
  return f->caret != f->anchor;
}

static void field_set(field *f, const char *text, double time) {
  snprintf(f->text, sizeof f->text, "%s", text ? text : "");
  f->caret = f->anchor = (uint32_t)strlen(f->text);
  f->since = time;
}

static uint32_t char_before(const field *f, uint32_t at) {
  while (at > 0) {
    at--;

    if (((uint8_t)f->text[at] & 0xc0) != 0x80) {
      break;
    }
  }

  return at;
}

static uint32_t char_after(const field *f, uint32_t at) {
  uint32_t len = (uint32_t)strlen(f->text);

  if (at >= len) {
    return len;
  }

  at++;

  while (at < len && ((uint8_t)f->text[at] & 0xc0) == 0x80) {
    at++;
  }

  return at;
}

// where a word ends, as lazer's text box goes from word to word.
static uint32_t word_from(const field *f, uint32_t at, int32_t way) {
  uint32_t len = (uint32_t)strlen(f->text);

  if (way < 0) {
    while (at > 0 && f->text[at - 1] == ' ') {
      at--;
    }

    while (at > 0 && f->text[at - 1] != ' ') {
      at--;
    }

    return at;
  }

  while (at < len && f->text[at] == ' ') {
    at++;
  }

  while (at < len && f->text[at] != ' ') {
    at++;
  }

  return at;
}

static void field_cut(field *f, uint32_t from, uint32_t to) {
  if (from > to) {
    uint32_t swap = from;

    from = to;
    to = swap;
  }

  memmove(f->text + from, f->text + to, strlen(f->text + to) + 1);
  f->caret = f->anchor = from;
}

// lazer's samples of a text box, once in 15 ms.
static void field_sound(mod_select *m, uint32_t bit) {
  m->sounds |= bit;
}

static void field_insert(mod_select *m, field *f, const char *text,
                         double time) {
  if (field_selecting(f)) {
    field_cut(f, f->caret, f->anchor);
  }

  size_t len = strlen(f->text);
  size_t add = strlen(text);

  if (len + add + 1 > sizeof f->text) {
    field_sound(m, MOD_SELECT_SOUND_INVALID);
    return;
  }

  memmove(f->text + f->caret + add, f->text + f->caret, len - f->caret + 1);
  memcpy(f->text + f->caret, text, add);
  f->caret = f->anchor = f->caret + (uint32_t)add;
  f->since = time;

  bool caps = false;

  for (size_t i = 0; i < add; i++) {
    caps |= text[i] >= 'A' && text[i] <= 'Z';
  }

  field_sound(m, caps ? MOD_SELECT_SOUND_CAPS : MOD_SELECT_SOUND_TYPE);
}

// backspace when `way` is under 0, delete when over: a character, a word,
// or all of the line on that side.
static bool field_erase(mod_select *m, field *f, int32_t way, bool word,
                        bool line, double time) {
  if (field_selecting(f)) {
    field_cut(f, f->caret, f->anchor);
  }
  else {
    uint32_t len = (uint32_t)strlen(f->text);
    uint32_t to = line      ? (way < 0 ? 0 : len)
                  : word    ? word_from(f, f->caret, way)
                  : way < 0 ? char_before(f, f->caret)
                            : char_after(f, f->caret);

    if (to == f->caret) {
      return false;
    }

    field_cut(f, f->caret, to);
  }

  f->since = time;
  field_sound(m, MOD_SELECT_SOUND_DELETE);
  return true;
}

static void field_move(mod_select *m, field *f, int32_t way, bool word,
                       bool line, bool select, double time) {
  uint32_t len = (uint32_t)strlen(f->text);
  bool had = field_selecting(f);
  uint32_t to;

  // a selection given up leaves the caret on its side.
  if (had && !select) {
    to = way < 0 ? (f->caret < f->anchor ? f->caret : f->anchor)
                 : (f->caret > f->anchor ? f->caret : f->anchor);
  }
  else {
    to = line      ? (way < 0 ? 0 : len)
         : word    ? word_from(f, f->caret, way)
         : way < 0 ? char_before(f, f->caret)
                   : char_after(f, f->caret);
  }

  if (to == f->caret && (select || !had)) {
    return;
  }

  f->caret = to;

  if (!select) {
    f->anchor = to;
    field_sound(m, had ? MOD_SELECT_SOUND_DESELECT : MOD_SELECT_SOUND_MOVE);
  }
  else {
    field_sound(m, word || line ? MOD_SELECT_SOUND_SELECT_WORD
                                : MOD_SELECT_SOUND_SELECT_CHAR);
  }

  f->since = time;
}

static void field_select_all(mod_select *m, field *f, double time) {
  uint32_t len = (uint32_t)strlen(f->text);

  if (!len || (f->anchor == 0 && f->caret == len)) {
    return;
  }

  f->anchor = 0;
  f->caret = len;
  f->since = time;
  field_sound(m, MOD_SELECT_SOUND_SELECT_ALL);
}

// the keys a focused text box takes. `digits` is a number box's, which
// takes nothing else. false for what is left to the rest.
static bool field_key(mod_select *m, field *f, const cirface_event *e,
                      bool digits, double time) {
  bool shift = e->mods & CIRFACE_MOD_SHIFT;
  bool alt = e->mods & CIRFACE_MOD_ALT;
  bool super = e->mods & CIRFACE_MOD_SUPER;

  switch (e->key) {
    case CIRFACE_KEY_BACKSPACE:
      field_erase(m, f, -1, alt, super, time);
      return true;

    case CIRFACE_KEY_DELETE:
      field_erase(m, f, 1, alt, super, time);
      return true;

    case CIRFACE_KEY_LEFT:
    case CIRFACE_KEY_RIGHT:
      field_move(m, f, e->key == CIRFACE_KEY_LEFT ? -1 : 1, alt, super, shift,
                 time);
      return true;

    case CIRFACE_KEY_HOME:
    case CIRFACE_KEY_END:
      field_move(m, f, e->key == CIRFACE_KEY_HOME ? -1 : 1, false, true, shift,
                 time);
      return true;

    case CIRFACE_KEY_A:
      if (super) {
        field_select_all(m, f, time);
        return true;
      }

      break;

    default:
      break;
  }

  if (e->mods & (CIRFACE_MOD_CONTROL | CIRFACE_MOD_SUPER)) {
    return false;
  }

  if (!e->text[0] || (uint8_t)e->text[0] < 0x20 || e->text[0] == 0x7f) {
    return false;
  }

  if (digits && (e->text[0] < '0' || e->text[0] > '9' || e->text[1])) {
    field_sound(m, MOD_SELECT_SOUND_INVALID);
    return true;
  }

  field_insert(m, f, e->text, time);
  return true;
}

/* ========================================================================== */
/* the mods, as lazer's mod select keeps them.                                */
/* ========================================================================== */

static bool is_on(const mod_select *m, aoku_mod mod) {
  return m->mods.on & AOKU_MOD_BIT(mod);
}

// lazer's ValidForSelection: the mods a player can pick, the system's
// being left out of the columns.
static bool valid(aoku_mod mod) {
  const aoku_mod_info *info = &aoku_mod_infos[mod];

  return info->playable && info->type != AOKU_MOD_SYSTEM;
}

// lazer's SearchContainer: every word of the search is in one of `terms`.
static bool search_matches(const mod_select *m, const char *const *terms,
                           uint32_t count) {
  const char *at = m->search.text;
  char word[TEXT];

  while (*at) {
    while (*at == ' ') {
      at++;
    }

    size_t len = strcspn(at, " ");

    if (!len) {
      break;
    }

    snprintf(word, sizeof word, "%.*s", (int)len, at);
    at += len;

    bool found = false;

    for (uint32_t i = 0; i < count && !found; i++) {
      found = terms[i] && strcasestr(terms[i], word);
    }

    if (!found) {
      return false;
    }
  }

  return true;
}

// ModPanel's FilterTerms: its name, without its spaces too, and its
// acronym.
static bool mod_matches(const mod_select *m, aoku_mod mod) {
  const aoku_mod_info *info = &aoku_mod_infos[mod];
  char joined[64];
  size_t n = 0;

  for (const char *c = info->name; *c && n + 1 < sizeof joined; c++) {
    if (*c != ' ') {
      joined[n++] = *c;
    }
  }

  joined[n] = 0;

  const char *terms[] = {info->name, joined, info->acronym};

  return search_matches(m, terms, countof(terms));
}

static bool visible(const mod_select *m, aoku_mod mod) {
  return valid(mod) && mod_matches(m, mod);
}

static uint32_t column_of(aoku_mod mod) {
  for (uint32_t i = 0; i < countof(COLUMN_TYPES); i++) {
    if (COLUMN_TYPES[i] == aoku_mod_infos[mod].type) {
      return i + 1;
    }
  }

  return 0;
}

// the mods of a column, in the order lazer shows them.
static uint32_t mods_of(uint32_t col, aoku_mod out[AOKU_MOD_COUNT]) {
  uint32_t count = 0;

  for (uint8_t mod = 0; col > 0 && mod < AOKU_MOD_COUNT; mod++) {
    if (valid(mod) && column_of(mod) == col) {
      out[count++] = mod;
    }
  }

  return count;
}

// IncompatibilityDisplayingModPanel: it cannot go with those on.
static bool incompatible(const mod_select *m, aoku_mod mod) {
  return m->mods.on && !is_on(m, mod) &&
         !aoku_mods_compatible(m->mods.on | AOKU_MOD_BIT(mod));
}

static bool same_values(const double *a, const double *b, uint8_t count) {
  for (uint8_t i = 0; i < count; i++) {
    if (a[i] != b[i] && !(isnan(a[i]) && isnan(b[i]))) {
      return false;
    }
  }

  return true;
}

// the mods of a preset of the library, read from its json.
static aoku_mods preset_mods(const mod_select *m, uint32_t i) {
  aoku_mods mods;
  const char *json = m->l->presets[i].mods;

  aoku_mods_init(&mods);

  if (json) {
    aoku_mods_parse(&mods, json, strlen(json));
  }

  return mods;
}

// ModPresetPanel: active while the mods on but the system's are those of
// the preset, set alike.
static bool preset_active(const mod_select *m, uint32_t i) {
  aoku_mods p = preset_mods(m, i);
  uint64_t system = 0;

  for (uint8_t mod = 0; mod < AOKU_MOD_COUNT; mod++) {
    if (aoku_mod_infos[mod].type == AOKU_MOD_SYSTEM) {
      system |= AOKU_MOD_BIT(mod);
    }
  }

  if ((m->mods.on & ~system) != p.on) {
    return false;
  }

  for (uint8_t mod = 0; mod < AOKU_MOD_COUNT; mod++) {
    if (p.on & AOKU_MOD_BIT(mod) &&
        !same_values(m->mods.values[mod], p.values[mod],
                     aoku_mod_infos[mod].nsettings)) {
      return false;
    }
  }

  return true;
}

// ModPresetPanel's FilterTerms: its name, its description, and the name,
// acronym and description of each of its mods.
static bool preset_matches(const mod_select *m, uint32_t i) {
  const library_preset *p = &m->l->presets[i];
  aoku_mods mods = preset_mods(m, i);
  const char *terms[2 + 3 * AOKU_MOD_COUNT] = {p->name, p->description};
  uint32_t count = 2;

  for (uint8_t mod = 0; mod < AOKU_MOD_COUNT; mod++) {
    if (mods.on & AOKU_MOD_BIT(mod)) {
      terms[count++] = aoku_mod_infos[mod].name;
      terms[count++] = aoku_mod_infos[mod].acronym;
      terms[count++] = aoku_mod_infos[mod].description;
    }
  }

  return search_matches(m, terms, count);
}

static bool any_settings(const mod_select *m) {
  for (uint8_t mod = 0; mod < AOKU_MOD_COUNT; mod++) {
    if (is_on(m, mod) && aoku_mod_infos[mod].nsettings) {
      return true;
    }
  }

  return false;
}

static aoku_stats base_stats(const mod_select *m) {
  return (aoku_stats){m->map.cs, m->map.ar, m->map.od, m->map.hp};
}

/* ========================================================================== */
/* how what is shown follows the mods.                                        */
/* ========================================================================== */

static void tween_toward(tween *t, double time, float to, double length,
                         ease kind) {
  if (t->to != to) {
    tween_to(t, time, to, 0, length, kind);
  }
}

// ModSelectPanel.UpdateState and the switches of the panels.
static void restyle(mod_select *m, double time) {
  for (uint8_t mod = 0; mod < AOKU_MOD_COUNT; mod++) {
    mod_panel *p = &m->panels[mod];
    float on = is_on(m, mod) ? 1 : 0;
    // a press takes the switch halfway, four times slower.
    float width = p->down ? 62 : on ? 70 : 54;

    tween_toward(&p->active, time, on, 150, EASE_OUT_QUINT);
    tween_toward(&p->lit, time, on, 200, EASE_OUT_QUINT);
    tween_toward(&p->width, time, width, p->down ? 600 : 150, EASE_OUT_QUINT);
    tween_toward(&p->incompatible, time, incompatible(m, mod) ? 1 : 0, 150,
                 EASE_OUT_QUINT);
  }

  for (uint32_t i = 0; i < m->npresets; i++) {
    preset_panel *p = &m->presets[i];
    float on = preset_active(m, i) ? 1 : 0;
    float width = p->down ? 32 : on ? 40 : 24;

    tween_toward(&p->active, time, on, 150, EASE_OUT_QUINT);
    tween_toward(&p->width, time, width, p->down ? 600 : 150, EASE_OUT_QUINT);
  }
}

static bool setting_default(const mod_select *m, aoku_mod mod, uint8_t i) {
  aoku_mods fresh;

  aoku_mods_init(&fresh);

  double a = m->mods.values[mod][i];
  double b = fresh.values[mod][i];

  return a == b || (isnan(a) && isnan(b));
}

// ModCustomisationPanel.updateMods: a section for each mod on with
// settings, in the order of the columns.
static void rebuild(mod_select *m, double time) {
  m->ncontrols = 0;
  m->dragging = m->typing = m->dropped = -1;
  m->custom_scroll = m->custom_scroll_to = 0;

  for (uint8_t mod = 0; mod < AOKU_MOD_COUNT; mod++) {
    const aoku_mod_info *info = &aoku_mod_infos[mod];

    if (!is_on(m, mod)) {
      continue;
    }

    for (uint8_t i = 0; i < info->nsettings && m->ncontrols < CONTROLS; i++) {
      control *k = &m->controls[m->ncontrols++];
      double v = m->mods.values[mod][i];

      *k = (control){.mod = mod, .setting = i, .item = -1};
      tween_set(&k->revert, setting_default(m, mod, i) ? 0 : 1);
      tween_set(&k->chevron, 1);

      if (info->settings[i].kind == AOKU_SETTING_NUMBER) {
        char text[32] = "";

        if (!isnan(v)) {
          snprintf(text, sizeof text, "%.0f", v);
        }

        field_set(&k->typed, text, time);
      }
    }
  }
}

static void custom_to(mod_select *m, custom_state state, double time) {
  if (m->state == state) {
    return;
  }

  bool open = state != COLLAPSED;
  bool was = m->state != COLLAPSED;

  m->state = state;
  m->outside = false;
  tween_to(&m->custom_chevron, time, open ? -1 : 1, 0, 300, EASE_OUT_QUINT);
  tween_to(&m->custom_bg, time, open ? 1 : 0, 0, 500, EASE_OUT_QUINT);

  if (open != was) {
    tween_to(&m->custom_alpha, time, open ? 1 : 0, 0, open ? 120 : 400,
             open ? EASE_OUT_QUINT : EASE_OUT_SINE);
    tween_to(&m->custom_dim, time, open ? 0.5f : 1, 0, 400, EASE_OUT_QUINT);

    // the search lets go of the keys while the panel is open.
    m->search_focused = !open && m->shown && m->set.search_starts_active;
    m->search.since = time;
  }

  if (!open) {
    m->dropped = -1;
    m->typing = -1;
  }
}

static void ranking_flash(mod_select *m, double time) {
  m->ranking_flash[0] = (tween){1, 0.15f, time, 60, EASE_OUT_QUINT};
  m->ranking_flash[1] = (tween){0.15f, 0, time + 60, 500, EASE_OUT_QUINT};
}

// what lazer works out again when a setting changes: the multiplier, the
// ranking, and which presets are on.
static void values_changed(mod_select *m, double time, bool sound) {
  double multiplier =
    m->has_map ? aoku_mods_multiplier(&m->mods, base_stats(m)) : 1;
  bool ranked = aoku_mods_ranked(&m->mods);

  if (multiplier != m->multiplier) {
    float colour = multiplier > 1 ? 1 : multiplier < 1 ? -1 : 0;
    float y = tween_at(&m->multiplier_y, time);

    // the counter jumps 4 the way it went, at most 8 away, and comes back.
    y = multiplier > m->multiplier ? fmaxf(-8, y - 4) : fminf(8, y + 4);
    tween_set(&m->multiplier_y, y);
    tween_to(&m->multiplier_y, time, 0, 0, 400, EASE_OUT_QUINT);
    tween_to(&m->multiplier_shown, time, (float)multiplier, 0, 250,
             EASE_OUT_QUINT);
    tween_toward(&m->multiplier_colour, time, colour, 200, EASE_OUT_QUINT);
    m->multiplier = multiplier;
    ranking_flash(m, time);
  }

  if (ranked != m->ranked) {
    m->ranked = ranked;
    tween_to(&m->ranked_colour, time, ranked ? 0 : 1, 0, 200, EASE_OUT_QUINT);
    ranking_flash(m, time);
  }

  for (uint32_t i = 0; i < m->npresets; i++) {
    float on = preset_active(m, i) ? 1 : 0;

    if (m->presets[i].active.to != on && sound) {
      check_sound(m, on > 0, time);
    }
  }

  for (uint32_t i = 0; i < m->ncontrols; i++) {
    control *k = &m->controls[i];

    tween_toward(&k->revert, time,
                 setting_default(m, k->mod, k->setting) ? 0 : 1, 200,
                 EASE_OUT_QUINT);
  }

  restyle(m, time);
}

// ModSelectOverlay when its SelectedMods change: the mods off lose their
// settings, the panels follow, and the customisation panel is made again.
static void selection_changed(mod_select *m, uint64_t was, double time) {
  for (uint8_t mod = 0; mod < AOKU_MOD_COUNT; mod++) {
    if (!is_on(m, mod)) {
      aoku_mod_reset(&m->mods, mod);
    }
    else if (AOKU_MOD_BIT(mod) & RATE_MODS) {
      m->last_rate = mod;
    }

    if ((was ^ m->mods.on) & AOKU_MOD_BIT(mod) && valid(mod)) {
      check_sound(m, is_on(m, mod), time);
    }
  }

  if (was != m->mods.on) {
    custom_to(m, COLLAPSED, time);
    rebuild(m, time);

    bool customisable = any_settings(m);

    if (customisable) {
      if (!m->enabled) {
        m->flash[0] = (tween){0, 1, time, 150, EASE_OUT};
        m->flash[1] = (tween){1, 0, time + 150, 350, EASE_OUT};
      }

      m->enabled = true;

      if (m->pending_config & m->mods.on) {
        custom_to(m, EXPANDED_BY_MOD, time);
      }
    }
    else {
      custom_to(m, COLLAPSED, time);
      m->enabled = false;
    }

    tween_toward(&m->custom_gray, time, m->enabled ? 1 : 0.6f, 300,
                 EASE_OUT_QUINT);
  }

  m->pending_config = 0;
  values_changed(m, time, true);
  request(m, MOD_SELECT_CHANGED, 0, 0);
}

static void apply(mod_select *m, const aoku_mods *next, double time) {
  uint64_t was = m->mods.on;

  m->mods = *next;
  selection_changed(m, was, time);
}

// a mod turned on or off, by its panel or a key: what it cannot go with
// goes.
static void toggle(mod_select *m, aoku_mod mod, bool on, bool by_panel,
                   double time) {
  aoku_mods next = m->mods;

  if (on == is_on(m, mod)) {
    return;
  }

  aoku_mod_toggle(&next, mod, on);

  if (on && by_panel && aoku_mod_infos[mod].needs_settings) {
    m->pending_config |= AOKU_MOD_BIT(mod);
  }

  apply(m, &next, time);
}

static uint64_t system_mods(void) {
  uint64_t system = 0;

  for (uint8_t mod = 0; mod < AOKU_MOD_COUNT; mod++) {
    if (aoku_mod_infos[mod].type == AOKU_MOD_SYSTEM) {
      system |= AOKU_MOD_BIT(mod);
    }
  }

  return system;
}

// ModPresetPanel: its mods replace those on, but the system's that can
// stay.
static void preset_select(mod_select *m, uint32_t i, double time) {
  aoku_mods p = preset_mods(m, i);
  aoku_mods next = m->mods;
  uint64_t keep = 0;

  for (uint8_t mod = 0; mod < AOKU_MOD_COUNT; mod++) {
    if (m->mods.on & system_mods() & AOKU_MOD_BIT(mod) &&
        !(aoku_mod_infos[mod].incompatible & p.on)) {
      keep |= AOKU_MOD_BIT(mod);
    }

    if (p.on & AOKU_MOD_BIT(mod)) {
      memcpy(next.values[mod], p.values[mod], sizeof next.values[mod]);
    }
  }

  next.on = p.on | keep;
  apply(m, &next, time);
}

static void preset_deselect(mod_select *m, uint32_t i, double time) {
  aoku_mods p = preset_mods(m, i);
  aoku_mods next = m->mods;

  next.on &= ~p.on;
  apply(m, &next, time);
}

static void preset_toggle(mod_select *m, uint32_t i, double time) {
  if (preset_active(m, i)) {
    preset_deselect(m, i, time);
  }
  else {
    preset_select(m, i, time);
  }
}

// ModColumn.DeselectAll: what is hidden goes at once, the rest one after
// the other.
static void deselect_all(mod_select *m, double time) {
  aoku_mods next = m->mods;

  for (uint32_t c = 1; c < COLUMNS; c++) {
    aoku_mod mods[AOKU_MOD_COUNT];
    uint32_t count = mods_of(c, mods);
    column *col = &m->columns[c];

    col->pending = 0;
    col->pending_on = false;

    for (uint32_t i = 0; i < count; i++) {
      if (!is_on(m, mods[i])) {
        continue;
      }

      if (!visible(m, mods[i])) {
        next.on &= ~AOKU_MOD_BIT(mods[i]);
      }
      else {
        col->pending |= AOKU_MOD_BIT(mods[i]);
      }
    }
  }

  if (next.on != m->mods.on) {
    apply(m, &next, time);
  }
}

// the queues of the columns, one selection each time it is due.
static void run_pending(mod_select *m, bool flush, double time) {
  for (uint32_t c = 1; c < COLUMNS; c++) {
    column *col = &m->columns[c];

    while (col->pending) {
      if (!flush && col->delay != 120 && time - col->last < col->delay) {
        break;
      }

      aoku_mod mod = (aoku_mod)__builtin_ctzll(col->pending);

      col->pending &= col->pending - 1;
      toggle(m, mod, col->pending_on, false, time);
      col->delay = fmax(30, col->delay * 0.8);
      col->last = time;

      if (!flush) {
        break;
      }
    }

    if (!col->pending && col->delay != 120 && time - col->last >= col->delay) {
      col->delay = 120;
    }
  }
}

void mod_select_speed(mod_select *m, int32_t way, double time) {
  double delta = way > 0 ? 0.05 : -0.05;
  double speed = 1;

  for (uint8_t mod = 0; mod < AOKU_MOD_COUNT; mod++) {
    if (is_on(m, mod) && AOKU_MOD_BIT(mod) & RATE_MODS) {
      speed = m->mods.values[mod][0];
    }
  }

  double target = speed + delta;
  aoku_mods next = m->mods;

  next.on &= ~RATE_MODS;

  if (fabs(target - 1) <= 0.005) {
    apply(m, &next, time);
    request(m, MOD_SELECT_SPEED, 0, target);
    return;
  }

  bool fun = m->last_rate == AOKU_MOD_DC || m->last_rate == AOKU_MOD_NC;
  aoku_mod want = target < 1 ? (fun ? AOKU_MOD_DC : AOKU_MOD_HT)
                             : (fun ? AOKU_MOD_NC : AOKU_MOD_DT);

  // the other settings of the last of them, by their names.
  if (m->last_rate < AOKU_MOD_COUNT) {
    const aoku_mod_info *from = &aoku_mod_infos[m->last_rate];
    const aoku_mod_info *to = &aoku_mod_infos[want];

    for (uint8_t i = 0; i < to->nsettings; i++) {
      for (uint8_t k = 0; k < from->nsettings; k++) {
        if (!strcmp(to->settings[i].key, from->settings[k].key)) {
          aoku_mod_set(&next, want, i, m->mods.values[m->last_rate][k]);
        }
      }
    }
  }

  aoku_mod_set(&next, want, 0, target);

  if (!aoku_mods_compatible(next.on | AOKU_MOD_BIT(want))) {
    return;
  }

  next.on |= AOKU_MOD_BIT(want);
  apply(m, &next, time);
  request(m, MOD_SELECT_SPEED, 0, target);
}

// a setting changed by its control.
static void set_setting(mod_select *m, const control *k, double value,
                        double time) {
  double was = m->mods.values[k->mod][k->setting];

  aoku_mod_set(&m->mods, k->mod, k->setting, value);

  // a toggle of difficulty adjust can take the others back within their
  // limits, and muted's the combo it ends at.
  if (was != m->mods.values[k->mod][k->setting] ||
      (isnan(was) != isnan(m->mods.values[k->mod][k->setting]))) {
    values_changed(m, time, false);
    request(m, MOD_SELECT_CHANGED, 0, 0);
  }
}

static void reset_setting(mod_select *m, const control *k, double time) {
  aoku_mods fresh;

  aoku_mods_init(&fresh);
  set_setting(m, k, fresh.values[k->mod][k->setting], time);
}

/* ========================================================================== */
/* the icons of the mods.                                                     */
/* ========================================================================== */

static bool mod_icon_ready(mod_select *m, aoku_mod mod) {
  if (!m->icons[mod]) {
    char name[96];

    snprintf(name, sizeof name, "Textures/Icons/Mods/mod-%s.png",
             ICON_NAMES[mod]);
    m->icons[mod] =
      canvas_icon_load(m->c, ICON_MODS + (uint32_t)mod, name) ? 1 : 2;
  }

  return m->icons[mod] == 1;
}

// the hexagon of lazer's mod icons, 135 by 100, fitted in a square of
// `size` units with its middle at `x`, `y`.
static void hexagon(mod_select *m, float x, float y, float size,
                    civue_color color) {
  float h = size * 100 / 135;

  if (m->icon_back) {
    canvas_icon_in(m->c, (canvas_icon_kind)ICON_HEXAGON,
                   box(&m->v, x - size / 2, y - h / 2, x + size / 2, y + h / 2),
                   color);
  }
}

// ModSwitchTiny, 73 by 30 at `scale`, its middle at `x`, `y`.
static void switch_tiny(mod_select *m, aoku_mod mod, float x, float y,
                        float scale, float lit, float alpha) {
  float w = 73 * scale;
  float h = 30 * scale;
  civue_color type = type_colour(mod);
  civue_color back = mix(rgb(BACKGROUND5, 1), type, lit);
  civue_color text = mix(rgb(BACKGROUND2, 1), mix(BLACK, type, 0.1f), lit);

  civue_dl_fill(&m->c->list,
                box(&m->v, x - w / 2, y - h / 2, x + w / 2, y + h / 2),
                h / 2 * m->v.u, fade(back, alpha));
  plain(m, aoku_mod_infos[mod].acronym, x, y - h / 2 + 4 * scale, 24 * scale,
        900, FONT_VENERA, fade(text, alpha), 0.5f);
}

// ModSwitchSmall, 60 by 60 at `scale`: the hexagon, the icon over it, and
// its acronym under the icon.
static void switch_small(mod_select *m, aoku_mod mod, float x, float y,
                         float scale, float lit, float dim, float alpha) {
  civue_color type = type_colour(mod);
  civue_color back = mix(rgb(BACKGROUND2, 1), mix(BLACK, type, 0.1f), lit);
  civue_color front = mix(rgb(BACKGROUND5, 1), type, lit);

  hexagon(m, x, y, 60 * scale, ink(back, dim, alpha));

  if (mod_icon_ready(m, mod)) {
    float iy = y + (-30 + 12 + 13) * scale;

    canvas_icon_in(m->c, (canvas_icon_kind)(ICON_MODS + mod),
                   box(&m->v, x - 18.5f * scale, iy - 13 * scale,
                       x + 18.5f * scale, iy + 13 * scale),
                   ink(front, dim, alpha));
    switch_tiny(m, mod, x, y + (-30 + 42.5f) * scale, 0.3f * scale, lit,
                alpha * dim);
  }
  else {
    switch_tiny(m, mod, x, y, 0.6f * scale, lit, alpha * dim);
  }
}

void mod_icon_extended(aoku_mod mod, const aoku_mods *with, char *out,
                       size_t size) {
  const double *v = with ? with->values[mod] : nullptr;

  out[0] = 0;

  if (!v) {
    return;
  }

  if (AOKU_MOD_BIT(mod) & RATE_MODS) {
    double fallback = aoku_mod_infos[mod].settings[0].fallback;

    if (fabs(v[0] - fallback) > 0.005) {
      snprintf(out, size, "%.2fx", v[0]);
    }
  }
  else if (mod == AOKU_MOD_DA) {
    static const char *const NAMES[] = {"CS", "HP", "OD", "AR"};
    static const uint8_t ORDER[] = {AOKU_DA_CS, AOKU_DA_AR, AOKU_DA_OD,
                                    AOKU_DA_HP};
    uint32_t set = 0;

    for (uint8_t i = 0; i < 4; i++) {
      set += !isnan(v[i]);
    }

    for (uint8_t i = 0; i < 4 && set == 1; i++) {
      if (!isnan(v[ORDER[i]])) {
        char number[16];

        snprintf(number, sizeof number, "%.1f", v[ORDER[i]]);

        // ToStandardFormattedString drops a zero after the point.
        size_t n = strlen(number);

        if (n > 2 && !strcmp(number + n - 2, ".0")) {
          number[n - 2] = 0;
        }

        snprintf(out, size, "%s%s", NAMES[ORDER[i]], number);
      }
    }
  }
}

float mod_icon_draw(mod_select *m, aoku_mod mod, const aoku_mods *with,
                    aoku_vec2 at, float unit, bool selected, bool extended,
                    float alpha) {
  view saved = m->v;
  civue_color back = type_colour(mod);
  civue_color dark = mix(BLACK, back, 0.1f);
  char text[32] = "";

  if (extended) {
    mod_icon_extended(mod, with, text, sizeof text);
  }

  m->v = (view){.u = unit, .top = at.y};

  float x0 = at.x / unit;
  float width = 80;

  if (text[0]) {
    civue_color extender = selected ? darker(back, 2.4f) : darker(back, 2.8f);
    float ex = x0 + 58;

    if (!m->icon_extender) {
      m->icon_extender =
        canvas_icon_load(m->c, ICON_EXTENDER,
                         "Textures/Icons/BeatmapDetails/mod-icon-extender.png");
    }

    if (m->icon_extender) {
      // its picture is 194 by 100, fitted in 116 by 80.
      float eh = 116 * 100 / 194.0f;

      canvas_icon_in(m->c, (canvas_icon_kind)ICON_EXTENDER,
                     box(&m->v, ex, 40 - eh / 2, ex + 116, 40 + eh / 2),
                     fade(extender, alpha));
    }

    plain(m, text, ex + 58 + 6, 40 - 34 * 0.4f, 34, 700, FONT_TORUS,
          fade(selected ? lighter(back, 0.2f) : back, alpha), 0.5f);
    width = 58 + 116;
  }

  hexagon(m, x0 + 40, 40, 80,
          fade(selected ? lighter(back, 0.2f) : back, alpha));

  if (mod_icon_ready(m, mod)) {
    float w = 80 * 131 / 135.0f;
    float h = 80 * 92 / 135.0f;

    canvas_icon_in(
      m->c, (canvas_icon_kind)(ICON_MODS + mod),
      box(&m->v, x0 + 40 - w / 2, 40 - h / 2, x0 + 40 + w / 2, 40 + h / 2),
      fade(dark, alpha));
  }
  else {
    plain(m, aoku_mod_infos[mod].acronym, x0 + 40, 40 - 22 * 0.4f, 22, 900,
          FONT_VENERA, fade(dark, alpha), 0.5f);
  }

  // the cog of a mod set otherwise than by default.
  if (with && aoku_mod_customised(with, mod)) {
    disc(&m->c->list, (aoku_vec2){px(&m->v, x0 + 64), py(&m->v, 14)}, 10 * unit,
         fade(dark, alpha), (civue_color){}, 0);
    icon(m, ICON_COG, x0 + 64, 14, 12, fade(back, alpha));
  }

  m->v = saved;
  return width * unit;
}

// lazer's ModExtensions.AsOrdered: by their type, then their acronym.
static uint32_t ordered(const aoku_mods *mods, aoku_mod out[AOKU_MOD_COUNT]) {
  uint32_t count = 0;

  for (uint8_t mod = 0; mod < AOKU_MOD_COUNT; mod++) {
    if (mods->on & AOKU_MOD_BIT(mod)) {
      out[count++] = mod;
    }
  }

  for (uint32_t i = 1; i < count; i++) {
    for (uint32_t k = i; k > 0; k--) {
      const aoku_mod_info *a = &aoku_mod_infos[out[k - 1]];
      const aoku_mod_info *b = &aoku_mod_infos[out[k]];

      if (a->type < b->type ||
          (a->type == b->type && strcmp(a->acronym, b->acronym) <= 0)) {
        break;
      }

      aoku_mod swap = out[k];

      out[k] = out[k - 1];
      out[k - 1] = swap;
    }
  }

  return count;
}

// where the icons of a ModDisplay go, in the order they are laid out.
// returns how big it is in pixels.
static aoku_vec2 lay_display(mod_select *m, const aoku_mods *mods, aoku_vec2 at,
                             float unit, float expanded, bool extended,
                             bool down, aoku_mod list[AOKU_MOD_COUNT],
                             civue_rect places[AOKU_MOD_COUNT],
                             uint32_t *count) {
  static constexpr float SCALE = 0.6f, TALL = 80 * SCALE;
  // lazer's spacing apart is 5 across and -10 down, -25 together.
  float spacing = lerp(-25, down ? -10 : 5, expanded) * unit;
  aoku_vec2 size = {};
  aoku_vec2 next = at;

  *count = ordered(mods, list);

  for (uint32_t i = 0; i < *count; i++) {
    float wide =
      mod_icon_draw(m, list[i], mods, at, unit * SCALE, false, extended, 0);

    places[i] =
      (civue_rect){next.x, next.y, next.x + wide, next.y + TALL * unit};

    if (down) {
      size.x = fmaxf(size.x, wide);
      size.y = next.y + TALL * unit - at.y;
      next.y += TALL * unit + spacing;
    }
    else {
      size.x = next.x + wide - at.x;
      size.y = TALL * unit;
      next.x += wide + spacing;
    }
  }

  return size;
}

aoku_vec2 mod_display_flow(mod_select *m, const aoku_mods *mods, aoku_vec2 at,
                           float unit, float expanded, bool extended, bool down,
                           float alpha) {
  aoku_mod list[AOKU_MOD_COUNT];
  civue_rect places[AOKU_MOD_COUNT];
  uint32_t count;
  aoku_vec2 size = lay_display(m, mods, at, unit, expanded, extended, down,
                               list, places, &count);

  // the first is on top: they are laid out first, then drawn from the
  // last.
  for (uint32_t i = count; i-- > 0 && alpha > 0;) {
    mod_icon_draw(m, list[i], mods, (aoku_vec2){places[i].x0, places[i].y0},
                  unit * 0.6f, false, extended, alpha);
  }

  return size;
}

uint32_t mod_display_icons(mod_select *m, const aoku_mods *mods, aoku_vec2 at,
                           float unit, float expanded,
                           aoku_mod list[AOKU_MOD_COUNT],
                           civue_rect places[AOKU_MOD_COUNT]) {
  uint32_t count;

  lay_display(m, mods, at, unit, expanded, true, false, list, places, &count);
  return count;
}

float mod_display_draw(mod_select *m, const aoku_mods *mods, aoku_vec2 at,
                       float unit, float expanded, float alpha) {
  return mod_display_flow(m, mods, at, unit, expanded, true, false, alpha).x;
}

/* ========================================================================== */
/* the columns.                                                               */
/* ========================================================================== */

// where the columns are, in units of the screen.
typedef struct {
  // the top and the bottom of a column, the bottom of what they lean
  // about, and where the first one starts.
  float top, bottom, pivot, x;
} lanes;

static lanes lanes_of(const mod_select *m) {
  float pivot = m->v.sh - FOOTER - PADDING - PADDING;

  return (lanes){
    .top = HEADER + COLUMN_HEADER + PADDING,
    .bottom = pivot - 10,
    .pivot = pivot,
    .x = 70 - m->column_scroll,
  };
}

static uint32_t visible_mods(const mod_select *m, uint32_t col,
                             aoku_mod out[AOKU_MOD_COUNT]) {
  aoku_mod all[AOKU_MOD_COUNT];
  uint32_t count = mods_of(col, all);
  uint32_t shown = 0;

  for (uint32_t i = 0; i < count; i++) {
    if (visible(m, all[i])) {
      out[shown++] = all[i];
    }
  }

  return shown;
}

// lays the columns out along their scroll, and tells which are active as
// lazer's ColumnScrollContainer does. returns how wide they all are.
static float lay_columns(mod_select *m, double time) {
  float x = 0;
  lanes l = lanes_of(m);
  float flow = l.pivot - (HEADER + COLUMN_HEADER + PADDING);

  for (uint32_t c = 0; c < COLUMNS; c++) {
    column *col = &m->columns[c];
    aoku_mod shown[AOKU_MOD_COUNT];

    col->filtered = c > 0 && !visible_mods(m, c, shown);
    col->width = c ? COLUMN : tween_at(&m->preset_width, time);
    col->x = x;

    if (!col->filtered) {
      x += col->width + 10;
    }
  }

  float content = 70 + x + 70;
  float most = fmaxf(content - m->v.sw, 0);
  float left = clampf(m->column_scroll, 0, most);
  float right = left + m->v.sw;
  float from = fminf(m->column_scroll, m->column_scroll_to);
  float to = fmaxf(m->column_scroll, m->column_scroll_to) + m->v.sw;

  for (uint32_t c = 0; c < COLUMNS; c++) {
    column *col = &m->columns[c];
    float top_left = 70 + col->x + SHEAR * flow;
    float bottom_right = 70 + col->x + col->width + SHEAR * 10;
    bool active =
      (top_left >= left - 0.001f && right > bottom_right + 0.001f) ||
      (top_left >= from - 0.001f && to > bottom_right + 0.001f);

    if (active != col->active) {
      col->active = active;
    }

    float dim = col->active ? 1 : col->hovered ? 0.8f : 0.5333f;

    tween_toward(&col->dim, time, dim, 800, EASE_OUT_QUINT);
  }

  return content;
}

// lazer's ScrollIntoView of a column, 140 past it.
static void scroll_into_view(mod_select *m, uint32_t c, float content) {
  column *col = &m->columns[c];
  lanes l = lanes_of(m);
  float flow = l.pivot - l.top;
  float a = 70 + col->x + SHEAR * flow;
  float b = 70 + col->x + col->width + SHEAR * 10;
  float min = fminf(a, b);
  float max = fmaxf(a, b);
  float most = fmaxf(content - m->v.sw, 0);
  float now = m->column_scroll_to;

  if (min < now || (min > now && col->width > m->v.sw)) {
    m->column_scroll_to = clampf(min - 140, 0, most);
  }
  else if (max > now + m->v.sw) {
    m->column_scroll_to = clampf(max - m->v.sw + 140, 0, most);
  }
}

// lazer's TrianglesV2 of a column's header: outlines rising slowly, clamped
// to it.
static void triangles(mod_select *m, float x, float y, float w, float h,
                      uint32_t seed, civue_color top, civue_color bottom,
                      double time) {
  civue_draw_list *d = &m->c->list;
  uint32_t count = (uint32_t)fmaxf(1, w * 0.02f);
  float side = 100;
  float tall = side * 0.866f;
  float span = h + tall;

  civue_dl_push_clip(d, box(&m->v, x, y, x + w, y + h));

  for (uint32_t i = 0; i < count; i++) {
    uint32_t hash = (seed * 31 + i) * 2654435761u;
    float tx = x + (float)(hash % 1000) / 1000 * w;
    float ty = y + h + tall -
               fmodf((float)(hash >> 10 & 1023) / 1023 * span +
                       (float)(time / 1000) * 0.7f * 50,
                     span);
    float along = clampf((ty - tall / 2 - y) / h, 0, 1);
    civue_color color = mix(top, bottom, along);
    civue_vec2 a = {px(&m->v, tx), py(&m->v, ty - tall)};
    civue_vec2 b = {px(&m->v, tx - side / 2), py(&m->v, ty)};
    civue_vec2 c = {px(&m->v, tx + side / 2), py(&m->v, ty)};
    float thick = fmaxf(side * 0.02f * m->v.u, 1);

    civue_dl_line(d, a, b, thick, color, false);
    civue_dl_line(d, b, c, thick, color, false);
    civue_dl_line(d, c, a, thick, color, false);
  }

  civue_dl_pop_clip(d);
}

// the colours of a panel of lazer's mod select.
typedef struct {
  civue_color back, front, text;
} panel_colours;

static panel_colours panel_colours_of(civue_color accent, float active,
                                      float hover, float off) {
  civue_color back =
    mix(mix_hex(BACKGROUND3, BACKGROUND6, off), darker(accent, 0.3f), active);
  civue_color front =
    mix(mix_hex(BACKGROUND2, BACKGROUND5, off), accent, active);

  return (panel_colours){
    .back = lighter(back, 0.1f * hover),
    .front = lighter(front, 0.1f * hover),
    .text = mix(WHITE, rgb(BACKGROUND6, 1), active),
  };
}

// ModSelectPanel: its background with the switch on it, its text over its
// foreground, and the border going from one to the other.
static void draw_panel(mod_select *m, float x, float y, float w, float pivot,
                       float switch_width, panel_colours k, const char *title,
                       const char *description, float dim, float alpha) {
  const view *v = &m->v;
  civue_rect r = lean_box(v, x, y, x + w, y + PANEL, pivot);
  civue_color back = ink(k.back, dim, alpha);
  civue_color front = ink(k.front, dim, alpha);
  civue_color text = ink(k.text, dim, alpha);
  char cut[256];

  bordered(m, r, SHEAR, CORNER * v->u, 2 * v->u, back, back, front);

  float fx = x + switch_width;
  float fw = w - switch_width - CORNER;

  shape_lean(m->c, lean_box(v, fx, y + 2, fx + fw, y + PANEL - 2, pivot), SHEAR,
             (CORNER - 2) * v->u, SHAPE_BOTH, front);

  float tx = fx + 17.5f;
  float room = fw - 35;

  if (title) {
    say(m, truncated(m, title, room, 18, 600, FONT_ALTERNATE, cut, sizeof cut),
        lean_x(tx - 18 * SHEAR, y + 4, pivot), y + 4, 18, 600, FONT_ALTERNATE,
        text, 0);
  }

  if (description) {
    say(m,
        truncated(m, description, room, 12, 500, FONT_TORUS, cut, sizeof cut),
        lean_x(tx, y + 22, pivot), y + 22, 12, 500, FONT_TORUS, text, 0);
  }
}

static void draw_mod_panel(mod_select *m, aoku_mod mod, float x, float y,
                           float w, float pivot, float dim, float alpha,
                           double time) {
  mod_panel *p = &m->panels[mod];
  const aoku_mod_info *info = &aoku_mod_infos[mod];
  float switch_width = tween_at(&p->width, time);
  panel_colours k = panel_colours_of(
    type_colour(mod), tween_at(&p->active, time), tween_at(&p->hover, time),
    tween_at(&p->incompatible, time));

  // the glow of the mod the search would turn on.
  if (m->preselected == (int32_t)mod && m->search.text[0]) {
    shape_shadow(m->c, lean_box(&m->v, x, y, x + w, y + PANEL, pivot), SHEAR,
                 CORNER * m->v.u, 2 * m->v.u, true,
                 ink(type_colour(mod), dim, alpha));
  }

  draw_panel(m, x, y, w, pivot, switch_width, k, info->name, info->description,
             dim, alpha);

  // the switch greys with the panel when it cannot be on.
  float grey = lerp(1, 0.5f, tween_at(&p->incompatible, time));

  switch_small(m, mod, lean_x(x + switch_width / 2, y + PANEL / 2, pivot),
               y + PANEL / 2, PANEL / 60, tween_at(&p->lit, time), dim * grey,
               alpha);
}

static void draw_preset_panel(mod_select *m, uint32_t i, float x, float y,
                              float w, float pivot, float dim, float alpha,
                              double time) {
  preset_panel *p = &m->presets[i];
  const library_preset *preset = &m->l->presets[i];
  float switch_width = tween_at(&p->width, time);
  float active = tween_at(&p->active, time);
  panel_colours k =
    panel_colours_of(rgb(ORANGE1, 1), active, tween_at(&p->hover, time), 0);

  draw_panel(m, x, y, w, pivot, switch_width, k, preset->name,
             preset->description, dim, alpha);

  // the key that turns it on, for the first ten.
  if (i < 10) {
    char key[4];

    snprintf(key, sizeof key, "%u", (i + 1) % 10);
    say(m, key, lean_x(x + switch_width / 2, y + PANEL / 2, pivot),
        y + PANEL / 2 - 9, 18, 600, FONT_TORUS,
        ink(WHITE, dim, alpha * lerp(0.4f, 1, active)), 0.5f);
  }
}

// lazer's ShearedButton colours: its dark under its text, its border going
// to the light, `lit` of a hover and `on` of it enabled.
typedef struct {
  civue_color dark, light, text;
} button_colours;

static button_colours button_state(uint32_t dark, uint32_t light, uint32_t text,
                                   float hover, float on) {
  civue_color d = rgb(dark, 1);
  civue_color l = rgb(light, 1);
  civue_color off_d = darker(d, 1);
  civue_color off_l = darker(l, 1);

  d = lighter(d, 0.2f * hover);
  l = lighter(l, 0.2f * hover);

  return (button_colours){
    .dark = mix(off_d, d, on),
    .light = mix(off_l, l, on),
    .text = fade(rgb(text, 1), lerp(0.6f, 1, on)),
  };
}

// the button adding a preset, under them.
static void draw_add_button(mod_select *m, float x, float y, float w,
                            float pivot, float dim, float alpha, double time) {
  float on = tween_at(&m->add_active, time);
  bool enabled = m->mods.on != 0;
  button_colours inactive =
    button_state(BACKGROUND3, BACKGROUND1, CONTENT1,
                 tween_at(&m->add_hover, time), enabled ? 1 : 0);
  button_colours active = button_state(ORANGE1, ORANGE0, BACKGROUND6,
                                       tween_at(&m->add_hover, time), 1);
  civue_color dark = ink(mix(inactive.dark, active.dark, on), dim, alpha);
  civue_color light = ink(mix(inactive.light, active.light, on), dim, alpha);
  civue_color text = mix(inactive.text, active.text, on);

  bordered(m, lean_box(&m->v, x, y, x + w, y + PANEL, pivot), SHEAR,
           CORNER * m->v.u, 2 * m->v.u, dark, dark, light);
  say(m, "+", lean_x(x + w / 2, y + PANEL / 2, pivot), y + PANEL / 2 - 15, 30,
      400, FONT_ALTERNATE, ink(text, dim, alpha * text.a), 0.5f);
}

// a column: its header in the colour of its mods, its panels in a scroll
// under it.
static void draw_column(mod_select *m, uint32_t c, const lanes *l, float alpha,
                        double time) {
  column *col = &m->columns[c];
  const view *v = &m->v;
  civue_draw_list *d = &m->c->list;
  float dy = tween_at(&col->y, time);
  float a = alpha * tween_at(&col->alpha, time);
  float dim = tween_at(&col->dim, time) * tween_at(&m->custom_dim, time);
  float x = l->x + col->x;
  float w = col->width;
  float top = l->top + dy;
  float bottom = l->bottom + dy;
  float pivot = l->pivot;
  civue_color accent =
    c ? rgb(TYPE_COLOURS[COLUMN_TYPES[c - 1]], 1) : rgb(ORANGE1, 1);

  if (col->filtered || a <= 0) {
    return;
  }

  // what the pointer finds of it when its panels do not take it.
  add_hit(m, HIT(KIND_COLUMN, c), lean_box(v, x, top, x + w, bottom, pivot),
          SHEAR);

  shape_lean(m->c,
             lean_box(v, x, top, x + w, top + COLUMN_HEADER + CORNER, pivot),
             SHEAR, CORNER * v->u, SHAPE_BOTH, ink(accent, dim, a));

  // the triangles are upright, so lean only with the middle of the header.
  float hx = lean_x(x, top, pivot);
  float hue = 0;
  float sat = 0;
  float val = fmaxf(accent.r, fmaxf(accent.g, accent.b));
  float least = fminf(accent.r, fminf(accent.g, accent.b));

  if (val > least) {
    sat = (val - least) / val;

    if (val == accent.r) {
      hue = fmodf((accent.g - accent.b) / (val - least), 6);
    }
    else if (val == accent.g) {
      hue = (accent.b - accent.r) / (val - least) + 2;
    }
    else {
      hue = (accent.r - accent.g) / (val - least) + 4;
    }
  }

  // Colour4.FromHSV of the accent, more saturated and darker.
  float s2 = clampf(sat + 0.2f, 0, 1);
  float v2 = clampf(val - 0.1f, 0, 1);
  float hh = hue < 0 ? hue + 6 : hue;
  float cc = v2 * s2;
  float xx = cc * (1 - fabsf(fmodf(hh, 2) - 1));
  float mm = v2 - cc;
  float rgb3[3] = {};
  int sector = (int)hh % 6;
  static const int PICK[6][3] = {{0, 1, 2}, {1, 0, 2}, {1, 2, 0},
                                 {2, 1, 0}, {2, 0, 1}, {0, 2, 1}};

  rgb3[PICK[sector][0]] = cc;
  rgb3[PICK[sector][1]] = xx;
  rgb3[PICK[sector][2]] = 0;

  civue_color deep = {rgb3[0] + mm, rgb3[1] + mm, rgb3[2] + mm, 1};

  triangles(m, hx, top, w, COLUMN_HEADER, c + 1, ink(deep, dim, a),
            ink(accent, dim, a), time);

  // the first word of its name is bolder.
  const char *name = COLUMN_NAMES[c];
  const char *space = strchr(name, ' ');
  char first[32];
  float tx = lean_x(x + 17, top + 21, pivot);

  snprintf(first, sizeof first, "%.*s",
           (int)(space ? (size_t)(space - name) : strlen(name)), name);

  float wide = plain(m, first, tx, top + 21 - 8.5f, 17, 600, FONT_ALTERNATE,
                     ink(BLACK, 1, a), 0);

  if (space) {
    plain(m, space, tx + wide, top + 21 - 8.5f, 17, 400, FONT_ALTERNATE,
          ink(BLACK, 1, a), 0);
  }

  // its content, a border going from the dark to the darker.
  civue_color b4 = hex(BACKGROUND4, dim, a);
  civue_color b3 = hex(BACKGROUND3, dim, a);

  bordered(m, lean_box(v, x, top + COLUMN_HEADER, x + w, bottom, pivot), SHEAR,
           CORNER * v->u, 3 * v->u, b4, b4, b3);

  // the panels, in the scroll of the column.
  float s0 = top + COLUMN_HEADER + 1;
  float s1 = bottom - 3;
  aoku_mod shown[AOKU_MOD_COUNT];
  uint32_t count = c ? visible_mods(m, c, shown) : 0;
  uint32_t presets = 0;
  uint32_t which[256];

  for (uint32_t i = 0; !c && i < m->npresets && presets < countof(which); i++) {
    if (preset_matches(m, i)) {
      which[presets++] = i;
    }
  }

  uint32_t items = c ? count : presets + 1;

  col->room = s1 - s0;
  col->extent = 7 + (float)items * (PANEL + 7);

  float most = fmaxf(col->extent - col->room, 0);
  float pw = w - 14 - (most > 0 ? BAR + 3 : 0);

  civue_dl_push_clip(
    d, box(v, x - (bottom - top), s0, x + w + (bottom - top) * 2, s1));

  for (uint32_t i = 0; i < items; i++) {
    float py0 = s0 + 7 + (float)i * (PANEL + 7) - col->scroll;
    float px0 = x + 7;

    if (py0 + PANEL < s0 || py0 > s1) {
      continue;
    }

    civue_rect r = lean_box(v, px0, py0, px0 + pw, py0 + PANEL, pivot);

    if (c) {
      draw_mod_panel(m, shown[i], px0, py0, pw, pivot, dim, a, time);

      if (col->active) {
        add_hit_between(m, HIT(KIND_MOD, shown[i]), r, SHEAR, py(v, s0),
                        py(v, s1));
      }
    }
    else if (i < presets) {
      draw_preset_panel(m, which[i], px0, py0, pw, pivot, dim, a, time);
      m->presets[which[i]].at = (area){lean_x(px0, py0, pivot), py0, pw, PANEL};

      if (col->active) {
        add_hit_between(m, HIT(KIND_PRESET, which[i]), r, SHEAR, py(v, s0),
                        py(v, s1));
      }
    }
    else {
      draw_add_button(m, px0, py0, pw, pivot, dim, a, time);
      m->add_area = (area){lean_x(px0, py0, pivot), py0, pw, PANEL};

      if (col->active) {
        add_hit_between(m, HIT(KIND_ADD, 0), r, SHEAR, py(v, s0), py(v, s1));
      }
    }
  }

  civue_dl_pop_clip(d);

  // lazer's scroll bar, additive, when there is more than it shows.
  if (most > 0) {
    float length = fmaxf(col->room * col->room / col->extent, BAR * 3);
    float at = s0 + (col->room - length) * clampf(col->scroll / most, 0, 1);
    float bx = x + w - 3 - BAR;
    uint32_t first = d->quads.len;

    shape_lean(m->c, lean_box(v, bx, at, bx + BAR, at + length, pivot), SHEAR,
               5 * v->u, SHAPE_BOTH, hex(GRAY8, dim, a));
    canvas_added_since(m->c, first);
  }
}

/* ========================================================================== */
/* the header and the search.                                                 */
/* ========================================================================== */

static const char DESCRIPTION[] =
  "Mods provide different ways to enjoy gameplay. Some have an effect on the "
  "score you can achieve during ranked play. Others are just for fun.";

// lazer's ShearedOverlayHeader, 70 wide of the sides, its corners above the
// screen.
static void draw_header(mod_select *m, float alpha, double time) {
  const view *v = &m->v;
  float y = tween_at(&m->header_y, time);
  float x0 = 70;
  float x1 = v->sw - 70;
  float r = 14 * v->u;
  civue_color dark4 = hex(DARK4, 1, alpha);
  civue_color dark3 = hex(DARK3, 1, alpha);

  bordered(m, box(v, x0, y - 14, x1, y + HEADER - 14), 0, r, 2 * v->u, dark4,
           ink(BLACK, 1, alpha), dark4);
  shape_shadow(m->c, box(v, x0, y - 13, x1, y + 71), 0, r, 3 * v->u, false,
               ink(BLACK, 1, 0.1f * alpha));
  bordered(m, box(v, x0, y - 14, x1, y + 70), 0, r, 2 * v->u, dark3, dark3,
           hex(DARK1, 1, alpha));
  add_hit(m, HIT(KIND_HEADER, 0), box(v, x0, y - 14, x1, y + HEADER - 14), 0);

  float width = x1 - x0 - 200;
  uint32_t starts[WRAP];
  uint32_t lines = wrap(m, DESCRIPTION, width, 12, 500, FONT_TORUS, starts);
  float tall = 20 + 12 * (float)lines;
  float ty = y + (70 - tall) / 2;

  say(m, "Mod Select", x0 + 100, ty, 20, 400, FONT_ALTERNATE,
      ink(WHITE, 1, alpha), 0);
  say_wrapped(m, DESCRIPTION, x0 + 100, ty + 20, width, 12, 12, 500, FONT_TORUS,
              ink(WHITE, 1, alpha));

  // its close button, an IconButton at 0.6 of its size.
  float hover = tween_at(&m->close_hover, time);
  float k = 0.6f * tween_at(&m->close_squeeze, time);
  float cx = x1 - 21 - 9;
  float cy = y + 35;
  uint32_t first = m->c->list.quads.len;

  civue_dl_fill(&m->c->list,
                box(v, cx - 15 * k, cy - 15 * k, cx + 15 * k, cy + 15 * k),
                5 * k * v->u, ink(WHITE, 1, 0.1f * hover * alpha));
  canvas_added_since(m->c, first);
  icon(m, ICON_TIMES, cx, cy, 18 * k,
       ink(mix(WHITE, rgb(HIGHLIGHT1, 1), hover), 1, alpha));
  add_hit(m, HIT(KIND_CLOSE, 0), box(v, cx - 9, cy - 9, cx + 9, cy + 9), 0);
}

// the caret of lazer's text boxes, or what it selected.
static void draw_caret(mod_select *m, const field *f, float tx, float cy,
                       float size, float weight, canvas_font font, float alpha,
                       double time) {
  char part[TEXT];
  uint32_t from = f->caret < f->anchor ? f->caret : f->anchor;
  uint32_t to = f->caret < f->anchor ? f->anchor : f->caret;

  snprintf(part, sizeof part, "%.*s", (int)from, f->text);

  float a = measure(m, part, size, weight, font);
  float h = size * 0.9f;

  if (from != to) {
    snprintf(part, sizeof part, "%.*s", (int)to, f->text);

    float b = measure(m, part, size, weight, font);

    civue_dl_fill(&m->c->list,
                  box(&m->v, tx + a, cy - h / 2, tx + b + 1.5f, cy + h / 2),
                  1.5f * m->v.u, hex(BACKGROUND1, 1, alpha));
    return;
  }

  // 0.7 on each beat, fading to 0.4 over it.
  float into = (float)fmod(time - f->since, 1000) / 1000;
  float lit = lerp(0.7f, 0.4f, eased(EASE_IN_OUT_SINE, into));

  civue_dl_fill(
    &m->c->list,
    box(&m->v, tx + a - 1.5f, cy - h / 2, tx + a + 1.5f, cy + h / 2),
    1.5f * m->v.u, ink(WHITE, 1, lit * alpha));
}

// lazer's ShearedSearchTextBox, 300 wide over the columns.
static void draw_search(mod_select *m, float top, float alpha, double time) {
  const view *v = &m->v;
  float dim = tween_at(&m->custom_dim, time);
  float x = 100;
  float w = 300;
  float h = 42;
  float radius = CORNER * v->u;
  civue_rect all = box(v, x, top, x + w, top + h);
  civue_rect text = box(v, x, top, x + w - 50, top + h);

  shape_lean(m->c, all, SHEAR, radius, SHAPE_BOTH,
             hex(BACKGROUND3, dim, alpha));
  shape_lean(m->c, text, SHEAR, radius, SHAPE_BOTH,
             hex(BACKGROUND4, dim, alpha));

  if (m->search_focused) {
    shape_lean_border(m->c, text, SHEAR, radius, 3 * v->u,
                      hex(HIGHLIGHT1, dim, alpha));
  }

  icon(m, ICON_SEARCH, x + w - 25 - SHEAR * h / 2, top + h / 2, 16,
       ink(WHITE, dim, alpha));
  add_hit(m, HIT(KIND_SEARCH, 0), all, SHEAR);

  // its text upright 10 in, about its middle.
  float tx = x + 10 - SHEAR * h / 2;
  float shown = tween_at(&m->search.placeholder, time);
  const char *placeholder =
    m->search_focused ? "search..." : "tab to search...";

  civue_dl_push_clip(&m->c->list, text);

  if (shown > 0) {
    plain(m, placeholder, tx, top + h / 2 - 10.5f + 3 * (1 - shown), 21, 600,
          FONT_TORUS, hex(FOREGROUND1, dim, alpha * shown), 0);
  }

  if (m->search.text[0]) {
    say(m, m->search.text, tx, top + h / 2 - 10, 20, 600, FONT_TORUS,
        ink(WHITE, dim, alpha), 0);
  }

  if (m->search_focused) {
    draw_caret(m, &m->search, tx, top + h / 2, 20, 600, FONT_TORUS, alpha * dim,
               time);
  }

  civue_dl_pop_clip(&m->c->list);
}

/* ========================================================================== */
/* the customisation panel.                                                   */
/* ========================================================================== */

static float custom_x(const mod_select *m) {
  return m->v.sw - 100 - CUSTOMISE;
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

static int digits_of(double step) {
  int digits = 0;

  while (digits < 6 && fabs(step * pow(10, digits) -
                            nearbyint(step * pow(10, digits))) > 1e-6) {
    digits++;
  }

  return digits;
}

static double setting_min(const mod_select *m, const aoku_setting *s) {
  return s->kind == AOKU_SETTING_DIFFICULTY &&
             m->mods.values[AOKU_MOD_DA][AOKU_DA_EXTENDED]
           ? s->extended_min
           : s->min;
}

static double setting_max(const mod_select *m, const aoku_setting *s) {
  return s->kind == AOKU_SETTING_DIFFICULTY &&
             m->mods.values[AOKU_MOD_DA][AOKU_DA_EXTENDED]
           ? s->extended_max
           : s->max;
}

// what a slider shows: its value, or the beatmap's while a difficulty is
// not set.
static double shown_value(const mod_select *m, const control *k) {
  double v = m->mods.values[k->mod][k->setting];

  if (!isnan(v)) {
    return v;
  }

  if (k->mod == AOKU_MOD_DA && m->has_map) {
    switch (k->setting) {
      case AOKU_DA_CS:
        return m->map.cs;
      case AOKU_DA_HP:
        return m->map.hp;
      case AOKU_DA_OD:
        return m->map.od;
      case AOKU_DA_AR:
        return m->map.ar;
      default:
        break;
    }
  }

  return 5;
}

// the tooltip of a slider, as OsuSliderBar writes it.
static void slider_tip(const mod_select *m, const control *k, char *out,
                       size_t size) {
  const aoku_setting *s = &aoku_mod_infos[k->mod].settings[k->setting];
  double v = shown_value(m, k);
  int digits = digits_of(s->step);
  char number[32];

  if (k->mod == AOKU_MOD_MU && k->setting == AOKU_MU_COMBO && v == 0) {
    snprintf(out, size, "always muted");
    return;
  }

  if (k->mod == AOKU_MOD_NS && k->setting == AOKU_NS_COMBO && v == 0) {
    snprintf(out, size, "always hidden");
    return;
  }

  switch (s->kind) {
    case AOKU_SETTING_PERCENTAGE:
      standard(number, sizeof number, v * 100, digits > 2 ? digits - 2 : 0);
      snprintf(out, size, "%s%%", number);
      break;

    case AOKU_SETTING_MULTIPLIER:
      standard(number, sizeof number, v, digits);
      snprintf(out, size, "%sx", number);
      break;

    case AOKU_SETTING_DIFFICULTY:
      standard(number, sizeof number, v, 1);

      // the approach rate beyond its limits says how long objects show.
      if (k->setting == AOKU_DA_AR &&
          m->mods.values[AOKU_MOD_DA][AOKU_DA_EXTENDED]) {
        double preempt = v > 5   ? 1200 - 750 * (v - 5) / 5
                         : v < 5 ? 1200 + 600 * (5 - v) / 5
                                 : 1200;

        snprintf(out, size, "%s (%.0f ms)", number, preempt);
      }
      else {
        snprintf(out, size, "%s", number);
      }

      break;

    default:
      standard(number, sizeof number, v, digits);
      snprintf(out, size, "%s", number);
      break;
  }
}

static float control_height(const mod_select *m, const control *k,
                            double time) {
  const aoku_setting *s = &aoku_mod_infos[k->mod].settings[k->setting];

  switch (s->kind) {
    case AOKU_SETTING_TOGGLE:
      return 20;

    case AOKU_SETTING_CHOICE:
      return 16 + 5 + 40 + 4 + tween_at(&k->menu, time);

    case AOKU_SETTING_NUMBER:
      return 16 + 5 + 40;

    default:
      (void)m;
      return 16 + 5 + 15;
  }
}

// lazer's Nub, 50 by 15: hollow when off, full when on.
static void nub(mod_select *m, float right, float cy, float on, float glow,
                float alpha) {
  const view *v = &m->v;
  float w = 50 * lerp(0.75f, 1, on);
  float border = lerp(3, 8.5f, on);
  civue_color accent = rgb(HIGHLIGHT1, 1);
  civue_color glowing = lighter(accent, 0.2f);
  civue_color color = ink(mix(accent, glowing, glow), 1, alpha);
  civue_rect r = box(v, right - w, cy - 7.5f, right, cy + 7.5f);

  if (glow > 0) {
    shape_shadow(m->c, r, 0, 7.5f * v->u, 8 * v->u, true,
                 ink(glowing, 1, 0.1f * glow * alpha));
  }

  civue_dl_rect(&m->c->list, r,
                (float[4]){7.5f * v->u, 7.5f * v->u, 7.5f * v->u, 7.5f * v->u},
                (civue_color){}, color, fminf(border, 7.5f) * v->u);
}

// lazer's RoundedSliderBar from `x0` to `x1`, its bar in the middle.
static void draw_slider(mod_select *m, const control *k, float x0, float x1,
                        float y, float alpha, double time) {
  const view *v = &m->v;
  const aoku_setting *s = &aoku_mod_infos[k->mod].settings[k->setting];
  double lo = setting_min(m, s);
  double hi = setting_max(m, s);
  float norm =
    hi > lo ? clampf((float)((shown_value(m, k) - lo) / (hi - lo)), 0, 1) : 0;
  float at = x0 + 25 + norm * (x1 - x0 - 50);
  float cy = y + 7.5f;

  civue_dl_fill(&m->c->list,
                box(v, x0 + 2, cy - 2.5f, fmaxf(at - 15, x0 + 2), cy + 2.5f),
                2.5f * v->u, hex(HIGHLIGHT1, 1, alpha));
  civue_dl_fill(&m->c->list,
                box(v, fminf(at + 15, x1 - 2), cy - 2.5f, x1 - 2, cy + 2.5f),
                2.5f * v->u, hex(BACKGROUND5, 1, alpha));
  nub(m, at + 25, cy, 1, tween_at(&k->glow, time), alpha);
}

static void draw_revert(mod_select *m, const control *k, float x, float y,
                        float alpha, double time) {
  float shown = tween_at(&k->revert, time);
  float hover = tween_at(&k->revert_hover, time);
  float scale = lerp(1, 1.2f, hover);

  if (shown <= 0) {
    return;
  }

  disc(&m->c->list, (aoku_vec2){px(&m->v, x), py(&m->v, y)}, 7 * scale * m->v.u,
       ink(mix_hex(BACKGROUND3, BACKGROUND2, hover), 1, shown * alpha),
       (civue_color){}, 0);
  icon(m, ICON_UNDO, x, y, 8 * scale,
       ink(mix_hex(COLOUR0, LIGHT1, hover), 1, shown * alpha));
}

// how far the drop down of a control scrolls, 100 of it shown.
static float drop_extent(const control *k) {
  const aoku_setting *s = &aoku_mod_infos[k->mod].settings[k->setting];

  return fmaxf(10 + 20 * (float)s->nchoices - 100, 0);
}

static void draw_control(mod_select *m, uint32_t i, float x, float y,
                         float clip0, float clip1, float alpha, double time) {
  control *k = &m->controls[i];
  const view *v = &m->v;
  const aoku_setting *s = &aoku_mod_infos[k->mod].settings[k->setting];
  float x0 = x + 27;
  float x1 = x + CUSTOMISE - MARGINS;
  float height = control_height(m, k, time);
  civue_color white = ink(WHITE, 1, alpha);
  double value = m->mods.values[k->mod][k->setting];

  k->y = y;
  k->height = height;
  add_hit_between(m, HIT(KIND_CONTROL, i), box(v, x0, y, x1, y + height), 0,
                  py(v, clip0), py(v, clip1));

  if (s->kind == AOKU_SETTING_TOGGLE) {
    say(m, s->label, x0, y + 2, 16, 500, FONT_TORUS, white, 0);
    nub(m, x1 - 5, y + 10, tween_at(&k->nub, time), tween_at(&k->glow, time),
        alpha);
    draw_revert(m, k, x + 17, y + 10, alpha, time);
    add_hit_between(m, HIT(KIND_REVERT, i),
                    box(v, x + 10, y + 3, x + 24, y + 17), 0, py(v, clip0),
                    py(v, clip1));
    return;
  }

  say(m, s->label, x0, y, 16, 500, FONT_TORUS, white, 0);
  draw_revert(m, k, x + 17, y + 8, alpha, time);
  add_hit_between(m, HIT(KIND_REVERT, i), box(v, x + 10, y + 1, x + 24, y + 15),
                  0, py(v, clip0), py(v, clip1));

  float cy = y + 21;

  switch (s->kind) {
    case AOKU_SETTING_CHOICE: {
      float hover = tween_at(&k->hover, time);
      float menu = tween_at(&k->menu, time);
      uint32_t chosen = isnan(value) ? 0 : (uint32_t)value;
      char cut[128];

      civue_dl_fill(&m->c->list, box(v, x0, cy, x1, cy + 40), 5 * v->u,
                    ink(mix_hex(BACKGROUND5, LIGHT4, hover), 1, alpha));
      say(m,
          truncated(m, chosen < s->nchoices ? s->choices[chosen] : "",
                    x1 - x0 - 40, 16, 500, FONT_TORUS, cut, sizeof cut),
          x0 + 10, cy + 12, 16, 500, FONT_TORUS, white, 0);

      float flip = tween_at(&k->chevron, time);

      canvas_icon_in(m->c, flip >= 0 ? ICON_DOWN : ICON_UP,
                     box(v, x1 - 22, cy + 20 - 5 * fabsf(flip), x1 - 12,
                         cy + 20 + 5 * fabsf(flip)),
                     white);

      if (menu > 0.5f) {
        float my = cy + 44;
        float shown = tween_at(&k->menu, time) /
                      fmaxf(1, fminf(100, 10 + 20 * (float)s->nchoices));

        civue_dl_push_clip(&m->c->list, box(v, x0, fmaxf(my, clip0), x1,
                                            fminf(my + menu, clip1)));
        civue_dl_fill(&m->c->list, box(v, x0, my, x1, my + menu), 5 * v->u,
                      hex(BACKGROUND5, 1, alpha * shown));

        for (uint32_t c = 0; c < s->nchoices; c++) {
          float iy = my + 5 + 20 * (float)c - k->scroll;
          bool over = k->item == (int32_t)c;
          float lit = over ? tween_at(&k->item_hover, time) : 0;

          if (iy + 20 < my || iy > my + menu) {
            continue;
          }

          if (c == chosen || lit > 0) {
            civue_dl_fill(&m->c->list, box(v, x0 + 5, iy, x1 - 5, iy + 20),
                          5 * v->u,
                          ink(over ? rgb(LIGHT4, 1) : rgb(BACKGROUND3, 1), 1,
                              alpha * shown * (over ? 1 : 1)));
          }

          if (over) {
            icon(m, ICON_RIGHT, x0 + 5 + 2 + 3 + 4 - 3 * (1 - lit), iy + 10, 8,
                 hex(BACKGROUND5, 1, alpha * shown * lit));
          }

          say(m, s->choices[c], x0 + 5 + 2 + 15, iy + 2, 16, 500, FONT_TORUS,
              ink(WHITE, 1, alpha * shown), 0);
          add_hit_between(m, HIT(KIND_DROP_ITEM, i * 32 + c),
                          box(v, x0 + 5, iy, x1 - 5, iy + 20), 0,
                          py(v, fmaxf(my, clip0)),
                          py(v, fminf(my + menu, clip1)));
        }

        civue_dl_pop_clip(&m->c->list);
      }

      break;
    }

    case AOKU_SETTING_NUMBER: {
      bool focused = m->typing == (int32_t)i;

      civue_dl_rect(&m->c->list, box(v, x0, cy, x1, cy + 40),
                    (float[4]){5 * v->u, 5 * v->u, 5 * v->u, 5 * v->u},
                    hex(focused ? BACKGROUND4 : BACKGROUND5, 1, alpha),
                    focused ? hex(HIGHLIGHT1, 1, alpha)
                            : hex(GRAY4, 1, 0.5f * alpha),
                    3 * v->u);
      civue_dl_push_clip(&m->c->list, box(v, x0, cy, x1, cy + 40));
      say(m, k->typed.text, x0 + 10, cy + 10, 20, 500, FONT_TORUS, white, 0);

      if (focused) {
        draw_caret(m, &k->typed, x0 + 10, cy + 20, 20, 500, FONT_TORUS, alpha,
                   time);
      }

      civue_dl_pop_clip(&m->c->list);
      break;
    }

    default:
      draw_slider(m, k, x0, x1, cy, alpha, time);
      break;
  }
}

// ModCustomisationPanel: its header, and under it the sections of the mods
// on with their settings.
static void draw_customise(mod_select *m, float top, float bottom, float alpha,
                           double time) {
  const view *v = &m->v;
  float x = custom_x(m);
  float gray = tween_at(&m->custom_gray, time);
  float a = alpha;
  float panel = bottom - top;

  // the sections, laid out.
  float content = 20;
  uint32_t sections = 0;

  for (uint32_t i = 0; i < m->ncontrols; i++) {
    if (!i || m->controls[i].mod != m->controls[i - 1].mod) {
      content += (sections ? 40 : 0) + 20 + 4 + 8;
      sections++;
    }
    else {
      content += 8;
    }

    content += control_height(m, &m->controls[i], time);
  }

  content += 25;

  if (!m->ncontrols) {
    content = 45;
  }

  float scroll_h = fminf(content, panel - 42);
  float target = m->state != COLLAPSED ? 46 + scroll_h : 42;
  float height = tween_at(&m->custom_height, time);

  if (fabsf(m->custom_height.to - target) > 0.01f) {
    tween_to(&m->custom_height, time, target, 0, 400, EASE_OUT_QUINT);
  }

  m->custom_extent = content;

  float shown = tween_at(&m->custom_alpha, time);

  // while open, it takes every press around it.
  if (m->state != COLLAPSED) {
    add_hit(m, HIT(KIND_BLOCK, 0),
            box(v, -1000, -1000, v->sw + 1000, v->sh - FOOTER), 0);
  }

  if (shown > 0 && height > 42) {
    civue_rect r = box(v, x, top, x + CUSTOMISE, top + height);
    float radius = 10 * v->u;

    shape_shadow(m->c, box(v, x, top + 5, x + CUSTOMISE, top + height + 5), 0,
                 radius, 20 * v->u, false, ink(BLACK, 1, 0.25f * shown * a));
    civue_dl_rect(&m->c->list, r, (float[4]){radius, radius, radius, radius},
                  hex(DARK4, gray, shown * a), hex(DARK3, gray, shown * a),
                  2 * v->u);
    add_hit(m, HIT(KIND_CONTENT, 0), r, 0);

    float s0 = top + 44;
    float s1 = fminf(top + height - 2, s0 + scroll_h);
    m->custom_most = fmaxf(content - scroll_h, 0);

    civue_dl_push_clip(&m->c->list, box(v, x, s0, x + CUSTOMISE, s1));

    float y = s0 + 20 - m->custom_scroll;

    for (uint32_t i = 0; i < m->ncontrols; i++) {
      control *k = &m->controls[i];

      if (!i || k->mod != m->controls[i - 1].mod) {
        y += i ? 40 - 8 : 0;

        const aoku_mod_info *info = &aoku_mod_infos[k->mod];

        say(m, info->name, x + 7 + 20, y, 20, 600, FONT_ALTERNATE,
            ink(WHITE, gray, shown * a), 0);
        switch_tiny(m, k->mod, x + CUSTOMISE - 27 - 73 * 0.25f, y + 10, 0.5f, 1,
                    shown * a * gray);
        y += 20 + 4 + 8;
      }

      draw_control(m, i, x + 7, y, s0, s1, shown * a, time);
      y += k->height + 8;
    }

    civue_dl_pop_clip(&m->c->list);

    float most = m->custom_most;

    if (most > 0) {
      float length = fmaxf(scroll_h * scroll_h / content, BAR * 3);
      float at =
        s0 + (scroll_h - length) * clampf(m->custom_scroll / most, 0, 1);
      uint32_t first = m->c->list.quads.len;

      civue_dl_fill(
        &m->c->list,
        box(v, x + CUSTOMISE - 3 - BAR, at, x + CUSTOMISE - 3, at + length),
        5 * v->u, hex(GRAY8, 1, shown * a));
      canvas_added_since(m->c, first);
    }
  }

  // the header over it all.
  civue_rect h = box(v, x, top, x + CUSTOMISE, top + 42);
  float radius = 10 * v->u;
  civue_color back = mix_hex(DARK3, LIGHT4, tween_at(&m->custom_bg, time));

  civue_dl_fill(&m->c->list, h, radius, ink(back, gray, a));

  uint32_t first = m->c->list.quads.len;
  float lit = 0.4f * tween_at(&m->custom_hover, time);
  float flashed = m->flash[1].length > 0 && time >= m->flash[1].start
                    ? tween_at(&m->flash[1], time)
                    : tween_at(&m->flash[0], time);

  civue_dl_fill(&m->c->list, h, radius, ink(rgb(0x323232, 1), gray, lit * a));
  civue_dl_fill(&m->c->list, h, radius, ink(WHITE, gray, 0.4f * flashed * a));
  canvas_added_since(m->c, first);
  say(m, "Customise", x + 20, top + 21 - 10, 20, 600, FONT_TORUS,
      ink(WHITE, gray, a), 0);

  float flip = tween_at(&m->custom_chevron, time);
  float cx = x + CUSTOMISE - 20 - 8;

  canvas_icon_in(m->c, flip >= 0 ? ICON_DOWN : ICON_UP,
                 box(v, cx - 8, top + 21 - 8 * fabsf(flip), cx + 8,
                     top + 21 + 8 * fabsf(flip)),
                 ink(WHITE, gray, a));
  add_hit(m, HIT(KIND_CUSTOMISE, 0), h, 0);
}

/* ========================================================================== */
/* lazer's popovers and context menus.                                        */
/* ========================================================================== */

// what lazer's ModPresetRow writes of a setting that is not its default.
static void setting_text(const aoku_mods *mods, aoku_mod mod, uint8_t i,
                         char *out, size_t size) {
  const aoku_setting *s = &aoku_mod_infos[mod].settings[i];
  double v = mods->values[mod][i];

  switch (s->kind) {
    case AOKU_SETTING_TOGGLE:
      snprintf(out, size, "%s", v != 0 ? "On" : "Off");
      break;

    case AOKU_SETTING_CHOICE:
      snprintf(out, size, "%s",
               (uint32_t)v < s->nchoices ? s->choices[(uint32_t)v] : "");
      break;

    case AOKU_SETTING_MULTIPLIER:
      snprintf(out, size, "%.2fx", v);
      break;

    case AOKU_SETTING_DIFFICULTY:
      snprintf(out, size, "%.1f", v);
      break;

    default:
      standard(out, size, v, digits_of(s->step));
      break;
  }
}

static bool setting_set(const aoku_mods *mods, aoku_mod mod, uint8_t i) {
  aoku_mods fresh;

  aoku_mods_init(&fresh);

  double a = mods->values[mod][i];
  double b = fresh.values[mod][i];

  return !(a == b || (isnan(a) && isnan(b)));
}

// ModPresetRow: the mod's switch and name, and under them what of its
// settings is set. returns how high it is.
static float preset_row(mod_select *m, const aoku_mods *mods, aoku_mod mod,
                        float x, float y, float w, float alpha, bool draw) {
  float h = 18;

  if (draw) {
    switch_tiny(m, mod, x + 73 * 0.3f, y + 9, 0.6f, 1, alpha);
    say(m, aoku_mod_infos[mod].name, x + 73 * 0.6f + 7, y + 1, 16, 600,
        FONT_TORUS, hex(CONTENT1, 1, alpha), 0);
  }

  const aoku_mod_info *info = &aoku_mod_infos[mod];
  float line = y + h + 5;
  bool any = false;

  for (uint8_t i = 0; i < info->nsettings; i++) {
    if (!setting_set(mods, mod, i)) {
      continue;
    }

    if (draw) {
      char value[64];

      setting_text(mods, mod, i, value, sizeof value);
      say(m, info->settings[i].label, x + 10, line, 12, 600, FONT_TORUS,
          hex(CONTENT2, 1, alpha), 0);
      say(m, value, x + w - 10, line, 12, 600, FONT_TORUS,
          hex(CONTENT1, 1, alpha), 1);
    }

    line += 12;
    any = true;
  }

  return any ? line - y : h;
}

// lazer's ShearedButton, 50 high and leaning from its top.
typedef struct {
  uint32_t dark, light, text;
} button_look;

static void sheared_button(mod_select *m, int32_t id, float x, float y, float w,
                           const char *text, button_look look, bool enabled,
                           float hover, float squeeze, float flashed,
                           float alpha) {
  const view *v = &m->v;
  button_colours k = button_state(look.dark, look.light, look.text,
                                  enabled ? hover : 0, enabled ? 1 : 0);
  float cx = x + w / 2 - SHEAR * BUTTON / 2;
  float cy = y + BUTTON / 2;
  float hw = w / 2 * squeeze;
  float hh = BUTTON / 2 * squeeze;
  civue_rect r =
    box(v, cx - hw + SHEAR * hh, cy - hh, cx + hw + SHEAR * hh, cy + hh);
  float radius = CORNER * squeeze * v->u;

  bordered(m, r, SHEAR, radius, 2 * v->u, fade(k.dark, alpha),
           fade(k.dark, alpha), fade(k.light, alpha));
  plain(m, text, cx, cy - 17.0f / 2, 17, 400, FONT_ALTERNATE,
        fade(k.text, alpha * k.text.a), 0.5f);

  if (flashed > 0) {
    uint32_t first = m->c->list.quads.len;

    shape_lean(m->c, r, SHEAR, radius, SHAPE_BOTH,
               ink(WHITE, 1, 0.9f * flashed * alpha));
    canvas_added_since(m->c, first);
  }

  add_hit(m, id, box(v, x, y, x + w, y + BUTTON), SHEAR);
}

// lazer's LabelledTextBox: its label, and the box filling what is left.
static void labelled_box(mod_select *m, int32_t which, field *f,
                         const char *label, float x, float y, float w,
                         float alpha, double time) {
  const view *v = &m->v;
  bool focused = m->focused_field == which;
  float radius = 15 * v->u;
  float bx = x + 15 + measure(m, label, 16, 700, FONT_TORUS) + 20;

  civue_dl_fill(&m->c->list, box(v, x, y, x + w, y + 40), radius,
                hex(BACKGROUND4, 1, alpha));
  say(m, label, x + 15, y + 12, 16, 700, FONT_TORUS, ink(WHITE, 1, alpha), 0);
  civue_dl_rect(&m->c->list, box(v, bx, y, x + w, y + 40),
                (float[4]){radius, radius, radius, radius},
                hex(focused ? BACKGROUND4 : BACKGROUND5, 1, alpha),
                focused ? hex(BLUE1, 1, alpha) : (civue_color){},
                focused ? 3 * v->u : 0);
  civue_dl_push_clip(&m->c->list, box(v, bx, y, x + w, y + 40));
  say(m, f->text, bx + 10, y + 10, 20, 500, FONT_TORUS, ink(WHITE, 1, alpha),
      0);

  if (focused) {
    draw_caret(m, f, bx + 10, y + 20, 20, 500, FONT_TORUS, alpha, time);
  }

  civue_dl_pop_clip(&m->c->list);
  add_hit(m, HIT(KIND_FIELD, which), box(v, bx, y, x + w, y + 40), 0);
}

static bool blank(const char *text) {
  for (; *text; text++) {
    if (*text != ' ' && *text != '\t' && *text != '\n') {
      return false;
    }
  }

  return true;
}

// the mods on but the system's, as presets keep them.
static aoku_mods without_system(const mod_select *m) {
  aoku_mods kept = m->mods;

  kept.on &= ~system_mods();
  return kept;
}

static bool same_mods(const aoku_mods *a, const aoku_mods *b) {
  if (a->on != b->on) {
    return false;
  }

  for (uint8_t mod = 0; mod < AOKU_MOD_COUNT; mod++) {
    if (a->on & AOKU_MOD_BIT(mod) &&
        !same_values(a->values[mod], b->values[mod],
                     aoku_mod_infos[mod].nsettings)) {
      return false;
    }
  }

  return true;
}

// EditPresetPopover's use current mods: when there are mods on, other than
// those it keeps.
static bool can_use_current(const mod_select *m) {
  aoku_mods now = without_system(m);

  return m->mods.on && !same_mods(&now, &m->saveable);
}

static float popover_height(const mod_select *m) {
  return m->popover == POPOVER_EDIT
           ? 40 + 7 + 40 + 7 + 100 + 7 + BUTTON + 7 + BUTTON
           : 40 + 7 + 40 + 7 + BUTTON;
}

// PopoverContainer: on the side of its target with the most room that it
// fits in, then moved into the screen between the header and the footer.
static void place_popover(mod_select *m) {
  area t = m->popover == POPOVER_EDIT && m->popover_preset < m->npresets
             ? m->presets[m->popover_preset].at
             : m->add_area;
  float bw = 300 + 40;
  float bh = popover_height(m) + 40;
  float left = 0;
  float top = HEADER;
  float right = m->v.sw;
  float bottom = m->v.sh - FOOTER - 14;
  float width = right - left;
  float height = bottom - top;
  // the corners of the target, leaning.
  aoku_vec2 tl = {t.x, t.y};
  aoku_vec2 tr = {t.x + t.w, t.y};
  aoku_vec2 bl = {t.x - SHEAR * t.h, t.y + t.h};
  float best = 0;
  int32_t ax = 1;
  int32_t ay = 1;

  for (int32_t a = 0; a < 9; a++) {
    int32_t x = a % 3;
    int32_t y = a / 3;

    if (x == 1 && y == 1) {
      continue;
    }

    float w = x == 0   ? fmaxf(0, tl.x - left)
              : x == 2 ? fmaxf(0, right - (bl.x + t.w))
                       : width;
    float h = y == 0   ? fmaxf(0, tl.y - top)
              : y == 2 ? fmaxf(0, bottom - bl.y)
                       : height;

    if (w < bw + 20 || h < bh + 20) {
      continue;
    }

    if (w * h / (width * height) > best + 0.01f) {
      best = w * h / (width * height);
      ax = x;
      ay = y;
    }
  }

  // the point of the target, and the popover's opposite one on it.
  aoku_vec2 at = {
    tl.x + (tr.x - tl.x) * (float)ax / 2 + (bl.x - tl.x) * (float)ay / 2,
    tl.y + (bl.y - tl.y) * (float)ay / 2,
  };
  float x0 = at.x - (bw + 20) * (float)(2 - ax) / 2 + 10;
  float y0 = at.y - (bh + 20) * (float)(2 - ay) / 2 + 10;
  float dx = x0 < left ? left - x0 : x0 + bw > right ? right - x0 - bw : 0;
  float dy = y0 < top ? top - y0 : y0 + bh > bottom ? bottom - y0 - bh : 0;

  m->popover_body = (area){x0 + dx, y0 + dy, bw, bh};
  m->popover_pivot = (aoku_vec2){at.x + dx, at.y + dy};
}

static void draw_popover(mod_select *m, double time) {
  float scale = tween_at(&m->popover_scale, time);
  float alpha = tween_at(&m->popover_alpha, time);

  if (m->popover == POPOVER_NONE || alpha <= 0) {
    return;
  }

  place_popover(m);

  view saved = m->v;
  aoku_vec2 p = m->popover_pivot;

  // it grows from the point of its target, the text keeping its size.
  m->v.glyph = saved.u;
  m->v.u = saved.u * scale;
  m->v.ox = px(&saved, p.x) - p.x * m->v.u;
  m->v.top = py(&saved, p.y) - p.y * m->v.u;

  const view *v = &m->v;
  area b = m->popover_body;
  float radius = 10 * v->u;
  civue_rect body = box(v, b.x, b.y, b.x + b.w, b.y + b.h);

  civue_dl_shadow(&m->c->list, box(v, b.x, b.y + 2, b.x + b.w, b.y + b.h + 2),
                  radius, 5 * v->u, ink(BLACK, 1, 0.3f * alpha));
  civue_dl_rect(&m->c->list, body, (float[4]){radius, radius, radius, radius},
                hex(BACKGROUND4, 1, alpha), hex(ORANGE1, 1, alpha), 3 * v->u);
  add_hit(m, HIT(KIND_POPOVER, 0), body, 0);

  float x = b.x + 20;
  float y = b.y + 20;
  bool named = !blank(m->name.text);

  labelled_box(m, 0, &m->name, "Name", x, y, 300, alpha, time);
  y += 47;
  labelled_box(m, 1, &m->description, "Description", x, y, 300, alpha, time);
  y += 47;

  if (m->popover == POPOVER_ADD) {
    sheared_button(m, HIT(KIND_POPOVER_BUTTON, 1), x, y, 300, "Add preset",
                   (button_look){ORANGE1, ORANGE0, BACKGROUND6}, named,
                   tween_at(&m->button_hover[1], time),
                   tween_at(&m->button_squeeze[1], time),
                   tween_at(&m->button_flash[1], time), alpha);
    m->v = saved;
    return;
  }

  // the mods it keeps, in a list of their own.
  aoku_mod list[AOKU_MOD_COUNT];
  uint32_t count = ordered(&m->saveable, list);
  float lr = 10 * v->u;
  float l0 = y + 7;
  float l1 = y + 100 - 7;
  float extent = 7;

  civue_dl_fill(&m->c->list, box(v, x, y, x + 300, y + 100), lr,
                hex(BACKGROUND5, 1, alpha));

  for (uint32_t i = 0; i < count; i++) {
    extent += preset_row(m, &m->saveable, list[i], 0, 0, 0, 0, false) +
              (i + 1 < count ? 7 : 0);
  }

  extent += 7;
  m->saveable_extent = extent;

  bool scrolls = extent > 86;
  float rw = 300 - 14 - 14 - (scrolls ? 13 : 0);
  float ry = l0 + 7 - m->saveable_scroll;

  civue_dl_push_clip(&m->c->list, box(v, x, l0, x + 300, l1));

  for (uint32_t i = 0; i < count; i++) {
    ry += preset_row(m, &m->saveable, list[i], x + 14, ry, rw, alpha, true) + 7;
  }

  civue_dl_pop_clip(&m->c->list);

  if (scrolls) {
    float length = fmaxf(86 * 86 / extent, BAR * 3);
    float at =
      l0 + (86 - length) * clampf(m->saveable_scroll / (extent - 86), 0, 1);
    uint32_t first = m->c->list.quads.len;

    civue_dl_fill(&m->c->list,
                  box(v, x + 300 - 7 - BAR, at, x + 300 - 7, at + length),
                  5 * v->u, hex(GRAY8, 1, alpha));
    canvas_added_since(m->c, first);
  }

  add_hit(m, HIT(KIND_POPOVER, 1), box(v, x, y, x + 300, y + 100), 0);
  y += 107;
  sheared_button(m, HIT(KIND_POPOVER_BUTTON, 0), x, y, 300, "Use current mods",
                 (button_look){BLUE1, BLUE0, BACKGROUND6}, can_use_current(m),
                 tween_at(&m->button_hover[0], time),
                 tween_at(&m->button_squeeze[0], time),
                 tween_at(&m->button_flash[0], time), alpha);
  y += BUTTON + 7;
  sheared_button(m, HIT(KIND_POPOVER_BUTTON, 1), x, y, 300, "Save",
                 (button_look){ORANGE1, ORANGE0, BACKGROUND6}, named,
                 tween_at(&m->button_hover[1], time),
                 tween_at(&m->button_squeeze[1], time),
                 tween_at(&m->button_flash[1], time), alpha);
  m->v = saved;
}

static void popover_show(mod_select *m, popover_kind kind, uint32_t preset,
                         double time) {
  m->popover = kind;
  m->popover_preset = preset;
  m->popover_closing = false;
  m->saveable_scroll = m->saveable_scroll_to = 0;
  tween_set(&m->popover_scale, 0.7f);
  tween_to(&m->popover_scale, time, 1, 0, 500, EASE_OUT_ELASTIC_HALF);
  tween_to(&m->popover_alpha, time, 1, 0, 250, EASE_OUT_QUINT);

  for (uint32_t i = 0; i < 2; i++) {
    tween_set(&m->button_hover[i], 0);
    tween_set(&m->button_squeeze[i], 1);
    tween_set(&m->button_flash[i], 0);
  }

  if (kind == POPOVER_EDIT) {
    const library_preset *p = &m->l->presets[preset];

    field_set(&m->name, p->name ? p->name : "", time);
    field_set(&m->description, p->description ? p->description : "", time);
    m->saveable = preset_mods(m, preset);
  }
  else {
    field_set(&m->name, "", time);
    field_set(&m->description, "", time);
    tween_to(&m->add_active, time, 1, 0, 150, EASE_OUT_QUINT);
  }

  // the name takes the keys, and the search lets go of them.
  m->focused_field = 0;
  m->search_focused = false;
  m->preselected = -1;
  m->sounds |= MOD_SELECT_SOUND_POPOVER_IN;
}

static void popover_hide(mod_select *m, double time) {
  if (m->popover == POPOVER_NONE || m->popover_closing) {
    return;
  }

  m->popover_closing = true;
  m->focused_field = -1;
  tween_to(&m->popover_scale, time, 0.7f, 0, 500, EASE_OUT_QUINT);
  tween_to(&m->popover_alpha, time, 0, 0, 250, EASE_OUT_QUINT);
  tween_to(&m->add_active, time, 0, 0, 150, EASE_OUT_QUINT);
  m->sounds |= MOD_SELECT_SOUND_POPOVER_OUT;
}

// the library has other presets: their panels follow.
static void sync_presets(mod_select *m, double time) {
  uint32_t count = m->l ? m->l->npresets : 0;

  if (count > m->presets_room) {
    uint32_t room = count < 8 ? 8 : count * 2;
    preset_panel *grown = realloc(m->presets, room * sizeof *grown);

    if (!grown) {
      return;
    }

    m->presets = grown;
    m->presets_room = room;
  }

  for (uint32_t i = m->npresets; i < count; i++) {
    preset_panel *p = &m->presets[i];

    *p = (preset_panel){};
    tween_set(&p->width, 24);
  }

  m->npresets = count;
  tween_toward(&m->preset_width, time, count ? COLUMN : 200, 200,
               EASE_OUT_QUINT);
  restyle(m, time);
}

static void popover_confirm(mod_select *m, double time) {
  if (blank(m->name.text) || !m->l) {
    return;
  }

  char json[4096];

  if (m->popover == POPOVER_ADD) {
    aoku_mods kept = without_system(m);

    aoku_mods_json(&kept, json, sizeof json);
    library_preset_new(m->l, m->store, m->name.text, m->description.text, json);
  }
  else if (m->popover_preset < m->npresets) {
    aoku_mods_json(&m->saveable, json, sizeof json);
    library_preset_edit(m->l, m->store, m->popover_preset, m->name.text,
                        m->description.text, json);
  }

  sync_presets(m, time);
  values_changed(m, time, false);
  popover_hide(m, time);
}

// lazer's OsuContextMenu of a preset: Edit... and Delete.
static const char *const MENU_ITEMS[] = {"Edit...", "Delete"};
static const uint32_t MENU_COLOURS[] = {YELLOW, RED1};

static area menu_area(mod_select *m) {
  float w = 0;

  for (uint32_t i = 0; i < countof(MENU_ITEMS); i++) {
    w = fmaxf(w, measure(m, MENU_ITEMS[i], 17, 700, FONT_TORUS));
  }

  w += 10 + 10 + 10 + 10;

  float h = 4 + 25 * (float)countof(MENU_ITEMS) + 4;
  float x = fminf(m->menu_at.x, m->v.sw - w);
  float y = fminf(m->menu_at.y, m->v.sh - h);

  return (area){x, y, w, h};
}

static void draw_menu(mod_select *m, double time) {
  float alpha = tween_at(&m->menu_alpha, time);

  if (alpha <= 0) {
    return;
  }

  const view *v = &m->v;
  area a = menu_area(m);
  float h = tween_at(&m->menu_height, time) * a.h;
  float radius = 5 * v->u;

  civue_dl_shadow(&m->c->list, box(v, a.x, a.y, a.x + a.w, a.y + h), radius,
                  4 * v->u, ink(BLACK, 1, 0.1f * alpha));
  civue_dl_push_clip(&m->c->list, box(v, a.x, a.y, a.x + a.w, a.y + h));
  civue_dl_fill(&m->c->list, box(v, a.x, a.y, a.x + a.w, a.y + a.h), radius,
                hex(MENU, 1, alpha));

  // under its items, which are on it.
  if (m->menu) {
    add_hit(m, HIT(KIND_MENU, 0), box(v, a.x, a.y, a.x + a.w, a.y + h), 0);
  }

  for (uint32_t i = 0; i < countof(MENU_ITEMS); i++) {
    float iy = a.y + 4 + 25 * (float)i;
    float bold = tween_at(&m->menu_bold[i], time);
    civue_color color = rgb(MENU_COLOURS[i], 1);

    if (m->menu_over == (int32_t)i && m->menu) {
      civue_dl_fill(&m->c->list, box(v, a.x, iy, a.x + a.w, iy + 25), 0,
                    hex(MENU_HOVER, 1, alpha));
    }

    if (bold < 1) {
      say(m, MENU_ITEMS[i], a.x + 30, iy + 4, 17, 500, FONT_TORUS,
          fade(color, alpha * (1 - bold)), 0);
    }

    if (bold > 0) {
      say(m, MENU_ITEMS[i], a.x + 30, iy + 4, 17, 700, FONT_TORUS,
          fade(color, alpha * bold), 0);
    }

    if (m->menu) {
      add_hit(m, HIT(KIND_MENU_ITEM, i), box(v, a.x, iy, a.x + a.w, iy + 25),
              0);
    }
  }

  civue_dl_pop_clip(&m->c->list);
}

static void menu_open(mod_select *m, uint32_t preset, aoku_vec2 at,
                      double time) {
  m->menu = true;
  m->menu_preset = preset;
  m->menu_at = at;
  m->menu_over = -1;
  tween_set(&m->menu_height, 0);
  tween_to(&m->menu_height, time, 1, 0, 300, EASE_OUT_QUINT);
  tween_to(&m->menu_alpha, time, 1, 0, 280, EASE_OUT_QUINT);

  for (uint32_t i = 0; i < countof(m->menu_bold); i++) {
    tween_set(&m->menu_bold[i], 0);
  }

  m->sounds |= MOD_SELECT_SOUND_MENU_SELECT | MOD_SELECT_SOUND_MENU_OPEN;
}

static void menu_close(mod_select *m, double time) {
  if (!m->menu) {
    return;
  }

  m->menu = false;
  tween_to(&m->menu_alpha, time, 0, 50, 280, EASE_OUT_QUINT);
  m->sounds |= MOD_SELECT_SOUND_MENU_CLOSE;
}

/* ========================================================================== */
/* what it puts in the footer.                                                */
/* ========================================================================== */

// lazer's StarRatingDisplay of the regular size, from `x` with its middle
// at `cy`. returns its width.
static float star_pill(mod_select *m, float x, float cy, double stars,
                       float alpha, bool draw) {
  const view *v = &m->v;
  char text[16];
  float size = 14.4f;
  float h = size + 1.5f + 4;
  canvas_style style = {
    .size = size * glyph(v),
    .weight = 700,
    .spacing = -1.4f * glyph(v),
    .anchor = 0.5f,
    .font = FONT_TORUS,
    .fixed = true,
  };

  snprintf(text, sizeof text, "%.2f", floor(fmax(stars, 0) * 100) / 100);

  float wide = fmaxf(
    canvas_text(m->c, text, (aoku_vec2){}, style, (civue_color){}) / glyph(v),
    25);
  float width = 8 * 2 + 8 + 3 + wide;

  if (!draw) {
    return width;
  }

  civue_color ink_of = star_text(stars);

  civue_dl_fill(&m->c->list, box(v, x, cy - h / 2, x + width, cy + h / 2),
                h / 2 * v->u, fade(star_color(stars), alpha));
  icon(m, ICON_STAR, x + 8 + 4, cy, 8, fade(ink_of, alpha));
  canvas_text(m->c, text,
              (aoku_vec2){px(v, x + 8 + 11 + wide / 2), py(v, cy - 0.75f)},
              style, fade(ink_of, alpha));
  return width;
}

static void score_multiplier(char *out, size_t size, double multiplier) {
  double hundred = nearbyint(multiplier * 100 * 10000) / 10000;

  multiplier = multiplier > 1 ? ceil(hundred) / 100 : floor(hundred) / 100;
  snprintf(out, size, "%.2fx", multiplier);
}

// ModFooterInformationDisplay: `width` wide with its inner part `inner`
// wide, leaning from its top.
static void information(mod_select *m, float x, float y, float width,
                        float inner, civue_color front, float alpha) {
  const view *v = &m->v;
  civue_color main = hex(BACKGROUND4, 1, alpha);
  civue_color glowing = hex(BACKGROUND1, 1, alpha);
  float radius = CORNER * v->u;

  bordered(m, box(v, x, y, x + width, y + BUTTON), SHEAR, radius, 2 * v->u,
           main, main, glowing);
  bordered(m, box(v, x, y, x + inner, y + BUTTON), SHEAR, radius, 2 * v->u,
           fade(front, alpha), fade(front, alpha), glowing);
}

static const char *const RANKED_TIPS[] = {
  "Performance points can be granted for the active mods.",
  "Performance points will not be granted due to active mods.",
};

// RankingInformationDisplay: whether the mods are ranked, and what they
// multiply a score by.
static void draw_ranking(mod_select *m, float x, float y, float alpha,
                         double time) {
  const view *v = &m->v;
  float unranked = tween_at(&m->ranked_colour, time);
  civue_color front = mix_hex(BACKGROUND3, ORANGE1, unranked);

  information(m, x, y, 160, 100, front, alpha);

  float flashed = chain_at(m->ranking_flash, time);

  if (flashed > 0) {
    uint32_t first = m->c->list.quads.len;

    shape_lean(m->c, box(v, x, y, x + 160, y + BUTTON), SHEAR, CORNER * v->u,
               SHAPE_BOTH, ink(WHITE, 1, flashed * alpha));
    canvas_added_since(m->c, first);
  }

  const char *ranked = m->ranked ? "Ranked" : "Unranked";
  float cy = y + BUTTON / 2;
  float lx = x + 50 - SHEAR * BUTTON / 2;
  float rw =
    plain(m, ranked, lx, cy - 8.5f, 17, 600, FONT_TORUS,
          ink(mix_hex(0xffffff, BACKGROUND5, unranked), 1, alpha), 0.5f);

  add_hit(m, HIT(KIND_RANKING, 0),
          box(v, lx - rw / 2, cy - 8.5f, lx + rw / 2, cy + 8.5f), 0);

  char text[16];
  float colour = tween_at(&m->multiplier_colour, time);
  civue_color tint = colour > 0 ? mix(WHITE, rgb(RED1, 1), colour)
                                : mix(WHITE, rgb(LIME1, 1), -colour);
  float mx = x + 130 - SHEAR * BUTTON / 2;
  float my = cy + tween_at(&m->multiplier_y, time);

  score_multiplier(text, sizeof text, tween_at(&m->multiplier_shown, time));

  float mw =
    plain(m, text, mx, my - 8.5f, 17, 600, FONT_TORUS, fade(tint, alpha), 0.5f);

  add_hit(m, HIT(KIND_RANKING, 1),
          box(v, mx - mw / 2, my - 8.5f, mx + mw / 2, my + 8.5f), 0);
}

// IBeatmapDifficultyInfo.DifficultyRange and its inverse.
static double difficulty_range(double d, double low, double mid, double high) {
  return d > 5   ? mid + (high - mid) * (d - 5) / 5
         : d < 5 ? mid + (mid - low) * (d - 5) / 5
                 : mid;
}

static double inverse_range(double value, double low, double mid, double high) {
  return (value - mid > 0) == (high - mid > 0)
           ? (value - mid) / (high - mid) * 5 + 5
           : (value - mid) / (mid - low) * 5 + 5;
}

// OsuRuleset.GetBeatmapAttributesForDisplay: what the mods make of the
// beatmap, the rate changing what approach and accuracy feel like.
static void attributes(const mod_select *m, float out[4]) {
  aoku_stats s = aoku_mods_stats(&m->mods, base_stats(m));
  double rate = aoku_mods_rate(&m->mods);
  double preempt = difficulty_range(s.ar, 1800, 1200, 450) / rate;
  double great = difficulty_range(s.od, 80, 50, 20) / rate;

  out[0] = s.cs;
  out[1] = (float)inverse_range(preempt, 1800, 1200, 450);
  out[2] = (float)inverse_range(great, 80, 50, 20);
  out[3] = s.hp;
}

static float attributes_width(mod_select *m, double time) {
  float stars = tween_at(&m->stars_shown, time);

  return 15 + star_pill(m, 0, 0, stars, 0, false) + 10 + 75 + 15 +
         4 * 42 * tween_at(&m->attributes_right, time);
}

// BeatmapAttributesDisplay: the stars and the bpm, then the values the
// mods change, coloured by which way.
static void draw_attributes(mod_select *m, float x, float y, float alpha,
                            double time) {
  static const char *const NAMES[] = {"CS", "AR", "OD", "HP"};
  const view *v = &m->v;
  float stars = tween_at(&m->stars_shown, time);
  float pill = star_pill(m, 0, 0, stars, 0, false);
  float inner = 15 + pill + 10 + 75 + 15;
  float right = tween_at(&m->attributes_right, time);
  float width = inner + 4 * 42 * right;
  float cy = y + BUTTON / 2;
  float lean = SHEAR * BUTTON / 2;
  char text[32];

  information(m, x, y, width, inner, rgb(BACKGROUND3, 1), alpha);
  add_hit(m, HIT(KIND_ATTRIBUTES, 0), box(v, x, y, x + width, y + BUTTON),
          SHEAR);
  star_pill(m, x + 15 - lean, cy, stars, alpha, true);
  snprintf(text, sizeof text, "%d BPM",
           (int)nearbyint(tween_at(&m->bpm_shown, time)));
  plain(m, text, x + 15 + pill + 10 + 75 - lean, cy - 10, 20, 600, FONT_TORUS,
        ink(WHITE, 1, alpha), 1);

  if (right <= 0) {
    return;
  }

  float now[4];
  float base[4] = {m->map.cs, m->map.ar, m->map.od, m->map.hp};

  attributes(m, now);
  civue_dl_push_clip(&m->c->list,
                     box(v, x + inner - lean, y, x + width - lean, y + BUTTON));

  for (uint32_t i = 0; i < 4; i++) {
    float ax = x + inner + 42 * (float)i - lean + 21;
    uint32_t colour = fabsf(now[i] - base[i]) <= 0.01f ? 0xffffff
                      : now[i] < base[i]               ? LIME1
                                                       : RED1;

    plain(m, NAMES[i], ax, cy - 25 + 6, 20, 700, FONT_TORUS,
          hex(colour, 1, alpha * right), 0.5f);
    standard(text, sizeof text, tween_at(&m->stat_shown[i], time), 2);

    // "0.0#" keeps one digit after the point.
    if (!strchr(text, '.')) {
      strncat(text, ".0", sizeof text - strlen(text) - 1);
    }

    plain(m, text, ax, cy - 25 + 26, 18, 600, FONT_TORUS,
          hex(colour, 1, alpha * right), 0.5f);
  }

  civue_dl_pop_clip(&m->c->list);
}

// what the counters roll to, and how the stars move to theirs.
static void follow_attributes(mod_select *m, double time) {
  float now[4];
  double rate = aoku_mods_rate(&m->mods);
  float bpm = m->has_map ? (float)nearbyint(m->map.bpm * rate) : 0;

  if (!m->has_map) {
    return;
  }

  attributes(m, now);
  tween_toward(&m->bpm_shown, time, bpm, 250, EASE_OUT_QUINT);

  for (uint32_t i = 0; i < 4; i++) {
    tween_toward(&m->stat_shown[i], time, now[i], 250, EASE_OUT_QUINT);
  }

  if (!isnan(m->stars) && m->stars_shown.to != (float)m->stars) {
    float from = tween_at(&m->stars_shown, time);
    double length = fmin(1000, 100 + 80 * fabs(m->stars - from));

    tween_to(&m->stars_shown, time, (float)m->stars, 0, length, EASE_OUT_QUINT);
  }
}

/* ========================================================================== */
/* tooltips.                                                                  */
/* ========================================================================== */

// what the pointer can rest on for a tooltip: HIT_NONE for none.
static int32_t tip_target(const mod_select *m, int32_t over) {
  switch (kind_of(over)) {
    case KIND_MOD:
    case KIND_PRESET:
    case KIND_REVERT:
    case KIND_RANKING:
      return over;

    case KIND_CUSTOMISE:
      return m->enabled ? HIT_NONE : over;

    case KIND_CONTROL: {
      const control *k = &m->controls[index_of(over)];
      aoku_setting_kind kind = aoku_mod_infos[k->mod].settings[k->setting].kind;

      return kind == AOKU_SETTING_TOGGLE || kind == AOKU_SETTING_CHOICE ||
                 kind == AOKU_SETTING_NUMBER
               ? HIT_NONE
               : over;
    }

    default:
      return HIT_NONE;
  }
}

// lazer's TooltipContainer: shown once the pointer stayed 220 ms within 20
// of where it stopped, and going 150 ms after it left.
static void follow_tooltip(mod_select *m, double time) {
  int32_t target = m->pressed == HIT_NONE ? tip_target(m, m->over) : HIT_NONE;

  if (target != m->tip_of) {
    m->tip_of = target;
    m->tip_since = time;
    m->tip_still = m->pointer;

    if (m->tip_shown && target == HIT_NONE) {
      m->tip_shown = false;
      tween_to(&m->tip_alpha, time, 0, 150, 300, EASE_OUT_QUINT);
    }
    else if (m->tip_shown) {
      m->tip_last = target;
    }
  }

  if (target == HIT_NONE || m->tip_shown) {
    return;
  }

  float dx = (m->pointer.x - m->tip_still.x) / m->v.u;
  float dy = (m->pointer.y - m->tip_still.y) / m->v.u;

  if (dx * dx + dy * dy > 20 * 20) {
    m->tip_still = m->pointer;
    m->tip_since = time;
  }

  if (time - m->tip_since >= 220) {
    bool custom = kind_of(target) == KIND_MOD || kind_of(target) == KIND_PRESET;

    m->tip_shown = true;
    m->tip_last = target;
    tween_to(&m->tip_alpha, time, 1, 0, custom ? 200 : 300, EASE_OUT_QUINT);
  }
}

// where a tooltip `w` by `h` goes: under and right of the pointer, above it
// when there is no room under.
static aoku_vec2 tip_place(const mod_select *m, float w, float h) {
  const view *v = &m->v;
  float radius = 14;
  float cx = (m->pointer.x - v->ox) / v->u;
  float cy = (m->pointer.y - v->top) / v->u;
  float x = fminf(cx + radius * 0.7071f, v->sw - w - 5);
  float ddx = fmaxf(0, x - cx);
  float ddy = sqrtf(fmaxf(0, radius * radius - ddx * ddx));
  float y = cy + radius * 0.7071f > v->sh - h - 5 ? cy - ddy - h : cy + ddy;

  return (aoku_vec2){x, y};
}

static void text_tip(mod_select *m, const char *text, float alpha) {
  const view *v = &m->v;
  uint32_t starts[WRAP];
  uint32_t lines = wrap(m, text, 500, 16, 400, FONT_TORUS, starts);
  float w = 0;
  char part[512];

  for (uint32_t i = 0; i < lines; i++) {
    size_t end = i + 1 < lines ? starts[i + 1] : strlen(text);

    snprintf(part, sizeof part, "%.*s", (int)(end - starts[i]),
             text + starts[i]);
    w = fmaxf(w, measure(m, part, 16, 400, FONT_TORUS));
  }

  float h = 16 * (float)lines + 10;
  aoku_vec2 at = tip_place(m, w + 10, h);

  civue_dl_shadow(&m->c->list, box(v, at.x, at.y, at.x + w + 10, at.y + h),
                  5 * v->u, 5 * v->u, ink(BLACK, 1, 0.25f * alpha));
  civue_dl_fill(&m->c->list, box(v, at.x, at.y, at.x + w + 10, at.y + h),
                5 * v->u, hex(GRAY3, 1, 0.9f * alpha));
  say_wrapped(m, text, at.x + 5, at.y + 5, 500, 16, 16, 400, FONT_TORUS,
              ink(WHITE, 1, alpha));
}

// IncompatibilityDisplayingTooltip: what the mod does, and what it cannot
// be on with.
static void mod_tip(mod_select *m, aoku_mod mod, float alpha) {
  const view *v = &m->v;
  const aoku_mod_info *info = &aoku_mod_infos[mod];
  aoku_mods others;

  aoku_mods_init(&others);
  others.on = info->incompatible & ~AOKU_MOD_BIT(mod);

  const char *line =
    others.on ? "Incompatible with:" : "Compatible with all mods";
  float w = fmaxf(measure(m, info->description, 16, 400, FONT_TORUS),
                  measure(m, line, 16, 400, FONT_TORUS));
  float shown =
    others.on
      ? mod_display_draw(m, &others, (aoku_vec2){}, v->u * 0.7f, 1, 0) / v->u
      : 0;
  float icons = others.on ? 80 * 0.6f * 0.7f : 0;

  w = fmaxf(w, shown) + 20;

  float h = 5 + 16 + 5 + 16 + icons + 5;
  aoku_vec2 at = tip_place(m, w, h);

  civue_dl_fill(&m->c->list, box(v, at.x, at.y, at.x + w, at.y + h), 5 * v->u,
                hex(BACKGROUND6, 1, alpha));
  say(m, info->description, at.x + 10, at.y + 5, 16, 400, FONT_TORUS,
      hex(CONTENT1, 1, alpha), 0);
  say(m, line, at.x + 10, at.y + 26, 16, 400, FONT_TORUS,
      hex(CONTENT2, 1, alpha), 0);

  if (others.on) {
    mod_display_draw(m, &others,
                     (aoku_vec2){px(v, at.x + 10), py(v, at.y + 42)},
                     v->u * 0.7f, 1, alpha);
  }
}

// ModPresetTooltip: its description, and a row for each of its mods.
static void preset_tip(mod_select *m, uint32_t i, float alpha) {
  const view *v = &m->v;
  const library_preset *p = &m->l->presets[i];
  aoku_mods mods = preset_mods(m, i);
  aoku_mod list[AOKU_MOD_COUNT];
  uint32_t count = ordered(&mods, list);
  bool described = p->description && p->description[0];
  uint32_t starts[WRAP];
  float text = described ? 16 * (float)wrap(m, p->description, 230, 16, 400,
                                            FONT_TORUS, starts) +
                             5
                         : 0;
  float h = 10 + text;

  for (uint32_t k = 0; k < count; k++) {
    h += (h > 10 ? 7 : 0) + preset_row(m, &mods, list[k], 0, 0, 0, 0, false);
  }

  h += 10;

  aoku_vec2 at = tip_place(m, 250, h);
  float y = at.y + 10;

  civue_dl_fill(&m->c->list, box(v, at.x, at.y, at.x + 250, at.y + h), 7 * v->u,
                hex(BACKGROUND6, 1, alpha));

  if (described) {
    say_wrapped(m, p->description, at.x + 10, y, 230, 16, 16, 400, FONT_TORUS,
                hex(CONTENT1, 1, alpha));
    y += text;
  }

  for (uint32_t k = 0; k < count; k++) {
    y += (y > at.y + 10 ? 7 : 0);
    y += preset_row(m, &mods, list[k], at.x + 10, y, 230, alpha, true);
  }
}

static void draw_tooltip(mod_select *m, double time) {
  float alpha = tween_at(&m->tip_alpha, time);
  int32_t id = m->tip_last;
  char text[128];

  if (alpha <= 0 || id == HIT_NONE) {
    return;
  }

  switch (kind_of(id)) {
    case KIND_MOD:
      mod_tip(m, (aoku_mod)index_of(id), alpha);
      break;

    case KIND_PRESET:
      if ((uint32_t)index_of(id) < m->npresets) {
        preset_tip(m, (uint32_t)index_of(id), alpha);
      }

      break;

    case KIND_REVERT:
      text_tip(m, "revert to default", alpha);
      break;

    case KIND_RANKING:
      text_tip(
        m, index_of(id) ? "Score Multiplier" : RANKED_TIPS[m->ranked ? 0 : 1],
        alpha);
      break;

    case KIND_CUSTOMISE:
      text_tip(m, "No mod selected which can be customised.", alpha);
      break;

    case KIND_CONTROL:
      if ((uint32_t)index_of(id) < m->ncontrols) {
        slider_tip(m, &m->controls[index_of(id)], text, sizeof text);
        text_tip(m, text, alpha);
      }

      break;

    default:
      break;
  }
}

/* ========================================================================== */
/* every frame.                                                               */
/* ========================================================================== */

static void place(mod_select *m, const mod_select_place *at) {
  float u = at->unit > 0 ? at->unit : 1;

  m->v = (view){
    .u = u,
    .top = at->top,
    .sw = (float)m->c->width / u,
    .sh = ((float)m->c->height - at->top) / u,
  };
}

// the top of the search and of the customisation panel, and the bottom of
// what they have.
static float above_top(const mod_select *m, double time) {
  return HEADER + tween_at(&m->above_y, time);
}

static float above_bottom(const mod_select *m, double time) {
  return m->v.sh - FOOTER - PADDING - (m->stacked ? 75 : 15) +
         tween_at(&m->above_y, time);
}

// lazer's ModSelectOverlay.preselectMod: the first visible mod named as
// searched, or else the first visible one.
static void preselect(mod_select *m) {
  int32_t first = -1;

  m->preselected = -1;

  if (!m->search.text[0]) {
    return;
  }

  for (uint32_t c = 1; c < COLUMNS; c++) {
    aoku_mod shown[AOKU_MOD_COUNT];
    uint32_t count = visible_mods(m, c, shown);

    for (uint32_t i = 0; i < count; i++) {
      const aoku_mod_info *info = &aoku_mod_infos[shown[i]];

      if (first < 0) {
        first = shown[i];
      }

      if (!strcasecmp(info->acronym, m->search.text) ||
          !strcasecmp(info->name, m->search.text)) {
        m->preselected = shown[i];
        return;
      }
    }
  }

  m->preselected = first;
}

static void search_focus(mod_select *m, bool focused, double time) {
  m->search_focused = focused;
  m->search.since = time;

  if (focused) {
    m->focused_field = -1;
    m->typing = -1;
    preselect(m);
  }
  else {
    m->preselected = -1;
  }
}

static bool plays_hover(const mod_select *m, int32_t id) {
  switch (kind_of(id)) {
    case KIND_MOD:
    case KIND_PRESET:
    case KIND_ADD:
    case KIND_CLOSE:
    case KIND_CONTROL:
    case KIND_REVERT:
    case KIND_DROP_ITEM:
    case KIND_MENU_ITEM:
      return true;

    case KIND_CUSTOMISE:
      return m->enabled;

    case KIND_DESELECT:
      return m->deselect_enabled.to > 0;

    case KIND_POPOVER_BUTTON:
      return index_of(id) ? !blank(m->name.text) : can_use_current(m);

    default:
      return false;
  }
}

static void hover_to(mod_select *m, int32_t id, bool in, double time) {
  float to = in ? 1 : 0;
  int32_t i = index_of(id);

  switch (kind_of(id)) {
    case KIND_MOD:
      tween_to(&m->panels[i].hover, time, to, 0, 150, EASE_OUT_QUINT);
      break;

    case KIND_PRESET:
      if ((uint32_t)i < m->npresets) {
        tween_to(&m->presets[i].hover, time, to, 0, 150, EASE_OUT_QUINT);
      }

      break;

    case KIND_ADD:
      tween_to(&m->add_hover, time, to, 0, 150, EASE_OUT_QUINT);
      break;

    case KIND_CLOSE:
      tween_to(&m->close_hover, time, to, 0, 200, EASE_OUT_QUINT);
      break;

    case KIND_CUSTOMISE:
      if (in && !m->enabled) {
        break;
      }

      tween_to(&m->custom_hover, time, to, 0, 200, EASE_OUT_QUINT);

      // the header opens the panel once the pointer is on it.
      if (in && m->state == COLLAPSED) {
        custom_to(m, EXPANDED, time);
      }

      break;

    case KIND_CONTROL:
      if ((uint32_t)i < m->ncontrols) {
        control *k = &m->controls[i];

        tween_to(&k->hover, time, to, 0, 200, EASE_OUT_QUINT);

        if (in) {
          tween_to(&k->glow, time, 1, 0, 40, EASE_OUT_QUINT);
        }
        else if (m->dragging != i) {
          tween_to(&k->glow, time, 0, 0, 800, EASE_OUT_QUINT);
        }
      }

      break;

    case KIND_REVERT:
      if ((uint32_t)i < m->ncontrols) {
        tween_to(&m->controls[i].revert_hover, time, to, 0, 300,
                 EASE_OUT_QUINT);
      }

      break;

    case KIND_DROP_ITEM:
      if ((uint32_t)i / 32 < m->ncontrols) {
        control *k = &m->controls[i / 32];

        if (in) {
          k->item = i % 32;
          tween_set(&k->item_hover, 0);
          tween_to(&k->item_hover, time, 1, 0, 200, EASE_OUT_QUINT);
        }
        else if (k->item == i % 32) {
          k->item = -1;
        }
      }

      break;

    case KIND_POPOVER_BUTTON:
      tween_to(&m->button_hover[i & 1], time, to, 0, 150, EASE_OUT_QUINT);
      break;

    case KIND_MENU_ITEM:
      if (in) {
        m->menu_over = i;
      }
      else if (m->menu_over == i) {
        m->menu_over = -1;
      }

      tween_to(&m->menu_bold[i & 1], time, to, 0, 80, EASE_OUT_QUINT);
      break;

    case KIND_DESELECT:
      tween_to(&m->deselect_hover, time, to, 0, 150, EASE_OUT_QUINT);
      break;

    case KIND_ATTRIBUTES:
      m->attributes_hovered = in;
      break;

    default:
      break;
  }
}

// what the pointer is on, from where things were last drawn.
static void follow_hover(mod_select *m, double time) {
  int32_t over = hit_at(m, m->pointer);

  // what is pressed keeps it until it lets go.
  if (m->pressed != HIT_NONE && over != m->pressed &&
      (m->dragging >= 0 || m->dragging_columns || m->dragging_column)) {
    over = HIT_NONE;
  }

  if (over != m->over) {
    if (m->over != HIT_NONE) {
      hover_to(m, m->over, false, time);
    }

    if (over != HIT_NONE) {
      hover_to(m, over, true, time);

      if (plays_hover(m, over)) {
        hover_sound(m, time);
      }
    }

    m->over = over;
  }

  int32_t kind = kind_of(over);
  bool panel = kind == KIND_COLUMN || kind == KIND_MOD || kind == KIND_PRESET ||
               kind == KIND_ADD;

  for (uint32_t c = 0; c < COLUMNS; c++) {
    const hit *h = hit_of(m, HIT(KIND_COLUMN, c));

    m->columns[c].hovered = panel && h && inside(h, m->pointer);
  }
}

static void tick(mod_select *m, double time) {
  double dt = m->drawn > 0 ? fmin(fmax(time - m->drawn, 0), 100) : 0;

  m->drawn = time;

  if (m->l && m->l->npresets != m->npresets) {
    sync_presets(m, time);
  }

  run_pending(m, false, time);

  // AddPresetButton goes off with the last mod, and its popover with it.
  if (m->popover == POPOVER_ADD && !m->mods.on) {
    popover_hide(m, time);
  }

  if (m->popover_closing && tween_at(&m->popover_alpha, time) <= 0) {
    m->popover = POPOVER_NONE;
    m->popover_closing = false;
  }

  float content = lay_columns(m, time);
  float most = fmaxf(content - m->v.sw, 0);

  m->column_most = most;

  // lazer starts the columns scrolled to their end, and brings them back.
  if (!m->scrolled_once) {
    m->scrolled_once = true;
    m->column_scroll = most;
    m->column_scroll_to = 0;
  }

  if (m->dragging_columns) {
    m->column_scroll = m->column_scroll_to;
  }

  scroll_step(&m->column_motion, &m->column_scroll, &m->column_scroll_to, most,
              m->dragging_columns, (float)dt);

  for (uint32_t c = 0; c < COLUMNS; c++) {
    column *col = &m->columns[c];
    bool dragged = m->dragging_column && m->dragged_column == c;

    if (dragged) {
      col->scroll = col->scroll_to;
    }

    scroll_step(&col->motion, &col->scroll, &col->scroll_to,
                fmaxf(col->extent - col->room, 0), dragged, (float)dt);
  }

  scroll_step(&m->custom_motion, &m->custom_scroll, &m->custom_scroll_to,
              m->custom_most, false, (float)dt);
  scroll_step(&m->saveable_motion, &m->saveable_scroll, &m->saveable_scroll_to,
              fmaxf(0, m->saveable_extent - 86),
              m->held_moved && m->held == HELD_SAVEABLE, (float)dt);

  if (m->dropped >= 0) {
    control *k = &m->controls[m->dropped];

    scroll_step(&k->motion, &k->scroll, &k->scroll_to, drop_extent(k),
                m->held_moved && m->held == HELD_DROP, (float)dt);
  }

  // the columns are heard as they come in.
  while (m->pops_done < m->npops && time >= m->pops[m->pops_done]) {
    m->last_volume = m->pop_volume[m->pops_done];
    m->last_balance = m->pop_balance[m->pops_done];
    m->sounds |= MOD_SELECT_SOUND_COLUMN;
    m->pops_done++;
  }

  tween_toward(&m->search.placeholder, time, m->search.text[0] ? 0 : 1, 250,
               EASE_OUT_QUINT);

  // the open panel closes once the pointer stayed away from it.
  if (m->state == EXPANDED) {
    float x = custom_x(m);
    float top = above_top(m, time);
    float height = tween_at(&m->custom_height, time);
    float cx = (m->pointer.x - m->v.ox) / m->v.u;
    float cy = (m->pointer.y - m->v.top) / m->v.u;
    bool near = cx >= x - 40 && cx < x + CUSTOMISE + 40 && cy >= top - 40 &&
                cy < top + height + 40;

    if (near || m->dragging >= 0) {
      m->outside = false;
    }
    else if (!m->outside) {
      m->outside = true;
      m->outside_since = time;
    }
    else if (time - m->outside_since >= 180) {
      custom_to(m, COLLAPSED, time);
    }
  }

  follow_attributes(m, time);
  tween_toward(&m->attributes_right, time,
               m->collapsed && !m->attributes_hovered ? 0 : 1, 250,
               EASE_OUT_QUINT);
  tween_toward(&m->deselect_enabled, time, m->mods.on & ~system_mods() ? 1 : 0,
               150, EASE_OUT_QUINT);
}

void mod_select_draw(mod_select *m, const mod_select_place *at, double time) {
  place(m, at);
  follow_hover(m, time);
  tick(m, time);
  m->nhits = 0;

  float presence = tween_at(&m->presence, time);

  if (presence <= 0) {
    return;
  }

  const view *v = &m->v;

  civue_dl_fill(&m->c->list, box(v, 0, 0, v->sw, v->sh), 0,
                hex(BACKGROUND6, 1, 0.75f * presence));

  if (m->shown) {
    add_hit(m, HIT(KIND_BACKDROP, 0), box(v, 0, 0, v->sw, v->sh - FOOTER), 0);
  }

  lanes l = lanes_of(m);

  for (uint32_t c = 0; c < COLUMNS; c++) {
    draw_column(m, c, &l, presence, time);
  }

  float above = presence * tween_at(&m->above_alpha, time);

  if (above > 0) {
    draw_search(m, above_top(m, time), above, time);
    draw_customise(m, above_top(m, time), above_bottom(m, time), above, time);
  }

  draw_header(m, presence, time);
  draw_popover(m, time);
  draw_menu(m, time);
}

void mod_select_draw_footer(mod_select *m, const mod_select_place *at, float x,
                            double time) {
  place(m, at);

  const view *v = &m->v;
  float alpha = tween_at(&m->footer_alpha, time);
  float fy = tween_at(&m->footer_y, time);
  float x1 = v->sw - EDGE;
  float bottom = v->sh - EDGE + fy;

  // ModSelectFooterContent: stacked once the deselect button would reach
  // where the attributes generally are.
  m->stacked = x + 20 + 200 > x1 - 620;

  if (m->shown && alpha >= 1) {
    m->collapsed = m->stacked;
  }

  if (alpha > 0) {
    sheared_button(
      m, HIT(KIND_DESELECT, 0), x + 20, bottom - BUTTON, 200, "Deselect All",
      (button_look){BACKGROUND3, BACKGROUND1, CONTENT1},
      m->deselect_enabled.to > 0, tween_at(&m->deselect_hover, time),
      tween_at(&m->deselect_squeeze, time), tween_at(&m->deselect_flash, time),
      alpha);

    float rx = x1 - 160;
    float width = attributes_width(m, time);

    draw_ranking(m, rx, bottom - BUTTON, alpha, time);

    if (m->has_map) {
      if (m->stacked) {
        draw_attributes(m, x1 - width, bottom - BUTTON - 10 - BUTTON, alpha,
                        time);
      }
      else {
        draw_attributes(m, rx - 30 - width, bottom - BUTTON, alpha, time);
      }
    }
  }

  follow_tooltip(m, time);
  draw_tooltip(m, time);
}

/* ========================================================================== */
/* input.                                                                     */
/* ========================================================================== */

static void squeeze(tween *t, bool down, double time) {
  if (down) {
    tween_to(t, time, 0.9f, 0, 2000, EASE_OUT_QUINT);
  }
  else {
    tween_to(t, time, 1, 0, 1000, EASE_OUT_ELASTIC);
  }
}

// the x of the slider of a control, from its left to its right.
static void slider_span(const mod_select *m, float *x0, float *x1) {
  *x0 = custom_x(m) + 7 + 27;
  *x1 = custom_x(m) + CUSTOMISE - MARGINS;
}

static void slide(mod_select *m, uint32_t i, double time) {
  control *k = &m->controls[i];
  const aoku_setting *s = &aoku_mod_infos[k->mod].settings[k->setting];
  double lo = setting_min(m, s);
  double hi = setting_max(m, s);
  float x0;
  float x1;

  slider_span(m, &x0, &x1);

  float at = (m->pointer.x - m->v.ox) / m->v.u;
  float norm = clampf((at - x0 - 25) / (x1 - x0 - 50), 0, 1);
  double before = m->mods.values[k->mod][k->setting];

  set_setting(m, k, lo + norm * (hi - lo), time);

  double after = m->mods.values[k->mod][k->setting];

  // OsuSliderBar ticks once in 30 ms as the value moves.
  if (after != before && after != k->ticked_value && time - k->ticked > 30) {
    m->sounds |= MOD_SELECT_SOUND_NOTCH;
    k->ticked = time;
    k->ticked_value = after;
  }
}

static float menu_height(const aoku_setting *s) {
  return fminf(100, 10 + 20 * (float)s->nchoices);
}

static void dropdown(mod_select *m, int32_t i, bool open, double time) {
  if (i < 0 || (uint32_t)i >= m->ncontrols) {
    return;
  }

  control *k = &m->controls[i];
  const aoku_setting *s = &aoku_mod_infos[k->mod].settings[k->setting];

  if (k->open == open) {
    return;
  }

  k->open = open;
  m->dropped = open ? i : -1;
  k->scroll = k->scroll_to = 0;
  tween_to(&k->menu, time, open ? menu_height(s) : 0, 0, 300, EASE_OUT_QUINT);
  tween_to(&k->chevron, time, open ? -1 : 1, 0, 300, EASE_OUT_QUINT);
  m->sounds |=
    open ? MOD_SELECT_SOUND_DROPDOWN_OPEN : MOD_SELECT_SOUND_DROPDOWN_CLOSE;
}

// the number typed in a box is its setting, none while it is empty.
static void typed(mod_select *m, uint32_t i, double time) {
  control *k = &m->controls[i];

  set_setting(m, k, k->typed.text[0] ? strtod(k->typed.text, nullptr) : NAN,
              time);
}

static void stop_typing(mod_select *m) {
  if (m->typing >= 0 && (uint32_t)m->typing < m->ncontrols) {
    control *k = &m->controls[m->typing];
    double v = m->mods.values[k->mod][k->setting];

    // what it took, held within its limits.
    if (isnan(v)) {
      k->typed.text[0] = 0;
    }
    else {
      snprintf(k->typed.text, sizeof k->typed.text, "%.0f", v);
    }

    k->typed.caret = k->typed.anchor = (uint32_t)strlen(k->typed.text);
  }

  m->typing = -1;
}

// a byte of `f` the pointer is closest to, its text starting at `x`.
static uint32_t caret_at(mod_select *m, const field *f, float x, float size,
                         float weight) {
  float at = (m->pointer.x - m->v.ox) / m->v.u - x;
  uint32_t best = 0;
  float closest = INFINITY;
  char part[TEXT];
  size_t len = strlen(f->text);

  for (uint32_t i = 0; i <= len; i++) {
    if (i < len && ((uint8_t)f->text[i] & 0xc0) == 0x80) {
      continue;
    }

    snprintf(part, sizeof part, "%.*s", (int)i, f->text);

    float d = fabsf(measure(m, part, size, weight, FONT_TORUS) - at);

    if (d < closest) {
      closest = d;
      best = i;
    }
  }

  return best;
}

static void hide(mod_select *m, double time) {
  mod_select_show(m, false, time);
  request(m, MOD_SELECT_CLOSED, 0, 0);
}

static bool in_columns(int32_t id) {
  int32_t kind = kind_of(id);

  return kind == KIND_BACKDROP || kind == KIND_COLUMN || kind == KIND_MOD ||
         kind == KIND_PRESET || kind == KIND_ADD;
}

static int32_t column_under(const mod_select *m) {
  for (uint32_t c = 0; c < COLUMNS; c++) {
    const hit *h = hit_of(m, HIT(KIND_COLUMN, c));

    if (h && inside(h, m->pointer)) {
      return (int32_t)c;
    }
  }

  return -1;
}

static void press(mod_select *m, double time) {
  int32_t id = m->over;
  int32_t kind = kind_of(id);
  int32_t i = index_of(id);

  m->pressed = id;
  m->down_at = m->pointer;

  // lazer's scrolls stop where they are when pressed.
  if (in_columns(id)) {
    int32_t c = column_under(m);

    scroll_grab(&m->column_motion, m->column_scroll, &m->column_scroll_to,
                m->pointer.x / m->v.u, time);

    if (c >= 0) {
      column *col = &m->columns[c];

      scroll_grab(&col->motion, col->scroll, &col->scroll_to,
                  m->pointer.y / m->v.u, time);
    }
  }

  m->down_scroll = m->column_scroll_to;
  m->dragging_columns = m->dragging_column = false;
  m->held = HELD_NONE;
  m->held_moved = false;

  if (kind == KIND_DROP_ITEM && i / 32 == m->dropped) {
    control *k = &m->controls[m->dropped];

    m->held = HELD_DROP;
    m->down_scroll = k->scroll;
    scroll_grab(&k->motion, k->scroll, &k->scroll_to, m->pointer.y / m->v.u,
                time);
  }
  else if (id == HIT(KIND_POPOVER, 1)) {
    m->held = HELD_SAVEABLE;
    m->down_scroll = m->saveable_scroll;
    scroll_grab(&m->saveable_motion, m->saveable_scroll, &m->saveable_scroll_to,
                m->pointer.y / m->v.u, time);
  }

  // what is open closes when pressed away from, and lets the press through.
  if (m->popover != POPOVER_NONE && kind != KIND_POPOVER &&
      kind != KIND_FIELD && kind != KIND_POPOVER_BUTTON) {
    popover_hide(m, time);
  }

  if (m->menu && kind != KIND_MENU && kind != KIND_MENU_ITEM) {
    menu_close(m, time);
  }

  if (m->dropped >= 0 && !(kind == KIND_DROP_ITEM && i / 32 == m->dropped) &&
      !(kind == KIND_CONTROL && i == m->dropped)) {
    dropdown(m, m->dropped, false, time);
  }

  if (m->typing >= 0 && !(kind == KIND_CONTROL && i == m->typing)) {
    stop_typing(m);
  }

  if (m->focused_field >= 0 && kind != KIND_FIELD) {
    m->focused_field = -1;
  }

  switch (kind) {
    case KIND_MOD:
      m->panels[i].down = true;
      restyle(m, time);
      break;

    case KIND_PRESET:
      if ((uint32_t)i < m->npresets) {
        m->presets[i].down = true;
        restyle(m, time);
      }

      break;

    case KIND_CLOSE:
      tween_to(&m->close_squeeze, time, 0.75f, 0, 2000, EASE_OUT_QUINT);
      break;

    case KIND_SEARCH:
      search_focus(m, true, time);
      break;

    case KIND_DESELECT:
      squeeze(&m->deselect_squeeze, true, time);
      break;

    case KIND_POPOVER_BUTTON:
      squeeze(&m->button_squeeze[i & 1], true, time);
      break;

    case KIND_FIELD: {
      field *f = i ? &m->description : &m->name;
      float lx = m->popover_body.x + 20 + 15 +
                 measure(m, i ? "Description" : "Name", 16, 700, FONT_TORUS) +
                 20 + 10;

      m->focused_field = i;
      f->caret = f->anchor = caret_at(m, f, lx, 20, 500);
      f->since = time;
      break;
    }

    case KIND_CONTROL: {
      control *k = &m->controls[i];
      const aoku_setting *s = &aoku_mod_infos[k->mod].settings[k->setting];

      switch (s->kind) {
        case AOKU_SETTING_TOGGLE:
          break;

        case AOKU_SETTING_CHOICE:
          // only its header opens it.
          if ((m->pointer.y - m->v.top) / m->v.u < k->y + 21 + 40) {
            dropdown(m, i, !k->open, time);
          }

          break;

        case AOKU_SETTING_NUMBER:
          m->typing = i;
          m->search_focused = false;
          k->typed.since = time;
          k->typed.caret = k->typed.anchor = (uint32_t)strlen(k->typed.text);
          break;

        default:
          m->dragging = i;
          tween_to(&k->glow, time, 1, 0, 40, EASE_OUT_QUINT);
          slide(m, (uint32_t)i, time);
          break;
      }

      break;
    }

    default:
      break;
  }
}

static void click(mod_select *m, int32_t id, double time) {
  int32_t i = index_of(id);

  switch (kind_of(id)) {
    // ShearedOverlayContainer: what is pressed but handles nothing hides it.
    case KIND_BACKDROP:
    case KIND_HEADER:
      hide(m, time);
      break;

    case KIND_CLOSE:
      m->sounds |= MOD_SELECT_SOUND_SELECT;
      hide(m, time);
      break;

    // ColumnDimContainer: brought into view, and the search lets go.
    case KIND_COLUMN: {
      column *col = &m->columns[i];

      if (!col->active) {
        float content = 70 + 70;

        for (uint32_t c = 0; c < COLUMNS; c++) {
          content += m->columns[c].filtered ? 0 : m->columns[c].width + 10;
        }

        scroll_into_view(m, (uint32_t)i, content);
      }

      search_focus(m, false, time);
      break;
    }

    case KIND_MOD:
      toggle(m, (aoku_mod)i, !is_on(m, (aoku_mod)i), true, time);
      break;

    case KIND_PRESET:
      if ((uint32_t)i < m->npresets) {
        preset_toggle(m, (uint32_t)i, time);
      }

      break;

    // AddPresetButton: toggled on, its popover shows.
    case KIND_ADD:
      if (m->mods.on) {
        popover_show(m, POPOVER_ADD, 0, time);
      }

      break;

    case KIND_BLOCK:
      custom_to(m, COLLAPSED, time);
      break;

    case KIND_CONTROL: {
      control *k = &m->controls[i];
      const aoku_setting *s = &aoku_mod_infos[k->mod].settings[k->setting];

      if (s->kind == AOKU_SETTING_TOGGLE) {
        bool on = m->mods.values[k->mod][k->setting] == 0;

        set_setting(m, k, on ? 1 : 0, time);
        tween_to(&k->nub, time, on ? 1 : 0, 0, 200, EASE_OUT_ELASTIC_HALF);
        m->sounds |=
          on ? MOD_SELECT_SOUND_CHECK_ON : MOD_SELECT_SOUND_CHECK_OFF;
      }

      break;
    }

    case KIND_REVERT:
      if ((uint32_t)i < m->ncontrols) {
        control *k = &m->controls[i];

        reset_setting(m, k, time);
        tween_to(&k->nub, time, m->mods.values[k->mod][k->setting] != 0, 0, 200,
                 EASE_OUT_ELASTIC_HALF);

        if (aoku_mod_infos[k->mod].settings[k->setting].kind ==
            AOKU_SETTING_NUMBER) {
          stop_typing(m);
          m->typing = -1;
          snprintf(k->typed.text, sizeof k->typed.text, "%s",
                   isnan(m->mods.values[k->mod][k->setting]) ? "" : "0");
        }

        m->sounds |= MOD_SELECT_SOUND_SELECT;
      }

      break;

    case KIND_DROP_ITEM:
      if ((uint32_t)i / 32 < m->ncontrols) {
        set_setting(m, &m->controls[i / 32], i % 32, time);
        m->sounds |= MOD_SELECT_SOUND_SELECT;
        dropdown(m, i / 32, false, time);
      }

      break;

    case KIND_POPOVER_BUTTON:
      if (i == 0) {
        if (!can_use_current(m)) {
          m->sounds |= MOD_SELECT_SOUND_DISABLED;
          break;
        }

        m->saveable = without_system(m);
        m->saveable_scroll = m->saveable_scroll_to = 0;
      }
      else if (blank(m->name.text)) {
        m->sounds |= MOD_SELECT_SOUND_DISABLED;
        break;
      }

      m->sounds |= MOD_SELECT_SOUND_SELECT;
      flash(&m->button_flash[i & 1], time, 800);

      if (i == 1) {
        popover_confirm(m, time);
      }

      break;

    case KIND_MENU_ITEM:
      m->sounds |= MOD_SELECT_SOUND_SELECT;
      menu_close(m, time);

      if (i == 0) {
        popover_show(m, POPOVER_EDIT, m->menu_preset, time);
      }
      else {
        request(m, MOD_SELECT_DELETE, m->menu_preset, 0);
      }

      break;

    case KIND_DESELECT:
      if (!(m->mods.on & ~system_mods())) {
        m->sounds |= MOD_SELECT_SOUND_DISABLED;
        break;
      }

      m->sounds |= MOD_SELECT_SOUND_SELECT;
      flash(&m->deselect_flash, time, 800);
      deselect_all(m, time);
      break;

    default:
      break;
  }
}

static void release(mod_select *m, double time) {
  int32_t id = m->pressed;
  bool dragged = m->dragging_columns || m->dragging_column || m->held_moved;

  if (m->held_moved && m->held == HELD_DROP && m->dropped >= 0) {
    control *k = &m->controls[m->dropped];

    scroll_fling(&k->motion, k->scroll, &k->scroll_to, drop_extent(k), time);
  }
  else if (m->held_moved && m->held == HELD_SAVEABLE) {
    scroll_fling(&m->saveable_motion, m->saveable_scroll,
                 &m->saveable_scroll_to, fmaxf(0, m->saveable_extent - 86),
                 time);
  }

  m->held = HELD_NONE;
  m->held_moved = false;

  m->pressed = HIT_NONE;

  for (uint8_t mod = 0; mod < AOKU_MOD_COUNT; mod++) {
    m->panels[mod].down = false;
  }

  for (uint32_t i = 0; i < m->npresets; i++) {
    m->presets[i].down = false;
  }

  restyle(m, time);

  switch (kind_of(id)) {
    case KIND_CLOSE:
      tween_to(&m->close_squeeze, time, 1, 0, 1000, EASE_OUT_ELASTIC);
      break;

    case KIND_DESELECT:
      squeeze(&m->deselect_squeeze, false, time);
      break;

    case KIND_POPOVER_BUTTON:
      squeeze(&m->button_squeeze[index_of(id) & 1], false, time);
      break;

    default:
      break;
  }

  if (m->dragging >= 0) {
    int32_t was = m->dragging;

    m->dragging = -1;

    if (m->over != HIT(KIND_CONTROL, was) && (uint32_t)was < m->ncontrols) {
      tween_to(&m->controls[was].glow, time, 0, 0, 800, EASE_OUT_QUINT);
    }

    return;
  }

  if (m->dragging_columns) {
    scroll_fling(&m->column_motion, m->column_scroll, &m->column_scroll_to,
                 m->column_most, time);
  }
  else if (m->dragging_column) {
    column *col = &m->columns[m->dragged_column];

    scroll_fling(&col->motion, col->scroll, &col->scroll_to,
                 fmaxf(col->extent - col->room, 0), time);
  }

  m->dragging_columns = m->dragging_column = false;

  if (!dragged && id != HIT_NONE && id == m->over) {
    click(m, id, time);
  }
}

static void drag_held(mod_select *m, float dx, float dy, double time) {
  if (!m->held_moved && dx * dx + dy * dy < 10 * 10) {
    return;
  }

  float to = m->down_scroll - dy / m->v.u;
  float y = m->pointer.y / m->v.u;

  m->held_moved = true;

  if (m->held == HELD_DROP && m->dropped >= 0) {
    control *k = &m->controls[m->dropped];

    scroll_follow(&k->motion, y, time);
    k->scroll = k->scroll_to = scroll_dragged(&k->motion, to, drop_extent(k));
  }
  else if (m->held == HELD_SAVEABLE) {
    scroll_follow(&m->saveable_motion, y, time);
    m->saveable_scroll = m->saveable_scroll_to = scroll_dragged(
      &m->saveable_motion, to, fmaxf(0, m->saveable_extent - 86));
  }
}

// a move with the left button held: what it is on is dragged once it went
// 10 pixels, along what scrolls that way.
static void drag(mod_select *m, double time) {
  if (m->dragging >= 0) {
    slide(m, (uint32_t)m->dragging, time);
    return;
  }

  float dx = m->pointer.x - m->down_at.x;
  float dy = m->pointer.y - m->down_at.y;

  if (m->held != HELD_NONE) {
    drag_held(m, dx, dy, time);
    return;
  }

  if (!m->dragging_columns && !m->dragging_column) {
    if (m->pressed == HIT_NONE || !in_columns(m->pressed) ||
        dx * dx + dy * dy < 10 * 10) {
      return;
    }

    int32_t c = column_under(m);

    if (fabsf(dx) > fabsf(dy) || c < 0) {
      m->dragging_columns = true;
    }
    else {
      m->dragging_column = true;
      m->dragged_column = (uint32_t)c;
      m->down_scroll = m->columns[c].scroll_to;
    }

    for (uint8_t mod = 0; mod < AOKU_MOD_COUNT; mod++) {
      m->panels[mod].down = false;
    }

    for (uint32_t i = 0; i < m->npresets; i++) {
      m->presets[i].down = false;
    }

    restyle(m, time);
  }

  if (m->dragging_columns) {
    float to = m->down_scroll - dx / m->v.u;

    scroll_follow(&m->column_motion, m->pointer.x / m->v.u, time);
    m->column_scroll_to = scroll_dragged(&m->column_motion, to, m->column_most);
  }
  else {
    column *col = &m->columns[m->dragged_column];
    float to = m->down_scroll - dy / m->v.u;

    scroll_follow(&col->motion, m->pointer.y / m->v.u, time);
    col->scroll_to =
      scroll_dragged(&col->motion, to, fmaxf(col->extent - col->room, 0));
  }
}

static void scroll(mod_select *m, const cirface_event *e) {
  float lines = scroll_lines(m->c, e->dy);
  int32_t kind = kind_of(m->over);
  int32_t i = index_of(m->over);

  // the open panel takes the wheel, its content scrolling.
  if (m->state != COLLAPSED) {
    if (kind == KIND_DROP_ITEM && (uint32_t)i / 32 < m->ncontrols) {
      control *k = &m->controls[i / 32];

      scroll_wheel(&k->motion, &k->scroll_to, drop_extent(k), lines,
                   e->precise);
    }
    else {
      scroll_wheel(&m->custom_motion, &m->custom_scroll_to, m->custom_most,
                   lines, e->precise);
    }

    return;
  }

  if (m->popover != POPOVER_NONE && kind == KIND_POPOVER) {
    scroll_wheel(&m->saveable_motion, &m->saveable_scroll_to,
                 fmaxf(0, m->saveable_extent - 86), lines, e->precise);
    return;
  }

  int32_t c = column_under(m);

  if (c >= 0 && fabsf(e->dy) >= fabsf(e->dx) &&
      (kind == KIND_COLUMN || kind == KIND_MOD || kind == KIND_PRESET ||
       kind == KIND_ADD)) {
    column *col = &m->columns[c];

    scroll_wheel(&col->motion, &col->scroll_to,
                 fmaxf(col->extent - col->room, 0), lines, e->precise);
    return;
  }

  // anywhere else, the columns go along.
  float along = fabsf(e->dx) > fabsf(e->dy) ? e->dx : e->dy;

  scroll_wheel(&m->column_motion, &m->column_scroll_to, m->column_most,
               scroll_lines(m->c, along), e->precise);
}

// lazer's hotkeys of a column: by place, or as stable had them.
static bool hotkey(mod_select *m, const cirface_event *e, double time) {
  bool shift = e->mods & CIRFACE_MOD_SHIFT;

  if (!m->classic) {
    for (uint32_t row = 0; row < countof(SEQUENTIAL); row++) {
      for (uint32_t i = 0; i < countof(SEQUENTIAL[row]); i++) {
        if (!SEQUENTIAL[row][i] || SEQUENTIAL[row][i] != e->key) {
          continue;
        }

        aoku_mod shown[AOKU_MOD_COUNT];
        uint32_t count = visible_mods(m, row + 1, shown);

        if (i < count) {
          toggle(m, shown[i], !is_on(m, shown[i]), false, time);
          return true;
        }
      }
    }

    return false;
  }

  for (uint32_t k = 0; k < countof(CLASSIC); k++) {
    if (CLASSIC[k].key != e->key) {
      continue;
    }

    aoku_mod matching[AOKU_MOD_COUNT];
    uint32_t count = 0;

    for (uint32_t c = 1; c < COLUMNS && !count; c++) {
      aoku_mod shown[AOKU_MOD_COUNT];
      uint32_t n = visible_mods(m, c, shown);

      for (uint32_t i = 0; i < n; i++) {
        if (CLASSIC[k].mods & AOKU_MOD_BIT(shown[i])) {
          matching[count++] = shown[i];
        }
      }
    }

    if (!count) {
      return false;
    }

    if (count == 1) {
      toggle(m, matching[0], !is_on(m, matching[0]), false, time);
      return true;
    }

    int32_t current = -1;

    for (uint32_t i = 0; i < count; i++) {
      if (is_on(m, matching[i])) {
        current = (int32_t)i;
      }
    }

    if (current < 0 && shift) {
      current = (int32_t)count;
    }

    int32_t next = shift ? current - 1 : current + 1;
    aoku_mods mods = m->mods;

    if (current >= 0 && current < (int32_t)count) {
      aoku_mod_toggle(&mods, matching[current], false);
    }

    if (next >= 0 && next < (int32_t)count) {
      aoku_mod_toggle(&mods, matching[next], true);
    }

    apply(m, &mods, time);
    return true;
  }

  return false;
}

static bool key_down(mod_select *m, const cirface_event *e, double time) {
  bool ctrl = e->mods & CIRFACE_MOD_CONTROL;
  bool alt = e->mods & CIRFACE_MOD_ALT;
  bool super = e->mods & CIRFACE_MOD_SUPER;
  bool select = e->key == CIRFACE_KEY_ENTER || e->key == CIRFACE_KEY_PAD_ENTER;

  if (e->key == CIRFACE_KEY_ESCAPE) {
    if (e->repeat) {
      return true;
    }

    if (m->popover != POPOVER_NONE && !m->popover_closing) {
      popover_hide(m, time);
    }
    else if (m->menu) {
      menu_close(m, time);
    }
    else if (m->dropped >= 0) {
      dropdown(m, m->dropped, false, time);
    }
    else if (m->typing >= 0) {
      stop_typing(m);
    }
    else if (m->search_focused && m->search.text[0]) {
      field_set(&m->search, "", time);
      m->sounds |= MOD_SELECT_SOUND_DELETE;
      preselect(m);
    }
    else if (m->state != COLLAPSED) {
      custom_to(m, COLLAPSED, time);
    }
    else {
      hide(m, time);
    }

    return true;
  }

  if (e->key == CIRFACE_KEY_F1) {
    if (!e->repeat) {
      hide(m, time);
    }

    return true;
  }

  if (ctrl && (e->key == CIRFACE_KEY_UP || e->key == CIRFACE_KEY_DOWN)) {
    mod_select_speed(m, e->key == CIRFACE_KEY_UP ? 1 : -1, time);
    return true;
  }

  // the fields of the popover keep the keys while they are typed in.
  if (m->popover != POPOVER_NONE && !m->popover_closing &&
      m->focused_field >= 0) {
    field *f = m->focused_field ? &m->description : &m->name;

    if (select) {
      if (!e->repeat) {
        click(m, HIT(KIND_POPOVER_BUTTON, 1), time);
      }

      return true;
    }

    if (e->key == CIRFACE_KEY_TAB) {
      m->focused_field = !m->focused_field;
      f = m->focused_field ? &m->description : &m->name;
      field_select_all(m, f, time);
      return true;
    }

    field_key(m, f, e, false, time);
    return true;
  }

  if (m->popover != POPOVER_NONE && !m->popover_closing && select) {
    if (!e->repeat) {
      click(m, HIT(KIND_POPOVER_BUTTON, 1), time);
    }

    return true;
  }

  if (m->typing >= 0 && (uint32_t)m->typing < m->ncontrols) {
    control *k = &m->controls[m->typing];

    if (select) {
      stop_typing(m);
      m->sounds |= MOD_SELECT_SOUND_CONFIRM;
      return true;
    }

    char before[TEXT];

    snprintf(before, sizeof before, "%s", k->typed.text);
    field_key(m, &k->typed, e, true, time);

    if (strcmp(before, k->typed.text)) {
      typed(m, (uint32_t)m->typing, time);
    }

    return true;
  }

  if (m->search_focused && !select && e->key != CIRFACE_KEY_TAB) {
    char before[TEXT];

    snprintf(before, sizeof before, "%s", m->search.text);

    if (field_key(m, &m->search, e, false, time)) {
      if (strcmp(before, m->search.text)) {
        preselect(m);
      }

      return true;
    }
  }

  if (select || (e->key == CIRFACE_KEY_SPACE && !m->search_focused)) {
    if (e->repeat) {
      return true;
    }

    // ModSelectOverlay: without a search it closes, as stable did.
    if (!m->search.text[0]) {
      hide(m, time);
    }
    else if (m->preselected >= 0) {
      toggle(m, (aoku_mod)m->preselected, !is_on(m, (aoku_mod)m->preselected),
             false, time);
      field_select_all(m, &m->search, time);
    }

    return true;
  }

  // the open panel keeps every other key.
  if (m->state != COLLAPSED) {
    return true;
  }

  if (e->key == CIRFACE_KEY_TAB) {
    if (!e->repeat) {
      search_focus(m, !m->search_focused, time);
    }

    return true;
  }

  if (e->key == CIRFACE_KEY_BACKSPACE && !m->search_focused) {
    if (!e->repeat) {
      click(m, HIT(KIND_DESELECT, 0), time);
    }

    return true;
  }

  if (ctrl || alt || super || e->repeat || m->search_focused) {
    return true;
  }

  for (uint32_t i = 0; i < countof(PRESET_KEYS); i++) {
    if (PRESET_KEYS[i] == e->key) {
      if (i < m->npresets) {
        preset_toggle(m, i, time);
      }

      return true;
    }
  }

  hotkey(m, e, time);
  return true;
}

bool mod_select_event(mod_select *m, const cirface_event *e,
                      const mod_select_place *at, double time) {
  if (!m->shown) {
    return false;
  }

  place(m, at);

  switch (e->kind) {
    case CIRFACE_EVENT_POINTER: {
      m->pointer = (aoku_vec2){e->x, e->y};

      if (m->pressed != HIT_NONE || m->dragging >= 0) {
        drag(m, time);
      }

      follow_hover(m, time);
      return m->over != HIT_NONE;
    }

    case CIRFACE_EVENT_BUTTON_DOWN:
      m->pointer = (aoku_vec2){e->x, e->y};
      follow_hover(m, time);

      if (m->over == HIT_NONE) {
        // what is open closes all the same.
        if (m->popover != POPOVER_NONE) {
          popover_hide(m, time);
        }

        menu_close(m, time);
        return false;
      }

      if (e->button == 1) {
        if (m->menu) {
          menu_close(m, time);
        }

        if (kind_of(m->over) == KIND_PRESET &&
            (uint32_t)index_of(m->over) < m->npresets) {
          aoku_vec2 p = {(e->x - m->v.ox) / m->v.u, (e->y - m->v.top) / m->v.u};

          popover_hide(m, time);
          menu_open(m, (uint32_t)index_of(m->over), p, time);
        }

        return true;
      }

      if (e->button == 0) {
        press(m, time);
      }

      return true;

    case CIRFACE_EVENT_BUTTON_UP:
      if (e->button != 0 || m->pressed == HIT_NONE) {
        bool ours = m->over != HIT_NONE || m->dragging >= 0;

        if (e->button == 0) {
          release(m, time);
        }

        return ours;
      }

      m->pointer = (aoku_vec2){e->x, e->y};
      follow_hover(m, time);
      release(m, time);
      return true;

    case CIRFACE_EVENT_SCROLL:
      if (m->over == HIT_NONE) {
        return false;
      }

      scroll(m, e);
      return true;

    case CIRFACE_EVENT_KEY_DOWN:
      m->shift = e->mods & CIRFACE_MOD_SHIFT;
      return key_down(m, e, time);

    case CIRFACE_EVENT_KEY_UP:
      m->shift = e->mods & CIRFACE_MOD_SHIFT;
      return true;

    default:
      return false;
  }
}

/* ========================================================================== */
/* what the host calls.                                                       */
/* ========================================================================== */

mod_select *mod_select_new(canvas *c, library *l, const storage *s) {
  mod_select *m = calloc(1, sizeof *m);

  if (!m) {
    return nullptr;
  }

  m->c = c;
  m->l = l;
  m->store = s;
  aoku_mods_init(&m->mods);
  m->saveable = m->mods;
  m->last_rate = AOKU_MOD_COUNT;
  m->stars = NAN;
  m->multiplier = 1;
  m->ranked = true;
  m->preselected = -1;
  m->dragging = m->typing = m->dropped = -1;
  m->focused_field = m->menu_over = -1;
  m->over = m->pressed = HIT_NONE;
  m->tip_of = m->tip_last = HIT_NONE;
  m->state = COLLAPSED;
  // lazer's columns and their row go 100 past their ends.
  m->column_motion.extension = 100;

  for (uint32_t c = 0; c < COLUMNS; c++) {
    m->columns[c].motion.extension = 100;
  }

  tween_set(&m->header_y, -84);
  tween_set(&m->above_y, -DISTANCE);
  tween_set(&m->custom_height, 42);
  tween_set(&m->custom_dim, 1);
  tween_set(&m->custom_gray, 0.6f);
  tween_set(&m->custom_chevron, 1);
  tween_set(&m->close_squeeze, 1);
  tween_set(&m->deselect_squeeze, 1);
  tween_set(&m->footer_y, -20);
  tween_set(&m->attributes_right, 1);
  tween_set(&m->multiplier_shown, 1);
  tween_set(&m->search.placeholder, 1);
  tween_set(&m->preset_width, l && l->npresets ? COLUMN : 200);

  for (uint32_t i = 0; i < 2; i++) {
    tween_set(&m->button_squeeze[i], 1);
  }

  for (uint32_t c = 0; c < COLUMNS; c++) {
    tween_set(&m->columns[c].dim, 1);
    tween_set(&m->columns[c].alpha, 1);
    m->columns[c].delay = 120;
  }

  for (uint8_t mod = 0; mod < AOKU_MOD_COUNT; mod++) {
    tween_set(&m->panels[mod].width, 54);
  }

  m->icon_back = canvas_icon_load(c, ICON_HEXAGON,
                                  "Textures/Icons/BeatmapDetails/mod-icon.png");
  sync_presets(m, 0);
  restyle(m, 0);
  return m;
}

void mod_select_free(mod_select *m) {
  if (!m) {
    return;
  }

  free(m->presets);
  free(m);
}

void mod_select_set(mod_select *m, const mod_select_settings *set) {
  m->set = *set;
  m->classic = set->hotkeys && !strcasecmp(set->hotkeys, "Classic");
  m->set.hotkeys = nullptr;
}

void mod_select_beatmap(mod_select *m, const mod_select_map *map, double time) {
  bool seen = tween_at(&m->presence, time) > 0;

  m->has_map = map;

  if (!map) {
    return;
  }

  m->map = *map;
  m->stars = map->stars;
  values_changed(m, time, false);

  // what is not seen is where it goes at once.
  if (!seen) {
    float now[4];

    attributes(m, now);
    tween_set(&m->stars_shown, (float)map->stars);
    tween_set(&m->bpm_shown,
              (float)nearbyint(map->bpm * aoku_mods_rate(&m->mods)));

    for (uint32_t i = 0; i < 4; i++) {
      tween_set(&m->stat_shown[i], now[i]);
    }

    tween_set(&m->multiplier_shown, (float)m->multiplier);
  }
}

void mod_select_stars(mod_select *m, double stars, double time) {
  (void)time;
  m->stars = stars;
}

void mod_select_show(mod_select *m, bool shown, double time) {
  if (shown == m->shown) {
    return;
  }

  m->shown = shown;
  m->npops = m->pops_done = 0;

  if (shown) {
    m->shown_at = time;
    tween_to(&m->presence, time, 1, 0, 400, EASE_OUT_QUINT);
    tween_to(&m->header_y, time, 0, 0, 400, EASE_OUT_QUINT);
    tween_to(&m->above_alpha, time, 1, 0, 400, EASE_OUT_QUINT);
    tween_to(&m->above_y, time, 0, 0, 400, EASE_OUT_QUINT);
    lay_columns(m, time);

    uint32_t n = 0;

    for (uint32_t c = 0; c < COLUMNS; c++) {
      column *col = &m->columns[c];
      float alpha = tween_at(&col->alpha, time);

      if (col->filtered) {
        tween_set(&col->y, 0);
        tween_set(&col->alpha, 1);
        continue;
      }

      double delay = n * 30.0;

      col->y = (tween){n % 2 ? DISTANCE : -DISTANCE, 0, time + delay, 400,
                       EASE_OUT_QUINT};
      col->alpha = (tween){alpha, 1, time + delay, 400, EASE_OUT_QUINT};

      // ModSelectOverlay: heard louder over the first five, from where they
      // are.
      if (n <= 5 || col->active) {
        float centre = 70 - m->column_scroll + col->x + col->width / 2;

        m->pops[m->npops] = time + delay;
        m->pop_volume[m->npops] = fmaxf(fminf(1, (float)n / 5), 0.2f);
        m->pop_balance[m->npops] = clampf(-1 + 2 * centre / m->v.sw, -1, 1);
        m->npops++;
      }

      n++;
    }

    search_focus(m, m->set.search_starts_active, time);
    tween_to(&m->footer_y, time, 0, 60, 400, EASE_OUT_QUINT);
    tween_to(&m->footer_alpha, time, 1, 60, 400, EASE_OUT_QUINT);
    return;
  }

  m->hidden_at = time;
  tween_to(&m->presence, time, 0, 0, 500, EASE_OUT_QUINT);
  tween_to(&m->header_y, time, -84, 0, 500, EASE_OUT_QUINT);
  tween_to(&m->above_alpha, time, 0, 0, 250, EASE_OUT_QUINT);
  tween_to(&m->above_y, time, -DISTANCE, 0, 250, EASE_OUT_QUINT);
  run_pending(m, true, time);

  uint32_t n = 0;

  for (uint32_t c = 0; c < COLUMNS; c++) {
    column *col = &m->columns[c];

    if (col->filtered) {
      tween_set(&col->y, 0);
      tween_set(&col->alpha, 0);
      continue;
    }

    tween_to(&col->y, time, n % 2 ? DISTANCE : -DISTANCE, 0, 500,
             EASE_OUT_QUINT);
    tween_to(&col->alpha, time, 0, 0, 500, EASE_OUT_QUINT);
    n++;
  }

  popover_hide(m, time);
  menu_close(m, time);
  dropdown(m, m->dropped, false, time);
  stop_typing(m);
  custom_to(m, COLLAPSED, time);
  m->sounds |= MOD_SELECT_SOUND_POP_OUT;
  field_set(&m->search, "", time);
  search_focus(m, false, time);
  m->pressed = HIT_NONE;
  m->dragging = -1;
  m->dragging_columns = m->dragging_column = m->held_moved = false;
  m->held = HELD_NONE;
  tween_to(&m->footer_y, time, -20, 0, 200, EASE_OUT_QUINT);
  tween_to(&m->footer_alpha, time, 0, 0, 200, EASE_OUT_QUINT);
}

bool mod_select_shown(const mod_select *m) {
  return m->shown;
}

float mod_select_presence(const mod_select *m, double time) {
  return tween_at(&m->presence, time);
}

const aoku_mods *mod_select_mods(const mod_select *m) {
  return &m->mods;
}

void mod_select_set_mods(mod_select *m, const aoku_mods *mods, double time) {
  uint32_t asked = m->nasks;

  apply(m, mods, time);
  m->nasks = asked;
}

void mod_select_clear(mod_select *m, double time) {
  aoku_mods none = m->mods;

  none.on = 0;
  apply(m, &none, time);
}

bool mod_select_asked(mod_select *m, mod_select_request *out) {
  if (!m->nasks) {
    return false;
  }

  *out = m->asks[0];
  memmove(m->asks, m->asks + 1, --m->nasks * sizeof *m->asks);
  return true;
}

void mod_select_delete_preset(mod_select *m, uint32_t which, double time) {
  if (!m->l || which >= m->l->npresets) {
    return;
  }

  library_preset_delete(m->l, m->store, which);
  sync_presets(m, time);
  values_changed(m, time, false);
}

uint32_t mod_select_sounds(mod_select *m) {
  uint32_t sounds = m->sounds;

  m->sounds = 0;
  return sounds;
}

void mod_select_pop(const mod_select *m, float *volume, float *balance) {
  *volume = m->last_volume;
  *balance = m->last_balance;
}

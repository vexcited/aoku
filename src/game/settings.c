#include "settings.h"

#include "settings_data.h"
#include "bindings.h"
#include "settings_parts.h"
#include "gpu.h"
#include "shapes.h"
#include "textbox.h"
#include "tween.h"

#include <CoreFoundation/CoreFoundation.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define countof(a) (sizeof(a) / sizeof *(a))

// its SettingsFooter, and the form controls of UserInterfaceV2.
static constexpr float FOOTER = 20 + 20 + 10 + 18 + 20 + 30;
static constexpr float TOGGLE_HEADER = 12 + 18 + 12;
static constexpr float LABEL = 16;
static constexpr float SWITCH = 56;
static constexpr float SLIDER_HEIGHT = 40;
static constexpr float NUB = 10;
static constexpr float ROW = 16 + 2 * 2;
static constexpr float MENU_MOST = 200;

static constexpr double SAVE_DELAY = 100;
static constexpr double DOUBLE_CLICK = 250;
static constexpr uint32_t ASKS = 64;

static const char *const RANDOM_SKIN = "d39dfefb-477c-4372-b1ea-2bcea5fb8908";
static const char *const ARGON = "cffa69de-b3e3-4dee-8563-3c4f425c05d0";

const char *const SETTINGS_SAMPLES[SETTINGS_SOUND_COUNT] = {
  "UI/settings-pop-in",
  "UI/overlay-pop-out",
  "UI/button-sidebar-hover",
  "UI/button-sidebar-select",
  "UI/default-hover",
  "UI/default-select",
  "UI/button-hover",
  "UI/button-select",
  "UI/check-on",
  "UI/check-off",
  "UI/notch-tick",
  "UI/dropdown-open",
  "UI/dropdown-close",
  "Keyboard/key-press-1.mp3",
  "Keyboard/key-caps.mp3",
  "Keyboard/key-delete.mp3",
  "Keyboard/key-confirm.mp3",
  "Keyboard/key-invalid",
  "Keyboard/key-movement.mp3",
  "Keyboard/select-char",
  "Keyboard/select-word",
  "Keyboard/select-all",
  "Keyboard/deselect",
  "UI/generic-error",
};

/* ========================================================================== */
/* the state of what is shown.                                                */
/* ========================================================================== */

typedef struct sub sub;
typedef struct section section;

typedef struct {
  const item_def *def;
  sub *sub;
  section *section;
  // what it is set to: 0 or 1, a number, or the index of a choice.
  double value;
  // the name of a choice not among those known, or a text.
  char text[192];
  // the choices of a dropdown, its own or made as it opens.
  const item_choice *choices;
  uint32_t nchoices;
  item_choice *made;
  char *made_text;
  // a change not written yet.
  bool dirty;
  // units from the top of the content scrolled, its height, that of its
  // control and that of its note.
  float y, h, control_h;
  bool visible;
  wrapped caption;
  // under the pointer, pressed and released there.
  bool hovered;
  form_back back;
  revert_button revert;
  // its SettingsNote: the text it shows, its kind, its height and alpha.
  const char *note;
  note_kind note_kind;
  wrapped note_lines;
  tween note_h, note_alpha;
  // a check: its SwitchButton.
  tween switch_width;
  paint switch_fill, switch_border;
  bool switch_hovered;
  // a slider: what it shows while dragged, its nub, its line at the
  // default, and its colours.
  double instant;
  tween nub, line;
  paint nub_color, left_color, line_color;
  bool dragging, slider_hovered;
  double notched, notch_value, last_click;
  // a dropdown: open, its menu's height, alpha and margin, the row under
  // the pointer and its scroll, and its chevron.
  bool open;
  tween menu_h, menu_alpha, menu_margin, chevron;
  int32_t row;
  float menu_scroll, menu_scroll_to;
  scroll_motion menu_motion;
  tween row_alpha;
  // a button: pressed, its scale, its colour and its flash.
  bool pressed;
  tween scale;
  paint button_color;
  double flashed;
  // the three skin buttons, and the one of the offset hint.
  int32_t part, part_pressed;
  tween part_scale[3];
  paint part_color[3];
} item;

struct sub {
  const subsection_def *def;
  item *items;
  uint32_t nitems;
  float y, h;
  bool visible;
  // the handler of the input it is of is enabled.
  bool enabled;
  tween open;
  paint header_color, switch_fill, switch_border;
  bool header_hovered;
};

struct section {
  const section_def *def;
  sub *subs;
  uint32_t nsubs;
  float y, h;
  bool visible, hovered;
  tween dim;
  // its button in the sidebar.
  side_button button;
};

// what is under the pointer.
typedef enum : uint8_t {
  ON_NOTHING,
  ON_OUTSIDE,
  ON_TOOLBAR,
  ON_SIDEBAR,
  ON_SEARCH,
  ON_SECTION,
  ON_SUB_HEADER,
  ON_ITEM,
  ON_REVERT,
  ON_SWITCH,
  ON_SLIDER,
  ON_LABEL,
  ON_MENU,
  ON_PART,
  ON_POPOVER,
  ON_POPOVER_BOX,
  ON_POPOVER_SAVE,
  ON_LINK,
} place;

typedef struct {
  place kind;
  section *section;
  sub *sub;
  item *item;
  int32_t index;
} target;

// what a pressed editing box edits.
typedef enum : uint8_t {
  EDIT_NONE,
  EDIT_SLIDER,
  EDIT_DROPDOWN,
  EDIT_RENAME,
} edit_kind;

struct settings {
  canvas *c;
  library *library;
  const storage *storage;
  dialog *dialog;
  section *sections;
  uint32_t nsections;
  // opened, and when it was last opened or closed.
  bool shown, loaded;
  double opened, loaded_at;
  tween content_x, sidebar_x, alpha, shadow;
  // lazer's KeyBindingPanel, open beside it: the sidebar contracted and
  // darker while it is.
  bindings *keys;
  bool keying;
  tween sidebar_w, sidebar_tint;
  // the scroll: where it is and heads for, and the section a click on the
  // sidebar asked for.
  float scroll, scroll_to, most;
  double moved;
  section *current, *clicked;
  // the search box, and what it filters with.
  textbox search;
  char terms[256];
  // the box an item is edited with, and which.
  textbox edit;
  edit_kind editing;
  item *edited;
  // the item a dropdown is open of.
  item *menu;
  // the pointer, and what it pressed.
  aoku_vec2 pointer;
  target down, hover;
  aoku_vec2 down_at;
  bool held, dragging_scroll, selecting;
  float drag_scroll;
  scroll_motion motion;
  double hover_sound, last_press;
  // the rename popover of the skin.
  bool popover;
  tween popover_alpha;
  // the dialog asked of, for which action.
  settings_action asking;
  // the plays AudioOffsetAdjustControl knows of.
  double offsets[64];
  uint32_t noffsets;
  // what main asked, waiting.
  settings_request asks[ASKS];
  uint32_t nasks, first_ask;
  uint32_t sounds;
  float notch_rate;
  double save_at;
  bool supporter;
  // where it was last drawn.
  settings_place place;
  // the system's clock is in 24 hours.
  bool clock24;
};

/* ========================================================================== */
/* numbers, as lazer writes them.                                             */
/* ========================================================================== */

// how many decimals `v` has once rounded to `most` of them.
static int32_t decimals(double v, int32_t most) {
  char text[64];

  snprintf(text, sizeof text, "%.*f", most, fabs(v));

  char *point = strchr(text, '.');

  if (!point) {
    return 0;
  }

  int32_t n = (int32_t)strlen(point + 1);

  while (n > 0 && point[n] == '0') {
    n--;
  }

  return n;
}

// .NET's N format: thousands apart with commas.
static void grouped(char *out, size_t size, double v, int32_t digits) {
  char text[64];

  snprintf(text, sizeof text, "%.*f", digits, fabs(v));

  char *point = strchr(text, '.');
  size_t whole = point ? (size_t)(point - text) : strlen(text);
  size_t at = 0;
  bool negative = v < 0 && strtod(text, nullptr) != 0;

  if (negative && at + 1 < size) {
    out[at++] = '-';
  }

  for (size_t i = 0; i < whole && at + 1 < size; i++) {
    if (i > 0 && (whole - i) % 3 == 0 && at + 2 < size) {
      out[at++] = ',';
    }

    out[at++] = text[i];
  }

  for (const char *p = point; p && *p && at + 1 < size; p++) {
    out[at++] = *p;
  }

  out[at] = 0;
}

// lazer's ToStandardFormattedString.
static void standard(char *out, size_t size, double v, int32_t most,
                     bool percent) {
  int32_t digits = decimals(v, most);

  if (percent) {
    int32_t shown = digits - 2 > 0 ? digits - 2 : 0;

    snprintf(out, size, "%.*f%%", shown, v * 100);
    return;
  }

  grouped(out, size, v, digits);
}

// "0.##" and the like: at most `most` decimals, none left trailing.
static void trimmed(char *out, size_t size, double v, int32_t most) {
  snprintf(out, size, "%.*f", most, v);

  char *point = strchr(out, '.');

  if (point) {
    char *end = out + strlen(out) - 1;

    while (end > point && *end == '0') {
      *end-- = 0;
    }

    if (end == point) {
      *end = 0;
    }
  }

  if (!strcmp(out, "-0")) {
    snprintf(out, size, "0");
  }
}

static void label_of(const item_def *d, double v, char *out, size_t size) {
  char number[64];

  switch (d->label) {
    case LABEL_TIMES:
      trimmed(number, sizeof number, v, 2);
      snprintf(out, size, "%sx", number);
      return;

    case LABEL_MS:
      grouped(number, sizeof number, round(v), 0);
      snprintf(out, size, "%s ms", number);
      return;

    case LABEL_DISABLED:
      if (v == 0) {
        snprintf(out, size, "Disabled");
        return;
      }

      standard(out, size, v, 5, true);
      return;

    case LABEL_SCROLL:
      snprintf(out, size, "%dms (speed %.1f)", (int32_t)(11485 / v), v);
      return;

    default:
      standard(out, size, v, 5, d->percent);
      return;
  }
}

// lazer's BindableNumber: kept within its bounds, on its precision.
static double bounded(const item_def *d, double v) {
  if (d->precision > 0) {
    v = round(v / d->precision) * d->precision;
  }

  return fmin(fmax(v, d->min), d->max);
}

// what BindableDouble writes: 0.0###.
static void ini_number(char *out, size_t size, double v) {
  snprintf(out, size, "%.4f", v);

  for (size_t end = strlen(out) - 1;
       end > 1 && out[end] == '0' && out[end - 1] != '.'; end--) {
    out[end] = 0;
  }

  if (!strcmp(out, "-0.0")) {
    snprintf(out, size, "0.0");
  }
}

// what Json.NET writes of a double: as short as it is, with a point.
static void json_number(char *out, size_t size, double v) {
  snprintf(out, size, "%.15g", v);

  if (!strpbrk(out, ".eE")) {
    strncat(out, ".0", size - strlen(out) - 1);
  }
}

/* ========================================================================== */
/* input.json, of which only the values of handlers are changed.             */
/* ========================================================================== */

static char *read_whole(const char *path, size_t *len) {
  FILE *f = fopen(path, "rb");

  if (!f) {
    return nullptr;
  }

  fseek(f, 0, SEEK_END);

  long n = ftell(f);

  fseek(f, 0, SEEK_SET);

  char *text = n >= 0 ? malloc((size_t)n + 1) : nullptr;

  if (text && fread(text, 1, (size_t)n, f) != (size_t)n) {
    free(text);
    text = nullptr;
  }

  fclose(f);

  if (text) {
    text[n] = 0;
    *len = (size_t)n;
  }

  return text;
}

// where the object of the handler described as `handler` starts and ends.
static bool handler_span(const char *json, const char *handler,
                         const char **from, const char **to) {
  char needle[128];

  snprintf(needle, sizeof needle, "\"Description\":\"%s\"", handler);

  const char *at = strstr(json, needle);

  if (!at) {
    return false;
  }

  const char *open = at;
  int32_t depth = 0;

  // back to the brace of the object it is in.
  while (open > json) {
    open--;

    if (*open == '}') {
      depth++;
    }
    else if (*open == '{') {
      if (depth == 0) {
        break;
      }

      depth--;
    }
  }

  const char *close = open + 1;

  depth = 0;

  for (; *close; close++) {
    if (*close == '{') {
      depth++;
    }
    else if (*close == '}') {
      if (depth == 0) {
        break;
      }

      depth--;
    }
  }

  *from = open;
  *to = close;
  return *close == '}';
}

// where the value of `field` of a handler is, and how long it is.
static const char *field_of(const char *from, const char *to, const char *field,
                            size_t *len) {
  char needle[128];

  snprintf(needle, sizeof needle, "\"%s\":", field);

  size_t n = strlen(needle);

  for (const char *at = from; at + n <= to; at++) {
    if (!strncmp(at, needle, n)) {
      const char *value = at + n;
      const char *end = value;

      while (end < to && *end != ',' && *end != '}') {
        end++;
      }

      *len = (size_t)(end - value);
      return value;
    }
  }

  return nullptr;
}

static bool input_read(const storage *st, const char *handler,
                       const char *field, char *out, size_t size) {
  char path[2048];
  size_t len;

  storage_path(st, "input.json", path, sizeof path);

  char *json = read_whole(path, &len);
  const char *from, *to;
  bool found = false;

  if (json && handler_span(json, handler, &from, &to)) {
    size_t n;
    const char *value = field_of(from, to, field, &n);

    if (value && n < size) {
      memcpy(out, value, n);
      out[n] = 0;
      found = true;
    }
  }

  free(json);
  return found;
}

double settings_input_number(const storage *st, const char *handler,
                             const char *field, double otherwise) {
  char text[64];

  return input_read(st, handler, field, text, sizeof text)
           ? strtod(text, nullptr)
           : otherwise;
}

static bool input_write(const storage *st, const char *handler,
                        const char *field, const char *value) {
  char path[2048];
  size_t len;

  storage_path(st, "input.json", path, sizeof path);

  char *json = read_whole(path, &len);
  const char *from, *to;

  if (!json || !handler_span(json, handler, &from, &to)) {
    free(json);
    return false;
  }

  size_t n;
  const char *at = field_of(from, to, field, &n);
  size_t added = strlen(value);
  char *out = malloc(len + added + strlen(field) + 8);
  size_t used;

  if (!out) {
    free(json);
    return false;
  }

  if (at) {
    size_t before = (size_t)(at - json);

    memcpy(out, json, before);
    memcpy(out + before, value, added);
    memcpy(out + before + added, at + n, len - before - n);
    used = len - n + added;
  }
  // a field it has not written is put first in its object.
  else {
    size_t before = (size_t)(from - json) + 1;

    used =
      (size_t)sprintf(out, "%.*s\"%s\":%s,", (int)before, json, field, value);
    memcpy(out + used, json + before, len - before);
    used += len - before;
  }

  free(json);

  char temp[2100];

  snprintf(temp, sizeof temp, "%s.aoku", path);

  FILE *f = fopen(temp, "wb");
  bool kept = f && fwrite(out, 1, used, f) == used;

  if (f) {
    kept = fclose(f) == 0 && kept;
  }

  free(out);

  if (!kept || rename(temp, path) != 0) {
    remove(temp);
    return false;
  }

  return true;
}

/* ========================================================================== */
/* values.                                                                    */
/* ========================================================================== */

static const char *ini_of(settings_store store) {
  return store == SETTINGS_FRAMEWORK ? "framework.ini" : "game.ini";
}

static uint32_t choice_index(const item *it, const char *name) {
  for (uint32_t i = 0; i < it->nchoices; i++) {
    if (!strcasecmp(it->choices[i].name, name)) {
      return i;
    }
  }

  return UINT32_MAX;
}

static const char *choice_name(const item *it) {
  uint32_t i = (uint32_t)it->value;

  return it->value >= 0 && i < it->nchoices ? it->choices[i].name : it->text;
}

static const char *choice_label(const item *it) {
  uint32_t i = (uint32_t)it->value;

  return it->value >= 0 && i < it->nchoices ? it->choices[i].label : it->text;
}

static double default_of(const settings *s, const item *it) {
  if (it->def->key && !strcmp(it->def->key, "Prefer24HourTime")) {
    return s->clock24;
  }

  if (it->def->kind == ITEM_DROPDOWN && it->def->from != CHOICES_OWN) {
    // lazer's defaults: argon, the default device, the size of the window.
    const char *name = it->def->from == CHOICES_SKINS          ? ARGON
                       : it->def->from == CHOICES_DEVICES      ? ""
                       : !strcmp(it->def->key, "WindowedSize") ? "1366x768"
                                                               : "9999x9999";
    uint32_t at = choice_index(it, name);

    return at == UINT32_MAX ? -1 : at;
  }

  return it->def->def;
}

static bool is_default(const settings *s, const item *it) {
  return fabs(it->value - default_of(s, it)) < 1e-9;
}

// what lazer writes for the value of `it`.
static void text_of(const item *it, char *out, size_t size) {
  const item_def *d = it->def;

  switch (d->kind) {
    case ITEM_CHECK:
      if (d->on) {
        snprintf(out, size, "%s", it->value != 0 ? d->on : d->off);
      }
      else {
        snprintf(out, size, "%s", it->value != 0 ? "True" : "False");
      }

      return;

    case ITEM_SLIDER:
      ini_number(out, size, it->value);
      return;

    default:
      snprintf(out, size, "%s", choice_name(it));
      return;
  }
}

static void read_value(settings *s, item *it, const char *text) {
  const item_def *d = it->def;

  it->text[0] = 0;

  if (!text) {
    it->value = default_of(s, it);
    return;
  }

  switch (d->kind) {
    case ITEM_CHECK:
      it->value = d->on ? strcasecmp(text, d->off) != 0
                        : !strcasecmp(text, "True") || !strcmp(text, "1");
      return;

    case ITEM_SLIDER: {
      char *end;
      double v = strtod(text, &end);

      it->value = end != text ? bounded(d, v) : default_of(s, it);
      return;
    }

    default: {
      // lazer's language is english when the locale is the system's.
      if (d->key && !strcmp(d->key, "Locale") && !*text) {
        text = "en";
      }

      uint32_t at = choice_index(it, text);

      if (at == UINT32_MAX) {
        snprintf(it->text, sizeof it->text, "%s", text);
        it->value = -1;
      }
      else {
        it->value = at;
      }

      return;
    }
  }
}

static void load_value(settings *s, item *it) {
  const item_def *d = it->def;
  char text[256];
  bool found = false;

  switch (d->store) {
    case SETTINGS_GAME:
    case SETTINGS_FRAMEWORK:
      found = storage_setting(s->storage, ini_of(d->store), d->key, text,
                              sizeof text);
      break;

    case SETTINGS_RULESET: {
      const char *v = s->library
                        ? library_ruleset_setting(s->library, d->owner, d->key)
                        : nullptr;

      if (v) {
        snprintf(text, sizeof text, "%s", v);
        found = true;
      }

      break;
    }

    case SETTINGS_INPUT:
      found = input_read(s->storage, d->owner, d->key, text, sizeof text);
      break;

    default:
      break;
  }

  read_value(s, it, found ? text : nullptr);
  it->instant = it->value;
  it->dirty = false;
}

static void ask(settings *s, settings_request r) {
  if (s->nasks < ASKS) {
    s->asks[(s->first_ask + s->nasks++) % ASKS] = r;
  }
}

static void write_value(settings *s, item *it) {
  const item_def *d = it->def;
  char text[256];

  it->dirty = false;

  switch (d->store) {
    case SETTINGS_GAME:
    case SETTINGS_FRAMEWORK:
      text_of(it, text, sizeof text);
      storage_set(s->storage, ini_of(d->store), d->key, text);
      return;

    case SETTINGS_RULESET:
      text_of(it, text, sizeof text);

      if (s->library) {
        library_set_ruleset_setting(s->library, s->storage, d->owner, d->key,
                                    text);
      }

      return;

    case SETTINGS_INPUT:
      if (d->kind == ITEM_CHECK) {
        snprintf(text, sizeof text, "%s", it->value != 0 ? "true" : "false");
      }
      else {
        json_number(text, sizeof text, it->value);
      }

      input_write(s->storage, d->owner, d->key, text);
      return;

    default:
      return;
  }
}

static void flush(settings *s, double time) {
  if (time < s->save_at) {
    return;
  }

  s->save_at = INFINITY;

  for (uint32_t i = 0; i < s->nsections; i++) {
    section *sec = &s->sections[i];

    for (uint32_t j = 0; j < sec->nsubs; j++) {
      for (uint32_t k = 0; k < sec->subs[j].nitems; k++) {
        if (sec->subs[j].items[k].dirty) {
          write_value(s, &sec->subs[j].items[k]);
        }
      }
    }
  }
}

// the value of `it` changed: it is kept, and the game told.
static void changed(settings *s, item *it, double time) {
  const item_def *d = it->def;
  char text[256];

  if (d->store == SETTINGS_NOWHERE) {
    return;
  }

  it->dirty = true;
  s->save_at = fmin(s->save_at, time + SAVE_DELAY);
  text_of(it, text, sizeof text);
  ask(s, (settings_request){.ask = SETTINGS_CHANGED,
                            .store = d->store,
                            .key = d->key,
                            .owner = d->owner,
                            .number = it->value,
                            .text = d->kind == ITEM_DROPDOWN ? choice_name(it)
                                    : d->kind == ITEM_CHECK && d->on
                                      ? (it->value != 0 ? d->on : d->off)
                                      : nullptr});
}

static item *find(const settings *s, const char *key) {
  const char *colon = strchr(key, ':');
  size_t owner = colon ? (size_t)(colon - key) : 0;
  const char *name = colon ? colon + 1 : key;

  for (uint32_t i = 0; i < s->nsections; i++) {
    const section *sec = &s->sections[i];

    for (uint32_t j = 0; j < sec->nsubs; j++) {
      for (uint32_t k = 0; k < sec->subs[j].nitems; k++) {
        item *it = &sec->subs[j].items[k];
        const item_def *d = it->def;

        if (!d->key || strcmp(d->key, name)) {
          continue;
        }

        if (colon && (!d->owner || strlen(d->owner) != owner ||
                      strncmp(d->owner, key, owner))) {
          continue;
        }

        return it;
      }
    }
  }

  return nullptr;
}

double settings_number(const settings *s, const char *key) {
  const item *it = find(s, key);

  return it ? it->value : 0;
}

const char *settings_text(const settings *s, const char *key) {
  const item *it = find(s, key);

  return it ? choice_name(it) : "";
}

bool settings_supporter(const settings *s) {
  return s->supporter;
}

/* ========================================================================== */
/* the choices of a dropdown that are not its own.                            */
/* ========================================================================== */

static void forget_choices(item *it) {
  free(it->made);
  free(it->made_text);
  it->made = nullptr;
  it->made_text = nullptr;

  if (it->def->from != CHOICES_OWN) {
    it->choices = nullptr;
    it->nchoices = 0;
  }
}

// a list of `count` choices, their names and labels at once in `texts`.
static void make_choices(item *it, uint32_t count, size_t room) {
  forget_choices(it);
  it->made = calloc(count ? count : 1, sizeof *it->made);
  it->made_text = calloc(room ? room : 1, 1);
  it->choices = it->made;
  it->nchoices = 0;
}

static const char *keep(item *it, size_t *used, const char *text) {
  char *at = it->made_text + *used;
  size_t n = strlen(text) + 1;

  memcpy(at, text, n);
  *used += n;
  return at;
}

static void skins_of(settings *s, item *it) {
  const library *l = s->library;
  uint32_t count = (l ? l->nskins : 0) + 1;
  size_t room = 64;

  for (uint32_t i = 0; l && i < l->nskins; i++) {
    room += strlen(l->skins[i].name) + strlen(l->skins[i].creator) + 48;
  }

  make_choices(it, count, room);

  size_t used = 0;
  bool random = false;

  for (uint32_t i = 0; l && i <= l->nskins; i++) {
    // lazer's random skin comes after its own.
    if (!random && (i == l->nskins || !l->skins[i].builtin)) {
      random = true;
      it->made[it->nchoices++] = (item_choice){
        keep(it, &used, RANDOM_SKIN), keep(it, &used, "<Random Skin>")};
    }

    if (i == l->nskins) {
      break;
    }

    char id[37], label[512];
    const library_skin *k = &l->skins[i];

    library_id_text(k->id, id);

    if (*k->creator) {
      snprintf(label, sizeof label, "%s (%s)", k->name, k->creator);
    }
    else {
      snprintf(label, sizeof label, "%s", k->name);
    }

    it->made[it->nchoices++] =
      (item_choice){keep(it, &used, id), keep(it, &used, label)};
  }
}

static void resolutions_of(item *it) {
  uint32_t sizes[64][2], count = 0, usable[2] = {0, 0};
  bool full = !strcmp(it->def->key, "SizeFullscreen");

  gpu_resolutions(sizes, &count, countof(sizes), usable);
  make_choices(it, count + 1, (count + 1) * 48);

  size_t used = 0;

  if (full) {
    it->made[it->nchoices++] =
      (item_choice){keep(it, &used, "9999x9999"), keep(it, &used, "Default")};
  }

  for (uint32_t i = 0; i < count; i++) {
    char name[32];

    if (!full && (sizes[i][0] > usable[0] || sizes[i][1] > usable[1])) {
      continue;
    }

    snprintf(name, sizeof name, "%ux%u", sizes[i][0], sizes[i][1]);

    const char *kept = keep(it, &used, name);

    it->made[it->nchoices++] = (item_choice){kept, kept};
  }
}

static void devices_of(item *it) {
  char names[32][128];
  uint32_t count = gpu_audio_devices(names, countof(names));

  make_choices(it, count + 1, (count + 1) * 256);

  size_t used = 0;

  it->made[it->nchoices++] =
    (item_choice){keep(it, &used, ""), keep(it, &used, "Default")};

  for (uint32_t i = 0; i < count; i++) {
    const char *kept = keep(it, &used, names[i]);

    it->made[it->nchoices++] = (item_choice){kept, kept};
  }
}

static void choices_of(settings *s, item *it) {
  switch (it->def->from) {
    case CHOICES_SKINS:
      skins_of(s, it);
      return;

    case CHOICES_RESOLUTIONS:
      resolutions_of(it);
      return;

    case CHOICES_DEVICES:
      devices_of(it);
      return;

    default:
      it->choices = it->def->choices;
      it->nchoices = it->def->nchoices;
      return;
  }
}

/* ========================================================================== */
/* making and reading it.                                                     */
/* ========================================================================== */

bool settings_clock24(void) {
  CFLocaleRef locale = CFLocaleCopyCurrent();
  CFStringRef format =
    CFDateFormatterCreateDateFormatFromTemplate(nullptr, CFSTR("j"), 0, locale);
  bool day = true;

  if (format) {
    day = CFStringFind(format, CFSTR("a"), 0).location == kCFNotFound;
    CFRelease(format);
  }

  CFRelease(locale);
  return day;
}

settings *settings_new(canvas *c, library *l, const storage *st) {
  settings *s = calloc(1, sizeof *s);

  if (!s) {
    return nullptr;
  }

  s->c = c;
  s->library = l;
  s->storage = st;
  s->dialog = dialog_new(c);
  s->keys = bindings_new(c, l, st);
  tween_set(&s->sidebar_w, SIDEBAR);
  tween_set(&s->sidebar_tint, 1);
  s->nsections = SETTINGS_NSECTIONS;
  s->sections = calloc(s->nsections, sizeof *s->sections);
  s->save_at = INFINITY;
  s->clock24 = settings_clock24();
  tween_set(&s->content_x, -(SIDEBAR + PANEL));
  tween_set(&s->sidebar_x, -SIDEBAR);
  textbox_init(&s->search, c, SEARCH / 2, 10, 35);
  s->search.flags = TEXTBOX_SEARCH | TEXTBOX_NO_ARROWS;
  textbox_init(&s->edit, c, LABEL, 0, 0);

  for (uint32_t i = 0; i < s->nsections; i++) {
    section *sec = &s->sections[i];

    sec->def = &SETTINGS_SECTIONS[i];
    sec->nsubs = sec->def->nsubs;
    sec->subs = calloc(sec->nsubs ? sec->nsubs : 1, sizeof *sec->subs);
    tween_set(&sec->dim, 0.8f);

    for (uint32_t j = 0; j < sec->nsubs; j++) {
      sub *b = &sec->subs[j];

      b->def = &sec->def->subs[j];
      b->nitems = b->def->nitems;
      b->items = calloc(b->nitems ? b->nitems : 1, sizeof *b->items);
      b->enabled = true;
      tween_set(&b->open, 1);

      for (uint32_t k = 0; k < b->nitems; k++) {
        item *it = &b->items[k];

        it->def = &b->def->items[k];
        it->sub = b;
        it->section = sec;
        it->row = -1;
        it->part = -1;
        it->part_pressed = -1;
        it->choices = it->def->choices;
        it->nchoices = it->def->nchoices;
        it->value = it->def->def;
        it->instant = it->value;
        tween_set(&it->scale, 1);
        tween_set(&it->switch_width, 0.75f);

        for (uint32_t p = 0; p < 3; p++) {
          tween_set(&it->part_scale[p], 1);
        }
      }
    }
  }

  if (!s->dialog || !s->keys || !s->sections) {
    settings_free(s);
    return nullptr;
  }

  return s;
}

void settings_free(settings *s) {
  if (!s) {
    return;
  }

  flush(s, INFINITY);
  bindings_free(s->keys);

  for (uint32_t i = 0; s->sections && i < s->nsections; i++) {
    section *sec = &s->sections[i];

    for (uint32_t j = 0; j < sec->nsubs; j++) {
      for (uint32_t k = 0; k < sec->subs[j].nitems; k++) {
        forget_choices(&sec->subs[j].items[k]);
      }

      free(sec->subs[j].items);
    }

    free(sec->subs);
  }

  free(s->sections);
  textbox_free(&s->search);
  textbox_free(&s->edit);
  dialog_free(s->dialog);
  free(s);
}

static void read_all(settings *s) {
  char text[64];

  s->supporter = storage_flag(s->storage, "game.ini", "WasSupporter", false);

  for (uint32_t i = 0; i < s->nsections; i++) {
    section *sec = &s->sections[i];

    for (uint32_t j = 0; j < sec->nsubs; j++) {
      sub *b = &sec->subs[j];

      if (b->def->handler) {
        b->enabled = !input_read(s->storage, b->def->handler, "Enabled", text,
                                 sizeof text) ||
                     strcmp(text, "false") != 0;
        tween_set(&b->open, b->enabled ? 1 : 0);
      }

      for (uint32_t k = 0; k < b->nitems; k++) {
        item *it = &b->items[k];

        if (it->def->kind == ITEM_DROPDOWN) {
          choices_of(s, it);
        }

        if (it->def->store != SETTINGS_NOWHERE) {
          load_value(s, it);
        }

        tween_set(&it->nub, 0);
        it->open = false;
        tween_set(&it->menu_h, 0);
        tween_set(&it->menu_alpha, 0);
        tween_set(&it->menu_margin, 0);
        tween_set(&it->chevron, 1);
      }
    }
  }
}

/* ========================================================================== */
/* opening and closing.                                                       */
/* ========================================================================== */

static void close_menu(settings *s, double time);
static void stop_editing(settings *s, bool commit, double time);

// lazer's SettingsOverlay as a sub panel comes and goes.
static void show_keys(settings *s, bool open, double time) {
  if (open == s->keying) {
    return;
  }

  s->keying = open;
  bindings_show(s->keys, open, time);
  tween_to(&s->sidebar_w, time, open ? SIDEBAR_CONTRACTED : SIDEBAR, 0, 500,
           EASE_OUT_QUINT);
  tween_to(&s->sidebar_tint, time, open ? 169.0f / 255 : 1, 0, 300,
           EASE_OUT_QUINT);
  tween_to(&s->content_x, time, open ? -PANEL : 0, 0, 500, EASE_OUT_QUINT);
  textbox_focus(&s->search, !open, time);
}

void settings_show(settings *s, bool open, double time) {
  if (open == s->shown) {
    return;
  }

  s->shown = open;
  s->opened = time;

  if (open) {
    read_all(s);
    tween_to(&s->content_x, time, 0, 0, TRANSITION, EASE_OUT_QUINT);
    tween_to(&s->sidebar_x, time, 0, 0, TRANSITION, EASE_OUT_QUINT);
    tween_to(&s->alpha, time, 1, 0, TRANSITION / 2, EASE_OUT_QUINT);
    tween_to(&s->shadow, time, 0.2f, 0, 800, EASE_OUT);
    textbox_focus(&s->search, true, time);
    s->sounds |= SETTINGS_SOUND_POP_IN;

    // lazer loads its sections a third of the way in, the first time.
    if (!s->loaded) {
      s->loaded = true;
      s->loaded_at = time + TRANSITION / 3;

      for (uint32_t i = 0; i < s->nsections; i++) {
        tween_set(&s->sections[i].button.alpha, 0);
        tween_to(&s->sections[i].button.alpha, time, 1,
                 TRANSITION / 3 + 40.0 * i, FADE_IN, EASE_OUT_QUINT);
      }
    }
  }
  else {
    close_menu(s, time);
    stop_editing(s, true, time);
    show_keys(s, false, time);
    s->popover = false;
    tween_to(&s->content_x, time, -(SIDEBAR + PANEL), 0, TRANSITION,
             EASE_OUT_QUINT);
    tween_to(&s->sidebar_x, time, -SIDEBAR, 0, TRANSITION, EASE_OUT_QUINT);
    tween_to(&s->alpha, time, 0, 0, TRANSITION / 2, EASE_OUT_QUINT);
    tween_to(&s->shadow, time, 0, 0, 500, EASE_IN);
    textbox_focus(&s->search, false, time);
    s->sounds |= SETTINGS_SOUND_POP_OUT;
    flush(s, INFINITY);
  }
}

void settings_save(settings *s) {
  flush(s, INFINITY);
}

bool settings_shown(const settings *s) {
  return s->shown;
}

float settings_presence(const settings *s, double time) {
  return clampf(1 + tween_at(&s->content_x, time) / (SIDEBAR + PANEL), 0, 1);
}

void settings_put(settings *s, settings_store store, const char *key,
                  const char *value) {
  for (uint32_t i = 0; i < s->nsections; i++) {
    section *sec = &s->sections[i];

    for (uint32_t j = 0; j < sec->nsubs; j++) {
      for (uint32_t k = 0; k < sec->subs[j].nitems; k++) {
        item *it = &sec->subs[j].items[k];

        if (it->def->store == store && it->def->key &&
            !strcmp(it->def->key, key) && !it->dragging) {
          read_value(s, it, value);
          it->instant = it->value;
        }
      }
    }
  }
}

void settings_offsets(settings *s, const double *suggested, uint32_t count) {
  uint32_t from = count > countof(s->offsets) ? count - countof(s->offsets) : 0;

  s->noffsets = count - from;
  memcpy(s->offsets, suggested + from, s->noffsets * sizeof *s->offsets);
}

static bool suggestion(const settings *s, double *offset) {
  if (!s->noffsets) {
    return false;
  }

  double sum = 0;

  for (uint32_t i = 0; i < s->noffsets; i++) {
    sum += s->offsets[i];
  }

  *offset = round(sum / s->noffsets);
  return true;
}

const char *settings_offset_note(const settings *s, note_kind *kind) {
  static char text[160];
  double offset;

  *kind = NOTE_INFO;

  if (!suggestion(s, &offset)) {
    return "Play a few beatmaps to receive a suggested offset!";
  }

  bool one = s->noffsets == 1;

  if (fabs(offset - settings_number(s, "AudioOffset")) < 1) {
    snprintf(text, sizeof text,
             "Based on the last %u play%s, your offset is set correctly!",
             s->noffsets, one ? "" : "s");
  }
  else {
    char number[32];

    standard(number, sizeof number, offset, 0, false);
    snprintf(text, sizeof text,
             "Based on the last %u play%s, the suggested offset is %s ms.",
             s->noffsets, one ? "" : "s", number);
  }

  return text;
}

/* ========================================================================== */
/* what is shown and where, in units.                                         */
/* ========================================================================== */

static bool disabled(const settings *s, const item *it, const char **hint) {
  const char *ignored;

  if (!hint) {
    hint = &ignored;
  }

  *hint = nullptr;

  if (it->def->disabled && it->def->disabled(s, hint)) {
    return true;
  }

  // the dropdown of a release stream lazer's updater is fixed to.
  return it->sub->def->handler && !it->sub->enabled;
}

static const char *hint_of(const settings *s, const item *it) {
  const char *hint = nullptr;

  disabled(s, it, &hint);
  return hint ? hint : it->def->hint;
}

static bool can_revert(const settings *s, const item *it) {
  const item_def *d = it->def;

  return d->store != SETTINGS_NOWHERE && !d->no_revert &&
         (d->kind == ITEM_CHECK || d->kind == ITEM_SLIDER ||
          d->kind == ITEM_DROPDOWN) &&
         !is_default(s, it) && !disabled(s, it, nullptr);
}

static float caption_height(settings *s, item *it, float width, float u) {
  const wrapped *w =
    wrap(s->c, &it->caption, it->def->caption, CAPTION, 400, width, u);

  return fmaxf((float)w->count, 1) * CAPTION;
}

// what the search asks for: every term in what `it` is found by.
static bool term_in(const settings *s, const item *it, const char *term) {
  const item_def *d = it->def;

  if (contains(d->caption, term) || contains(hint_of(s, it), term)) {
    return true;
  }

  for (const char *const *k = d->keywords; k && *k; k++) {
    if (contains(*k, term)) {
      return true;
    }
  }

  if (d->kind == ITEM_SKIN_BUTTONS) {
    return contains("Rename...", term) || contains("Export", term) ||
           contains("Delete", term);
  }

  for (uint32_t i = 0; d->kind == ITEM_DROPDOWN && i < it->nchoices; i++) {
    if (contains(it->choices[i].label, term)) {
      return true;
    }
  }

  return false;
}

// the terms of the search not found in `text` or `keywords`.
static uint32_t remaining(const char *const *terms, uint32_t count, bool *left,
                          const char *text, const char *const *keywords) {
  uint32_t n = 0;

  for (uint32_t i = 0; i < count; i++) {
    if (!left[i]) {
      continue;
    }

    bool found = contains(text, terms[i]);

    for (const char *const *k = keywords; !found && k && *k; k++) {
      found = contains(*k, terms[i]);
    }

    left[i] = !found;
    n += left[i];
  }

  return n;
}

static bool filterable(const item *it) {
  item_kind k = it->def->kind;

  return k != ITEM_NOTE && k != ITEM_NO_TABLET;
}

// lazer's SearchContainer: what a parent matched its children need not.
static void filter(settings *s) {
  char copy[256];
  const char *terms[32];
  uint32_t count = 0;

  snprintf(copy, sizeof copy, "%s", s->search.text ? s->search.text : "");

  for (char *word = strtok(copy, " "); word && count < countof(terms);
       word = strtok(nullptr, " ")) {
    terms[count++] = word;
  }

  for (uint32_t i = 0; i < s->nsections; i++) {
    section *sec = &s->sections[i];
    bool left[32];

    for (uint32_t t = 0; t < count; t++) {
      left[t] = true;
    }

    uint32_t after = remaining(terms, count, left, sec->def->header, nullptr);

    sec->visible = false;

    for (uint32_t j = 0; j < sec->nsubs; j++) {
      sub *b = &sec->subs[j];
      bool more[32];

      memcpy(more, left, sizeof left);

      uint32_t rest =
        after ? remaining(terms, count, more, b->def->header, b->def->keywords)
              : 0;
      bool any = rest == 0;

      for (uint32_t k = 0; k < b->nitems; k++) {
        item *it = &b->items[k];
        bool shown = !it->def->shown || it->def->shown(s);
        bool found = rest == 0;

        for (uint32_t t = 0; !found && filterable(it) && t < count; t++) {
          found = true;

          for (uint32_t u = 0; u < count && found; u++) {
            found = !more[u] || term_in(s, it, terms[u]);
          }

          break;
        }

        it->visible = shown && found;
        any |= it->visible && filterable(it);
      }

      // a note shows with what it is about.
      for (uint32_t k = 0; k < b->nitems; k++) {
        if (!filterable(&b->items[k])) {
          b->items[k].visible =
            any && (!b->items[k].def->shown || b->items[k].def->shown(s));
        }
      }

      b->visible = any || (rest == 0);
      sec->visible |= b->visible;
    }
  }
}

static float note_height(settings *s, item *it, float u) {
  const wrapped *w =
    wrap(s->c, &it->note_lines, it->note, CAPTION, 600, INNER - 16, u);

  return SPACING + 8 + (float)w->count * CAPTION + 8;
}

static float menu_full(const item *it) {
  uint32_t rows = 0;

  for (uint32_t i = 0; i < it->nchoices; i++) {
    rows++;
  }

  return fminf((float)rows * ROW + 2 * (9 - BORDER) + 2 * BORDER, MENU_MOST);
}

// how far the menu of a dropdown scrolls.
static float menu_extent(const item *it) {
  float view = menu_full(it) - 2 * BORDER - 2 * (9 - BORDER);

  return fmaxf((float)it->nchoices * ROW - view, 0);
}

static float control_height(settings *s, item *it, float u) {
  switch (it->def->kind) {
    case ITEM_CHECK:
      return 9 + fmaxf(caption_height(s, it, INNER - 18 - SWITCH - 5, u), 16) +
             9;

    case ITEM_SLIDER: {
      float left =
        4 + caption_height(s, it, (INNER - 14) / 2 - 10, u) + 4 + LABEL + 4;

      return 5 + fmaxf(left, SLIDER_HEIGHT) + 5;
    }

    case ITEM_DROPDOWN:
      return 9 + caption_height(s, it, INNER - 18, u) + 4 + LABEL + 9;

    // lazer's button to the key configuration is taller.
    case ITEM_BUTTON:
      return it->def->action == SETTINGS_ACTION_BINDINGS ? 60 : BUTTON;

    case ITEM_SKIN_BUTTONS:
      return BUTTON;

    case ITEM_NOTE: {
      const wrapped *w =
        wrap(s->c, &it->note_lines, it->def->text, CAPTION, 600, INNER - 16, u);

      return 8 + (float)w->count * CAPTION + 8 - SPACING;
    }

    case ITEM_NO_TABLET: {
      static const char *const LINK = "If your tablet is not detected, please "
                                      "read this FAQ for troubleshooting "
                                      "steps.";
      const wrapped *w =
        wrap(s->c, &it->note_lines, LINK, CAPTION, 600, INNER - 16, u);

      return 10 + CAPTION + 5 + (float)w->count * CAPTION + 10;
    }

    case ITEM_OFFSET_HINT: {
      double offset;
      note_kind kind;

      it->note = settings_offset_note(s, &kind);

      float notes = note_height(s, it, u) - SPACING;

      return (suggestion(s, &offset) ? 10 : -SPACING) + notes + SPACING +
             BUTTON;
    }
  }

  return 0;
}

// lays everything out from the top of what scrolls, and finds the section
// lazer calls selected.
static void layout(settings *s, float u, float view, double time) {
  filter(s);

  float y = HEADER;

  for (uint32_t i = 0; i < s->nsections; i++) {
    section *sec = &s->sections[i];

    sec->y = y;

    if (!sec->visible) {
      sec->h = 0;
      continue;
    }

    float flow = 0;
    bool first = true;

    for (uint32_t j = 0; j < sec->nsubs; j++) {
      sub *b = &sec->subs[j];

      if (!b->visible) {
        continue;
      }

      if (!first) {
        flow += SPACING;
      }

      first = false;
      b->y = SECTION_TOP + flow;

      float head = !b->def->header   ? 0
                   : b->def->handler ? TOGGLE_HEADER
                                     : SUB_HEADER;
      float inner = 0;
      bool any = false;

      for (uint32_t k = 0; k < b->nitems; k++) {
        item *it = &b->items[k];

        if (!it->visible) {
          continue;
        }

        if (any) {
          inner += SPACING;
        }

        any = true;
        it->y = y + b->y + head + (b->def->header ? SPACING : 0) + inner;
        it->control_h = control_height(s, it, u);

        float extra = 0;

        if (it->def->kind == ITEM_DROPDOWN) {
          extra =
            tween_at(&it->menu_margin, time) + tween_at(&it->menu_h, time);
        }

        // its note, when it has one.
        note_kind kind = NOTE_INFO;
        const char *note =
          it->def->note ? it->def->note(s, &kind)
          : it->def->kind == ITEM_NOTE || it->def->kind == ITEM_OFFSET_HINT
            ? nullptr
            : it->def->text;

        if (it->def->kind != ITEM_OFFSET_HINT) {
          if (note != it->note || (note && kind != it->note_kind)) {
            if (note) {
              it->note = note;
              it->note_kind = kind;
              tween_to(&it->note_h, time, note_height(s, it, u), 0, 300,
                       EASE_OUT_QUINT);
              tween_to(&it->note_alpha, time, 1, 0, 250, EASE_OUT_QUINT);
            }
            else if (it->note_alpha.to != 0) {
              tween_to(&it->note_h, time, 0, 0, 300, EASE_OUT_QUINT);
              tween_to(&it->note_alpha, time, 0, 0, 250, EASE_OUT_QUINT);
            }
          }
          else if (note && it->note_h.to != note_height(s, it, u)) {
            tween_set(&it->note_h, note_height(s, it, u));
          }

          if (!note && tween_at(&it->note_alpha, time) <= 0) {
            it->note = nullptr;
          }
        }

        it->h =
          it->control_h + extra +
          (it->def->kind == ITEM_OFFSET_HINT ? 0 : tween_at(&it->note_h, time));
        inner += it->h;
      }

      float shown = b->def->handler ? tween_at(&b->open, time) : 1;
      // lazer's InputSubsection pulls up under a header with nothing open.
      float pulled = b->def->handler && (!b->enabled || !b->nitems)
                       ? -(SUB_HEADER - 20) / 2 * (1 - shown)
                       : 0;

      if (b->def->handler && !b->nitems) {
        pulled = -(SUB_HEADER - 20) / 2;
      }

      b->h = head + pulled +
             (any ? ((b->def->header ? SPACING : 0) + inner) * shown : 0);
      flow += b->h;
    }

    sec->h = SECTION_TOP + flow + SECTION_BOTTOM;
    y += sec->h;
  }

  float content = y + FOOTER;

  s->most = fmaxf(content - view, 0);

  // lazer's SectionsContainer picks the section at a tenth of the view.
  float smallest = INFINITY;
  section *first = nullptr, *last = nullptr;

  for (uint32_t i = 0; i < s->nsections; i++) {
    if (s->sections[i].visible) {
      smallest = fminf(smallest, s->sections[i].h);
      first = first ? first : &s->sections[i];
      last = &s->sections[i];
    }
  }

  float lenience = fminf(smallest / 2, view * 0.05f);
  float centre = FIXED + view * SCROLL_CENTRE + lenience;

  if (s->clicked) {
    s->current = s->clicked;
  }
  else if (s->scroll <= 0) {
    s->current = first;
  }
  else if (s->scroll >= s->most) {
    s->current = last;
  }
  else {
    s->current = first;

    for (uint32_t i = 0; i < s->nsections; i++) {
      section *sec = &s->sections[i];

      if (!sec->visible) {
        continue;
      }

      if (sec->y - s->scroll - centre > 0) {
        break;
      }

      s->current = sec;
    }
  }
}

/* ========================================================================== */
/* geometry in pixels.                                                        */
/* ========================================================================== */

typedef struct {
  float u, top, bottom;
  // the left of the sidebar and of the content, in pixels.
  float sidebar, x0;
  // how far the content is scrolled, and the height it shows.
  float scroll, view;
} geometry;

static geometry geometry_of(const settings *s, const settings_place *at,
                            double time) {
  geometry g = {
    .u = at->unit,
    .top = at->top,
    .bottom = (float)s->c->height,
  };

  g.sidebar = tween_at(&s->sidebar_x, time) * g.u;
  g.x0 = (tween_at(&s->sidebar_w, time) + tween_at(&s->content_x, time)) * g.u;
  g.view = (g.bottom - g.top) / g.u - FIXED;
  g.scroll = s->scroll;
  return g;
}

// where `y` units of what scrolls is on the surface.
static float screen_y(const geometry *g, float y) {
  return g->top + (FIXED + y - g->scroll) * g->u;
}

static civue_rect control_rect(const geometry *g, const item *it) {
  return (civue_rect){g->x0 + PAD_LEFT * g->u, screen_y(g, it->y),
                      g->x0 + (PAD_LEFT + INNER) * g->u,
                      screen_y(g, it->y + it->control_h)};
}

static civue_rect slider_rect(const geometry *g, const item *it) {
  civue_rect r = control_rect(g, it);
  float half = (INNER - 14) / 2;
  float x0 = (float)r.x0 + (9 + half) * g->u;
  float mid = (float)(r.y0 + r.y1) / 2;

  return (civue_rect){x0, mid - SLIDER_HEIGHT / 2 * g->u, x0 + half * g->u,
                      mid + SLIDER_HEIGHT / 2 * g->u};
}

static civue_rect switch_rect(const geometry *g, const item *it) {
  civue_rect r = control_rect(g, it);
  float mid = (float)(r.y0 + r.y1) / 2;
  float x1 = (float)r.x1 - 9 * g->u;

  return (civue_rect){x1 - SWITCH * g->u, mid - 8 * g->u, x1, mid + 8 * g->u};
}

static civue_rect menu_rect(const geometry *g, const settings *s,
                            const item *it, double time) {
  civue_rect r = control_rect(g, it);
  float y0 = (float)r.y1 + tween_at(&it->menu_margin, time) * g->u;

  (void)s;
  return (civue_rect){r.x0, y0, r.x1, y0 + tween_at(&it->menu_h, time) * g->u};
}

static civue_rect revert_rect(const geometry *g, const item *it, double time) {
  return revert_box(&it->revert, control_rect(g, it), g->u, time);
}

// the three buttons under the skin, or the one of the offset hint.
static civue_rect part_rect(const geometry *g, const item *it, uint32_t part) {
  civue_rect r = control_rect(g, it);

  if (it->def->kind == ITEM_OFFSET_HINT) {
    return (civue_rect){r.x0, (float)r.y1 - BUTTON * g->u, r.x1, r.y1};
  }

  float third = INNER / 3;
  float x0 = (float)r.x0 + (third * (float)part + (part ? 2.5f : 0)) * g->u;
  float x1 =
    (float)r.x0 + (third * (float)(part + 1) - (part < 2 ? 2.5f : 0)) * g->u;

  return (civue_rect){x0, r.y0, x1, r.y1};
}

static civue_rect search_rect(const geometry *g, const settings *s) {
  float y = g->top + (HEADER - fminf(HEADER, s->scroll) + 6) * g->u;

  return (civue_rect){g->x0 + PAD_LEFT * g->u, y,
                      g->x0 + (PAD_LEFT + INNER) * g->u, y + SEARCH * g->u};
}

static civue_rect popover_rect(const geometry *g, const settings *s) {
  const item *it = nullptr;

  for (uint32_t i = 0; i < s->sections[1].subs[0].nitems; i++) {
    if (s->sections[1].subs[0].items[i].def->kind == ITEM_SKIN_BUTTONS) {
      it = &s->sections[1].subs[0].items[i];
    }
  }

  civue_rect b = part_rect(g, it, 0);
  float x0 = (float)b.x0;

  return (civue_rect){x0, (float)b.y1 + 10 * g->u, x0 + 250 * g->u,
                      (float)b.y1 + (10 + 20 + 40 + 10 + 40 + 20) * g->u};
}

static target target_at(settings *s, const geometry *g, aoku_vec2 p,
                        double time) {
  float u = g->u;

  if (p.y < g->top) {
    return (target){.kind = ON_TOOLBAR};
  }

  if (s->popover) {
    civue_rect r = popover_rect(g, s);

    if (in(r, p)) {
      civue_rect box = {r.x0 + 20 * u, r.y0 + 20 * u, r.x1 - 20 * u,
                        r.y0 + 60 * u};
      civue_rect save = {r.x0 + 20 * u, r.y1 - 60 * u, r.x1 - 20 * u,
                         r.y1 - 20 * u};

      return (target){.kind = in(box, p)    ? ON_POPOVER_BOX
                              : in(save, p) ? ON_POPOVER_SAVE
                                            : ON_POPOVER};
    }
  }

  float right = g->x0 + PANEL * u;

  if (p.x >= right) {
    return (target){.kind = ON_OUTSIDE};
  }

  if (p.x < g->sidebar + SIDEBAR * u && p.x < g->x0) {
    float y = g->top;

    for (uint32_t i = 0; i < s->nsections; i++) {
      section *sec = &s->sections[i];
      float h = 46 * (sec->def->small ? 0.8f : 1) * u;

      if (p.y >= y && p.y < y + h) {
        return (target){.kind = ON_SIDEBAR, .section = sec};
      }

      y += h;
    }

    return (target){.kind = ON_NOTHING};
  }

  if (in(search_rect(g, s), p)) {
    return (target){.kind = ON_SEARCH};
  }

  // the headers are over what scrolls.
  if (p.y < g->top + (HEADER - fminf(HEADER, s->scroll) + FIXED) * u) {
    return (target){.kind = ON_NOTHING};
  }

  for (uint32_t i = 0; i < s->nsections; i++) {
    section *sec = &s->sections[i];

    if (!sec->visible || p.y < screen_y(g, sec->y) ||
        p.y >= screen_y(g, sec->y + sec->h)) {
      continue;
    }

    // only the section lazer selected takes what is pressed in it.
    if (sec != s->current) {
      return (target){.kind = ON_SECTION, .section = sec};
    }

    for (uint32_t j = 0; j < sec->nsubs; j++) {
      sub *b = &sec->subs[j];

      if (!b->visible) {
        continue;
      }

      float y0 = sec->y + b->y;

      if (b->def->handler && p.y >= screen_y(g, y0) &&
          p.y < screen_y(g, y0 + TOGGLE_HEADER)) {
        return (target){.kind = ON_SUB_HEADER, .section = sec, .sub = b};
      }

      for (uint32_t k = 0; k < b->nitems; k++) {
        item *it = &b->items[k];

        if (!it->visible) {
          continue;
        }

        civue_rect r = control_rect(g, it);
        target t = {.kind = ON_ITEM, .section = sec, .sub = b, .item = it};

        if (it->def->kind == ITEM_DROPDOWN && it->open &&
            in(menu_rect(g, s, it, time), p)) {
          civue_rect m = menu_rect(g, s, it, time);
          float row =
            (p.y - (float)m.y0) / u - BORDER - (9 - BORDER) + it->menu_scroll;

          t.kind = ON_MENU;
          t.index = row >= 0 ? (int32_t)(row / ROW) : -1;

          if (t.index >= (int32_t)it->nchoices) {
            t.index = -1;
          }

          return t;
        }

        if (it->revert.shown && in(revert_rect(g, it, time), p) &&
            p.x >= r.x1) {
          t.kind = ON_REVERT;
          return t;
        }

        if (!in(r, p)) {
          continue;
        }

        switch (it->def->kind) {
          case ITEM_CHECK:
            if (in(switch_rect(g, it), p)) {
              t.kind = ON_SWITCH;
            }

            break;

          case ITEM_SLIDER:
            t.kind = in(slider_rect(g, it), p) ? ON_SLIDER : ON_LABEL;
            break;

          case ITEM_SKIN_BUTTONS:
          case ITEM_OFFSET_HINT:
            for (uint32_t q = 0; q < 3; q++) {
              if (in(part_rect(g, it, q), p)) {
                t.kind = ON_PART;
                t.index = (int32_t)q;
              }
            }

            if (t.kind != ON_PART) {
              t.kind = ON_NOTHING;
            }

            break;

          case ITEM_NO_TABLET:
            t.kind = ON_LINK;
            break;

          case ITEM_NOTE:
            t.kind = ON_NOTHING;
            break;

          default:
            break;
        }

        return t;
      }
    }

    return (target){.kind = ON_SECTION, .section = sec};
  }

  return (target){.kind = ON_NOTHING};
}

/* ========================================================================== */
/* doing.                                                                     */
/* ========================================================================== */

static void scroll_to(settings *s, section *sec, float view) {
  float target = sec->y - view * SCROLL_CENTRE;

  s->scroll_to = clampf(target, 0, s->most);
  s->clicked = sec;
}

static void close_menu(settings *s, double time) {
  item *it = s->menu;

  if (!it) {
    return;
  }

  it->open = false;
  s->menu = nullptr;
  tween_to(&it->menu_h, time, 0, 0, 300, EASE_OUT_QUINT);
  tween_to(&it->menu_alpha, time, 0, 0, 300, EASE_OUT_QUINT);
  tween_to(&it->menu_margin, time, 0, 0, 300, EASE_OUT_QUINT);
  tween_to(&it->chevron, time, 1, 0, 300, EASE_OUT_QUINT);
  s->sounds |= SETTINGS_SOUND_CLOSE;

  if (s->editing == EDIT_DROPDOWN) {
    stop_editing(s, false, time);
  }
}

static void start_editing(settings *s, edit_kind kind, item *it,
                          const char *text, double time) {
  s->editing = kind;
  s->edited = it;
  textbox_set(&s->edit, text, false, time);
  textbox_focus(&s->search, false, time);
  textbox_focus(&s->edit, true, time);
  s->edit.flags = kind == EDIT_SLIDER ? TEXTBOX_NUMBER | TEXTBOX_DECIMAL : 0;

  if (kind == EDIT_SLIDER) {
    textbox_select_all(&s->edit, time);
  }
}

static void slider_text(const item *it, char *out, size_t size) {
  if (it->def->percent) {
    standard(out, size, it->instant * 100, 3, false);
  }
  else {
    standard(out, size, it->instant, 5, false);
  }

  // what is typed has no commas.
  char *w = out;

  for (const char *r = out; *r; r++) {
    if (*r != ',') {
      *w++ = *r;
    }
  }

  *w = 0;
}

static void set_value(settings *s, item *it, double v, double time) {
  if (it->def->kind == ITEM_SLIDER) {
    v = bounded(it->def, v);
  }

  it->instant = v;

  if (v == it->value) {
    return;
  }

  it->value = v;
  it->back.flash = time;
  it->back.flash_color = DARK2;
  it->back.flash_length = 800;
  changed(s, it, time);
}

static void stop_editing(settings *s, bool commit, double time) {
  item *it = s->edited;

  if (s->editing == EDIT_SLIDER && it && commit && s->edit.text) {
    char *end;
    double v = strtod(s->edit.text, &end);

    if (end != s->edit.text) {
      set_value(s, it, it->def->percent ? v / 100 : v, time);
    }
    else {
      it->back.flash = time;
      it->back.flash_color = rgb(0xff0000, 1);
      it->back.flash_length = 200;
    }
  }

  s->editing = EDIT_NONE;
  s->edited = nullptr;
  textbox_focus(&s->edit, false, time);

  if (s->shown) {
    textbox_focus(&s->search, true, time);
  }
}

static void open_menu(settings *s, item *it, double time) {
  if (s->menu) {
    close_menu(s, time);
  }

  it->open = true;
  s->menu = it;
  it->row = it->value >= 0 ? (int32_t)it->value : -1;
  it->menu_scroll = 0;

  float full = menu_full(it);
  float shown = full - 2 * BORDER - 2 * (9 - BORDER);

  if (it->row >= 0 && (float)(it->row + 1) * ROW > shown) {
    it->menu_scroll = (float)(it->row + 1) * ROW - shown;
  }

  it->menu_scroll_to = it->menu_scroll;

  tween_to(&it->menu_h, time, full, 0, 300, EASE_OUT_QUINT);
  tween_to(&it->menu_alpha, time, 1, 0, 300, EASE_OUT_QUINT);
  tween_to(&it->menu_margin, time, 5, 0, 300, EASE_OUT_QUINT);
  tween_to(&it->chevron, time, -1, 0, 300, EASE_OUT_QUINT);
  s->sounds |= SETTINGS_SOUND_OPEN;

  if (it->def->search) {
    start_editing(s, EDIT_DROPDOWN, it, "", time);
  }
}

static void answered(void *ctx, uint32_t button);

static void push_question(settings *s, canvas_icon_kind icon,
                          const char *header, const char *body, bool dangerous,
                          settings_action action, double time) {
  const dialog_button buttons[] = {
    {"Yes. Go for it.", dangerous ? DIALOG_DANGEROUS : DIALOG_OK},
    {dangerous ? "No! Abort mission" : "Cancel", DIALOG_CANCEL},
  };

  s->asking = action;
  dialog_push(s->dialog,
              &(dialog_spec){.icon = icon,
                             .header = header,
                             .body = body,
                             .buttons = buttons,
                             .nbuttons = countof(buttons),
                             .done = answered,
                             .ctx = s},
              time);
}

static double dialog_time;

// a dropdown's choice.
static void choose(settings *s, item *it, uint32_t index, double time) {
  uint32_t was = (uint32_t)it->value;

  close_menu(s, time);

  if (index == was && it->value >= 0) {
    return;
  }

  // lazer's random skin is a choice of another at random.
  if (it->def->from == CHOICES_SKINS &&
      !strcmp(it->choices[index].name, RANDOM_SKIN)) {
    uint32_t others = 0;

    for (uint32_t i = 0; i < it->nchoices; i++) {
      others += i != index && i != was;
    }

    if (!others) {
      return;
    }

    uint32_t pick = arc4random_uniform(others);

    for (uint32_t i = 0; i < it->nchoices; i++) {
      if (i != index && i != was && pick-- == 0) {
        index = i;
        break;
      }
    }
  }

  set_value(s, it, index, time);
}

static item *skin_item(settings *s) {
  return &s->sections[1].subs[0].items[0];
}

static uint32_t current_skin(settings *s) {
  item *it = skin_item(s);

  return s->library ? library_skin_of(s->library, choice_name(it)) : UINT32_MAX;
}

static bool skin_editable(settings *s) {
  uint32_t at = current_skin(s);

  return at != UINT32_MAX && !s->library->skins[at].protected;
}

static void skins_changed(settings *s, double time) {
  item *it = skin_item(s);
  char id[64];

  snprintf(id, sizeof id, "%s", choice_name(it));
  skins_of(s, it);

  uint32_t at = choice_index(it, id);

  // a skin deleted from under it leaves argon.
  if (at == UINT32_MAX) {
    at = choice_index(it, ARGON);
    set_value(s, it, at == UINT32_MAX ? 0 : at, time);
  }
  else {
    it->value = it->instant = at;
  }
}

static void library_changed(settings *s) {
  ask(s, (settings_request){.ask = SETTINGS_LIBRARY});
}

// what a button does that the overlay can do itself, the rest asked of the
// game.
// what lazer's maintenance does to all at once, and whether the song
// select is to know of it.
static const struct {
  bool (*does)(library *l, const storage *s);
  bool tells;
} MASS[SETTINGS_ACTION_COUNT] = {
  [SETTINGS_ACTION_DELETE_BEATMAPS] = {library_delete_all_sets, true},
  [SETTINGS_ACTION_DELETE_VIDEOS] = {library_delete_all_videos, false},
  [SETTINGS_ACTION_RESET_OFFSETS] = {library_reset_all_offsets, true},
  [SETTINGS_ACTION_RESTORE_HIDDEN] = {library_restore_all_hidden, true},
  [SETTINGS_ACTION_DELETE_SKINS] = {library_skins_delete_all, false},
  [SETTINGS_ACTION_DELETE_COLLECTIONS] = {library_delete_all_collections, true},
  [SETTINGS_ACTION_DELETE_SCORES] = {library_delete_all_scores, true},
  [SETTINGS_ACTION_DELETE_PRESETS] = {library_delete_all_presets, true},
  [SETTINGS_ACTION_UNDELETE_PRESETS] = {library_undelete_all_presets, true},
};

static void run(settings *s, settings_action action, double time) {
  library *l = s->library;
  const storage *st = s->storage;

  if (MASS[action].does) {
    if (l) {
      MASS[action].does(l, st);
    }

    if (action == SETTINGS_ACTION_DELETE_SKINS) {
      skins_changed(s, time);
    }

    if (MASS[action].tells) {
      library_changed(s);
    }

    ask(s, (settings_request){.ask = SETTINGS_PRESSED, .action = action});
    return;
  }

  switch (action) {
    case SETTINGS_ACTION_SKIN_DELETE: {
      uint32_t at = current_skin(s);

      if (at != UINT32_MAX && l) {
        library_skin_delete(l, st, at);
        skins_changed(s, time);
      }

      break;
    }

    case SETTINGS_ACTION_SKIN_EXPORT: {
      uint32_t at = current_skin(s);
      static char path[2048];

      if (at != UINT32_MAX && l &&
          library_skin_export(l, st, at, path, sizeof path)) {
        ask(s, (settings_request){
                 .ask = SETTINGS_PRESSED, .action = action, .text = path});
        return;
      }

      break;
    }

    case SETTINGS_ACTION_APPLY_OFFSET: {
      double offset;
      item *it = find(s, "AudioOffset");

      if (it && suggestion(s, &offset)) {
        set_value(s, it, offset, time);
      }

      // lazer forgets the plays once applied.
      s->noffsets = 0;
      break;
    }

    default:
      break;
  }

  ask(s, (settings_request){.ask = SETTINGS_PRESSED, .action = action});
}

static void answered(void *ctx, uint32_t button) {
  settings *s = ctx;

  if (button == 0) {
    run(s, s->asking, dialog_time);
  }

  s->asking = SETTINGS_ACTION_NONE;
}

static void press_button(settings *s, item *it, double time) {
  const item_def *d = it->def;

  it->flashed = time;
  s->sounds |= SETTINGS_SOUND_BUTTON_SELECT;

  if (d->dangerous && d->body) {
    push_question(s, ICON_TRASH, "Caution", d->body, true, d->action, time);
    return;
  }

  if (d->action == SETTINGS_ACTION_BINDINGS) {
    close_menu(s, time);
    stop_editing(s, true, time);
    show_keys(s, true, time);
    return;
  }

  run(s, d->action, time);
}

static void press_part(settings *s, item *it, uint32_t part, double time) {
  it->flashed = time;

  if (it->def->kind == ITEM_OFFSET_HINT) {
    double offset;

    if (suggestion(s, &offset) &&
        fabs(offset - settings_number(s, "AudioOffset")) >= 1) {
      s->sounds |= SETTINGS_SOUND_BUTTON_SELECT;
      run(s, SETTINGS_ACTION_APPLY_OFFSET, time);
    }

    return;
  }

  if (!skin_editable(s)) {
    return;
  }

  s->sounds |= SETTINGS_SOUND_BUTTON_SELECT;

  switch (part) {
    case 0: {
      uint32_t at = current_skin(s);

      s->popover = true;
      tween_set(&s->popover_alpha, 0);
      tween_to(&s->popover_alpha, time, 1, 0, 200, EASE_OUT_QUINT);
      start_editing(s, EDIT_RENAME, it, s->library->skins[at].name, time);
      textbox_select_all(&s->edit, time);
      break;
    }

    case 1:
      run(s, SETTINGS_ACTION_SKIN_EXPORT, time);
      break;

    default: {
      uint32_t at = current_skin(s);

      push_question(
        s, ICON_TRASH, "Are you sure you want to delete the following:",
        s->library->skins[at].name, true, SETTINGS_ACTION_SKIN_DELETE, time);
      break;
    }
  }
}

static void rename_skin(settings *s, double time) {
  uint32_t at = current_skin(s);

  if (at != UINT32_MAX && s->edit.text && *s->edit.text) {
    library_skin_rename(s->library, s->storage, at, s->edit.text);
    skins_changed(s, time);
    ask(s, (settings_request){.ask = SETTINGS_CHANGED,
                              .store = SETTINGS_GAME,
                              .key = "Skin",
                              .text = choice_name(skin_item(s))});
  }

  s->popover = false;
  stop_editing(s, false, time);
}

// lazer's OsuSliderBar: a notch, higher the further along.
static void notch(settings *s, item *it, double time) {
  const item_def *d = it->def;

  if (time - it->notched <= 30 || it->instant == it->notch_value) {
    return;
  }

  float along = (float)((it->instant - d->min) / (d->max - d->min));

  it->notched = time;
  it->notch_value = it->instant;
  s->notch_rate =
    0.99f + (float)arc4random_uniform(1000) / 1000 * 0.02f + along * 0.2f;

  if (along <= 0 || along >= 1) {
    s->notch_rate -= 0.5f;
  }

  s->sounds |= SETTINGS_SOUND_NOTCH;
}

static void slide_to(settings *s, const geometry *g, item *it, float x,
                     double time) {
  civue_rect r = slider_rect(g, it);
  const item_def *d = it->def;
  float usable = ((float)(r.x1 - r.x0) / g->u - NUB);
  float along = clampf((x - (float)r.x0) / g->u - NUB / 2, 0, usable) / usable;
  double v = bounded(d, d->min + along * (d->max - d->min));

  if (v != it->instant) {
    it->instant = v;
    notch(s, it, time);

    if (!d->commit) {
      set_value(s, it, v, time);
    }
  }
}

static void toggle(settings *s, item *it, double time) {
  if (disabled(s, it, nullptr)) {
    return;
  }

  set_value(s, it, it->value != 0 ? 0 : 1, time);
  s->sounds |=
    it->value != 0 ? SETTINGS_SOUND_CHECK_ON : SETTINGS_SOUND_CHECK_OFF;
}

static void toggle_handler(settings *s, sub *b, double time) {
  if (!b->def->toggleable) {
    return;
  }

  b->enabled = !b->enabled;
  tween_to(&b->open, time, b->enabled ? 1 : 0, 0, 300, EASE_OUT_QUINT);
  s->sounds |= b->enabled ? SETTINGS_SOUND_CHECK_ON : SETTINGS_SOUND_CHECK_OFF;
  input_write(s->storage, b->def->handler, "Enabled",
              b->enabled ? "true" : "false");
  ask(s, (settings_request){.ask = SETTINGS_CHANGED,
                            .store = SETTINGS_INPUT,
                            .key = "Enabled",
                            .owner = b->def->handler,
                            .number = b->enabled});
}

static void revert(settings *s, item *it, double time) {
  double def = default_of(s, it);

  s->sounds |= SETTINGS_SOUND_SELECT;

  if (def >= 0 || it->def->kind != ITEM_DROPDOWN) {
    set_value(s, it, def, time);
  }
}

/* ========================================================================== */
/* events.                                                                    */
/* ========================================================================== */

static void hover_sound(settings *s, uint32_t sound, double time) {
  if (time - s->hover_sound >= HOVER_DEBOUNCE) {
    s->hover_sound = time;
    s->sounds |= sound;
  }
}

static bool same_target(target a, target b) {
  return a.kind == b.kind && a.section == b.section && a.sub == b.sub &&
         a.item == b.item && a.index == b.index;
}

static void hovered(settings *s, target t, double time) {
  target was = s->hover;

  s->hover = t;

  if (same_target(t, was)) {
    return;
  }

  // what each thing under the pointer is, for their looks.
  for (uint32_t i = 0; i < s->nsections; i++) {
    section *sec = &s->sections[i];
    bool on_button = t.kind == ON_SIDEBAR && t.section == sec;

    if (on_button && !sec->button.hovered) {
      hover_sound(s, SETTINGS_SOUND_SIDEBAR_HOVER, time);
    }

    sec->button.hovered = on_button;
    sec->hovered = (t.kind >= ON_SECTION && t.kind != ON_POPOVER &&
                    t.kind != ON_POPOVER_BOX && t.kind != ON_POPOVER_SAVE) &&
                   t.section == sec;
  }

  if (was.item && was.item != t.item) {
    was.item->hovered = false;
    was.item->switch_hovered = false;
    was.item->slider_hovered = false;
    was.item->revert.hovered = false;
    was.item->part = -1;
  }

  if (was.sub && was.sub != t.sub) {
    was.sub->header_hovered = false;
  }

  if (t.sub) {
    bool on = t.kind == ON_SUB_HEADER;

    if (on && !t.sub->header_hovered) {
      hover_sound(s, SETTINGS_SOUND_HOVER, time);
    }

    t.sub->header_hovered = on;
  }

  item *it = t.item;

  if (!it) {
    return;
  }

  bool control = t.kind != ON_REVERT && t.kind != ON_MENU;
  bool off = disabled(s, it, nullptr);

  if (control && !it->hovered && !off &&
      (it->def->kind == ITEM_CHECK || it->def->kind == ITEM_SLIDER ||
       it->def->kind == ITEM_DROPDOWN)) {
    hover_sound(s, SETTINGS_SOUND_HOVER, time);
  }

  if (control && !it->hovered && it->def->kind == ITEM_BUTTON) {
    hover_sound(s, SETTINGS_SOUND_BUTTON_HOVER, time);
  }

  if (t.kind == ON_PART && it->part != t.index) {
    hover_sound(s, SETTINGS_SOUND_BUTTON_HOVER, time);
  }

  if (t.kind == ON_REVERT && !it->revert.hovered) {
    hover_sound(s, SETTINGS_SOUND_HOVER, time);
  }

  it->hovered = control;
  it->switch_hovered = t.kind == ON_SWITCH;
  it->slider_hovered = t.kind == ON_SLIDER;
  it->revert.hovered = t.kind == ON_REVERT;
  it->part = t.kind == ON_PART ? t.index : -1;

  if (t.kind == ON_MENU && t.index >= 0) {
    it->row = t.index;
  }
}

static void down(settings *s, const geometry *g, const cirface_event *e,
                 double time) {
  target t = target_at(s, g, s->pointer, time);

  s->down = t;
  s->down_at = s->pointer;
  s->held = true;
  s->dragging_scroll = false;
  s->selecting = false;

  if (e->button != 0) {
    return;
  }

  float y = s->pointer.y / g->u;

  // the menu of a dropdown scrolls on its own.
  if (t.kind == ON_MENU) {
    s->drag_scroll = t.item->menu_scroll;
    scroll_grab(&t.item->menu_motion, t.item->menu_scroll,
                &t.item->menu_scroll_to, y, time);
  }
  else {
    s->drag_scroll = s->scroll;
    scroll_grab(&s->motion, s->scroll, &s->scroll_to, y, time);
  }

  // a dropdown open closes with a press anywhere else.
  if (s->menu && t.item != s->menu) {
    close_menu(s, time);
  }

  if (s->popover && t.kind != ON_POPOVER && t.kind != ON_POPOVER_BOX &&
      t.kind != ON_POPOVER_SAVE) {
    s->popover = false;
    stop_editing(s, false, time);
  }

  if (t.kind == ON_POPOVER_BOX) {
    civue_rect r = popover_rect(g, s);

    textbox_press(&s->edit,
                  (s->pointer.x - (float)r.x0) / g->u - 20 - 9 -
                    tween_at(&s->edit.slide, time),
                  (e->mods & CIRFACE_MOD_SHIFT) != 0, time);
    s->selecting = true;
    return;
  }

  if (t.kind == ON_SEARCH) {
    civue_rect r = search_rect(g, s);

    if (s->editing != EDIT_NONE) {
      stop_editing(s, true, time);
    }

    textbox_focus(&s->search, true, time);
    textbox_press(&s->search,
                  (s->pointer.x - (float)r.x0) / g->u -
                    tween_at(&s->search.slide, time),
                  (e->mods & CIRFACE_MOD_SHIFT) != 0, time);
    s->selecting = true;
    return;
  }

  item *it = t.item;

  if (s->editing == EDIT_SLIDER && it != s->edited) {
    stop_editing(s, true, time);
  }

  if (!it) {
    return;
  }

  if (t.kind == ON_SLIDER && !disabled(s, it, nullptr)) {
    it->dragging = true;
    slide_to(s, g, it, s->pointer.x, time);
    return;
  }

  if (t.kind == ON_LABEL && s->editing == EDIT_SLIDER && s->edited == it) {
    civue_rect r = control_rect(g, it);

    textbox_press(&s->edit, (s->pointer.x - (float)r.x0) / g->u - 9,
                  (e->mods & CIRFACE_MOD_SHIFT) != 0, time);
    s->selecting = true;
    return;
  }

  if (t.kind == ON_ITEM && it->def->kind == ITEM_BUTTON) {
    it->pressed = true;
    tween_to(&it->scale, time, 0.9f, 0, 4000, EASE_OUT_QUINT);
  }

  if (t.kind == ON_PART) {
    it->part_pressed = t.index;
    tween_to(&it->part_scale[t.index], time, 0.9f, 0, 4000, EASE_OUT_QUINT);
  }
}

static void up(settings *s, const geometry *g, const cirface_event *e,
               double time) {
  target t = target_at(s, g, s->pointer, time);
  target was = s->down;
  bool dragged = s->dragging_scroll;
  item *it = was.item;

  s->held = false;
  s->dragging_scroll = false;

  if (dragged && was.kind == ON_MENU) {
    scroll_fling(&it->menu_motion, it->menu_scroll, &it->menu_scroll_to,
                 menu_extent(it), time);
  }
  else if (dragged) {
    scroll_fling(&s->motion, s->scroll, &s->scroll_to, s->most, time);
  }

  if (it && it->pressed) {
    it->pressed = false;
    tween_to(&it->scale, time, 1, 0, 1000, EASE_OUT_ELASTIC);
  }

  if (it && it->part_pressed >= 0) {
    tween_to(&it->part_scale[it->part_pressed], time, 1, 0, 1000,
             EASE_OUT_ELASTIC);
    it->part_pressed = -1;
  }

  if (it && it->dragging) {
    it->dragging = false;

    // lazer's TransferValueOnCommit: kept once let go.
    set_value(s, it, it->instant, time);
    return;
  }

  if (s->selecting) {
    s->selecting = false;

    if (was.kind == ON_SEARCH) {
      s->search.clicked = time;
    }
    else {
      s->edit.clicked = time;
    }

    return;
  }

  if (e->button != 0 || dragged || !same_target(t, was)) {
    return;
  }

  bool twice = time - s->last_press < DOUBLE_CLICK;

  s->last_press = time;

  switch (t.kind) {
    case ON_OUTSIDE:
      settings_show(s, false, time);
      return;

    case ON_SIDEBAR:
      s->sounds |= SETTINGS_SOUND_SIDEBAR_SELECT;
      scroll_to(s, t.section, g->view);
      return;

    case ON_SECTION:
      if (t.section != s->current) {
        scroll_to(s, t.section, g->view);
      }

      return;

    case ON_SUB_HEADER:
      toggle_handler(s, t.sub, time);
      return;

    case ON_REVERT:
      revert(s, it, time);
      return;

    case ON_POPOVER_SAVE:
      s->sounds |= SETTINGS_SOUND_BUTTON_SELECT;
      rename_skin(s, time);
      return;

    case ON_LINK:
      ask(s, (settings_request){
               .ask = SETTINGS_PRESSED,
               .action = SETTINGS_ACTION_LINK,
               .text = "https://opentabletdriver.net/Wiki/FAQ/General"});
      return;

    case ON_PART:
      press_part(s, it, (uint32_t)t.index, time);
      return;

    case ON_MENU:
      if (t.index >= 0) {
        choose(s, it, (uint32_t)t.index, time);
      }

      return;

    default:
      break;
  }

  if (!it || disabled(s, it, nullptr)) {
    return;
  }

  switch (it->def->kind) {
    case ITEM_CHECK:
      toggle(s, it, time);
      return;

    case ITEM_SLIDER:
      // a double click on the nub puts it back.
      if (t.kind == ON_SLIDER && twice) {
        revert(s, it, time);
        return;
      }

      if (t.kind == ON_LABEL && s->editing != EDIT_SLIDER) {
        char text[64];

        slider_text(it, text, sizeof text);
        start_editing(s, EDIT_SLIDER, it, text, time);
      }

      return;

    case ITEM_DROPDOWN:
      if (it->open) {
        close_menu(s, time);
      }
      else {
        open_menu(s, it, time);
      }

      return;

    case ITEM_BUTTON:
      press_button(s, it, time);
      return;

    default:
      return;
  }
}

static void drag(settings *s, const geometry *g, double time) {
  target t = s->down;

  if (t.item && t.item->dragging) {
    slide_to(s, g, t.item, s->pointer.x, time);
    return;
  }

  if (s->selecting) {
    if (t.kind == ON_SEARCH) {
      civue_rect r = search_rect(g, s);

      textbox_drag(&s->search,
                   (s->pointer.x - (float)r.x0) / g->u -
                     tween_at(&s->search.slide, time),
                   time);
    }
    else if (s->edited) {
      civue_rect r = control_rect(g, s->edited);

      textbox_drag(&s->edit, (s->pointer.x - (float)r.x0) / g->u - 9, time);
    }

    return;
  }

  // lazer's ScrollContainer follows a drag on what does not take it.
  if (t.kind == ON_SIDEBAR || t.kind == ON_OUTSIDE || t.kind == ON_TOOLBAR) {
    return;
  }

  float dy = s->pointer.y - s->down_at.y;

  if (!s->dragging_scroll && fabsf(dy) / g->u < DRAG_DISTANCE) {
    return;
  }

  s->dragging_scroll = true;

  float to = s->drag_scroll - dy / g->u;

  if (t.kind == ON_MENU) {
    item *it = t.item;

    scroll_follow(&it->menu_motion, s->pointer.y / g->u, time);
    it->menu_scroll = it->menu_scroll_to =
      scroll_dragged(&it->menu_motion, to, menu_extent(it));
    return;
  }

  scroll_follow(&s->motion, s->pointer.y / g->u, time);
  s->scroll = s->scroll_to = scroll_dragged(&s->motion, to, s->most);
  s->clicked = nullptr;
}

static textbox *typing(settings *s) {
  return s->editing != EDIT_NONE ? &s->edit : &s->search;
}

static void key(settings *s, const geometry *g, const cirface_event *e,
                double time) {
  bool command = e->mods & (CIRFACE_MOD_SUPER | CIRFACE_MOD_CONTROL);
  bool control = e->mods & CIRFACE_MOD_CONTROL;

  if (e->key == CIRFACE_KEY_ESCAPE) {
    if (s->popover) {
      s->popover = false;
      stop_editing(s, false, time);
    }
    else if (s->menu) {
      close_menu(s, time);
    }
    else if (s->editing != EDIT_NONE) {
      stop_editing(s, false, time);
    }
    else if (s->search.count) {
      textbox_set(&s->search, "", true, time);
    }
    else {
      settings_show(s, false, time);
    }

    return;
  }

  // ctrl and o: lazer's ToggleSettings.
  if (control && e->key == CIRFACE_KEY_O) {
    settings_show(s, false, time);
    return;
  }

  item *menu = s->menu;

  if (menu && (e->key == CIRFACE_KEY_UP || e->key == CIRFACE_KEY_DOWN)) {
    int32_t step = e->key == CIRFACE_KEY_UP ? -1 : 1;
    int32_t at = menu->row < 0 ? (int32_t)menu->value : menu->row;

    menu->row =
      (int32_t)clampf((float)(at + step), 0, (float)menu->nchoices - 1);
    return;
  }

  if (menu && e->key == CIRFACE_KEY_ENTER) {
    if (menu->row >= 0) {
      choose(s, menu, (uint32_t)menu->row, time);
    }

    return;
  }

  if (e->key == CIRFACE_KEY_ENTER && s->popover) {
    rename_skin(s, time);
    return;
  }

  if (e->key == CIRFACE_KEY_ENTER && s->editing == EDIT_SLIDER) {
    stop_editing(s, true, time);
    return;
  }

  // a dropdown open takes what is typed to search it.
  if (menu && s->editing != EDIT_DROPDOWN && e->text[0] && !command) {
    start_editing(s, EDIT_DROPDOWN, menu, "", time);
  }

  (void)g;
  textbox_key(typing(s), e, time);
}

// where the sub panel is: right of what is left of the settings.
static bindings_place keys_place(const settings *s, const geometry *g,
                                 double time) {
  float sidebar = g->sidebar + tween_at(&s->sidebar_w, time) * g->u;

  return (bindings_place){
    .unit = g->u, .top = g->top, .left = fmaxf(sidebar, g->x0 + PANEL * g->u)};
}

bool settings_event(settings *s, const cirface_event *e,
                    const settings_place *at, double time) {
  geometry g = geometry_of(s, at, time);

  dialog_time = time;

  if (dialog_shown(s->dialog)) {
    return dialog_event(s->dialog, e,
                        &(dialog_place){.unit = at->unit, .top = at->top},
                        time) ||
           true;
  }

  if (!s->shown) {
    return false;
  }

  // the sub panel takes everything while it is open, a click beside it
  // closing it.
  if (s->keying) {
    bindings_place there = keys_place(s, &g, time);
    bool taken = bindings_event(s->keys, e, &there, time);

    if (!bindings_shown(s->keys)) {
      show_keys(s, false, time);
    }

    return taken;
  }

  switch (e->kind) {
    case CIRFACE_EVENT_POINTER: {
      s->pointer = (aoku_vec2){e->x, e->y};

      if (s->held) {
        drag(s, &g, time);
      }

      target t = target_at(s, &g, s->pointer, time);

      hovered(s, t, time);
      return t.kind != ON_TOOLBAR;
    }

    case CIRFACE_EVENT_BUTTON_DOWN: {
      s->pointer = (aoku_vec2){e->x, e->y};

      target t = target_at(s, &g, s->pointer, time);

      if (t.kind == ON_TOOLBAR) {
        return false;
      }

      down(s, &g, e, time);
      return true;
    }

    case CIRFACE_EVENT_BUTTON_UP: {
      bool held = s->held;

      s->pointer = (aoku_vec2){e->x, e->y};

      if (!held) {
        return target_at(s, &g, s->pointer, time).kind != ON_TOOLBAR;
      }

      up(s, &g, e, time);
      return true;
    }

    case CIRFACE_EVENT_SCROLL: {
      target t = target_at(s, &g, (aoku_vec2){e->x, e->y}, time);

      if (t.kind == ON_TOOLBAR || t.kind == ON_OUTSIDE) {
        return false;
      }

      if (t.kind == ON_MENU && s->menu) {
        item *it = s->menu;

        scroll_wheel(&it->menu_motion, &it->menu_scroll_to, menu_extent(it),
                     scroll_lines(s->c, e->dy), e->precise);
        return true;
      }

      if (t.kind == ON_SIDEBAR) {
        return true;
      }

      scroll_wheel(&s->motion, &s->scroll_to, s->most,
                   scroll_lines(s->c, e->dy), e->precise);
      s->clicked = nullptr;
      return true;
    }

    case CIRFACE_EVENT_KEY_DOWN:
      key(s, &g, e, time);
      return true;

    case CIRFACE_EVENT_KEY_UP:
      return true;

    default:
      return false;
  }
}

bool settings_asked(settings *s, settings_request *r) {
  if (!s->nasks) {
    return false;
  }

  *r = s->asks[s->first_ask];
  s->first_ask = (s->first_ask + 1) % ASKS;
  s->nasks--;
  return true;
}

uint32_t settings_sounds(settings *s, float *notch_rate) {
  uint32_t sounds = s->sounds | bindings_sounds(s->keys);
  uint32_t typed = textbox_sounds(&s->search) | textbox_sounds(&s->edit);

  for (uint32_t i = 0; i < TEXTBOX_SOUND_COUNT; i++) {
    if (typed & 1u << i) {
      sounds |= SETTINGS_SOUND_TYPE << i;
    }
  }

  s->sounds = 0;

  if (notch_rate) {
    *notch_rate = s->notch_rate;
  }

  return sounds;
}

dialog *settings_dialog(const settings *s) {
  return s->dialog;
}

/* ========================================================================== */
/* drawing.                                                                   */
/* ========================================================================== */

// lazer's FormFieldCaption: its text, and the question mark of its hint.
static void draw_caption(settings *s, item *it, float x, float y, float width,
                         civue_color color, float u) {
  const wrapped *w =
    wrap(s->c, &it->caption, it->def->caption, CAPTION, 400, width, u);
  float last = say_lines(s->c, w, x, y, CAPTION, 400, color, 0, u);

  if (hint_of(s, it) && w->count) {
    float line = y + (float)(w->count - 1) * CAPTION * u;

    canvas_icon(
      s->c, ICON_QUESTION,
      (aoku_vec2){x + (last + 5 + 5) * u, line + (CAPTION - 5 + 1) * u}, 10 * u,
      color);
  }
}

static void draw_revert(settings *s, const geometry *g, item *it, double time) {
  revert_draw(s->c, &it->revert, can_revert(s, it), control_rect(g, it), g->u,
              time);
}

static void draw_note(settings *s, const geometry *g, item *it, float y,
                      double time) {
  float alpha = tween_at(&it->note_alpha, time);
  float u = g->u;

  if (!it->note || alpha <= 0) {
    return;
  }

  civue_color back, text;

  switch (it->note_kind) {
    case NOTE_WARNING:
      back = rgb(ORANGE1, 1);
      text = BACKGROUND5;
      break;

    case NOTE_CRITICAL:
      back = rgb(RED1, 1);
      text = BACKGROUND5;
      break;

    default:
      back = DARK2;
      text = CONTENT2;
      break;
  }

  const wrapped *w =
    wrap(s->c, &it->note_lines, it->note, CAPTION, 600, INNER - 16, u);
  float h = 8 + (float)w->count * CAPTION + 8;
  float x0 = g->x0 + PAD_LEFT * u;
  civue_rect r = {x0, y, x0 + INNER * u, y + h * u};

  civue_dl_fill(&s->c->list, r, CORNER * u, fade(back, alpha));
  say_lines(s->c, w, x0 + 8 * u, y + 8 * u, CAPTION, 600, fade(text, alpha), 0,
            u);
}

static void draw_switch(settings *s, civue_rect r, float width,
                        civue_color fill, civue_color border, float u) {
  float w = (float)(r.x1 - r.x0) * width;
  float mid = (float)(r.x0 + r.x1) / 2;
  civue_rect in = {mid - w / 2, r.y0, mid + w / 2, r.y1};
  float radius = fminf((float)(in.x1 - in.x0), (float)(in.y1 - in.y0)) / 2;

  civue_dl_rect(&s->c->list, in, (float[4]){radius, radius, radius, radius},
                fill, border, 3.2f * u);
}

static void draw_check(settings *s, const geometry *g, item *it, double time) {
  float u = g->u;
  civue_rect r = control_rect(g, it);
  bool off = disabled(s, it, nullptr);
  bool on = it->value != 0;

  back_style(&it->back,
             off           ? STYLE_DISABLED
             : it->hovered ? STYLE_HOVERED
                           : STYLE_NORMAL,
             time);
  back_draw(s->c, &it->back, r, u, time);

  float lines = caption_height(s, it, INNER - 18 - SWITCH - 5, u);
  float top = ((float)(r.y0 + r.y1) - lines * u) / 2;

  draw_caption(s, it, (float)r.x0 + 9 * u, top, INNER - 18 - SWITCH - 5,
               off ? BACKGROUND1 : CONTENT2, u);

  civue_color border = it->switch_hovered ? HIGHLIGHT1
                       : on               ? darker(HIGHLIGHT1, 0.1f)
                                          : LIGHT4;
  civue_color fill = on ? border : fade(BACKGROUND5, 0);

  if (off) {
    fill = darker(fill, 0.4f);
    border = darker(border, 0.4f);
  }

  paint_to(&it->switch_fill, time, fill, 250, EASE_OUT_QUINT);
  paint_to(&it->switch_border, time, border, 250, EASE_OUT_QUINT);

  if (on && it->switch_width.to != 1) {
    tween_to(&it->switch_width, time, 1, 0, 200, EASE_OUT_ELASTIC_QUARTER);
  }
  else if (!on && it->switch_width.to != 0.75f) {
    tween_to(&it->switch_width, time, 0.75f, 0, 120, EASE_OUT_EXPO);
  }

  draw_switch(s, switch_rect(g, it), tween_at(&it->switch_width, time),
              paint_at(&it->switch_fill, time),
              paint_at(&it->switch_border, time), u);
}

static void draw_slider(settings *s, const geometry *g, item *it, double time) {
  float u = g->u;
  const item_def *d = it->def;
  civue_rect r = control_rect(g, it);
  bool off = disabled(s, it, nullptr);
  bool editing = s->editing == EDIT_SLIDER && s->edited == it;
  float half = (INNER - 14) / 2;
  char label[64];

  if (!it->dragging) {
    it->instant = it->value;
  }

  back_style(&it->back,
             off                           ? STYLE_DISABLED
             : editing                     ? STYLE_FOCUSED
             : it->hovered || it->dragging ? STYLE_HOVERED
                                           : STYLE_NORMAL,
             time);
  back_draw(s->c, &it->back, r, u, time);

  float x = (float)r.x0 + 9 * u;
  float y = (float)r.y0 + (5 + 4) * u;
  float lines = caption_height(s, it, half - 10, u);

  draw_caption(s, it, x, y, half - 10, off ? BACKGROUND1 : CONTENT2, u);
  y += (lines + 4) * u;

  if (editing) {
    textbox_draw(&s->edit,
                 &(textbox_look){.unfocused = {},
                                 .focused = {},
                                 .text = off ? BACKGROUND1 : CONTENT1,
                                 .placeholder_color = FOREGROUND1,
                                 .selection = BACKGROUND1,
                                 .middle = LABEL / 2},
                 (civue_rect){x, y, x + (half - 10) * u, y + LABEL * u}, u,
                 time);
  }
  else {
    label_of(d, it->instant, label, sizeof label);
    say_cut(s->c, label, x, y, LABEL, 400, off ? BACKGROUND1 : CONTENT1,
            half - 10 - 5, u);
  }

  // its InnerSlider.
  civue_rect bar = slider_rect(g, it);
  float usable = ((float)(bar.x1 - bar.x0) / u - NUB);
  float along = (float)((it->instant - d->min) / (d->max - d->min));
  float def = (float)((d->def - d->min) / (d->max - d->min));
  bool lit = it->slider_hovered || it->dragging;

  if (it->nub.to != along) {
    tween_to(&it->nub, time, along, 0, 250, EASE_OUT_ELASTIC_QUARTER);
  }

  float line = is_default(s, it) ? 28 : 6;

  if (it->line.to != line) {
    tween_to(&it->line, time, line, 0, 250, EASE_OUT_ELASTIC_QUARTER);
  }

  civue_color nub = lit ? HIGHLIGHT1 : darker(HIGHLIGHT1, 0.1f);
  civue_color left = LIGHT4;

  if (off) {
    nub = darker(nub, 0.4f);
    left = darker(left, 0.4f);
  }

  paint_to(&it->nub_color, time, nub, 250, EASE_OUT_QUINT);
  paint_to(&it->left_color, time, left, 250, EASE_OUT_QUINT);
  paint_to(&it->line_color, time, lit ? lighter(CONTENT1, 0.4f) : CONTENT2, 250,
           EASE_OUT_QUINT);

  float nx = (float)bar.x0 + (NUB / 2 + tween_at(&it->nub, time) * usable) * u;
  float radius = CORNER * u;

  civue_dl_push_round(&s->c->list, bar,
                      (float[4]){radius, radius, radius, radius});
  civue_dl_fill(&s->c->list, (civue_rect){bar.x0, bar.y0, nx, bar.y1}, 0,
                paint_at(&it->left_color, time));
  civue_dl_fill(&s->c->list, (civue_rect){nx, bar.y0, bar.x1, bar.y1}, 0,
                BACKGROUND5);
  civue_dl_pop_round(&s->c->list);
  civue_dl_fill(
    &s->c->list,
    (civue_rect){nx - NUB / 2 * u, bar.y0, nx + NUB / 2 * u, bar.y1},
    NUB / 2 * u, paint_at(&it->nub_color, time));

  float lx = (float)bar.x0 + (NUB / 2 + def * usable) * u;
  float lh = tween_at(&it->line, time) * u / 2;
  float my = (float)(bar.y0 + bar.y1) / 2;
  uint32_t first = s->c->list.quads.len;

  civue_dl_fill(&s->c->list,
                (civue_rect){lx - 2 * u, my - lh, lx + 2 * u, my + lh}, 2 * u,
                fade(paint_at(&it->line_color, time), 0.3f));
  canvas_added_since(s->c, first);
}

static void draw_menu(settings *s, const geometry *g, item *it, double time) {
  float alpha = tween_at(&it->menu_alpha, time);
  float u = g->u;

  if (alpha <= 0) {
    return;
  }

  canvas *c = s->c;
  civue_rect r = menu_rect(g, s, it, time);
  float radius = CORNER * u;
  const float radii[4] = {radius, radius, radius, radius};
  uint32_t first = c->list.quads.len;
  const char *term =
    s->editing == EDIT_DROPDOWN && s->edited == it && s->edit.text
      ? s->edit.text
      : "";

  if ((float)(r.y1 - r.y0) <= 0) {
    return;
  }

  civue_dl_fill(&c->list, r, radius, BACKGROUND5);
  civue_dl_push_round(&c->list, r, radii);
  civue_dl_push_clip(
    &c->list, (civue_rect){r.x0, r.y0 + BORDER * u, r.x1, r.y1 - BORDER * u});

  float y = (float)r.y0 + (BORDER + 9 - BORDER - it->menu_scroll) * u;
  float x0 = (float)r.x0 + (BORDER + 9) * u;
  float x1 = (float)r.x1 - (BORDER + 9) * u;
  for (uint32_t i = 0; i < it->nchoices; i++) {
    const item_choice *ch = &it->choices[i];

    if (*term && !contains(ch->label, term)) {
      continue;
    }

    civue_rect row = {x0, y, x1, y + ROW * u};
    bool selected = it->value >= 0 && (uint32_t)it->value == i;
    bool hover = it->row == (int32_t)i;

    if (hover || selected) {
      civue_dl_fill(&c->list, row, radius, hover ? LIGHT4 : BACKGROUND3);
    }

    if (hover) {
      canvas_icon(c, ICON_RIGHT,
                  (aoku_vec2){x0 + (2 + 3 + 4) * u, y + (ROW / 2 + 1) * u},
                  8 * u, BACKGROUND5);
    }

    say_cut(s->c, ch->label, x0 + (2 + 15) * u, y + 2 * u, LABEL, 400,
            CANVAS_WHITE, (x1 - x0) / u - 19, u);
    y += ROW * u;
  }

  civue_dl_pop_clip(&c->list);
  civue_dl_pop_round(&c->list);
  civue_dl_rect(&c->list, r, radii, (civue_color){}, HIGHLIGHT1, BORDER * u);
  canvas_fade_since(c, first, alpha);
}

static void draw_dropdown(settings *s, const geometry *g, item *it,
                          double time) {
  float u = g->u;
  civue_rect r = control_rect(g, it);
  bool off = disabled(s, it, nullptr);
  bool searching = s->editing == EDIT_DROPDOWN && s->edited == it;

  back_style(&it->back,
             off           ? STYLE_DISABLED
             : it->open    ? STYLE_FOCUSED
             : it->hovered ? STYLE_HOVERED
                           : STYLE_NORMAL,
             time);
  back_draw(s->c, &it->back, r, u, time);

  float x = (float)r.x0 + 9 * u;
  float y = (float)r.y0 + 9 * u;
  float lines = caption_height(s, it, INNER - 18, u);

  draw_caption(s, it, x, y, INNER - 18, off ? BACKGROUND1 : CONTENT2, u);
  y += (lines + 4) * u;

  bool term = searching && s->edit.count;

  if (searching && (it->def->search || term)) {
    textbox_draw(&s->edit,
                 &(textbox_look){.text = CONTENT1,
                                 .placeholder_color = FOREGROUND1,
                                 .selection = BACKGROUND1,
                                 .middle = LABEL / 2,
                                 .placeholder = "type to search"},
                 (civue_rect){x, y, (float)r.x1 - 34 * u, y + LABEL * u}, u,
                 time);
  }
  else {
    say_cut(s->c, choice_label(it), x, y, LABEL, 400,
            off ? BACKGROUND1 : CONTENT1, INNER - 18 - 25, u);
  }

  // lazer flips it upside down as its menu opens.
  float flip = tween_at(&it->chevron, time);

  canvas_icon(
    s->c, flip >= 0 ? ICON_DOWN : ICON_UP,
    (aoku_vec2){(float)r.x1 - (9 + 5 + 8) * u, (float)r.y1 - (9 + 8) * u},
    16 * u, off ? BACKGROUND1 : CONTENT1);

  draw_menu(s, g, it, time);
}

static void draw_button(settings *s, const geometry *g, item *it, double time) {
  civue_rect r = control_rect(g, it);
  civue_color color = it->def->dangerous ? rgb(PINK3, 1)
                      : it->def->color   ? rgb(it->def->color, 1)
                                         : COLOUR3;

  draw_rounded(s->c, r, it->def->caption, color, it->hovered, true, &it->scale,
               &it->button_color, it->flashed, g->u, time);
}

static void draw_parts(settings *s, const geometry *g, item *it, double time) {
  static const char *const SKIN[] = {"Rename...", "Export", "Delete"};
  float u = g->u;

  if (it->def->kind == ITEM_OFFSET_HINT) {
    civue_rect r = control_rect(g, it);
    double offset;
    bool has = suggestion(s, &offset);
    bool enabled = has && fabs(offset - settings_number(s, "AudioOffset")) >= 1;
    float y = (float)r.y0 + (has ? 10 : -SPACING) * u;

    // the notches of the plays, under the slider's right half.
    if (has) {
      float half = (INNER - 14) / 2;
      float x0 = (float)r.x0 + (9 + half + NUB / 2) * u;
      float wide = (half - NUB) * u;
      float alpha = 1;

      for (int32_t i = (int32_t)s->noffsets - 1; i >= 0; i--) {
        float at =
          (float)(clampf((float)s->offsets[i], -500, 500) / 1000 + 0.5);

        civue_dl_fill(&s->c->list,
                      (civue_rect){x0 + at * wide - 1 * u, (float)r.y0,
                                   x0 + at * wide + 1 * u,
                                   (float)r.y0 + 10 * u},
                      u, fade(LIGHT1, alpha));
        alpha *= 0.95f;
      }
    }

    tween_set(&it->note_alpha, 1);
    it->note_kind = NOTE_INFO;
    draw_note(s, g, it, y - SPACING * u, time);
    draw_rounded(s->c, part_rect(g, it, 0), it->def->caption, COLOUR3,
                 it->part == 0, enabled, &it->part_scale[0], &it->part_color[0],
                 it->flashed, u, time);
    return;
  }

  bool editable = skin_editable(s);

  for (uint32_t i = 0; i < 3; i++) {
    draw_rounded(s->c, part_rect(g, it, i), SKIN[i],
                 i == 2 ? rgb(PINK3, 1) : COLOUR3, it->part == (int32_t)i,
                 editable, &it->part_scale[i], &it->part_color[i],
                 it->part == (int32_t)i ? it->flashed : -INFINITY, u, time);
  }
}

static void draw_lone_note(settings *s, const geometry *g, item *it) {
  float u = g->u;
  civue_rect r = control_rect(g, it);
  const wrapped *w =
    wrap(s->c, &it->note_lines, it->def->text, CAPTION, 600, INNER - 16, u);
  civue_rect box = {r.x0, (float)r.y0 - SPACING * u, r.x1,
                    (float)r.y0 +
                      (-SPACING + 16 + (float)w->count * CAPTION) * u};

  civue_dl_fill(&s->c->list, box, CORNER * u, DARK2);
  say_lines(s->c, w, (float)box.x0 + 8 * u, (float)box.y0 + 8 * u, CAPTION, 600,
            CONTENT2, 0, u);
}

static void draw_no_tablet(settings *s, const geometry *g, item *it) {
  float u = g->u;
  civue_rect r = control_rect(g, it);
  float mid = (float)(r.x0 + r.x1) / 2;

  civue_dl_fill(&s->c->list, r, CORNER * u, DARK2);
  say(s->c, "No tablet detected!", mid, (float)r.y0 + 10 * u, CAPTION, 600,
      FONT_TORUS, CONTENT2, 0.5f, u);
  say_lines(s->c, &it->note_lines, mid, (float)r.y0 + (10 + CAPTION + 5) * u,
            CAPTION, 600, rgb(ORANGE1, 1), 0.5f, u);
}

static void draw_item(settings *s, const geometry *g, item *it, double time) {
  switch (it->def->kind) {
    case ITEM_CHECK:
    case ITEM_SLIDER:
    case ITEM_DROPDOWN:
      draw_revert(s, g, it, time);
      break;

    default:
      break;
  }

  switch (it->def->kind) {
    case ITEM_CHECK:
      draw_check(s, g, it, time);
      break;

    case ITEM_SLIDER:
      draw_slider(s, g, it, time);
      break;

    case ITEM_DROPDOWN:
      draw_dropdown(s, g, it, time);
      break;

    case ITEM_BUTTON:
      draw_button(s, g, it, time);
      break;

    case ITEM_SKIN_BUTTONS:
    case ITEM_OFFSET_HINT:
      draw_parts(s, g, it, time);
      return;

    case ITEM_NOTE:
      draw_lone_note(s, g, it);
      return;

    case ITEM_NO_TABLET:
      draw_no_tablet(s, g, it);
      return;
  }

  if (it->note) {
    float y =
      screen_y(g, it->y + it->control_h) +
      (it->def->kind == ITEM_DROPDOWN
         ? (tween_at(&it->menu_margin, time) + tween_at(&it->menu_h, time)) *
             g->u
         : 0) +
      SPACING * g->u;

    draw_note(s, g, it, y, time);
  }
}

static void draw_sub_header(settings *s, const geometry *g, section *sec,
                            sub *b, double time) {
  float u = g->u;
  float y = screen_y(g, sec->y + b->y);
  float x = g->x0;

  if (!b->def->header) {
    return;
  }

  if (!b->def->handler) {
    say(s->c, b->def->header, x + (PAD_LEFT + 5) * u, y + 11.5f * u, 20, 400,
        FONT_TORUS, CANVAS_WHITE, 0, u);
    return;
  }

  // lazer's ToggleableHeader of an InputSubsection.
  civue_color text = !b->enabled && b->def->toggleable
                       ? (b->header_hovered ? LIGHT1 : FOREGROUND1)
                       : CONTENT1;
  char header[128];

  paint_to(&b->header_color, time, text, 300, EASE_OUT_QUINT);
  snprintf(header, sizeof header, "Device: %s", b->def->header);
  say(s->c, header, x + (PAD_LEFT + 18) * u, y + (12 - 1) * u, 18, 600,
      FONT_TORUS, paint_at(&b->header_color, time), 0, u);

  civue_color border = b->header_hovered ? HIGHLIGHT1
                       : b->enabled      ? darker(HIGHLIGHT1, 0.1f)
                                         : LIGHT4;
  civue_color fill = b->enabled ? border : fade(BACKGROUND5, 0);

  if (!b->def->toggleable) {
    fill = darker(fill, 0.4f);
    border = darker(border, 0.4f);
  }

  paint_to(&b->switch_fill, time, fill, 250, EASE_OUT_QUINT);
  paint_to(&b->switch_border, time, border, 250, EASE_OUT_QUINT);

  float mid = y + TOGGLE_HEADER / 2 * u;

  draw_switch(s,
              (civue_rect){x + PAD_LEFT * u, mid - 11 * u,
                           x + (PAD_LEFT + 15) * u, mid + 11 * u},
              0.75f, paint_at(&b->switch_fill, time),
              paint_at(&b->switch_border, time), u);
}

static void draw_sections(settings *s, const geometry *g, double time) {
  canvas *c = s->c;
  float u = g->u;
  float x0 = g->x0, x1 = g->x0 + PANEL * u;

  for (uint32_t i = 0; i < s->nsections; i++) {
    section *sec = &s->sections[i];
    float y0 = screen_y(g, sec->y), y1 = screen_y(g, sec->y + sec->h);
    float dim = sec == s->current ? 0 : sec->hovered ? 0.5f : 0.8f;

    if (sec->dim.to != dim) {
      tween_to(&sec->dim, time, dim, 0, 300, EASE_OUT_QUINT);
    }

    if (!sec->visible || y1 < g->top || y0 > g->bottom) {
      continue;
    }

    civue_dl_fill(&c->list, (civue_rect){x0, y0, x1, y0 + 2 * u}, 0,
                  BACKGROUND6);
    say(s->c, sec->def->header, x0 + PAD_LEFT * u, y0 + (2 + 24) * u, 30, 400,
        FONT_ALTERNATE, CANVAS_WHITE, 0, u);

    for (uint32_t j = 0; j < sec->nsubs; j++) {
      sub *b = &sec->subs[j];

      if (!b->visible) {
        continue;
      }

      draw_sub_header(s, g, sec, b, time);

      float shown = b->def->handler ? tween_at(&b->open, time) : 1;

      if (shown <= 0) {
        continue;
      }

      float sy0 = screen_y(g, sec->y + b->y);
      float sy1 = screen_y(g, sec->y + b->y + b->h);
      uint32_t first = c->list.quads.len;

      civue_dl_push_clip(
        &c->list, (civue_rect){x0 - PANEL * u, sy0, x1 + PANEL * u, sy1});

      for (uint32_t k = 0; k < b->nitems; k++) {
        item *it = &b->items[k];

        if (!it->visible) {
          continue;
        }

        float iy0 = screen_y(g, it->y), iy1 = screen_y(g, it->y + it->h);

        if (iy1 < g->top || iy0 > g->bottom) {
          continue;
        }

        draw_item(s, g, it, time);
      }

      civue_dl_pop_clip(&c->list);

      if (shown < 1) {
        canvas_fade_since(c, first, shown);
      }
    }

    float alpha = tween_at(&sec->dim, time);

    if (alpha > 0) {
      civue_dl_fill(&c->list, (civue_rect){x0, y0, x1, y1}, 0,
                    fade(BACKGROUND5, alpha));
    }
  }
}

static void draw_footer(settings *s, const geometry *g, float y) {
  static const canvas_icon_kind RULESETS[] = {ICON_OSU, ICON_TAIKO, ICON_CATCH,
                                              ICON_MANIA};
  float u = g->u;
  float mid = g->x0 + (PAD_LEFT + INNER / 2) * u;
  float top = screen_y(g, y) + 20 * u;
  float wide = 4 * 20 + 3 * 5;

  for (uint32_t i = 0; i < countof(RULESETS); i++) {
    float x = mid + (-wide / 2 + 10 + 25 * (float)i) * u;

    canvas_icon(s->c, RULESETS[i], (aoku_vec2){x, top + 10 * u}, 20 * u,
                rgb(0x808080, 1));
  }

  say(s->c, "aoku", mid, top + 30 * u, 18, 700, FONT_TORUS, CANVAS_WHITE, 0.5f,
      u);
  say(s->c, "0.0.0", mid, top + (30 + 18 + 2) * u, 16, 400, FONT_TORUS,
      CANVAS_WHITE, 0.5f, u);
}

static void draw_headers(settings *s, const geometry *g, double time) {
  canvas *c = s->c;
  float u = g->u;
  float x0 = g->x0, x1 = g->x0 + PANEL * u;
  float offset = fminf(HEADER, s->scroll);
  float y = g->top - offset * u;

  civue_dl_fill(&c->list, (civue_rect){x0, y, x1, y + (HEADER + FIXED) * u}, 0,
                BACKGROUND5);
  say(s->c, "settings", x0 + PAD_LEFT * u, y + 20 * u, 40, 400, FONT_ALTERNATE,
      CANVAS_WHITE, 0, u);
  say(s->c, "change the way osu! behaves", x0 + PAD_LEFT * u, y + 60 * u, 18,
      400, FONT_TORUS, CONTENT2, 0, u);

  civue_rect r = search_rect(g, s);

  textbox_draw(&s->search,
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
               r, u, time);
}

// contracted and darker while a sub panel is open, as SettingsOverlay
// leaves it.
static void draw_sidebar(settings *s, const geometry *g, double time) {
  canvas *c = s->c;
  float u = g->u;
  float x = g->sidebar;
  float y = g->top;
  float width = tween_at(&s->sidebar_w, time);
  uint32_t first = c->list.quads.len;

  civue_dl_fill(&c->list, (civue_rect){x, g->top, x + width * u, g->bottom}, 0,
                BACKGROUND5);
  civue_dl_push_clip(&c->list,
                     (civue_rect){x, g->top, x + width * u, g->bottom});

  for (uint32_t i = 0; i < s->nsections; i++) {
    section *sec = &s->sections[i];

    side_draw(c, &sec->button, sec->def->icon, sec->def->header,
              sec->def->small, sec == s->current, x, y, width, u, time);
    y += side_height(sec->def->small) * u;
  }

  civue_dl_pop_clip(&c->list);
  tint_since(c, first, tween_at(&s->sidebar_tint, time));
}

static void draw_popover(settings *s, const geometry *g, double time) {
  float alpha = tween_at(&s->popover_alpha, time);
  float u = g->u;

  if (!s->popover || alpha <= 0) {
    return;
  }

  canvas *c = s->c;
  civue_rect r = popover_rect(g, s);
  uint32_t first = c->list.quads.len;

  shape_shadow(c, r, 0, 10 * u, 10 * u, true, rgb(0x000000, 0.25f));
  civue_dl_fill(&c->list, r, 10 * u, BACKGROUND4);

  civue_rect box = {r.x0 + 20 * u, r.y0 + 20 * u, r.x1 - 20 * u, r.y0 + 60 * u};

  textbox_draw(&s->edit,
               &(textbox_look){.unfocused = BACKGROUND5,
                               .focused = BACKGROUND5,
                               .text = CANVAS_WHITE,
                               .placeholder_color = FOREGROUND1,
                               .selection = BACKGROUND1,
                               .border_color = HIGHLIGHT1,
                               .corner = CORNER,
                               .middle = 20,
                               .border = true,
                               .placeholder = "Skin name"},
               box, u, time);

  static tween scale = {.from = 1, .to = 1};
  static paint color;

  draw_rounded(
    s->c,
    (civue_rect){r.x0 + 20 * u, r.y1 - 60 * u, r.x1 - 20 * u, r.y1 - 20 * u},
    "Save", COLOUR3, s->hover.kind == ON_POPOVER_SAVE, true, &scale, &color,
    -INFINITY, u, time);
  canvas_fade_since(c, first, alpha);
}

static void step(settings *s, const geometry *g, double time) {
  float dt = clampf((float)(time - s->moved), 0, 100);
  float most = s->most;

  s->moved = time;
  scroll_step(&s->motion, &s->scroll, &s->scroll_to, most,
              s->dragging_scroll && s->down.kind != ON_MENU, dt);

  if (s->menu) {
    item *it = s->menu;

    scroll_step(&it->menu_motion, &it->menu_scroll, &it->menu_scroll_to,
                menu_extent(it), s->dragging_scroll && s->down.kind == ON_MENU,
                dt);
  }

  // a section clicked is selected until it was scrolled to.
  if (s->clicked && fabsf(s->scroll - s->scroll_to) < 1) {
    s->clicked =
      s->scroll_to >= most - 1 || s->scroll_to <= 0 ? s->clicked : nullptr;
  }

  (void)g;
}

void settings_draw(settings *s, const settings_place *at, double time) {
  canvas *c = s->c;
  float alpha = tween_at(&s->alpha, time);

  s->place = *at;
  dialog_time = time;
  flush(s, time);

  if (alpha <= 0 && !s->shown) {
    if (dialog_shown(s->dialog)) {
      dialog_draw(s->dialog, &(dialog_place){.unit = at->unit, .top = at->top},
                  time);
    }

    return;
  }

  geometry g = geometry_of(s, at, time);

  layout(s, g.u, g.view, time);
  step(s, &g, time);
  g.scroll = s->scroll;

  float u = g.u;
  float x0 = g.x0, x1 = g.x0 + PANEL * u;
  uint32_t first = c->list.quads.len;

  // the shadow of its edge, then its background, over twice its width.
  shape_shadow(c, (civue_rect){x0, g.top, x1, g.bottom}, 0, 0, 10 * u, true,
               rgb(0x000000, tween_at(&s->shadow, time)));
  civue_dl_fill(&c->list, (civue_rect){x1 - 2 * PANEL * u, g.top, x1, g.bottom},
                0, BACKGROUND4);

  civue_dl_push_clip(&c->list, (civue_rect){x0, g.top, x1, g.bottom});

  uint32_t content = c->list.quads.len;

  draw_sections(s, &g, time);

  float end = HEADER;

  for (uint32_t i = 0; i < s->nsections; i++) {
    end = fmaxf(end, s->sections[i].y + s->sections[i].h);
  }

  draw_footer(s, &g, end);

  // lazer's sections fade in once they are loaded.
  if (time < s->loaded_at + FADE_IN) {
    float loaded = clampf((float)((time - s->loaded_at) / FADE_IN), 0, 1);

    canvas_fade_since(c, content, eased(EASE_OUT_QUINT, loaded));
  }

  draw_headers(s, &g, time);
  civue_dl_pop_clip(&c->list);
  // lazer's sub panel is behind the sidebar it contracts.
  bindings_place there = keys_place(s, &g, time);

  bindings_draw(s->keys, &there, time);
  draw_sidebar(s, &g, time);
  draw_popover(s, &g, time);
  canvas_fade_since(c, first, alpha);

  if (bindings_changed(s->keys)) {
    ask(s, (settings_request){.ask = SETTINGS_KEYS});
  }

  if (dialog_shown(s->dialog)) {
    dialog_draw(s->dialog, &(dialog_place){.unit = at->unit, .top = at->top},
                time);
  }
}

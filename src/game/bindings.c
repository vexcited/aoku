#include "bindings.h"

#include "bindings_data.h"
#include "keys.h"
#include "settings.h"
#include "settings_parts.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define countof(a) (sizeof(a) / sizeof *(a))

// its KeyBindingRow, the KeyButtons and the cancelAndClearButtons in it.
static constexpr float ROW_PAD = 5;
static constexpr float ROW_LEFT = 9;
static constexpr float GAP = 5;
static constexpr float KEY_HEIGHT = 14 + 2 * 5;
static constexpr float KEY_WIDTH = 65;
static constexpr float ACTION_WIDTH = 120;
static constexpr float ACTION_HEIGHT = 30;
static constexpr float FLOW_WIDTH = INNER - ROW_LEFT - ROW_PAD - 2 * 5;
static constexpr double RESIZE = 250;

// KeyBindingsSubsection and its ResetButton.
static constexpr float ROW_SPACING = 3;
static constexpr float RESET_MARGIN = 5;

// KeyBindingConflictPopover, in an OsuPopover.
static constexpr float POP_WIDTH = 250;
static constexpr float POP_PAD = 20;
static constexpr float POP_MARGIN = 10;
static constexpr float POP_TEXT = 16;
static constexpr float PREVIEW = 9 + CAPTION + 9;
static constexpr float POP_BUTTON = 0.48f * POP_WIDTH;

// the BackButton of its SettingsSidebar.
static constexpr float BACK = SIDEBAR;
static constexpr float BACK_PAD = 40;

static constexpr uint32_t MOST = 8;
static constexpr uint32_t HELD = 16;

static const char *const NONE = "(NONE)";
static const char *const PENDING =
  "Press a key combination to set a new binding...";
static const char *const CONFLICT =
  "The binding you've selected conflicts with another existing binding.";

// the keys of lazer's InputKey it tells apart.
enum {
  IK_SHIFT = 1,
  IK_CONTROL = 3,
  IK_ALT = 5,
  IK_SUPER = 7,
  IK_WHEEL_UP = 145,
  IK_WHEEL_DOWN,
  IK_WHEEL_RIGHT,
  IK_WHEEL_LEFT,
  IK_LSHIFT = 263,
  IK_RSHIFT,
  IK_LCONTROL,
  IK_RCONTROL,
  IK_LALT,
  IK_RALT,
  IK_LSUPER,
  IK_RSUPER,
};

/* ========================================================================== */
/* the state of what is shown.                                                */
/* ========================================================================== */

typedef struct sub sub;
typedef struct section section;

// a KeyButton: the binding of key_bindings it shows, and what it shows of
// it, changed while it is bound.
typedef struct {
  uint32_t which;
  uint16_t keys[MOST];
  uint8_t nkeys;
  char text[96];
  float w, w_u;
  bool hovered;
  paint box, color;
} key_button;

typedef struct {
  sub *sub;
  int32_t action;
  const char *caption;
  const binding_default *defaults[MOST];
  uint32_t ndefaults;
  key_button keys[MOST];
  uint32_t nkeys;
  bool is_default, visible, hovered;
  // units from the top of what scrolls, and its height heading for that of
  // its content, slowly once it was bound.
  float y, to_h;
  tween h;
  bool eased;
  form_back back;
  revert_button revert;
  wrapped lines;
  // its cancelAndClearButtons, and when its text started to pulse.
  tween flow;
  double pulsed;
  bool cancel_hovered, clear_hovered;
  tween cancel_scale, clear_scale;
  paint cancel_color, clear_color;
  double flashed_cancel, flashed_clear;
} row;

struct sub {
  const bindings_sub_def *def;
  section *section;
  row *rows;
  uint32_t nrows;
  float y, h, reset_y;
  bool visible, reset_visible, reset_hovered;
  tween reset_scale;
  paint reset_color;
  double reset_flashed;
};

struct section {
  const bindings_section_def *def;
  sub *subs;
  uint32_t nsubs;
  float y, h;
  bool visible, hovered;
  tween dim;
  side_button button;
};

typedef enum : uint8_t {
  ON_NOTHING,
  ON_OUTSIDE,
  ON_TOOLBAR,
  ON_SIDEBAR,
  ON_BACK,
  ON_SEARCH,
  ON_SECTION,
  ON_ROW,
  ON_REVERT,
  ON_CANCEL,
  ON_CLEAR,
  ON_RESET,
  ON_POPOVER,
  ON_KEEP,
  ON_APPLY,
} place;

typedef struct {
  place kind;
  section *section;
  sub *sub;
  row *row;
  // the KeyButton under the pointer, -1 for none.
  int32_t key;
} target;

// what KeyBindingConflictInfo tells: the binding there was and the one
// pressed, by their index in key_bindings, the keys both have once the new
// one is chosen, and those the new one had before.
typedef struct {
  bool shown;
  row *row;
  uint32_t existing, updated;
  const char *existing_caption;
  uint16_t chosen[MOST], before[MOST];
  uint8_t nchosen, nbefore;
  tween alpha, scale;
  bool keep_hovered, apply_hovered;
  tween keep_scale, apply_scale;
  paint keep_color, apply_color;
  form_back existing_back, new_back;
  wrapped text;
} conflict;

struct bindings {
  canvas *c;
  library *library;
  const storage *storage;
  section *sections;
  uint32_t nsections;
  bool shown, loaded;
  double loaded_at;
  tween content_x, sidebar_x, alpha, shadow;
  float scroll, scroll_to, most;
  double moved;
  section *current, *clicked;
  textbox search;
  // what the rows were last filtered with.
  char filtered[256];
  bool refilter;
  // the row binding, which of its KeyButtons, and whether the press of the
  // pointer went to it.
  row *focused;
  int32_t target;
  bool row_down;

  // the keys held, each with the row it went down on.
  struct {
    uint16_t key;
    row *row;
  } held[HELD];

  uint32_t nheld;
  uint32_t buttons;
  // the pointer, and what it pressed.
  aoku_vec2 pointer, down_at;
  target down, hover;
  bool pressing, dragging_scroll, selecting;
  float drag_scroll;
  scroll_motion motion;
  double hover_sound;
  conflict pop;
  // the back button of its sidebar.
  bool back_hovered;
  tween back_hover, back_scale;
  paint back_color;
  uint32_t sounds;
  bool changed;
};

/* ========================================================================== */
/* keys, as lazer writes them.                                                */
/* ========================================================================== */

[[gnu::const]] static uint16_t virtual_of(uint16_t k) {
  switch (k) {
    case IK_LSHIFT:
    case IK_RSHIFT:
      return IK_SHIFT;

    case IK_LCONTROL:
    case IK_RCONTROL:
      return IK_CONTROL;

    case IK_LALT:
    case IK_RALT:
      return IK_ALT;

    case IK_LSUPER:
    case IK_RSUPER:
      return IK_SUPER;

    default:
      return k;
  }
}

[[gnu::const]] static bool is_modifier(uint16_t k) {
  uint16_t v = virtual_of(k);

  return v == IK_SHIFT || v == IK_CONTROL || v == IK_ALT || v == IK_SUPER;
}

[[gnu::const]] static bool is_wheel(uint16_t k) {
  return k >= IK_WHEEL_UP && k <= IK_WHEEL_LEFT;
}

// the Order lazer's InputKey gives its modifiers, the others by their value.
[[gnu::const]] static uint32_t order_of(uint16_t k) {
  switch (virtual_of(k)) {
    case IK_CONTROL:
      return 1;

    case IK_ALT:
      return 2;

    case IK_SHIFT:
      return 3;

    case IK_SUPER:
      return 4;

    default:
      return k;
  }
}

// lazer's GetReadableString: a virtual modifier is left out when one of its
// sides is there too.
static void readable(const uint16_t *keys, uint8_t n, char *out, size_t size) {
  uint16_t sorted[MOST];
  size_t len = 0;

  n = n > MOST ? MOST : n;
  memcpy(sorted, keys, n * sizeof *keys);
  out[0] = 0;

  for (uint32_t i = 1; i < n; i++) {
    uint16_t k = sorted[i];
    uint32_t j = i;

    for (; j > 0 && order_of(sorted[j - 1]) > order_of(k); j--) {
      sorted[j] = sorted[j - 1];
    }

    sorted[j] = k;
  }

  for (uint32_t i = 0; i < n; i++) {
    uint16_t k = sorted[i];
    bool hidden = false;

    for (uint32_t j = 0; is_modifier(k) && virtual_of(k) == k && j < n; j++) {
      hidden |= sorted[j] != k && virtual_of(sorted[j]) == k;
    }

    const char *name = bindings_key_name(k);

    if (hidden || !*name || len + 1 >= size) {
      continue;
    }

    snprintf(out + len, size - len, "%s%s", len ? "-" : "", name);
    len = strlen(out);
  }
}

static bool same_keys(const uint16_t *a, uint8_t na, const uint16_t *b,
                      uint8_t nb) {
  return na == nb && !memcmp(a, b, na * sizeof *a);
}

// what a KeyButton writes, in capitals.
static void shown_text(const uint16_t *keys, uint8_t n, char *out,
                       size_t size) {
  readable(keys, n, out, size);

  if (!*out) {
    snprintf(out, size, "%s", NONE);
  }

  for (char *at = out; *at; at++) {
    *at = (char)toupper((unsigned char)*at);
  }
}

static void set_keys(key_button *k, const uint16_t *keys, uint8_t n) {
  n = n > MOST ? MOST : n;
  memcpy(k->keys, keys, n * sizeof *keys);
  k->nkeys = n;
  k->w_u = 0;
  shown_text(keys, n, k->text, sizeof k->text);
}

/* ========================================================================== */
/* the database.                                                              */
/* ========================================================================== */

static const char *ruleset_of(const sub *b) {
  return b->def->ruleset ? b->def->ruleset : "";
}

static int32_t variant_of(const sub *b) {
  return b->def->ruleset ? b->def->variant : 0;
}

static bool binds(const library_key_binding *k, const sub *b, int32_t action) {
  return k->action == action && k->variant == variant_of(b) &&
         !strcmp(k->ruleset, ruleset_of(b));
}

// lazer's IsDefault: the keys shown are its defaults, in their order.
static bool row_default(const row *r) {
  if (r->nkeys != r->ndefaults) {
    return false;
  }

  for (uint32_t i = 0; i < r->nkeys; i++) {
    const binding_default *d = r->defaults[i];

    if (!same_keys(r->keys[i].keys, r->keys[i].nkeys, d->keys, d->nkeys)) {
      return false;
    }
  }

  return true;
}

// lazer's reloadAllBindings, of one subsection.
static void reload(bindings *b, sub *s) {
  const library *l = b->library;

  for (uint32_t i = 0; i < s->nrows; i++) {
    row *r = &s->rows[i];

    r->nkeys = 0;

    for (uint32_t j = 0; j < l->nkey_bindings && r->nkeys < MOST; j++) {
      const library_key_binding *k = &l->key_bindings[j];

      if (binds(k, s, r->action)) {
        key_button *kb = &r->keys[r->nkeys++];

        kb->which = j;
        set_keys(kb, k->keys, k->nkeys);
      }
    }

    r->is_default = row_default(r);
  }

  b->refilter = true;
}

static void reload_all(bindings *b) {
  for (uint32_t i = 0; i < b->nsections; i++) {
    for (uint32_t j = 0; j < b->sections[i].nsubs; j++) {
      reload(b, &b->sections[i].subs[j]);
    }
  }
}

// lazer's RealmKeyBindingStore.Register: as many bindings of each action as
// it has defaults, the missing ones added and the last of the others taken
// away.
static void register_defaults(bindings *b) {
  library *l = b->library;

  for (uint32_t i = 0; i < b->nsections; i++) {
    section *sec = &b->sections[i];

    for (uint32_t j = 0; j < sec->nsubs; j++) {
      sub *s = &sec->subs[j];

      for (uint32_t k = 0; k < s->nrows; k++) {
        row *r = &s->rows[k];
        uint32_t count = 0, last = UINT32_MAX;

        for (uint32_t m = 0; m < l->nkey_bindings; m++) {
          if (binds(&l->key_bindings[m], s, r->action)) {
            count++;
            last = m;
          }
        }

        for (uint32_t m = count; m < r->ndefaults; m++) {
          const binding_default *d = r->defaults[m];

          if (library_binding_add(l, b->storage, s->def->ruleset, variant_of(s),
                                  r->action, d->keys, d->nkeys)) {
            b->changed = true;
          }
        }

        while (count > r->ndefaults && last != UINT32_MAX &&
               library_binding_remove(l, b->storage, last)) {
          b->changed = true;
          count--;
          last = UINT32_MAX;

          for (uint32_t m = 0; m < l->nkey_bindings; m++) {
            if (binds(&l->key_bindings[m], s, r->action)) {
              last = m;
            }
          }
        }
      }
    }
  }
}

static void write(bindings *b, uint32_t which, const uint16_t *keys,
                  uint8_t n) {
  if (which < b->library->nkey_bindings &&
      library_binding_set(b->library, b->storage, which, keys, n)) {
    b->changed = true;
  }
}

/* ========================================================================== */
/* making it.                                                                 */
/* ========================================================================== */

static bool make_sub(sub *s, const bindings_sub_def *def, section *sec) {
  int32_t actions[256];
  uint32_t count = 0;

  s->def = def;
  s->section = sec;
  tween_set(&s->reset_scale, 1);

  // lazer's rows: the defaults grouped by action, in the order they come.
  for (uint32_t i = 0; i < def->ndefaults && count < countof(actions); i++) {
    bool known = false;

    for (uint32_t j = 0; j < count && !known; j++) {
      known = actions[j] == def->defaults[i].action;
    }

    if (!known) {
      actions[count++] = def->defaults[i].action;
    }
  }

  s->nrows = count;
  s->rows = calloc(count ? count : 1, sizeof *s->rows);

  if (!s->rows) {
    return false;
  }

  for (uint32_t i = 0; i < count; i++) {
    row *r = &s->rows[i];

    r->sub = s;
    r->action = actions[i];
    r->caption = bindings_action_name(def->ruleset, r->action);
    tween_set(&r->h, 2 * ROW_PAD + KEY_HEIGHT);
    tween_set(&r->cancel_scale, 1);
    tween_set(&r->clear_scale, 1);

    for (uint32_t j = 0; j < def->ndefaults && r->ndefaults < MOST; j++) {
      if (def->defaults[j].action == r->action) {
        r->defaults[r->ndefaults++] = &def->defaults[j];
      }
    }
  }

  return true;
}

bindings *bindings_new(canvas *c, library *l, const storage *st) {
  bindings *b = calloc(1, sizeof *b);

  if (!b) {
    return nullptr;
  }

  b->c = c;
  b->library = l;
  b->storage = st;
  b->target = -1;
  b->nsections = BINDINGS_NSECTIONS;
  b->sections = calloc(b->nsections, sizeof *b->sections);
  b->refilter = true;
  tween_set(&b->content_x, -(SIDEBAR + PANEL));
  tween_set(&b->sidebar_x, -SIDEBAR);
  tween_set(&b->back_scale, 1);
  tween_set(&b->pop.keep_scale, 1);
  tween_set(&b->pop.apply_scale, 1);
  textbox_init(&b->search, c, SEARCH / 2, 10, 35);
  b->search.flags = TEXTBOX_SEARCH | TEXTBOX_NO_ARROWS;

  bool made = b->sections;

  for (uint32_t i = 0; made && i < b->nsections; i++) {
    section *sec = &b->sections[i];

    sec->def = &BINDINGS_SECTIONS[i];
    sec->nsubs = sec->def->nsubs;
    sec->subs = calloc(sec->nsubs, sizeof *sec->subs);
    tween_set(&sec->dim, 0.8f);
    made = sec->subs;

    for (uint32_t j = 0; made && j < sec->nsubs; j++) {
      made = make_sub(&sec->subs[j], &sec->def->subs[j], sec);
    }
  }

  if (!made) {
    bindings_free(b);
    return nullptr;
  }

  return b;
}

void bindings_free(bindings *b) {
  if (!b) {
    return;
  }

  for (uint32_t i = 0; b->sections && i < b->nsections; i++) {
    for (uint32_t j = 0; b->sections[i].subs && j < b->sections[i].nsubs; j++) {
      free(b->sections[i].subs[j].rows);
    }

    free(b->sections[i].subs);
  }

  free(b->sections);
  textbox_free(&b->search);
  free(b);
}

/* ========================================================================== */
/* binding.                                                                   */
/* ========================================================================== */

static void focus_row(bindings *b, row *r, double time);

static void show_conflict(bindings *b, row *r, uint32_t existing,
                          const key_button *k, double time) {
  const library_key_binding *e = &b->library->key_bindings[existing];
  const library_key_binding *before = &b->library->key_bindings[k->which];
  conflict *p = &b->pop;

  p->shown = true;
  p->row = r;
  p->existing = existing;
  p->updated = k->which;
  p->existing_caption = bindings_action_name(e->ruleset, e->action);
  memcpy(p->chosen, k->keys, k->nkeys * sizeof *k->keys);
  p->nchosen = k->nkeys;
  p->nbefore = before->nkeys > MOST ? MOST : before->nkeys;
  memcpy(p->before, before->keys, p->nbefore * sizeof *p->before);
  p->keep_hovered = p->apply_hovered = false;
  tween_set(&p->alpha, 0);
  tween_set(&p->scale, 0.7f);
  tween_to(&p->alpha, time, 1, 0, 250, EASE_OUT_QUINT);
  tween_to(&p->scale, time, 1, 0, 500, EASE_OUT_ELASTIC_HALF);
  b->sounds |= SETTINGS_SOUND_ERROR;
}

// its PopOut, after which the subsection shows what was kept.
static void hide_conflict(bindings *b, double time) {
  conflict *p = &b->pop;

  if (!p->shown) {
    return;
  }

  p->shown = false;
  tween_to(&p->alpha, time, 0, 0, 250, EASE_OUT_QUINT);
  tween_to(&p->scale, time, 0.7f, 0, 500, EASE_OUT_QUINT);
  b->sounds |= SETTINGS_SOUND_POP_OUT;
  reload(b, p->row->sub);
}

static void apply_new(bindings *b, double time) {
  conflict *p = &b->pop;

  write(b, p->existing, nullptr, 0);
  write(b, p->updated, p->chosen, p->nchosen);
  hide_conflict(b, time);
}

// lazer's tryPersistKeyBinding: written unless another binding of the
// subsection has the same keys, which is asked about first.
static void persist(bindings *b, row *r, uint32_t at, bool advance,
                    bool restoring, double time) {
  const library *l = b->library;
  key_button *k = &r->keys[at];
  sub *s = r->sub;

  if (k->nkeys) {
    for (uint32_t i = 0; i < s->nrows; i++) {
      const row *q = &s->rows[i];

      if (restoring && q->action == r->action) {
        continue;
      }

      for (uint32_t j = 0; j < q->nkeys; j++) {
        uint32_t other = q->keys[j].which;

        if (other == k->which || other >= l->nkey_bindings) {
          continue;
        }

        const library_key_binding *o = &l->key_bindings[other];

        if (same_keys(o->keys, o->nkeys, k->keys, k->nkeys)) {
          show_conflict(b, r, other, k, time);
          return;
        }
      }
    }
  }

  write(b, k->which, k->keys, k->nkeys);
  b->refilter = true;

  // AutoAdvanceTarget: the next row is bound next.
  uint32_t next = (uint32_t)(r - s->rows) + 1;

  if (advance && s->def->advance && next < s->nrows && s->rows[next].visible) {
    focus_row(b, &s->rows[next], time);
  }
}

// the KeyButton under the pointer, else the first.
static void update_target(bindings *b, row *r) {
  b->target = b->hover.row == r && b->hover.key >= 0 ? b->hover.key
              : r->nkeys                             ? 0
                                                     : -1;
}

static void finalise(bindings *b, bool advance, double time) {
  row *r = b->focused;

  if (!r) {
    return;
  }

  int32_t at = b->target;

  b->focused = nullptr;
  b->target = -1;
  b->row_down = false;
  r->is_default = row_default(r);
  tween_to(&r->flow, time, 0, 0, 300, EASE_OUT_QUINT);
  textbox_focus(&b->search, true, time);

  if (at >= 0 && (uint32_t)at < r->nkeys) {
    persist(b, r, (uint32_t)at, advance, false, time);
  }
}

static void focus_row(bindings *b, row *r, double time) {
  if (b->focused == r) {
    return;
  }

  finalise(b, false, time);
  b->focused = r;
  r->eased = true;
  r->pulsed = time;
  tween_to(&r->flow, time, 1, 0, 300, EASE_OUT_QUINT);
  textbox_focus(&b->search, false, time);
  update_target(b, r);
}

// lazer's UpdateKeyCombination: the modifiers held and the key pressed,
// either side of a modifier the same outside of gameplay.
static void press(bindings *b, uint16_t trigger) {
  row *r = b->focused;

  if (!r || b->target < 0) {
    return;
  }

  const bindings_sub_def *d = r->sub->def;
  bool merge = !d->ruleset || d->variant == BINDINGS_EDITOR;
  uint16_t keys[MOST];
  uint8_t n = 0;

  for (uint32_t i = 0; i <= b->nheld && n < MOST; i++) {
    uint16_t k = i < b->nheld ? b->held[i].key : trigger;

    if (i < b->nheld && !is_modifier(k)) {
      continue;
    }

    k = merge ? virtual_of(k) : k;

    bool known = false;

    for (uint32_t j = 0; j < n && !known; j++) {
      known = keys[j] == k;
    }

    if (!known) {
      keys[n++] = k;
    }
  }

  for (uint32_t i = 1; i < n; i++) {
    uint16_t k = keys[i];
    uint32_t j = i;

    for (; j > 0 && keys[j - 1] > k; j--) {
      keys[j] = keys[j - 1];
    }

    keys[j] = k;
  }

  // RealmKeyBindingStore.CheckValidForGameplay.
  for (uint32_t i = 0; d->ruleset && i < n; i++) {
    if (is_wheel(keys[i])) {
      return;
    }
  }

  set_keys(&r->keys[b->target], keys, n);
}

static void clear(bindings *b, double time) {
  if (b->focused && b->target >= 0) {
    set_keys(&b->focused->keys[b->target], nullptr, 0);
  }

  finalise(b, false, time);
}

// KeyBindingRow's RestoreDefaults.
static void restore(bindings *b, row *r, double time) {
  for (uint32_t i = 0; i < r->ndefaults && i < r->nkeys; i++) {
    set_keys(&r->keys[i], r->defaults[i]->keys, r->defaults[i]->nkeys);
    persist(b, r, i, false, true, time);
  }

  r->is_default = true;
}

static bool can_reset(const sub *s) {
  for (uint32_t i = 0; i < s->nrows; i++) {
    if (!s->rows[i].is_default) {
      return true;
    }
  }

  return false;
}

// the ResetButton: every row its defaults, conflicts or not.
static void reset(bindings *b, sub *s) {
  for (uint32_t i = 0; i < s->nrows; i++) {
    row *r = &s->rows[i];

    for (uint32_t j = 0; j < r->nkeys && j < r->ndefaults; j++) {
      write(b, r->keys[j].which, r->defaults[j]->keys, r->defaults[j]->nkeys);
    }
  }

  reload(b, s);
}

// held in the database to do `action` of the game, as `key` is pressed.
static bool bound_to(const bindings *b, int32_t action, uint16_t key) {
  uint16_t keys[MOST];
  uint8_t n = 0;

  for (uint32_t i = 0; i < b->nheld && n < MOST; i++) {
    uint16_t k = virtual_of(b->held[i].key);
    bool known = false;

    for (uint32_t j = 0; j < n && !known; j++) {
      known = keys[j] == k;
    }

    if (!known && (is_modifier(k) || k == virtual_of(key))) {
      keys[n++] = k;
    }
  }

  for (uint32_t i = 1; i < n; i++) {
    uint16_t k = keys[i];
    uint32_t j = i;

    for (; j > 0 && keys[j - 1] > k; j--) {
      keys[j] = keys[j - 1];
    }

    keys[j] = k;
  }

  for (uint32_t i = 0; i < b->library->nkey_bindings; i++) {
    const library_key_binding *k = &b->library->key_bindings[i];

    if (!k->ruleset[0] && k->action == action &&
        same_keys(k->keys, k->nkeys, keys, n)) {
      return true;
    }
  }

  return false;
}

/* ========================================================================== */
/* opening and closing.                                                       */
/* ========================================================================== */

void bindings_show(bindings *b, bool open, double time) {
  if (open == b->shown) {
    return;
  }

  b->shown = open;

  if (open) {
    register_defaults(b);
    reload_all(b);
    tween_to(&b->content_x, time, 0, 0, TRANSITION, EASE_OUT_QUINT);
    tween_to(&b->sidebar_x, time, 0, 0, TRANSITION, EASE_OUT_QUINT);
    tween_to(&b->alpha, time, 1, 0, TRANSITION / 2, EASE_OUT_QUINT);
    tween_to(&b->shadow, time, 0.2f, 0, 800, EASE_OUT);
    textbox_focus(&b->search, true, time);
    b->sounds |= SETTINGS_SOUND_POP_IN;

    if (!b->loaded) {
      b->loaded = true;
      b->loaded_at = time + TRANSITION / 3;

      for (uint32_t i = 0; i < b->nsections; i++) {
        tween_set(&b->sections[i].button.alpha, 0);
        tween_to(&b->sections[i].button.alpha, time, 1,
                 TRANSITION / 3 + 40.0 * i, FADE_IN, EASE_OUT_QUINT);
      }
    }
  }
  else {
    bindings_leave(b, time);
    tween_to(&b->content_x, time, -(SIDEBAR + PANEL), 0, TRANSITION,
             EASE_OUT_QUINT);
    tween_to(&b->sidebar_x, time, -SIDEBAR, 0, TRANSITION, EASE_OUT_QUINT);
    tween_to(&b->alpha, time, 0, 0, TRANSITION / 2, EASE_OUT_QUINT);
    tween_to(&b->shadow, time, 0, 0, 500, EASE_IN);
    textbox_focus(&b->search, false, time);
    b->sounds |= SETTINGS_SOUND_POP_OUT;
  }
}

bool bindings_shown(const bindings *b) {
  return b->shown;
}

void bindings_leave(bindings *b, double time) {
  finalise(b, false, time);
  hide_conflict(b, time);
  b->nheld = 0;
  b->buttons = 0;
  b->pressing = false;
}

bool bindings_changed(bindings *b) {
  bool changed = b->changed;

  b->changed = false;
  return changed;
}

uint32_t bindings_sounds(bindings *b) {
  uint32_t sounds = b->sounds;
  uint32_t typed = textbox_sounds(&b->search);

  for (uint32_t i = 0; i < TEXTBOX_SOUND_COUNT; i++) {
    if (typed & 1u << i) {
      sounds |= SETTINGS_SOUND_TYPE << i;
    }
  }

  b->sounds = 0;
  return sounds;
}

/* ========================================================================== */
/* laying it out.                                                             */
/* ========================================================================== */

static float key_width(bindings *b, key_button *k, float u) {
  if (k->w_u != u) {
    k->w_u = u;
    k->w = fmaxf(KEY_WIDTH, canvas_text(b->c, k->text, (aoku_vec2){},
                                        (canvas_style){.size = CAPTION * u,
                                                       .weight = 600,
                                                       .spacing = u},
                                        (civue_color){}) /
                                u +
                              2 * 10);
  }

  return k->w;
}

static float keys_width(bindings *b, row *r, float u) {
  float w = 0;

  for (uint32_t i = 0; i < r->nkeys; i++) {
    w += (i ? GAP : 0) + key_width(b, &r->keys[i], u);
  }

  return w;
}

static float caption_width(bindings *b, row *r, float u) {
  return INNER - ROW_LEFT - ROW_PAD - 9 - keys_width(b, r, u);
}

static float grid_height(bindings *b, row *r, float u) {
  const wrapped *w =
    wrap(b->c, &r->lines, r->caption, CAPTION, 400, caption_width(b, r, u), u);

  return fmaxf(fmaxf((float)w->count, 1) * CAPTION + 2 * 4, KEY_HEIGHT);
}

// where the cancelAndClearButtons put the text and the two buttons: units
// from the right of the flow to their right, and from its top.
typedef struct {
  float right[3], top[3], w[3], h[3];
  float height;
} flow_spots;

static flow_spots flow_of(bindings *b, float u) {
  flow_spots f = {
    .w = {measure(b->c, PENDING, CAPTION, 600, u), ACTION_WIDTH, ACTION_WIDTH},
    .h = {CAPTION, ACTION_HEIGHT, ACTION_HEIGHT},
  };
  float line = 0, top = 0, tallest = 0;

  for (uint32_t i = 0; i < 3; i++) {
    if (line > 0 && line + GAP + f.w[i] > FLOW_WIDTH) {
      top += tallest + GAP;
      line = tallest = 0;
    }

    f.right[i] = line ? line + GAP : 0;
    f.top[i] = top;
    line = f.right[i] + f.w[i];
    tallest = fmaxf(tallest, f.h[i]);
  }

  f.height = top + tallest;
  return f;
}

static float row_height(bindings *b, row *r, float u) {
  float h = ROW_PAD + grid_height(b, r, u) + ROW_PAD;

  if (b->focused == r) {
    h += GAP + flow_of(b, u).height + 5;
  }

  return h;
}

static bool row_term(const row *r, const char *term) {
  if (contains(r->caption, term)) {
    return true;
  }

  for (uint32_t i = 0; i < r->nkeys; i++) {
    if (r->keys[i].nkeys && contains(r->keys[i].text, term)) {
      return true;
    }
  }

  return false;
}

static uint32_t remaining(const char *const *terms, uint32_t count, bool *left,
                          const char *text) {
  uint32_t n = 0;

  for (uint32_t i = 0; i < count; i++) {
    left[i] = left[i] && !contains(text, terms[i]);
    n += left[i];
  }

  return n;
}

// lazer's SearchContainer, as the settings filter theirs.
static void filter(bindings *b) {
  const char *text = b->search.text ? b->search.text : "";

  if (!b->refilter && !strcmp(text, b->filtered)) {
    return;
  }

  b->refilter = false;
  snprintf(b->filtered, sizeof b->filtered, "%s", text);

  char copy[256];
  const char *terms[32];
  uint32_t count = 0;

  snprintf(copy, sizeof copy, "%s", text);

  for (char *word = strtok(copy, " "); word && count < countof(terms);
       word = strtok(nullptr, " ")) {
    terms[count++] = word;
  }

  for (uint32_t i = 0; i < b->nsections; i++) {
    section *sec = &b->sections[i];
    bool left[32];

    for (uint32_t t = 0; t < count; t++) {
      left[t] = true;
    }

    uint32_t after = remaining(terms, count, left, sec->def->header);

    sec->visible = false;

    for (uint32_t j = 0; j < sec->nsubs; j++) {
      sub *s = &sec->subs[j];
      bool more[32];

      memcpy(more, left, sizeof left);

      uint32_t rest = after ? remaining(terms, count, more, s->def->header) : 0;
      bool any = false;

      for (uint32_t k = 0; k < s->nrows; k++) {
        row *r = &s->rows[k];
        bool found = true;

        for (uint32_t t = 0; rest && t < count && found; t++) {
          found = !more[t] || row_term(r, terms[t]);
        }

        r->visible = found;
        any |= found;
      }

      s->reset_visible = rest == 0;
      s->visible = any || rest == 0;
      sec->visible |= s->visible;
    }
  }
}

static void layout(bindings *b, float u, float view, double time) {
  filter(b);

  float y = HEADER;

  for (uint32_t i = 0; i < b->nsections; i++) {
    section *sec = &b->sections[i];

    sec->y = y;

    if (!sec->visible) {
      sec->h = 0;
      continue;
    }

    float flow = 0;
    bool first = true;

    for (uint32_t j = 0; j < sec->nsubs; j++) {
      sub *s = &sec->subs[j];

      if (!s->visible) {
        continue;
      }

      if (!first) {
        flow += SPACING;
      }

      first = false;
      s->y = SECTION_TOP + flow;

      float head = s->def->header && *s->def->header ? SUB_HEADER : 0;
      float inner = SPACING;
      bool any = false;

      for (uint32_t k = 0; k < s->nrows; k++) {
        row *r = &s->rows[k];

        if (!r->visible) {
          continue;
        }

        float to = row_height(b, r, u);

        if (to != r->to_h) {
          r->to_h = to;

          if (r->eased) {
            tween_to(&r->h, time, to, 0, RESIZE, EASE_OUT_QUINT);
          }
          else {
            tween_set(&r->h, to);
          }
        }

        inner += any ? ROW_SPACING : 0;
        any = true;
        r->y = y + s->y + head + inner;
        inner += tween_at(&r->h, time);
      }

      if (s->reset_visible) {
        inner += (any ? ROW_SPACING : 0) + RESET_MARGIN;
        s->reset_y = y + s->y + head + inner;
        inner += BUTTON;
      }

      s->h = head + inner;
      flow += s->h;
    }

    sec->h = SECTION_TOP + flow + SECTION_BOTTOM;
    y += sec->h;
  }

  b->most = fmaxf(y - view, 0);

  // the section at a tenth of the view, as the settings pick theirs.
  float smallest = INFINITY;
  section *first = nullptr, *last = nullptr;

  for (uint32_t i = 0; i < b->nsections; i++) {
    if (b->sections[i].visible) {
      smallest = fminf(smallest, b->sections[i].h);
      first = first ? first : &b->sections[i];
      last = &b->sections[i];
    }
  }

  float lenience = fminf(smallest / 2, view * 0.05f);
  float centre = FIXED + view * SCROLL_CENTRE + lenience;

  if (b->clicked) {
    b->current = b->clicked;
  }
  else if (b->scroll <= 0) {
    b->current = first;
  }
  else if (b->scroll >= b->most) {
    b->current = last;
  }
  else {
    b->current = first;

    for (uint32_t i = 0; i < b->nsections; i++) {
      section *sec = &b->sections[i];

      if (!sec->visible) {
        continue;
      }

      if (sec->y - b->scroll - centre > 0) {
        break;
      }

      b->current = sec;
    }
  }
}

/* ========================================================================== */
/* geometry in pixels.                                                        */
/* ========================================================================== */

typedef struct {
  float u, top, bottom;
  // the left of its sidebar and of its content, in pixels.
  float sidebar, x0;
  float scroll, view;
} geometry;

static geometry geometry_of(const bindings *b, const bindings_place *at,
                            double time) {
  geometry g = {
    .u = at->unit,
    .top = at->top,
    .bottom = (float)b->c->height,
  };

  g.sidebar = at->left + tween_at(&b->sidebar_x, time) * g.u;
  g.x0 = at->left + (SIDEBAR + tween_at(&b->content_x, time)) * g.u;
  g.view = (g.bottom - g.top) / g.u - FIXED;
  g.scroll = b->scroll;
  return g;
}

static float screen_y(const geometry *g, float y) {
  return g->top + (FIXED + y - g->scroll) * g->u;
}

// the content of a row, its padding left out.
static civue_rect row_rect(const geometry *g, const row *r, double time) {
  float y = screen_y(g, r->y);

  return (civue_rect){g->x0 + PAD_LEFT * g->u, y,
                      g->x0 + (PAD_LEFT + INNER) * g->u,
                      y + tween_at(&r->h, time) * g->u};
}

static civue_rect key_rect(bindings *b, const geometry *g, row *r, uint32_t at,
                           double time) {
  civue_rect c = row_rect(g, r, time);
  float u = g->u;
  float x = (float)c.x1 - (ROW_PAD + keys_width(b, r, u)) * u;

  for (uint32_t i = 0; i < at; i++) {
    x += (key_width(b, &r->keys[i], u) + GAP) * u;
  }

  float y = (float)c.y0 + ROW_PAD * u;

  return (civue_rect){x, y, x + key_width(b, &r->keys[at], u) * u,
                      y + KEY_HEIGHT * u};
}

// the text, cancel and clear, by their place in the flow.
static civue_rect flow_rect(bindings *b, const geometry *g, row *r,
                            uint32_t which, double time) {
  civue_rect c = row_rect(g, r, time);
  float u = g->u;
  flow_spots f = flow_of(b, u);
  float right = (float)c.x1 - (ROW_PAD + 5 + f.right[which]) * u;
  float top =
    (float)c.y0 + (ROW_PAD + grid_height(b, r, u) + GAP + f.top[which]) * u;

  return (civue_rect){right - f.w[which] * u, top, right, top + f.h[which] * u};
}

static civue_rect reset_rect(const geometry *g, const sub *s) {
  float y = screen_y(g, s->reset_y);

  return (civue_rect){g->x0 + PAD_LEFT * g->u, y,
                      g->x0 + (PAD_LEFT + INNER) * g->u, y + BUTTON * g->u};
}

static civue_rect back_rect(const geometry *g) {
  float u = g->u;

  return (civue_rect){
    g->sidebar + BACK_PAD * u, g->bottom - (BACK - BACK_PAD) * u,
    g->sidebar + (BACK - BACK_PAD) * u, g->bottom - BACK_PAD * u};
}

static float pop_height(bindings *b, float u) {
  const wrapped *w =
    wrap(b->c, &b->pop.text, CONFLICT, POP_TEXT, 400, POP_WIDTH, u);

  return POP_PAD + (float)w->count * POP_TEXT + 10 + 10 + PREVIEW + 10 +
         PREVIEW + 10 + 10 + BUTTON + POP_PAD;
}

// its body, under the row or over it, where there is the most room, kept
// in the panel. `origin` is where it grows from.
static civue_rect pop_rect(bindings *b, const geometry *g, double time,
                           aoku_vec2 *origin) {
  const row *r = b->pop.row;
  float u = g->u;
  float y0 = screen_y(g, r->y);
  float y1 = y0 + tween_at(&r->h, time) * u;
  float w = (POP_WIDTH + 2 * POP_PAD + 2 * POP_MARGIN) * u;
  float h = (pop_height(b, u) + 2 * POP_MARGIN) * u;
  float mid = g->x0 + PANEL / 2 * u;
  bool below = g->bottom - y1 >= y0 - g->top;
  float x = clampf(mid - w / 2, g->x0, g->x0 + PANEL * u - w);
  float y = clampf(below ? y1 : y0 - h, g->top, g->bottom - h);

  if (origin) {
    *origin = (aoku_vec2){x + w / 2, below ? y : y + h};
  }

  return (civue_rect){x + POP_MARGIN * u, y + POP_MARGIN * u,
                      x + w - POP_MARGIN * u, y + h - POP_MARGIN * u};
}

static civue_rect pop_button(const geometry *g, civue_rect body, bool apply) {
  float u = g->u;
  float y = (float)body.y1 - (POP_PAD + BUTTON) * u;
  float x = apply ? (float)body.x1 - (POP_PAD + POP_BUTTON) * u
                  : (float)body.x0 + POP_PAD * u;

  return (civue_rect){x, y, x + POP_BUTTON * u, y + BUTTON * u};
}

static target target_at(bindings *b, const geometry *g, aoku_vec2 p,
                        double time) {
  float u = g->u;

  if (p.y < g->top) {
    return (target){.kind = ON_TOOLBAR, .key = -1};
  }

  if (b->pop.shown) {
    civue_rect r = pop_rect(b, g, time, nullptr);

    if (in(r, p)) {
      return (target){.kind = in(pop_button(g, r, false), p)  ? ON_KEEP
                              : in(pop_button(g, r, true), p) ? ON_APPLY
                                                              : ON_POPOVER,
                      .key = -1};
    }
  }

  float right = g->x0 + PANEL * u;

  if (p.x < g->sidebar || p.x >= right) {
    return (target){.kind = ON_OUTSIDE, .key = -1};
  }

  if (p.x < g->sidebar + SIDEBAR * u) {
    if (in(back_rect(g), p)) {
      return (target){.kind = ON_BACK, .key = -1};
    }

    float y = g->top;

    for (uint32_t i = 0; i < b->nsections; i++) {
      section *sec = &b->sections[i];
      float h = side_height(sec->def->small) * u;

      if (p.y >= y && p.y < y + h) {
        return (target){.kind = ON_SIDEBAR, .section = sec, .key = -1};
      }

      y += h;
    }

    return (target){.kind = ON_NOTHING, .key = -1};
  }

  if (in(search_box(g->x0, g->top, b->scroll, u), p)) {
    return (target){.kind = ON_SEARCH, .key = -1};
  }

  if (p.y < g->top + (HEADER - fminf(HEADER, b->scroll) + FIXED) * u) {
    return (target){.kind = ON_NOTHING, .key = -1};
  }

  for (uint32_t i = 0; i < b->nsections; i++) {
    section *sec = &b->sections[i];

    if (!sec->visible || p.y < screen_y(g, sec->y) ||
        p.y >= screen_y(g, sec->y + sec->h)) {
      continue;
    }

    if (sec != b->current) {
      return (target){.kind = ON_SECTION, .section = sec, .key = -1};
    }

    for (uint32_t j = 0; j < sec->nsubs; j++) {
      sub *s = &sec->subs[j];

      if (!s->visible) {
        continue;
      }

      for (uint32_t k = 0; k < s->nrows; k++) {
        row *r = &s->rows[k];

        if (!r->visible) {
          continue;
        }

        civue_rect c = row_rect(g, r, time);
        target t = {
          .kind = ON_ROW, .section = sec, .sub = s, .row = r, .key = -1};

        if (r->revert.shown && p.x >= c.x1 &&
            in(revert_box(&r->revert, c, u, time), p)) {
          t.kind = ON_REVERT;
          return t;
        }

        if (!in(c, p)) {
          continue;
        }

        if (r == b->focused) {
          if (in(flow_rect(b, g, r, 1, time), p)) {
            t.kind = ON_CANCEL;
            return t;
          }

          if (in(flow_rect(b, g, r, 2, time), p)) {
            t.kind = ON_CLEAR;
            return t;
          }
        }

        for (uint32_t m = 0; m < r->nkeys; m++) {
          if (in(key_rect(b, g, r, m, time), p)) {
            t.key = (int32_t)m;
          }
        }

        return t;
      }

      if (s->reset_visible && in(reset_rect(g, s), p)) {
        return (target){.kind = ON_RESET, .section = sec, .sub = s, .key = -1};
      }
    }

    return (target){.kind = ON_SECTION, .section = sec, .key = -1};
  }

  return (target){.kind = ON_NOTHING, .key = -1};
}

/* ========================================================================== */
/* events.                                                                    */
/* ========================================================================== */

static void hover_sound(bindings *b, uint32_t sound, double time) {
  if (time - b->hover_sound >= HOVER_DEBOUNCE) {
    b->hover_sound = time;
    b->sounds |= sound;
  }
}

static bool same_target(target a, target b) {
  return a.kind == b.kind && a.section == b.section && a.sub == b.sub &&
         a.row == b.row && a.key == b.key;
}

static void hovered(bindings *b, target t, double time) {
  target was = b->hover;

  b->hover = t;

  if (same_target(t, was)) {
    return;
  }

  for (uint32_t i = 0; i < b->nsections; i++) {
    section *sec = &b->sections[i];
    bool on = t.kind == ON_SIDEBAR && t.section == sec;

    if (on && !sec->button.hovered) {
      hover_sound(b, SETTINGS_SOUND_SIDEBAR_HOVER, time);
    }

    sec->button.hovered = on;
    sec->hovered =
      t.kind >= ON_SECTION && t.kind < ON_POPOVER && t.section == sec;
  }

  if (t.kind == ON_BACK && !b->back_hovered) {
    hover_sound(b, SETTINGS_SOUND_HOVER, time);
  }

  b->back_hovered = t.kind == ON_BACK;

  conflict *p = &b->pop;
  bool keep = t.kind == ON_KEEP, apply = t.kind == ON_APPLY;

  if ((keep && !p->keep_hovered) || (apply && !p->apply_hovered)) {
    hover_sound(b, SETTINGS_SOUND_BUTTON_HOVER, time);
  }

  p->keep_hovered = keep;
  p->apply_hovered = apply;

  if (was.sub && was.sub != t.sub) {
    was.sub->reset_hovered = false;
  }

  if (t.sub) {
    bool on = t.kind == ON_RESET;

    if (on && !t.sub->reset_hovered && can_reset(t.sub)) {
      hover_sound(b, SETTINGS_SOUND_BUTTON_HOVER, time);
    }

    t.sub->reset_hovered = on;
  }

  if (was.row && was.row != t.row) {
    row *r = was.row;

    r->hovered = r->cancel_hovered = r->clear_hovered = false;
    r->revert.hovered = false;

    for (uint32_t i = 0; i < r->nkeys; i++) {
      r->keys[i].hovered = false;
    }
  }

  row *r = t.row;

  if (!r) {
    return;
  }

  bool cancel = t.kind == ON_CANCEL, clear = t.kind == ON_CLEAR;

  if ((cancel && !r->cancel_hovered) || (clear && !r->clear_hovered)) {
    hover_sound(b, SETTINGS_SOUND_BUTTON_HOVER, time);
  }

  if (t.kind == ON_REVERT && !r->revert.hovered) {
    hover_sound(b, SETTINGS_SOUND_HOVER, time);
  }

  for (uint32_t i = 0; i < r->nkeys; i++) {
    bool on = t.key == (int32_t)i;

    if (on && !r->keys[i].hovered) {
      hover_sound(b, SETTINGS_SOUND_HOVER, time);
    }

    r->keys[i].hovered = on;
  }

  r->hovered = t.kind == ON_ROW || cancel || clear;
  r->cancel_hovered = cancel;
  r->clear_hovered = clear;
  r->revert.hovered = t.kind == ON_REVERT;
}

static void scroll_to(bindings *b, section *sec, float view) {
  b->scroll_to = clampf(sec->y - view * SCROLL_CENTRE, 0, b->most);
  b->clicked = sec;
}

// over the KeyButton the row binds.
static bool on_target(const bindings *b, target t) {
  return b->focused && t.row == b->focused && t.kind == ON_ROW &&
         t.key == b->target && t.key >= 0;
}

static void down(bindings *b, const geometry *g, const cirface_event *e,
                 double time) {
  target t = target_at(b, g, b->pointer, time);
  bool first = !b->pressing;

  if (first) {
    b->pressing = true;
    b->down = t;
    b->down_at = b->pointer;
    b->dragging_scroll = false;
    b->selecting = false;
    b->drag_scroll = b->scroll;
  }

  if (first && e->button == 0) {
    scroll_grab(&b->motion, b->scroll, &b->scroll_to, b->pointer.y / g->u,
                time);
  }

  // the popover goes with a press anywhere else, which goes on.
  bool on_pop = t.kind == ON_POPOVER || t.kind == ON_KEEP || t.kind == ON_APPLY;

  if (b->pop.shown && !on_pop) {
    hide_conflict(b, time);
  }

  if (on_pop) {
    tween *scale = t.kind == ON_KEEP    ? &b->pop.keep_scale
                   : t.kind == ON_APPLY ? &b->pop.apply_scale
                                        : nullptr;

    if (scale && e->button == 0) {
      tween_to(scale, time, 0.9f, 0, 4000, EASE_OUT_QUINT);
    }

    return;
  }

  row *r = b->focused;

  // the row binding takes the buttons pressed on what it binds, only the
  // middle and the others outside of gameplay.
  if (on_target(b, t)) {
    b->row_down = true;

    if (r->sub->def->mouse || e->button > 1) {
      press(b, keys_lazer_button(e->button));
    }

    return;
  }

  if (first) {
    b->row_down =
      r && t.row == r &&
      (t.kind == ON_ROW || t.kind == ON_CANCEL || t.kind == ON_CLEAR);
  }

  if (e->button != 0) {
    return;
  }

  if (t.kind == ON_SEARCH) {
    civue_rect s = search_box(g->x0, g->top, b->scroll, g->u);

    finalise(b, false, time);
    textbox_focus(&b->search, true, time);
    textbox_press(&b->search,
                  (b->pointer.x - (float)s.x0) / g->u -
                    tween_at(&b->search.slide, time),
                  (e->mods & CIRFACE_MOD_SHIFT) != 0, time);
    b->selecting = true;
    return;
  }

  tween *scale = t.kind == ON_CANCEL  ? &t.row->cancel_scale
                 : t.kind == ON_CLEAR ? &t.row->clear_scale
                 : t.kind == ON_RESET ? &t.sub->reset_scale
                 : t.kind == ON_BACK  ? &b->back_scale
                                      : nullptr;

  if (scale) {
    tween_to(scale, time, 0.9f, 0, 4000, EASE_OUT_QUINT);
  }
}

static void let_go(tween *scale, double time) {
  if (scale->to != 1) {
    tween_to(scale, time, 1, 0, 1000, EASE_OUT_ELASTIC);
  }
}

static void click(bindings *b, const geometry *g, target t, double time) {
  switch (t.kind) {
    case ON_ROW:
      if (t.row != b->focused) {
        focus_row(b, t.row, time);
      }

      return;

    case ON_CANCEL:
      b->sounds |= SETTINGS_SOUND_BUTTON_SELECT;
      t.row->flashed_cancel = time;
      finalise(b, false, time);
      return;

    case ON_CLEAR:
      b->sounds |= SETTINGS_SOUND_BUTTON_SELECT;
      clear(b, time);
      return;

    case ON_REVERT:
      // its button takes the focus from the row binding.
      b->sounds |= SETTINGS_SOUND_SELECT;
      restore(b, t.row, time);
      finalise(b, false, time);
      return;

    case ON_RESET:
      if (can_reset(t.sub)) {
        b->sounds |= SETTINGS_SOUND_BUTTON_SELECT;
        t.sub->reset_flashed = time;
        reset(b, t.sub);
      }

      return;

    case ON_SIDEBAR:
      b->sounds |= SETTINGS_SOUND_SIDEBAR_SELECT;
      scroll_to(b, t.section, g->view);
      return;

    case ON_SECTION:
      if (t.section != b->current) {
        scroll_to(b, t.section, g->view);
      }

      return;

    case ON_BACK:
      b->sounds |= SETTINGS_SOUND_SELECT;
      bindings_show(b, false, time);
      return;

    case ON_KEEP:
      b->sounds |= SETTINGS_SOUND_BUTTON_SELECT;
      hide_conflict(b, time);
      return;

    case ON_APPLY:
      b->sounds |= SETTINGS_SOUND_BUTTON_SELECT;
      apply_new(b, time);
      return;

    default:
      return;
  }
}

static void up(bindings *b, const geometry *g, const cirface_event *e,
               double time) {
  target t = target_at(b, g, b->pointer, time);
  row *r = b->focused;
  bool done = false;

  // the row hears the last button let go, after a press on it.
  if (r && b->row_down && !b->buttons) {
    b->row_down = false;

    if (on_target(b, t)) {
      finalise(b, false, time);
      done = true;
    }
    else if (t.row != r || (t.kind != ON_CANCEL && t.kind != ON_CLEAR)) {
      update_target(b, r);
    }
  }

  if (e->button != 0 || !b->pressing) {
    return;
  }

  target was = b->down;
  bool dragged = b->dragging_scroll;

  b->pressing = false;
  b->dragging_scroll = false;

  if (dragged) {
    scroll_fling(&b->motion, b->scroll, &b->scroll_to, b->most, time);
  }

  if (was.row) {
    let_go(&was.row->cancel_scale, time);
    let_go(&was.row->clear_scale, time);
  }

  if (was.sub) {
    let_go(&was.sub->reset_scale, time);
  }

  let_go(&b->back_scale, time);
  let_go(&b->pop.keep_scale, time);
  let_go(&b->pop.apply_scale, time);

  if (b->selecting) {
    b->selecting = false;
    b->search.clicked = time;
    return;
  }

  // OsuFocusedOverlayContainer: pressed and let go outside of it.
  if (was.kind == ON_OUTSIDE && t.kind == ON_OUTSIDE) {
    bindings_show(b, false, time);
    return;
  }

  if (done || dragged || !same_target(t, was)) {
    return;
  }

  click(b, g, t, time);
}

static void drag(bindings *b, const geometry *g, double time) {
  target t = b->down;

  if (b->selecting) {
    civue_rect s = search_box(g->x0, g->top, b->scroll, g->u);

    textbox_drag(&b->search,
                 (b->pointer.x - (float)s.x0) / g->u -
                   tween_at(&b->search.slide, time),
                 time);
    return;
  }

  if (t.kind == ON_SIDEBAR || t.kind == ON_BACK || t.kind == ON_OUTSIDE ||
      t.kind == ON_TOOLBAR || t.kind == ON_POPOVER || t.kind == ON_KEEP ||
      t.kind == ON_APPLY) {
    return;
  }

  float dy = b->pointer.y - b->down_at.y;

  if (!b->dragging_scroll && fabsf(dy) / g->u < DRAG_DISTANCE) {
    return;
  }

  b->dragging_scroll = true;
  scroll_follow(&b->motion, b->pointer.y / g->u, time);

  float to = b->drag_scroll - dy / g->u;

  b->scroll = b->scroll_to = scroll_dragged(&b->motion, to, b->most);
  b->clicked = nullptr;
}

static void hold(bindings *b, uint16_t key, row *r) {
  for (uint32_t i = 0; i < b->nheld; i++) {
    if (b->held[i].key == key) {
      return;
    }
  }

  if (b->nheld < HELD) {
    b->held[b->nheld].key = key;
    b->held[b->nheld++].row = r;
  }
}

static row *release(bindings *b, uint16_t key) {
  for (uint32_t i = 0; i < b->nheld; i++) {
    if (b->held[i].key == key) {
      row *r = b->held[i].row;

      b->held[i] = b->held[--b->nheld];
      return r;
    }
  }

  return nullptr;
}

static bool key_down(bindings *b, const cirface_event *e, double time) {
  uint16_t k = keys_lazer_key(e->key);

  if (b->pop.shown) {
    if (!e->repeat && k) {
      hold(b, k, nullptr);
    }

    if (e->repeat) {
      return true;
    }

    if (e->key == CIRFACE_KEY_ESCAPE || bound_to(b, BINDINGS_BACK, k)) {
      hide_conflict(b, time);
    }
    else if (bound_to(b, BINDINGS_SELECT, k)) {
      apply_new(b, time);
    }

    return true;
  }

  // the row binding has the keys before anything else.
  if (b->focused) {
    if (e->repeat || !k) {
      return true;
    }

    hold(b, k, b->focused);
    b->sounds |= SETTINGS_SOUND_TYPE;
    press(b, k);

    if (!is_modifier(k)) {
      finalise(b, true, time);
    }

    return true;
  }

  if (k && !e->repeat) {
    hold(b, k, nullptr);
  }

  if (e->key == CIRFACE_KEY_ESCAPE || (k && bound_to(b, BINDINGS_BACK, k))) {
    if (b->search.count) {
      textbox_set(&b->search, "", true, time);
    }
    else {
      bindings_show(b, false, time);
    }

    return true;
  }

  // ctrl and o is for the settings, lazer's ToggleSettings.
  if ((e->mods & CIRFACE_MOD_CONTROL) && e->key == CIRFACE_KEY_O) {
    return false;
  }

  textbox_key(&b->search, e, time);
  return true;
}

static void key_up(bindings *b, const cirface_event *e, double time) {
  uint16_t k = keys_lazer_key(e->key);
  row *r = k ? release(b, k) : nullptr;

  if (r && r == b->focused) {
    finalise(b, true, time);
  }
}

static void wheel(bindings *b, const cirface_event *e, target t, double time) {
  if (on_target(b, t)) {
    uint16_t k = e->dy > 0   ? IK_WHEEL_UP
                 : e->dy < 0 ? IK_WHEEL_DOWN
                 : e->dx > 0 ? IK_WHEEL_LEFT
                             : IK_WHEEL_RIGHT;

    press(b, k);
    finalise(b, true, time);
    return;
  }

  if (t.kind == ON_SIDEBAR || t.kind == ON_BACK || t.kind == ON_OUTSIDE ||
      t.kind == ON_POPOVER || t.kind == ON_KEEP || t.kind == ON_APPLY) {
    return;
  }

  scroll_wheel(&b->motion, &b->scroll_to, b->most, scroll_lines(b->c, e->dy),
               e->precise);
  b->clicked = nullptr;
}

bool bindings_event(bindings *b, const cirface_event *e,
                    const bindings_place *at, double time) {
  if (!b->shown) {
    return false;
  }

  geometry g = geometry_of(b, at, time);

  switch (e->kind) {
    case CIRFACE_EVENT_POINTER: {
      b->pointer = (aoku_vec2){e->x, e->y};

      if (b->pressing) {
        drag(b, &g, time);
      }

      target t = target_at(b, &g, b->pointer, time);

      hovered(b, t, time);
      return t.kind != ON_TOOLBAR;
    }

    case CIRFACE_EVENT_BUTTON_DOWN: {
      b->pointer = (aoku_vec2){e->x, e->y};

      if (target_at(b, &g, b->pointer, time).kind == ON_TOOLBAR &&
          !b->pressing) {
        return false;
      }

      b->buttons |= 1u << (e->button & 31);
      down(b, &g, e, time);
      return true;
    }

    case CIRFACE_EVENT_BUTTON_UP: {
      bool pressing = b->pressing || b->buttons;

      b->pointer = (aoku_vec2){e->x, e->y};
      b->buttons &= ~(1u << (e->button & 31));

      if (!pressing) {
        return target_at(b, &g, b->pointer, time).kind != ON_TOOLBAR;
      }

      up(b, &g, e, time);
      return true;
    }

    case CIRFACE_EVENT_SCROLL: {
      target t = target_at(b, &g, (aoku_vec2){e->x, e->y}, time);

      if (t.kind == ON_TOOLBAR) {
        return false;
      }

      wheel(b, e, t, time);
      return true;
    }

    case CIRFACE_EVENT_KEY_DOWN:
      return key_down(b, e, time);

    case CIRFACE_EVENT_KEY_UP:
      key_up(b, e, time);
      return true;

    case CIRFACE_EVENT_BLUR:
      b->nheld = 0;
      b->buttons = 0;
      return false;

    default:
      return false;
  }
}

/* ========================================================================== */
/* drawing.                                                                   */
/* ========================================================================== */

static void draw_key(bindings *b, const geometry *g, row *r, uint32_t i,
                     double time) {
  key_button *k = &r->keys[i];
  float u = g->u;
  bool binding = b->focused == r && b->target == (int32_t)i;
  bool lit = binding || k->hovered;
  float length = lit ? 120 : 240;
  civue_rect rect = key_rect(b, g, r, i, time);

  paint_to(&k->box, time,
           binding      ? LIGHT3
           : k->hovered ? LIGHT4
                        : BACKGROUND5,
           length, EASE_OUT_QUINT);
  paint_to(&k->color, time, lit ? rgb(0x000000, 1) : CONTENT1, length,
           EASE_OUT_QUINT);
  civue_dl_fill(&b->c->list, rect, 3 * u, paint_at(&k->box, time));
  canvas_text(
    b->c, k->text,
    (aoku_vec2){(float)(rect.x0 + rect.x1) / 2, (float)(rect.y0 + rect.y1) / 2},
    (canvas_style){
      .size = CAPTION * u, .weight = 600, .spacing = u, .anchor = 0.5f},
    fade(paint_at(&k->color, time), k->nkeys ? 1 : 0.4f));
}

static void draw_flow(bindings *b, const geometry *g, row *r, double time) {
  float alpha = tween_at(&r->flow, time);
  float u = g->u;

  if (alpha <= 0) {
    return;
  }

  canvas *c = b->c;
  uint32_t first = c->list.quads.len;
  // its text pulses from where it was to all there and back, every second.
  double phase = fmod(time - r->pulsed, 1000);
  float pulse = phase < 500 ? lerp(0.4f, 1, (float)(phase / 500))
                            : lerp(1, 0.4f, (float)((phase - 500) / 500));
  civue_rect text = flow_rect(b, g, r, 0, time);

  say(c, PENDING, (float)text.x0, (float)text.y0, CAPTION, 600, FONT_TORUS,
      fade(CANVAS_WHITE, pulse), 0, u);
  draw_rounded(c, flow_rect(b, g, r, 1, time), "Cancel", COLOUR3,
               r->cancel_hovered, true, &r->cancel_scale, &r->cancel_color,
               r->flashed_cancel, u, time);
  draw_rounded(c, flow_rect(b, g, r, 2, time), "Clear binding", rgb(PINK3, 1),
               r->clear_hovered, true, &r->clear_scale, &r->clear_color,
               r->flashed_clear, u, time);
  canvas_fade_since(c, first, alpha);
}

static void draw_row(bindings *b, const geometry *g, row *r, double time) {
  canvas *c = b->c;
  float u = g->u;
  civue_rect rect = row_rect(g, r, time);

  revert_draw(c, &r->revert, !r->is_default, rect, u, time);
  back_style(&r->back, r->hovered ? STYLE_HOVERED : STYLE_NORMAL, time);
  back_draw(c, &r->back, rect, u, time);

  const wrapped *w =
    wrap(c, &r->lines, r->caption, CAPTION, 400, caption_width(b, r, u), u);

  say_lines(c, w, (float)rect.x0 + ROW_LEFT * u,
            (float)rect.y0 + (ROW_PAD + 4) * u, CAPTION, 400, CANVAS_WHITE, 0,
            u);

  for (uint32_t i = 0; i < r->nkeys; i++) {
    draw_key(b, g, r, i, time);
  }

  draw_flow(b, g, r, time);
}

static void draw_sections(bindings *b, const geometry *g, double time) {
  canvas *c = b->c;
  float u = g->u;
  float x0 = g->x0, x1 = g->x0 + PANEL * u;

  for (uint32_t i = 0; i < b->nsections; i++) {
    section *sec = &b->sections[i];
    float y0 = screen_y(g, sec->y), y1 = screen_y(g, sec->y + sec->h);
    float dim = sec == b->current ? 0 : sec->hovered ? 0.5f : 0.8f;

    if (sec->dim.to != dim) {
      tween_to(&sec->dim, time, dim, 0, 300, EASE_OUT_QUINT);
    }

    if (!sec->visible || y1 < g->top || y0 > g->bottom) {
      continue;
    }

    civue_dl_fill(&c->list, (civue_rect){x0, y0, x1, y0 + 2 * u}, 0,
                  BACKGROUND6);
    say(c, sec->def->header, x0 + PAD_LEFT * u, y0 + (2 + 24) * u, 30, 400,
        FONT_ALTERNATE, CANVAS_WHITE, 0, u);

    for (uint32_t j = 0; j < sec->nsubs; j++) {
      sub *s = &sec->subs[j];

      if (!s->visible) {
        continue;
      }

      if (s->def->header && *s->def->header) {
        say(c, s->def->header, x0 + (PAD_LEFT + 5) * u,
            screen_y(g, sec->y + s->y) + 11.5f * u, 20, 400, FONT_TORUS,
            CANVAS_WHITE, 0, u);
      }

      for (uint32_t k = 0; k < s->nrows; k++) {
        row *r = &s->rows[k];
        float ry0 = screen_y(g, r->y);

        if (!r->visible || ry0 > g->bottom ||
            ry0 + (tween_at(&r->h, time) + 100) * u < g->top) {
          continue;
        }

        draw_row(b, g, r, time);
      }

      if (s->reset_visible) {
        draw_rounded(c, reset_rect(g, s), "Reset all bindings in section",
                     rgb(PINK3, 1), s->reset_hovered, can_reset(s),
                     &s->reset_scale, &s->reset_color, s->reset_flashed, u,
                     time);
      }
    }

    float alpha = tween_at(&sec->dim, time);

    if (alpha > 0) {
      civue_dl_fill(&c->list, (civue_rect){x0, y0, x1, y1}, 0,
                    fade(BACKGROUND5, alpha));
    }
  }
}

// a ConflictingKeyBindingPreview: green when it is chosen, red when not.
static void draw_preview(bindings *b, form_back *back, civue_rect r,
                         const char *caption, const uint16_t *chosen,
                         uint8_t nchosen, const uint16_t *other, uint8_t nother,
                         int32_t state, float u, double time) {
  canvas *c = b->c;
  char text[96];

  back_style(back, STYLE_NORMAL, time);
  back_draw(c, back, r, u, time);
  say_cut(c, caption, (float)r.x0 + 9 * u, (float)r.y0 + 9 * u, CAPTION, 400,
          CANVAS_WHITE, (float)(r.x1 - r.x0) / u - 9 - 80, u);

  if (state == 0) {
    shown_text(other, nother, text, sizeof text);
  }
  else {
    shown_text(chosen, nchosen, text, sizeof text);
  }

  canvas_style style = {.size = 14 * u, .weight = 700, .anchor = 0.5f};
  float w = fmaxf(
    60, canvas_text(c, text, (aoku_vec2){}, style, (civue_color){}) / u + 10);
  float mid = (float)(r.y0 + r.y1) / 2;
  civue_rect box = {(float)r.x1 - (5 + w) * u, mid - 12 * u,
                    (float)r.x1 - 5 * u, mid + 12 * u};
  civue_color color = state < 0    ? CANVAS_WHITE
                      : state == 0 ? rgb(RED1, 1)
                                   : rgb(GREEN1, 1);

  civue_dl_fill(&c->list, box, 5 * u, BACKGROUND6);
  canvas_text(c, text, (aoku_vec2){(float)(box.x0 + box.x1) / 2, mid}, style,
              color);
}

static void draw_popover(bindings *b, const geometry *g, double time) {
  conflict *p = &b->pop;
  float alpha = tween_at(&p->alpha, time);

  if (!p->row || alpha <= 0) {
    return;
  }

  canvas *c = b->c;
  float u = g->u;
  aoku_vec2 origin;
  civue_rect r = pop_rect(b, g, time, &origin);
  uint32_t first = c->list.quads.len;

  shape_shadow(
    c, (civue_rect){r.x0, (float)r.y0 + 2 * u, r.x1, (float)r.y1 + 2 * u}, 0,
    10 * u, 5 * u, true, rgb(0x000000, 0.3f));
  civue_dl_fill(&c->list, r, 10 * u, BACKGROUND4);

  const wrapped *w = wrap(c, &p->text, CONFLICT, POP_TEXT, 400, POP_WIDTH, u);
  float x = (float)r.x0 + POP_PAD * u;
  float y = (float)r.y0 + POP_PAD * u;

  say_lines(c, w, x, y, POP_TEXT, 400, CANVAS_WHITE, 0, u);
  y += ((float)w->count * POP_TEXT + 10 + 10) * u;

  // null while neither button is hovered, else which is chosen.
  int32_t existing = p->keep_hovered ? 1 : p->apply_hovered ? 0 : -1;
  int32_t updated = p->apply_hovered ? 1 : p->keep_hovered ? 0 : -1;
  float x1 = (float)r.x1 - POP_PAD * u;

  draw_preview(b, &p->existing_back, (civue_rect){x, y, x1, y + PREVIEW * u},
               p->existing_caption, p->chosen, p->nchosen, nullptr, 0, existing,
               u, time);
  y += (PREVIEW + 10) * u;
  draw_preview(b, &p->new_back, (civue_rect){x, y, x1, y + PREVIEW * u},
               p->row->caption, p->chosen, p->nchosen, p->before, p->nbefore,
               updated, u, time);
  draw_rounded(c, pop_button(g, r, false), "Keep existing", COLOUR3,
               p->keep_hovered, true, &p->keep_scale, &p->keep_color, -INFINITY,
               u, time);
  draw_rounded(c, pop_button(g, r, true), "Apply new", rgb(PINK3, 1),
               p->apply_hovered, true, &p->apply_scale, &p->apply_color,
               -INFINITY, u, time);
  canvas_scale_since(c, first, origin, tween_at(&p->scale, time));
  canvas_fade_since(c, first, alpha);
}

static void draw_sidebar(bindings *b, const geometry *g, double time) {
  canvas *c = b->c;
  float u = g->u;
  float x = g->sidebar;
  float y = g->top;

  civue_dl_fill(&c->list, (civue_rect){x, g->top, x + SIDEBAR * u, g->bottom},
                0, BACKGROUND5);

  for (uint32_t i = 0; i < b->nsections; i++) {
    section *sec = &b->sections[i];

    side_draw(c, &sec->button, sec->def->icon, sec->def->header,
              sec->def->small, sec == b->current, x, y, SIDEBAR, u, time);
    y += side_height(sec->def->small) * u;
  }

  // its BackButton.
  civue_rect r = back_rect(g);
  aoku_vec2 mid = {(float)(r.x0 + r.x1) / 2, (float)(r.y0 + r.y1) / 2};
  uint32_t first = c->list.quads.len;

  tween_toward(&b->back_hover, time, b->back_hovered ? 0.1f : 0, 500,
               EASE_OUT_QUINT);
  paint_to(&b->back_color, time, b->back_hovered ? LIGHT1 : LIGHT3, 500,
           EASE_OUT_QUINT);

  float hover = tween_at(&b->back_hover, time);
  civue_color color = paint_at(&b->back_color, time);
  float top = mid.y - (30 + 5 + 16) / 2.0f * u;

  if (hover > 0) {
    civue_dl_fill(&c->list, r, CORNER * u, fade(LIGHT4, hover));
  }

  canvas_icon(c, ICON_LEFT, (aoku_vec2){mid.x, top + (15 + 30 * 0.06f) * u},
              30 * u, rgb(0x000000, 0.2f));
  canvas_icon(c, ICON_LEFT, (aoku_vec2){mid.x, top + 15 * u}, 30 * u, color);
  say(c, "back", mid.x, top + 35 * u, 16, 400, FONT_TORUS, color, 0.5f, u);
  canvas_scale_since(c, first, mid, tween_at(&b->back_scale, time));
}

void bindings_draw(bindings *b, const bindings_place *at, double time) {
  float alpha = tween_at(&b->alpha, time);

  if (alpha <= 0 && !b->shown) {
    return;
  }

  canvas *c = b->c;
  geometry g = geometry_of(b, at, time);

  layout(b, g.u, g.view, time);
  float dt = clampf((float)(time - b->moved), 0, 100);

  b->moved = time;
  scroll_step(&b->motion, &b->scroll, &b->scroll_to, b->most,
              b->dragging_scroll, dt);

  // a section clicked is selected until it was scrolled to.
  if (b->clicked && fabsf(b->scroll - b->scroll_to) < 1) {
    b->clicked =
      b->scroll_to >= b->most - 1 || b->scroll_to <= 0 ? b->clicked : nullptr;
  }

  g.scroll = b->scroll;

  float u = g.u;
  float x0 = g.x0, x1 = g.x0 + PANEL * u;
  uint32_t first = c->list.quads.len;

  shape_shadow(c, (civue_rect){x0, g.top, x1, g.bottom}, 0, 0, 10 * u, true,
               rgb(0x000000, tween_at(&b->shadow, time)));
  civue_dl_fill(&c->list, (civue_rect){x1 - 2 * PANEL * u, g.top, x1, g.bottom},
                0, BACKGROUND4);
  civue_dl_push_clip(&c->list, (civue_rect){x0, g.top, x1, g.bottom});

  uint32_t content = c->list.quads.len;

  draw_sections(b, &g, time);

  if (time < b->loaded_at + FADE_IN) {
    float loaded = clampf((float)((time - b->loaded_at) / FADE_IN), 0, 1);

    canvas_fade_since(c, content, eased(EASE_OUT_QUINT, loaded));
  }

  header_draw(c, &b->search, "key configuration", "Customise your keys!", x0,
              g.top, b->scroll, u, time);
  civue_dl_pop_clip(&c->list);
  draw_popover(b, &g, time);
  draw_sidebar(b, &g, time);
  canvas_fade_since(c, first, alpha);
}

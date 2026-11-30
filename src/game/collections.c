#include "collections.h"

#include "scroll.h"
#include "textbox.h"
#include "tween.h"

#include <civue/system.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// sizes are in the units of lazer, as its ManageCollectionsDialog lays
// itself out: half as wide and four fifths as high as what is under the
// toolbar.
static constexpr float CORNER = 10;
static constexpr float HEADER = 50;
static constexpr float TITLE_SIZE = 30;
static constexpr float PADDING = 10;
static constexpr float SEARCH_HEIGHT = 40;
// the list leaves 50 units above it for the search and under it for the
// new collection.
static constexpr float LIST_PADDING = 50;
static constexpr float ITEM = 45;
static constexpr float ITEM_SPACING = 5;
static constexpr float ITEM_CORNER = 10;
// lazer's DrawableCollectionListItem: its delete button, and its count.
static constexpr float BUTTON_WIDTH = ITEM * 0.75f;
static constexpr float DELETE_WIDTH = BUTTON_WIDTH + ITEM / 2;
static constexpr float ITEM_TEXT = 16.5f;
static constexpr float COUNT_SIZE = 12;
// lazer's IconButton, 0.8 times as large, 10 units from the right.
static constexpr float CLOSE = 30 * 0.8f;
static constexpr float CLOSE_ICON = 18 * 0.8f;
static constexpr float CLOSE_CORNER = 10 * 0.8f;
// lazer's OsuScrollbar.
static constexpr float BAR = 10;
static constexpr float BAR_MARGIN = 3;
static constexpr double HOVER_DEBOUNCE = 20;
// pixels the pointer goes before a press is a drag.
static constexpr float DRAG_DISTANCE = 10;
static constexpr double ENTER = 500;
static constexpr double EXIT = 200;

static constexpr uint32_t SEA_FOAM = 0x33413c;
static constexpr uint32_t SEA_FOAM_DARK = 0x2c3532;
static constexpr uint32_t SEA_FOAM_DARKER = 0x1e2422;
static constexpr uint32_t YELLOW = 0xffcc22;
static constexpr uint32_t RED = 0xed1121;
static constexpr uint32_t GRAY8 = 0x888888;
static constexpr uint32_t GREEN = 0x88b300;
static constexpr uint32_t SEARCH_BACKGROUND = 0x0a0a0a;
static constexpr civue_color WHITE = {1, 1, 1, 1};

const char *const COLLECTIONS_SAMPLES[COLLECTIONS_SOUND_COUNT] = {
  "UI/overlay-big-pop-in",    "UI/overlay-big-pop-out",
  "UI/default-hover",         "UI/default-select",
  "Keyboard/key-press-1.mp3", "Keyboard/key-delete.mp3",
  "UI/button-hover",          "UI/button-select",
  "Keyboard/key-caps.mp3",    "Keyboard/key-confirm.mp3",
  "Keyboard/key-invalid",     "Keyboard/key-movement.mp3",
  "Keyboard/select-char",     "Keyboard/select-word",
  "Keyboard/select-all",      "Keyboard/deselect",
};

// lazer's DrawableCollectionListItem.
typedef struct {
  uint8_t id[16];
  // what the library says of it.
  char *name;
  uint32_t count;
  textbox box;
  bool matching, hovered, on_delete;
  tween shown, delete_alpha;
  double flash;
} entry;

typedef enum : uint8_t {
  FOCUS_NONE,
  FOCUS_SEARCH,
  FOCUS_NEW,
  FOCUS_ITEM,
} focus_kind;

typedef enum : uint8_t {
  ON_OUTSIDE,
  ON_DIALOG,
  ON_CLOSE,
  ON_SEARCH,
  ON_NEW,
  ON_ITEM,
  ON_DELETE,
  ON_BAR,
  ON_LIST,
} target_kind;

typedef struct {
  target_kind kind;
  int32_t item;
} target;

// where the dialog is: pixels a unit, how large it is shown, its top left
// at its full size in pixels, its size in units and its middle.
typedef struct {
  float u, k;
  float x0, y0, w, h;
  aoku_vec2 mid;
} geometry;

struct collections {
  canvas *c;
  library *l;
  const storage *s;
  dialog *dialogs;

  bool shown;
  tween alpha, scale, dim;

  entry *entries;
  uint32_t nentries;
  textbox search, fresh;
  focus_kind focus;
  uint8_t focus_id[16];

  // the list: where it is scrolled to and heads for, and its scrollbar.
  float scroll, scroll_to;
  double moved;
  scroll_motion motion;
  bool bar_shown;
  float bar_length;
  tween bar_alpha, bar_size, bar_hover, bar_press;

  // the pointer, what it is on and what a button went down on.
  aoku_vec2 pointer, down_at;
  bool pointed;
  uint32_t pressed;
  target over, down;
  // what the press became: a selection of text, a scroll of the list or
  // a move of the scrollbar.
  bool selecting, dragging_list, dragging_bar, moved_far;
  float drag_scroll, bar_grab;
  bool close_on_up;
  double hovered_at;
  tween close_hover, close_scale;
  double close_flash;

  // the collection asked to be deleted.
  uint8_t pending[16];
  bool asking;
  geometry last;
  bool changed;
  uint32_t sounds;
};

static float to_linear(float c) {
  return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

static float to_srgb(float c) {
  return c <= 0.0031308f ? c * 12.92f : 1.055f * powf(c, 1 / 2.4f) - 0.055f;
}

// lazer moves from a colour to another in linear light.
static civue_color mix(civue_color a, civue_color b, float t) {
  return (civue_color){
    to_srgb(lerp(to_linear(a.r), to_linear(b.r), t)),
    to_srgb(lerp(to_linear(a.g), to_linear(b.g), t)),
    to_srgb(lerp(to_linear(a.b), to_linear(b.b), t)),
    lerp(a.a, b.a, t),
  };
}

/* ========================================================================== */
/* focus.                                                                     */
/* ========================================================================== */

static entry *entry_of(collections *m, const uint8_t id[16]) {
  for (uint32_t i = 0; i < m->nentries; i++) {
    if (!memcmp(m->entries[i].id, id, 16)) {
      return &m->entries[i];
    }
  }

  return nullptr;
}

static const char *name_of(const library_collection *c) {
  return c->name ? c->name : "";
}

static int32_t collection_of(const collections *m, const uint8_t id[16]) {
  for (uint32_t i = 0; i < m->l->ncollections; i++) {
    if (!memcmp(m->l->collections[i].id, id, 16)) {
      return (int32_t)i;
    }
  }

  return -1;
}

static textbox *focused_box(collections *m) {
  switch (m->focus) {
    case FOCUS_SEARCH:
      return &m->search;
    case FOCUS_NEW:
      return &m->fresh;
    case FOCUS_ITEM: {
      entry *e = entry_of(m, m->focus_id);

      return e ? &e->box : nullptr;
    }
    default:
      return nullptr;
  }
}

static void scroll_into_view(collections *m, const uint8_t id[16], double time);

// lazer's DrawableCollectionList scrolls to the one collection that came,
// or that a new name moved.
static void scroll_to_changed(collections *m, const uint8_t *before,
                              uint32_t count, double time) {
  uint32_t n = m->l->ncollections;

  for (uint32_t i = 0; i < n; i++) {
    const uint8_t *id = m->l->collections[i].id;
    bool known = false;

    for (uint32_t j = 0; j < count; j++) {
      if (!memcmp(before + 16 * j, id, 16)) {
        known = true;
        break;
      }
    }

    if (!known && n == count + 1) {
      scroll_into_view(m, id, time);
      return;
    }
  }
}

static uint8_t *ids_of(const library *l) {
  uint8_t *ids = malloc(16 * (l->ncollections + 1));

  for (uint32_t i = 0; ids && i < l->ncollections; i++) {
    memcpy(ids + 16 * i, l->collections[i].id, 16);
  }

  return ids;
}

// whether `id` comes after another one than it did.
static bool moved(const uint8_t *before, uint32_t count, const library *l,
                  const uint8_t id[16]) {
  const uint8_t *was = nullptr, *now = nullptr;

  for (uint32_t i = 0; i < count; i++) {
    if (!memcmp(before + 16 * i, id, 16)) {
      was = i ? before + 16 * (i - 1) : nullptr;
      break;
    }
  }

  for (uint32_t i = 0; i < l->ncollections; i++) {
    if (!memcmp(l->collections[i].id, id, 16)) {
      now = i ? l->collections[i - 1].id : nullptr;
      break;
    }
  }

  return (was == nullptr) != (now == nullptr) || (was && memcmp(was, now, 16));
}

// lazer's commit of a text box that loses the focus: a new name for its
// collection, or a new collection.
static void commit(collections *m, focus_kind kind, const uint8_t id[16],
                   double time) {
  textbox *b = kind == FOCUS_NEW ? &m->fresh : nullptr;
  entry *e = kind == FOCUS_ITEM ? entry_of(m, id) : nullptr;

  b = e ? &e->box : b;

  if (!b) {
    return;
  }

  textbox_feedback(b, TEXTBOX_SOUND_CONFIRM, time);

  uint32_t count = m->l->ncollections;
  uint8_t *before = ids_of(m->l);

  if (!before) {
    return;
  }

  if (e) {
    int32_t which = collection_of(m, id);

    if (which >= 0 && strcmp(name_of(&m->l->collections[which]), b->text) &&
        library_collection_rename(m->l, m->s, (uint32_t)which, b->text)) {
      m->changed = true;

      if (moved(before, count, m->l, id)) {
        scroll_into_view(m, id, time);
      }
    }
  }
  else if (b->count) {
    if (library_collection_new(m->l, m->s, b->text)) {
      m->changed = true;
      scroll_to_changed(m, before, count, time);
    }

    textbox_set(b, "", true, time);
  }

  free(before);
}

static void blur(collections *m, double time) {
  textbox *b = focused_box(m);
  focus_kind kind = m->focus;
  uint8_t id[16];

  memcpy(id, m->focus_id, 16);
  m->focus = FOCUS_NONE;

  if (!b) {
    return;
  }

  textbox_focus(b, false, time);

  if (kind == FOCUS_NEW || kind == FOCUS_ITEM) {
    commit(m, kind, id, time);
  }
}

static void focus(collections *m, focus_kind kind, const uint8_t *id,
                  double time) {
  if (m->focus == kind &&
      (kind != FOCUS_ITEM || !memcmp(m->focus_id, id, 16))) {
    return;
  }

  blur(m, time);
  m->focus = kind;

  if (id) {
    memcpy(m->focus_id, id, 16);
  }

  textbox *b = focused_box(m);

  if (!b) {
    m->focus = FOCUS_NONE;
    return;
  }

  textbox_focus(b, true, time);
}

// lazer's search holds the focus when nothing else has it, and a dialog
// over this one takes it.
static void refocus(collections *m, double time) {
  if (!m->shown || dialog_shown(m->dialogs)) {
    if (m->focus != FOCUS_NONE) {
      blur(m, time);
    }

    return;
  }

  if (m->focus == FOCUS_NONE) {
    focus(m, FOCUS_SEARCH, nullptr, time);
  }
}

/* ========================================================================== */
/* the list.                                                                  */
/* ========================================================================== */

// lazer's SearchContainer: every word of the search is in the name.
static bool matches(const char *name, const char *search) {
  char word[256];

  while (*search) {
    while (*search == ' ') {
      search++;
    }

    size_t n = strcspn(search, " ");

    if (!n) {
      break;
    }

    snprintf(word, sizeof word, "%.*s", (int)n, search);

    if (!strcasestr(name, word)) {
      return false;
    }

    search += n;
  }

  return true;
}

static void refilter(collections *m, double time) {
  for (uint32_t i = 0; i < m->nentries; i++) {
    entry *e = &m->entries[i];
    bool now = matches(e->name, m->search.text);

    // lazer fades one in, and hides one at once.
    if (now && !e->matching) {
      tween_set(&e->shown, 0);
      tween_to(&e->shown, time, 1, 0, 200, EASE_NONE);
    }

    e->matching = now;
  }
}

static void entry_free(entry *e) {
  free(e->name);
  textbox_free(&e->box);
}

// the entries again from the collections of the library, each kept with
// what it shows as long as its collection is there.
static void sync(collections *m, double time) {
  const library *l = m->l;
  bool same = l->ncollections == m->nentries;

  for (uint32_t i = 0; same && i < m->nentries; i++) {
    const library_collection *c = &l->collections[i];
    const entry *e = &m->entries[i];

    same = !memcmp(c->id, e->id, 16) && c->count == e->count &&
           !strcmp(name_of(c), e->name);
  }

  if (same) {
    return;
  }

  entry *fresh = calloc(l->ncollections ? l->ncollections : 1, sizeof *fresh);

  if (!fresh) {
    return;
  }

  for (uint32_t i = 0; i < l->ncollections; i++) {
    const library_collection *c = &l->collections[i];
    const char *name = name_of(c);
    entry *old = entry_of(m, c->id);
    entry *e = &fresh[i];

    if (old) {
      *e = *old;
      memset(old->id, 0xff, 16);
      old->name = nullptr;
      old->box = (textbox){};
    }
    else {
      memcpy(e->id, c->id, 16);
      textbox_init(&e->box, m->c, ITEM_TEXT, ITEM / 2, 0);
      e->box.width = 400;
      tween_set(&e->shown, 1);
      tween_set(&e->delete_alpha, 0.1f);
      e->flash = -INFINITY;
      e->matching = true;
    }

    bool renamed = !e->name || strcmp(e->name, name);

    // lazer makes the item again: what it shows is what the library says.
    if (renamed &&
        !(m->focus == FOCUS_ITEM && !memcmp(m->focus_id, c->id, 16))) {
      textbox_set(&e->box, name, false, time);
    }

    free(e->name);
    e->name = strdup(name);
    e->count = c->count;
  }

  for (uint32_t i = 0; i < m->nentries; i++) {
    entry *old = &m->entries[i];

    // the one written in is gone, without a commit.
    if (old->name && m->focus == FOCUS_ITEM &&
        !memcmp(m->focus_id, old->id, 16)) {
      m->focus = FOCUS_NONE;
    }

    entry_free(old);
  }

  free(m->entries);
  m->entries = fresh;
  m->nentries = l->ncollections;

  for (uint32_t i = 0; i < m->nentries; i++) {
    entry *e = &m->entries[i];
    bool now = matches(e->name, m->search.text);

    e->matching = now;
  }
}

static float content_height(const collections *m) {
  uint32_t shown = 0;

  for (uint32_t i = 0; i < m->nentries; i++) {
    shown += m->entries[i].matching;
  }

  return shown ? (ITEM + ITEM_SPACING) * (float)shown - ITEM_SPACING : 0;
}

static float list_top(void) {
  return HEADER + PADDING + LIST_PADDING;
}

static float list_height(const geometry *g) {
  return fmaxf(g->h - HEADER - 2 * PADDING - 2 * LIST_PADDING, 0);
}

// how wide an item is: the list, less the padding of its flow and the room
// of the scrollbar when there is one.
static float item_width(const collections *m, const geometry *g) {
  return g->w - 2 * PADDING - ITEM_SPACING -
         (m->bar_shown ? BAR + BAR_MARGIN : 0);
}

static float extent(const collections *m, const geometry *g) {
  return fmaxf(content_height(m) - list_height(g), 0);
}

// lazer's OsuScrollContainer ScrollIntoView, of the item of `id`.
static void scroll_into_view(collections *m, const uint8_t id[16],
                             double time) {
  sync(m, time);

  float y = 0;
  bool found = false;

  for (uint32_t i = 0; i < m->nentries && !found; i++) {
    if (!memcmp(m->entries[i].id, id, 16)) {
      found = m->entries[i].matching;
      break;
    }

    y += m->entries[i].matching ? ITEM + ITEM_SPACING : 0;
  }

  if (!found) {
    return;
  }

  float view = list_height(&m->last);
  float most = extent(m, &m->last);

  if (y < m->scroll || (y > m->scroll && ITEM > view)) {
    m->scroll_to = clampf(y, -500, most + 500);
  }
  else if (y + ITEM > m->scroll + view) {
    m->scroll_to = clampf(y + ITEM - view, -500, most + 500);
  }
}

// lazer's ScrollContainer heads for its target, harder past its ends.
static void step(collections *m, const geometry *g, double time) {
  float dt = clampf((float)(time - m->moved), 0, 100);
  float most = extent(m, g);

  m->moved = time;
  scroll_step(&m->motion, &m->scroll, &m->scroll_to, most,
              m->dragging_list || m->dragging_bar, dt);

  // the scrollbar shows when there is more than the list holds.
  float view = list_height(g);
  float content = content_height(m);
  bool shown = content > view + 1;
  float length =
    content > 0 ? clampf(view / content, fminf(30 / view, 1), 1) : 1;

  if (shown != m->bar_shown) {
    m->bar_shown = shown;
    tween_to(&m->bar_alpha, time, shown ? 1 : 0, 0, 200, EASE_NONE);
  }

  if (length != m->bar_length) {
    m->bar_length = length;
    tween_to(&m->bar_size, time, length, 0, 200, EASE_OUT_QUINT);
  }
}

/* ========================================================================== */
/* where things are.                                                          */
/* ========================================================================== */

static geometry geometry_of(const collections *m, const dialog_place *at,
                            double time) {
  float u = at->unit;
  float width = (float)m->c->width, height = (float)m->c->height;
  geometry g = {
    .u = u,
    .k = tween_at(&m->scale, time),
    .w = width / u * 0.5f,
    .h = (height - at->top) / u * 0.8f,
  };

  g.x0 = (width - g.w * u) / 2;
  g.y0 = at->top + (height - at->top - g.h * u) / 2;
  g.mid = (aoku_vec2){g.x0 + g.w * u / 2, g.y0 + g.h * u / 2};
  return g;
}

// a point of the surface in units from the top left of the dialog, as it
// is at its full size.
static aoku_vec2 local(const geometry *g, aoku_vec2 p) {
  float k = g->k > 0 ? g->k : 1;

  return (aoku_vec2){(g->mid.x + (p.x - g->mid.x) / k - g->x0) / g->u,
                     (g->mid.y + (p.y - g->mid.y) / k - g->y0) / g->u};
}

static bool in_rect(aoku_vec2 p, float x0, float y0, float x1, float y1) {
  return p.x >= x0 && p.x < x1 && p.y >= y0 && p.y < y1;
}

static bool in_round(aoku_vec2 p, float x0, float y0, float x1, float y1,
                     float r) {
  if (!in_rect(p, x0, y0, x1, y1)) {
    return false;
  }

  float dx = fmaxf(fmaxf(x0 + r - p.x, p.x - (x1 - r)), 0);
  float dy = fmaxf(fmaxf(y0 + r - p.y, p.y - (y1 - r)), 0);

  return dx * dx + dy * dy <= r * r;
}

// where the item `i` is in the list, from its top, or under 0 when the
// search hides it.
static float item_y(const collections *m, uint32_t i) {
  float y = 0;

  if (!m->entries[i].matching) {
    return -1;
  }

  for (uint32_t j = 0; j < i; j++) {
    y += m->entries[j].matching ? ITEM + ITEM_SPACING : 0;
  }

  return y;
}

static target target_at(const collections *m, const geometry *g, aoku_vec2 at) {
  aoku_vec2 p = local(g, at);
  float w = g->w, h = g->h;

  if (!in_round(p, 0, 0, w, h, CORNER)) {
    return (target){ON_OUTSIDE, -1};
  }

  if (in_rect(p, w - PADDING - CLOSE, HEADER / 2 - CLOSE / 2, w - PADDING,
              HEADER / 2 + CLOSE / 2)) {
    return (target){ON_CLOSE, -1};
  }

  if (in_round(p, PADDING, h - PADDING - ITEM, w - PADDING, h - PADDING,
               ITEM_CORNER)) {
    return (target){ON_NEW, -1};
  }

  if (in_rect(p, PADDING, HEADER + PADDING, w - PADDING,
              HEADER + PADDING + SEARCH_HEIGHT)) {
    return (target){ON_SEARCH, -1};
  }

  float top = list_top(), bottom = top + list_height(g);

  if (!in_rect(p, PADDING, top, w - PADDING, bottom)) {
    return (target){ON_DIALOG, -1};
  }

  if (m->bar_shown && in_rect(p, w - PADDING - BAR_MARGIN - BAR, top,
                              w - PADDING - BAR_MARGIN, bottom)) {
    float length = tween_at(&m->bar_size, 0) * list_height(g);
    float most = extent(m, g);
    float y =
      top + (most > 0 ? (list_height(g) - length) * m->scroll / most : 0);

    if (p.y >= y && p.y < y + length) {
      return (target){ON_BAR, -1};
    }
  }

  float cw = item_width(m, g);

  for (uint32_t i = 0; i < m->nentries; i++) {
    float y = item_y(m, i);

    if (y < 0) {
      continue;
    }

    y += top - m->scroll;

    if (!in_round(p, PADDING, y, PADDING + cw, y + ITEM, ITEM_CORNER)) {
      continue;
    }

    // the delete button is where the text box leaves it.
    if (!in_round(p, PADDING, y, PADDING + cw - BUTTON_WIDTH, y + ITEM,
                  ITEM_CORNER) &&
        p.x >= PADDING + cw - DELETE_WIDTH) {
      return (target){ON_DELETE, (int32_t)i};
    }

    return (target){ON_ITEM, (int32_t)i};
  }

  return (target){ON_LIST, -1};
}

// where the text of a box starts, in units of the dialog.
static float text_left(const collections *m, target t) {
  switch (t.kind) {
    case ON_SEARCH:
      return PADDING + tween_at(&m->search.slide, m->moved);
    case ON_NEW:
      return PADDING + tween_at(&m->fresh.slide, m->moved);
    default:
      return PADDING + tween_at(&m->entries[t.item].box.slide, m->moved);
  }
}

static textbox *box_of(collections *m, target t) {
  switch (t.kind) {
    case ON_SEARCH:
      return &m->search;
    case ON_NEW:
      return &m->fresh;
    case ON_ITEM:
      return &m->entries[t.item].box;
    default:
      return nullptr;
  }
}

static bool same_target(target a, target b) {
  return a.kind == b.kind && a.item == b.item;
}

/* ========================================================================== */
/* the pointer.                                                               */
/* ========================================================================== */

static void hover_sound(collections *m, uint32_t sound, double time) {
  if (!m->pressed && time - m->hovered_at >= HOVER_DEBOUNCE) {
    m->sounds |= sound;
    m->hovered_at = time;
  }
}

static void hover(collections *m, const geometry *g, double time) {
  target t = m->pointed && m->shown && !dialog_shown(m->dialogs)
               ? target_at(m, g, m->pointer)
               : (target){ON_OUTSIDE, -1};
  bool close = t.kind == ON_CLOSE;

  if (close != (m->over.kind == ON_CLOSE)) {
    tween_to(&m->close_hover, time, close ? 1 : 0, 0, 500, EASE_OUT_QUINT);

    if (close) {
      hover_sound(m, COLLECTIONS_SOUND_BUTTON_HOVER, time);
    }
  }

  bool bar = t.kind == ON_BAR;

  if (bar != (m->over.kind == ON_BAR)) {
    tween_to(&m->bar_hover, time, bar ? 1 : 0, 0, 100, EASE_NONE);
  }

  int32_t item = t.kind == ON_ITEM || t.kind == ON_DELETE ? t.item : -1;
  bool fresh = t.kind == ON_NEW;

  for (uint32_t i = 0; i < m->nentries; i++) {
    entry *e = &m->entries[i];
    bool on = (int32_t)i == item;
    bool on_delete = on && t.kind == ON_DELETE;

    if (on && !e->hovered) {
      hover_sound(m, COLLECTIONS_SOUND_HOVER, time);
    }

    if (on_delete != e->on_delete) {
      if (on_delete) {
        hover_sound(m, COLLECTIONS_SOUND_HOVER, time);
        tween_to(&e->delete_alpha, time, 1, 0, 100, EASE_OUT);
      }
      else {
        tween_to(&e->delete_alpha, time, 0.1f, 0, 100, EASE_NONE);
      }
    }

    e->hovered = on;
    e->on_delete = on_delete;
  }

  if (fresh && m->over.kind != ON_NEW) {
    hover_sound(m, COLLECTIONS_SOUND_HOVER, time);
  }

  m->over = t;
}

// lazer's DeleteButton: an empty collection goes at once, one with
// beatmaps asks first.
static void answered(void *ctx, uint32_t button) {
  collections *m = ctx;

  if (!m->asking) {
    return;
  }

  m->asking = false;

  int32_t which = collection_of(m, m->pending);

  if (button == 0 && which >= 0 &&
      library_collection_delete(m->l, m->s, (uint32_t)which)) {
    m->changed = true;
  }
}

static void ask_delete(collections *m, uint32_t i, double time) {
  entry *e = &m->entries[i];
  int32_t which = collection_of(m, e->id);

  if (which < 0) {
    return;
  }

  const library_collection *c = &m->l->collections[which];

  if (!c->count) {
    if (library_collection_delete(m->l, m->s, (uint32_t)which)) {
      m->changed = true;
    }

    return;
  }

  static const dialog_button BUTTONS[] = {
    {"Yes. Go for it.", DIALOG_DANGEROUS},
    {"No! Abort mission", DIALOG_CANCEL},
  };
  char body[512];
  uint8_t id[16];

  memcpy(id, e->id, 16);
  snprintf(body, sizeof body, "%s (%u %s)", name_of(c), c->count,
           c->count == 1 ? "beatmap" : "beatmaps");
  dialog_push(m->dialogs,
              &(dialog_spec){
                .icon = ICON_TRASH,
                .header = "Are you sure you want to delete the following:",
                .body = body,
                .buttons = BUTTONS,
                .nbuttons = 2,
                .done = answered,
                .ctx = m,
              },
              time);
  memcpy(m->pending, id, 16);
  m->asking = true;
}

static void press(collections *m, const geometry *g, const cirface_event *e,
                  double time) {
  target t = target_at(m, g, m->pointer);

  m->down = t;
  m->down_at = m->pointer;
  m->selecting = false;
  m->dragging_list = false;
  m->dragging_bar = false;
  m->moved_far = false;
  m->close_on_up = t.kind == ON_OUTSIDE;

  if (e->button != 0) {
    return;
  }

  if (t.kind == ON_ITEM || t.kind == ON_DELETE || t.kind == ON_LIST) {
    scroll_grab(&m->motion, m->scroll, &m->scroll_to, local(g, m->pointer).y,
                time);
  }

  textbox *b = box_of(m, t);

  if (b) {
    textbox_press(b, local(g, m->pointer).x - text_left(m, t),
                  (e->mods & CIRFACE_MOD_SHIFT) != 0, time);
  }

  switch (t.kind) {
    case ON_CLOSE:
      tween_to(&m->close_scale, time, 0.75f, 0, 2000, EASE_OUT_QUINT);
      break;

    case ON_BAR: {
      float top = list_top();
      float length = tween_at(&m->bar_size, time) * list_height(g);
      float most = extent(m, g);
      float y =
        top + (most > 0 ? (list_height(g) - length) * m->scroll / most : 0);

      m->dragging_bar = true;
      m->bar_grab = local(g, m->pointer).y - y;
      tween_to(&m->bar_press, time, 1, 0, 100, EASE_NONE);
      break;
    }

    default:
      break;
  }

  m->drag_scroll = m->scroll;
}

static void drag(collections *m, const geometry *g, double time) {
  aoku_vec2 p = local(g, m->pointer);
  aoku_vec2 from = local(g, m->down_at);

  if (m->dragging_bar) {
    float view = list_height(g);
    float length = tween_at(&m->bar_size, time) * view;
    float room = view - length;
    float most = extent(m, g);
    float along = p.y - m->bar_grab - list_top();

    m->scroll = m->scroll_to = room > 0 ? clampf(along / room, 0, 1) * most : 0;
    return;
  }

  if (!m->moved_far) {
    float dx = m->pointer.x - m->down_at.x, dy = m->pointer.y - m->down_at.y;

    if (hypotf(dx, dy) <= DRAG_DISTANCE) {
      return;
    }

    m->moved_far = true;

    // lazer's TextBox OnDragStart: a focused box selects, another only
    // when the drag goes across. the list scrolls otherwise.
    textbox *b = box_of(m, m->down);

    if (b && (b->focused || fabsf(dx) > fabsf(dy))) {
      m->selecting = true;
    }
    else if (m->down.kind == ON_ITEM || m->down.kind == ON_DELETE ||
             m->down.kind == ON_LIST) {
      m->dragging_list = true;
    }
  }

  if (m->selecting) {
    textbox *b = box_of(m, m->down);

    textbox_drag(b, p.x - text_left(m, m->down), time);

    if (b->start != b->end && !b->focused) {
      focus(m,
            m->down.kind == ON_SEARCH ? FOCUS_SEARCH
            : m->down.kind == ON_NEW  ? FOCUS_NEW
                                      : FOCUS_ITEM,
            m->down.kind == ON_ITEM ? m->entries[m->down.item].id : nullptr,
            time);
    }
  }
  else if (m->dragging_list) {
    float most = extent(m, g);

    scroll_follow(&m->motion, p.y, time);

    float to = m->drag_scroll - (p.y - from.y);

    m->scroll = m->scroll_to = scroll_dragged(&m->motion, to, most);
  }
}

static void release(collections *m, const geometry *g, const cirface_event *e,
                    double time) {
  target t = target_at(m, g, m->pointer);
  target was = m->down;
  bool dragged = m->selecting || m->dragging_list || m->dragging_bar;

  if (m->close_on_up && t.kind == ON_OUTSIDE) {
    collections_show(m, false, time);
    return;
  }

  if (e->button != 0) {
    return;
  }

  if (was.kind == ON_CLOSE) {
    tween_to(&m->close_scale, time, 1, 0, 1000, EASE_OUT_ELASTIC);
  }

  if (m->dragging_bar) {
    tween_to(&m->bar_press, time, 0, 0, 100, EASE_NONE);
  }

  if (m->dragging_list) {
    scroll_fling(&m->motion, m->scroll, &m->scroll_to, extent(m, g), time);
  }

  textbox *pressed = box_of(m, was);

  if (pressed) {
    pressed->words = false;
  }

  m->selecting = false;
  m->dragging_list = false;
  m->dragging_bar = false;

  if (dragged || !same_target(t, was)) {
    return;
  }

  if (pressed) {
    pressed->clicked = time;
  }

  switch (t.kind) {
    case ON_CLOSE:
      m->sounds |= COLLECTIONS_SOUND_BUTTON_CLICK;
      m->close_flash = time;
      collections_show(m, false, time);
      break;

    case ON_SEARCH:
      focus(m, FOCUS_SEARCH, nullptr, time);
      break;

    case ON_NEW:
      focus(m, FOCUS_NEW, nullptr, time);
      break;

    case ON_ITEM:
      focus(m, FOCUS_ITEM, m->entries[t.item].id, time);
      break;

    // the button keeps the focus where it is.
    case ON_DELETE:
      m->sounds |= COLLECTIONS_SOUND_CLICK;
      m->entries[t.item].flash = time;
      ask_delete(m, (uint32_t)t.item, time);
      break;

    // nothing that takes the focus was clicked: it goes, and the search
    // takes it back.
    default:
      blur(m, time);
      break;
  }
}

/* ========================================================================== */
/* drawing.                                                                   */
/* ========================================================================== */

static void draw_item(collections *m, entry *e, civue_rect r, float u,
                      double time) {
  canvas *c = m->c;
  float corner = ITEM_CORNER * u;
  char count[32];

  // the delete button under the text box, lit under the pointer.
  float flash = (float)((time - e->flash) / 150);
  civue_color red = rgb(RED, 1);

  if (flash >= 0 && flash < 1) {
    red = mix(WHITE, red, flash);
  }

  civue_dl_push_round(&c->list, r, (float[4]){corner, corner, corner, corner});
  civue_dl_fill(&c->list,
                (civue_rect){r.x1 - DELETE_WIDTH * u, r.y0, r.x1, r.y1}, 0,
                fade(red, tween_at(&e->delete_alpha, time)));
  canvas_icon(c, ICON_TRASH,
              (aoku_vec2){(float)r.x1 - BUTTON_WIDTH * 0.6f * u,
                          (float)(r.y0 + r.y1) / 2},
              10 * u, fade(WHITE, tween_at(&e->delete_alpha, time)));
  civue_dl_pop_round(&c->list);

  snprintf(count, sizeof count, "%u %s", e->count,
           e->count == 1 ? "item" : "items");

  textbox_look look = TEXTBOX_LOOK;

  look.unfocused = darken(rgb(SEA_FOAM_DARKER, 1), 1 / 1.5f);
  look.focused = rgb(SEA_FOAM, 1);
  look.corner = ITEM_CORNER;
  look.middle = ITEM_TEXT;
  look.border = true;

  civue_rect box = {r.x0, r.y0, r.x1 - BUTTON_WIDTH * u, r.y1};
  float x0 = (float)box.x0 + tween_at(&e->box.slide, time) * u;
  float y =
    (float)box.y0 + (ITEM_TEXT + e->box.size / 2 + 2 + COUNT_SIZE / 2) * u;

  textbox_draw(&e->box, &look, box, u, time);
  civue_dl_push_round(&c->list, box,
                      (float[4]){ITEM_CORNER * u, ITEM_CORNER * u,
                                 ITEM_CORNER * u, ITEM_CORNER * u});
  civue_dl_push_clip(&c->list, box);
  canvas_text(
    c, count, (aoku_vec2){x0 + 2 * u, y},
    (canvas_style){.size = COUNT_SIZE * u, .weight = 600, .shadow = true},
    rgb(YELLOW, 1));
  civue_dl_pop_clip(&c->list);
  civue_dl_pop_round(&c->list);
}

static void draw_list(collections *m, const geometry *g, double time) {
  canvas *c = m->c;
  float u = g->u;
  float top = list_top(), view = list_height(g);
  float cw = item_width(m, g);
  civue_rect clip = {g->x0 + PADDING * u, g->y0 + top * u,
                     g->x0 + (g->w - PADDING) * u, g->y0 + (top + view) * u};

  civue_dl_push_clip(&c->list, clip);

  for (uint32_t i = 0; i < m->nentries; i++) {
    entry *e = &m->entries[i];
    float y = item_y(m, i);

    if (y < 0) {
      continue;
    }

    y += top - m->scroll;

    if (y + ITEM < top || y > top + view) {
      continue;
    }

    uint32_t first = c->list.quads.len;

    draw_item(m, e,
              (civue_rect){g->x0 + PADDING * u, g->y0 + y * u,
                           g->x0 + (PADDING + cw) * u, g->y0 + (y + ITEM) * u},
              u, time);
    canvas_fade_since(c, first, tween_at(&e->shown, time));
  }

  // lazer's OsuScrollbar, added to what is under it.
  float alpha = tween_at(&m->bar_alpha, time);

  if (alpha > 0) {
    float length = tween_at(&m->bar_size, time) * view;
    float most = extent(m, g);
    float y =
      top + (most > 0 ? (view - length) * clampf(m->scroll / most, 0, 1) : 0);
    float x1 = g->w - PADDING - BAR_MARGIN;
    civue_color color =
      mix(rgb(GRAY8, 1), WHITE, tween_at(&m->bar_hover, time));
    uint32_t first = c->list.quads.len;

    color = mix(color, rgb(GREEN, 1), tween_at(&m->bar_press, time));
    civue_dl_fill(&c->list,
                  (civue_rect){g->x0 + (x1 - BAR) * u, g->y0 + y * u,
                               g->x0 + x1 * u, g->y0 + (y + length) * u},
                  BAR / 2 * u, fade(color, alpha));
    canvas_added_since(c, first);
  }

  civue_dl_pop_clip(&c->list);
}

static void draw_close(collections *m, const geometry *g, double time) {
  canvas *c = m->c;
  float u = g->u;
  float k = tween_at(&m->close_scale, time);
  aoku_vec2 at = {g->x0 + (g->w - PADDING - CLOSE / 2) * u,
                  g->y0 + HEADER / 2 * u};
  // lazer tints the whole button.
  civue_color tint = rgb(SEA_FOAM_DARKER, 1);
  float half = CLOSE / 2 * u;
  float flash = (float)((time - m->close_flash) / 800);
  float lit = 0.1f;

  if (flash >= 0 && flash < 1) {
    lit = lerp(0.3f, 0.1f, eased(EASE_OUT_QUINT, flash));
  }

  uint32_t first = c->list.quads.len;
  float hovered = tween_at(&m->close_hover, time);

  if (hovered > 0) {
    civue_dl_fill(
      &c->list,
      (civue_rect){at.x - half, at.y - half, at.x + half, at.y + half},
      CLOSE_CORNER * u, fade(tint, lit * hovered));
    canvas_added_since(c, first);
  }

  canvas_icon(c, ICON_TIMES, at, CLOSE_ICON * u, tint);
  canvas_scale_since(c, first, at, k);
}

void collections_draw(collections *m, const dialog_place *at, double time) {
  canvas *c = m->c;
  float dim = tween_at(&m->dim, time);

  sync(m, time);
  refocus(m, time);

  geometry g = geometry_of(m, at, time);

  m->last = g;
  step(m, &g, time);
  hover(m, &g, time);

  // lazer darkens the screen under a dialog that blocks it.
  if (dim > 0) {
    civue_dl_fill(&c->list, (civue_rect){0, at->top, c->width, c->height}, 0,
                  rgb(0x000000, dim));
  }

  float alpha = tween_at(&m->alpha, time);

  if (alpha <= 0) {
    return;
  }

  float u = g.u;
  uint32_t first = c->list.quads.len;
  civue_rect r = {g.x0, g.y0, g.x0 + g.w * u, g.y0 + g.h * u};
  float corner = CORNER * u;

  civue_dl_fill(&c->list, r, corner, rgb(SEA_FOAM_DARK, 1));
  civue_dl_rect(&c->list, (civue_rect){r.x0, r.y0 + HEADER * u, r.x1, r.y1},
                (float[4]){0, 0, corner, corner}, rgb(SEA_FOAM_DARKER, 1),
                (civue_color){}, 0);
  canvas_text(
    c, "Manage Collections", (aoku_vec2){g.mid.x, g.y0 + HEADER / 2 * u},
    (canvas_style){
      .size = TITLE_SIZE * u, .weight = 500, .anchor = 0.5f, .shadow = true},
    WHITE);
  draw_close(m, &g, time);
  draw_list(m, &g, time);

  textbox_look search = TEXTBOX_LOOK;

  search.unfocused = rgb(SEARCH_BACKGROUND, 1);
  search.focused = rgb(SEARCH_BACKGROUND, 1);
  search.middle = SEARCH_HEIGHT / 2;
  search.icon = true;
  search.placeholder = "type to search";
  textbox_draw(&m->search, &search,
               (civue_rect){g.x0 + PADDING * u, g.y0 + (HEADER + PADDING) * u,
                            g.x0 + (g.w - PADDING) * u,
                            g.y0 + (HEADER + PADDING + SEARCH_HEIGHT) * u},
               u, time);

  textbox_look fresh = TEXTBOX_LOOK;

  fresh.unfocused = darken(rgb(SEA_FOAM_DARKER, 1), 1 / 1.5f);
  fresh.focused = rgb(SEA_FOAM, 1);
  fresh.corner = ITEM_CORNER;
  fresh.middle = ITEM / 2;
  fresh.border = true;
  fresh.placeholder = "Create a new collection";
  textbox_draw(
    &m->fresh, &fresh,
    (civue_rect){g.x0 + PADDING * u, g.y0 + (g.h - PADDING - ITEM) * u,
                 g.x0 + (g.w - PADDING) * u, g.y0 + (g.h - PADDING) * u},
    u, time);
  canvas_scale_since(c, first, g.mid, g.k);
  canvas_fade_since(c, first, alpha);
}

/* ========================================================================== */
/* the dialog.                                                                */
/* ========================================================================== */

collections *collections_new(canvas *c, library *l, const storage *s,
                             dialog *d) {
  collections *m = calloc(1, sizeof *m);

  if (!m) {
    return nullptr;
  }

  m->c = c;
  m->l = l;
  m->s = s;
  m->dialogs = d;
  m->hovered_at = -INFINITY;
  m->close_flash = -INFINITY;
  m->over = m->down = (target){ON_OUTSIDE, -1};
  tween_set(&m->scale, 1);
  tween_set(&m->close_scale, 1);
  tween_set(&m->bar_size, 1);
  m->bar_length = 1;
  textbox_init(&m->search, c, SEARCH_HEIGHT / 2, 10, 35);
  m->search.flags = TEXTBOX_SEARCH;
  textbox_init(&m->fresh, c, ITEM / 2, ITEM / 2, 0);
  return m;
}

void collections_free(collections *m) {
  if (!m) {
    return;
  }

  for (uint32_t i = 0; i < m->nentries; i++) {
    entry_free(&m->entries[i]);
  }

  free(m->entries);
  textbox_free(&m->search);
  textbox_free(&m->fresh);
  free(m);
}

void collections_show(collections *m, bool shown, double time) {
  if (m->shown == shown) {
    return;
  }

  m->shown = shown;
  m->sounds |= shown ? COLLECTIONS_SOUND_SHOW : COLLECTIONS_SOUND_HIDE;
  tween_to(&m->dim, time, shown ? 0.5f : 0, 0, 500, EASE_OUT_QUINT);

  // lazer's PopIn and PopOut.
  if (shown) {
    sync(m, time);
    refilter(m, time);
    tween_to(&m->alpha, time, 1, 0, ENTER, EASE_OUT_QUINT);
    tween_set(&m->scale, 0.9f);
    tween_to(&m->scale, time, 1, 0, ENTER, EASE_OUT_QUINT);
    refocus(m, time);
  }
  else {
    tween_to(&m->alpha, time, 0, 0, EXIT, EASE_OUT_QUINT);
    tween_to(&m->scale, time, 0.9f, 0, EXIT, EASE_NONE);
    m->pressed = 0;
    m->selecting = m->dragging_list = m->dragging_bar = false;
    blur(m, time);
  }
}

bool collections_shown(const collections *m) {
  return m->shown;
}

bool collections_changed(collections *m) {
  bool changed = m->changed;

  m->changed = false;
  return changed;
}

// the sounds of a text box, as the dialog names them.
static uint32_t heard(textbox *b) {
  static const uint32_t AS[TEXTBOX_SOUND_COUNT] = {
    COLLECTIONS_SOUND_TYPE,       COLLECTIONS_SOUND_CAPS,
    COLLECTIONS_SOUND_ERASE,      COLLECTIONS_SOUND_CONFIRM,
    COLLECTIONS_SOUND_INVALID,    COLLECTIONS_SOUND_MOVE,
    COLLECTIONS_SOUND_SELECT,     COLLECTIONS_SOUND_SELECT_WORD,
    COLLECTIONS_SOUND_SELECT_ALL, COLLECTIONS_SOUND_DESELECT,
  };
  uint32_t asked = textbox_sounds(b), out = 0;

  for (uint32_t i = 0; i < TEXTBOX_SOUND_COUNT; i++) {
    out |= asked & 1u << i ? AS[i] : 0;
  }

  return out;
}

uint32_t collections_sounds(collections *m) {
  uint32_t sounds = m->sounds | heard(&m->search) | heard(&m->fresh);

  for (uint32_t i = 0; i < m->nentries; i++) {
    sounds |= heard(&m->entries[i].box);
  }

  m->sounds = 0;
  return sounds;
}

static bool key(collections *m, const cirface_event *e, double time) {
  textbox *b = focused_box(m);

  if (e->key == CIRFACE_KEY_ESCAPE) {
    if (e->repeat) {
      return true;
    }

    // a text box lets go of the focus, the search empties first.
    if (m->focus == FOCUS_NEW || m->focus == FOCUS_ITEM) {
      blur(m, time);
    }
    else if (m->focus == FOCUS_SEARCH && m->search.count) {
      textbox_set(&m->search, "", true, time);
      textbox_feedback(&m->search, TEXTBOX_SOUND_ERASE, time);
      refilter(m, time);
    }
    else {
      collections_show(m, false, time);
    }

    return true;
  }

  if ((e->key == CIRFACE_KEY_ENTER || e->key == CIRFACE_KEY_PAD_ENTER) &&
      !(e->mods & CIRFACE_MOD_ALT)) {
    if (!e->repeat && (m->focus == FOCUS_NEW || m->focus == FOCUS_ITEM)) {
      blur(m, time);
    }

    return true;
  }

  if (!b) {
    return true;
  }

  bool search = m->focus == FOCUS_SEARCH;
  char *was = search ? strdup(m->search.text) : nullptr;

  textbox_key(b, e, time);

  if (was && strcmp(was, m->search.text)) {
    refilter(m, time);
  }

  free(was);
  return true;
}

bool collections_event(collections *m, const cirface_event *e,
                       const dialog_place *at, double time) {
  if (!m->shown) {
    return false;
  }

  sync(m, time);
  refocus(m, time);

  geometry g = geometry_of(m, at, time);

  m->last = g;

  switch (e->kind) {
    case CIRFACE_EVENT_POINTER:
      m->pointer = (aoku_vec2){e->x, e->y};
      m->pointed = true;

      if (m->pressed & 1) {
        drag(m, &g, time);
      }

      hover(m, &g, time);
      return true;

    case CIRFACE_EVENT_BUTTON_DOWN:
      m->pointer = (aoku_vec2){e->x, e->y};
      m->pointed = true;
      hover(m, &g, time);
      m->pressed |= 1u << e->button;
      press(m, &g, e, time);
      return true;

    case CIRFACE_EVENT_BUTTON_UP:
      m->pointer = (aoku_vec2){e->x, e->y};
      m->pointed = true;
      m->pressed &= ~(1u << e->button);
      release(m, &g, e, time);
      hover(m, &g, time);
      return true;

    // the wheel goes through beside it.
    case CIRFACE_EVENT_SCROLL: {
      target t = target_at(m, &g, (aoku_vec2){e->x, e->y});

      if (t.kind == ON_OUTSIDE) {
        return false;
      }

      if (t.kind == ON_ITEM || t.kind == ON_DELETE || t.kind == ON_LIST ||
          t.kind == ON_BAR) {
        scroll_wheel(&m->motion, &m->scroll_to, extent(m, &g),
                     scroll_lines(m->c, e->dy), e->precise);
      }

      return true;
    }

    case CIRFACE_EVENT_KEY_DOWN:
      return key(m, e, time);

    case CIRFACE_EVENT_KEY_UP:
      return true;

    default:
      return false;
  }
}

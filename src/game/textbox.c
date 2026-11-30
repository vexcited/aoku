#include "textbox.h"

#include <civue/system.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

// lazer's caret, how long it beats, and what its sounds and clicks wait for.
static constexpr float CARET = 3;
static constexpr double BEAT = 1000;
static constexpr double SAMPLE_DEBOUNCE = 15;
static constexpr double DOUBLE_CLICK = 250;

const char *const TEXTBOX_SAMPLES[TEXTBOX_SOUND_COUNT] = {
  "Keyboard/key-press-1.mp3", "Keyboard/key-caps.mp3",
  "Keyboard/key-delete.mp3",  "Keyboard/key-confirm.mp3",
  "Keyboard/key-invalid",     "Keyboard/key-movement.mp3",
  "Keyboard/select-char",     "Keyboard/select-word",
  "Keyboard/select-all",      "Keyboard/deselect",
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

static uint32_t utf8_size(unsigned char c) {
  return c < 0x80 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
}

static uint32_t decode(const char *s) {
  const unsigned char *b = (const unsigned char *)s;
  uint32_t n = utf8_size(b[0]);
  uint32_t cp = n == 1 ? b[0] : b[0] & (0xff >> (n + 1));

  for (uint32_t i = 1; i < n; i++) {
    cp = cp << 6 | (b[i] & 0x3f);
  }

  return cp;
}

// what .NET's char.IsLetterOrDigit and char.IsWhiteSpace say, as far as
// ascii goes: everything past it is taken as a letter.
static bool is_word(uint32_t cp) {
  return cp >= 0x80 || (cp >= '0' && cp <= '9') || (cp >= 'a' && cp <= 'z') ||
         (cp >= 'A' && cp <= 'Z');
}

static bool is_space(uint32_t cp) {
  return cp == ' ' || (cp >= '\t' && cp <= '\r') || cp == 0xa0;
}

static bool is_upper(uint32_t cp) {
  return (cp >= 'A' && cp <= 'Z') || (cp >= 0xc0 && cp <= 0xde && cp != 0xd7);
}

static uint32_t code_at(const textbox *b, uint32_t i) {
  return decode(b->letters[i].bytes);
}

static float x_at(const textbox *b, uint32_t i) {
  if (!b->count || !i) {
    return 0;
  }

  if (i < b->count) {
    return b->letters[i].x;
  }

  const textbox_letter *last = &b->letters[b->count - 1];

  return last->x + last->w;
}

static uint32_t left_of(const textbox *b) {
  return b->start < b->end ? b->start : b->end;
}

static uint32_t right_of(const textbox *b) {
  return b->start > b->end ? b->start : b->end;
}

// the text again as one string, and where each character is.
static void rebuild(textbox *b) {
  size_t bytes = 1;
  float x = 0;

  for (uint32_t i = 0; i < b->count; i++) {
    b->letters[i].x = x;
    x += b->letters[i].w;
    bytes += strlen(b->letters[i].bytes);
  }

  char *text = realloc(b->text, bytes);

  if (!text) {
    return;
  }

  b->text = text;
  text[0] = 0;

  for (uint32_t i = 0; i < b->count; i++) {
    strcat(text, b->letters[i].bytes);
  }
}

void textbox_init(textbox *b, canvas *c, float size, float pad,
                  float flow_pad) {
  *b = (textbox){
    .c = c,
    .size = size,
    .pad = pad,
    .flow_pad = flow_pad,
    .limit = 1000,
    .error = -INFINITY,
    .deselected = -INFINITY,
    .sampled = -INFINITY,
    .clicked = -INFINITY,
    .doubled = -INFINITY,
  };

  tween_set(&b->slide, pad);
  rebuild(b);
}

void textbox_free(textbox *b) {
  free(b->letters);
  free(b->text);
  *b = (textbox){};
}

static void feedback(textbox *b, uint32_t sound, double time) {
  if (time < b->sampled + SAMPLE_DEBOUNCE) {
    return;
  }

  b->sounds |= sound;
  b->sampled = time;
}

static float caret_beat(double time) {
  float along = (float)(fmod(time, BEAT) / BEAT);

  return lerp(0.7f, 0.4f, eased(EASE_IN_OUT_SINE, along));
}

// lazer's updateCursorAndLayout: the text moves to keep the caret in view,
// and the caret goes where it is.
static void relayout(textbox *b, double time) {
  float left = x_at(b, left_of(b));
  float end = x_at(b, b->end);
  float room = b->width - 2 * b->pad;
  float along = room > 0 ? (end - b->scroll) / room : 0;

  if (along < 0.1f || along > 0.9f) {
    b->scroll = end - b->width / 2 + b->pad * 2;
  }

  // a box not drawn yet has no width to scroll in.
  float most =
    b->width > 0 ? x_at(b, b->count) + b->flow_pad - b->width + b->pad * 2 : 0;

  b->scroll = clampf(b->scroll, 0, fmaxf(0, most));
  tween_to(&b->slide, time, b->pad - b->scroll, 0, 300, EASE_OUT_EXPO);

  if (!b->focused) {
    return;
  }

  if (b->start != b->end) {
    if (!b->selecting) {
      tween_set(&b->caret_alpha, caret_beat(time));
    }

    b->selecting = true;
    tween_to(&b->caret_x, time, left, 0, 60, EASE_OUT);
    tween_to(&b->caret_w, time, x_at(b, right_of(b)) - left + CARET / 2, 0, 60,
             EASE_OUT);
    tween_to(&b->caret_tint, time, 1, 0, 200, EASE_OUT);
    tween_to(&b->caret_alpha, time, 0.5f, 0, 200, EASE_OUT);
  }
  else {
    if (b->selecting) {
      b->deselected = time;
    }

    b->selecting = false;
    tween_to(&b->caret_x, time, left - CARET / 2, 0, 60, EASE_OUT);
    tween_to(&b->caret_w, time, CARET, 0, 60, EASE_OUT);
    tween_to(&b->caret_tint, time, 0, 0, 200, EASE_OUT);
  }

  if (!b->displayed) {
    b->displayed = true;
    tween_to(&b->caret_fade, time, 1, 0, 200, EASE_OUT);
  }
}

static void fall(textbox *b, uint32_t i, double time) {
  textbox_fallen *f = &b->falls[b->nfalls < TEXTBOX_FALLS ? b->nfalls++ : 0];

  memcpy(f->bytes, b->letters[i].bytes, sizeof f->bytes);
  f->x = b->letters[i].x;
  f->gone = time;
}

// lazer's removeSelection: what was selected falls away.
static void remove_selection(textbox *b, double time) {
  uint32_t left = left_of(b), right = right_of(b);

  for (uint32_t i = left; i < right; i++) {
    fall(b, i, time);
  }

  memmove(b->letters + left, b->letters + right,
          sizeof *b->letters * (b->count - right));
  b->count -= right - left;
  b->start = b->end = left;
  rebuild(b);
}

// osu!framework's canAddCharacter of a number box, in the invariant culture.
static bool numeric(const textbox *b, uint32_t cp) {
  if (!(b->flags & (TEXTBOX_NUMBER | TEXTBOX_DECIMAL))) {
    return true;
  }

  return (cp >= '0' && cp <= '9') || (cp == '-' && left_of(b) == 0) ||
         (cp == '.' && b->flags & TEXTBOX_DECIMAL);
}

static void input_error(textbox *b, double time) {
  b->error = time;
  feedback(b, TEXTBOX_SOUND_INVALID, time);
}

// lazer's insertString: the characters typed, pasted or set, each
// fading in. returns whether one was added.
static bool insert(textbox *b, const char *s, double born, double time) {
  bool added = false;

  while (*s) {
    uint32_t n = utf8_size((unsigned char)*s);
    uint32_t cp = decode(s);

    if (strnlen(s, n) < n) {
      break;
    }

    if (cp < 0x20 || cp == 0x7f || (cp >= 0x80 && cp < 0xa0) ||
        !numeric(b, cp)) {
      input_error(b, time);
      s += n;
      continue;
    }

    if (b->start != b->end) {
      remove_selection(b, time);
    }

    if (b->count + 1 > b->limit) {
      input_error(b, time);
      break;
    }

    if (b->count == b->room) {
      uint32_t room = b->room ? b->room * 2 : 16;
      textbox_letter *grown = realloc(b->letters, sizeof *grown * room);

      if (!grown) {
        break;
      }

      b->letters = grown;
      b->room = room;
    }

    uint32_t at = left_of(b);
    textbox_letter *l = &b->letters[at];

    memmove(l + 1, l, sizeof *l * (b->count - at));
    *l = (textbox_letter){.born = born};
    memcpy(l->bytes, s, n);
    // lazer's PasswordMaskChar is half as wide as the text is high.
    l->w = b->flags & TEXTBOX_PASSWORD
             ? b->size / 2
             : canvas_text(b->c, l->bytes, (aoku_vec2){},
                           (canvas_style){.size = b->size, .weight = 500},
                           (civue_color){});
    b->count++;
    b->start = b->end = at + 1;
    added = true;
    s += n;
  }

  rebuild(b);
  return added;
}

void textbox_set(textbox *b, const char *s, bool animated, double time) {
  if (animated) {
    b->start = 0;
    b->end = b->count;
    remove_selection(b, time);
  }
  else {
    b->count = 0;
  }

  b->start = b->end = 0;
  insert(b, s, animated ? time : -INFINITY, time);
  relayout(b, time);
}

// lazer's onTextDeselected and onTextSelectionChanged.
static void deselected(textbox *b, uint32_t start, uint32_t end, double time) {
  if (start == b->start && end == b->end) {
    return;
  }

  if (start != end && b->started) {
    feedback(b, TEXTBOX_SOUND_DESELECT, time);
    b->started = false;
  }
}

typedef enum : uint8_t {
  SELECT_CHARACTER,
  SELECT_WORD,
  SELECT_ALL,
} selection_kind;

static void selection_changed(textbox *b, selection_kind kind, uint32_t start,
                              uint32_t end, double time) {
  if (start == b->start && end == b->end) {
    return;
  }

  if (b->start == b->end) {
    deselected(b, start, end, time);
    return;
  }

  uint32_t sound = kind == SELECT_ALL ? TEXTBOX_SOUND_SELECT_ALL
                   : kind == SELECT_WORD && !b->started
                     ? TEXTBOX_SOUND_SELECT_WORD
                     : TEXTBOX_SOUND_SELECT;

  feedback(b, sound, time);
  b->started = true;
}

// lazer's findNextWord.
static uint32_t next_word(const textbox *b, int32_t dir) {
  int32_t at = (int32_t)b->end - (dir < 0 ? 1 : 0);
  int32_t step = 0;

  while (true) {
    if (at < 0) {
      return 0;
    }

    if (at >= (int32_t)b->count) {
      return b->count;
    }

    uint32_t cp = code_at(b, (uint32_t)at);

    if (step == 0) {
      if (is_space(cp)) {
        at += dir;
      }
      else {
        step = is_word(cp) ? 2 : 1;
      }

      continue;
    }

    if (step == 1) {
      if (is_word(cp)) {
        step = 2;
      }
      else if (is_space(cp)) {
        break;
      }

      at += dir;
      continue;
    }

    if (!is_word(cp)) {
      break;
    }

    at += dir;
  }

  return (uint32_t)(at + (dir < 0 ? 1 : 0));
}

static uint32_t clamp_index(const textbox *b, int64_t at) {
  return at < 0 ? 0 : at > b->count ? b->count : (uint32_t)at;
}

// lazer's MoveCursorBy.
static void move_to(textbox *b, uint32_t to, double time) {
  uint32_t start = b->start, end = b->end;

  b->start = b->end = to;

  if (to != end || start != end) {
    if (to != end) {
      feedback(b, TEXTBOX_SOUND_MOVE, time);
    }

    deselected(b, start, end, time);
  }

  relayout(b, time);
}

// lazer's ExpandSelectionBy.
static void expand_to(textbox *b, uint32_t to, selection_kind kind,
                      double time) {
  uint32_t start = b->start, end = b->end;

  b->end = to;
  selection_changed(b, kind, start, end, time);
  relayout(b, time);
}

// lazer's DeleteBy.
static void delete_by(textbox *b, int64_t amount, double time) {
  if (b->start == b->end) {
    b->end = clamp_index(b, (int64_t)b->start + amount);
  }

  if (b->start != b->end) {
    remove_selection(b, time);
    feedback(b, TEXTBOX_SOUND_ERASE, time);
  }

  relayout(b, time);
}

static void copy_selection(const textbox *b) {
  uint32_t left = left_of(b), right = right_of(b);
  size_t from = 0, length = 0;

  for (uint32_t i = 0; i < right; i++) {
    size_t n = strlen(b->letters[i].bytes);

    from += i < left ? n : 0;
    length += i >= left ? n : 0;
  }

  if (length) {
    civue_clipboard_set_text(b->text + from, length);
  }
}

static bool is_key(const cirface_event *e, uint16_t key, uint8_t mods) {
  uint8_t held = e->mods & (CIRFACE_MOD_SHIFT | CIRFACE_MOD_CONTROL |
                            CIRFACE_MOD_ALT | CIRFACE_MOD_SUPER);

  return e->key == key && held == mods;
}

// lazer's TextBox and macOS's bindings of its PlatformActions. a search
// lets the lines and the forward delete go. false when it is not for it.
bool textbox_key(textbox *b, const cirface_event *e, double time) {
  bool search = b->flags & TEXTBOX_SEARCH;
  constexpr uint8_t SHIFT = CIRFACE_MOD_SHIFT;
  constexpr uint8_t ALT = CIRFACE_MOD_ALT;
  constexpr uint8_t SUPER = CIRFACE_MOD_SUPER;
  uint32_t left = left_of(b), right = right_of(b);
  bool chosen = b->start != b->end;

  if ((is_key(e, CIRFACE_KEY_LEFT, 0) || is_key(e, CIRFACE_KEY_RIGHT, 0)) &&
      !(b->flags & TEXTBOX_NO_ARROWS)) {
    bool back = e->key == CIRFACE_KEY_LEFT;
    int64_t to =
      chosen ? (back ? left : right) : (int64_t)b->end + (back ? -1 : 1);

    move_to(b, clamp_index(b, to), time);
    return true;
  }

  if (is_key(e, CIRFACE_KEY_LEFT, ALT) || is_key(e, CIRFACE_KEY_RIGHT, ALT)) {
    bool back = e->key == CIRFACE_KEY_LEFT;

    move_to(b, chosen ? (back ? left : right) : next_word(b, back ? -1 : 1),
            time);
    return true;
  }

  if (!search && (is_key(e, CIRFACE_KEY_LEFT, SUPER) ||
                  is_key(e, CIRFACE_KEY_RIGHT, SUPER))) {
    move_to(b, e->key == CIRFACE_KEY_LEFT ? 0 : b->count, time);
    return true;
  }

  if (is_key(e, CIRFACE_KEY_LEFT, SHIFT) ||
      is_key(e, CIRFACE_KEY_RIGHT, SHIFT)) {
    expand_to(
      b,
      clamp_index(b, (int64_t)b->end + (e->key == CIRFACE_KEY_LEFT ? -1 : 1)),
      SELECT_CHARACTER, time);
    return true;
  }

  if (is_key(e, CIRFACE_KEY_LEFT, ALT | SHIFT) ||
      is_key(e, CIRFACE_KEY_RIGHT, ALT | SHIFT)) {
    expand_to(b, next_word(b, e->key == CIRFACE_KEY_LEFT ? -1 : 1), SELECT_WORD,
              time);
    return true;
  }

  if (is_key(e, CIRFACE_KEY_LEFT, SUPER | SHIFT) ||
      is_key(e, CIRFACE_KEY_RIGHT, SUPER | SHIFT)) {
    expand_to(b, e->key == CIRFACE_KEY_LEFT ? 0 : b->count, SELECT_ALL, time);
    return true;
  }

  if (is_key(e, CIRFACE_KEY_BACKSPACE, 0) ||
      is_key(e, CIRFACE_KEY_BACKSPACE, SHIFT)) {
    delete_by(b, -1, time);
    return true;
  }

  if (is_key(e, CIRFACE_KEY_BACKSPACE, ALT)) {
    delete_by(b, (int64_t)next_word(b, -1) - b->end, time);
    return true;
  }

  if (is_key(e, CIRFACE_KEY_BACKSPACE, SUPER)) {
    delete_by(b, -(int64_t)b->count, time);
    return true;
  }

  if (!search && (is_key(e, CIRFACE_KEY_DELETE, 0) ||
                  is_key(e, CIRFACE_KEY_DELETE, SHIFT))) {
    delete_by(b, 1, time);
    return true;
  }

  if (is_key(e, CIRFACE_KEY_DELETE, ALT)) {
    delete_by(b, (int64_t)next_word(b, 1) - b->end, time);
    return true;
  }

  if (is_key(e, CIRFACE_KEY_DELETE, SUPER)) {
    delete_by(b, b->count, time);
    return true;
  }

  if (is_key(e, CIRFACE_KEY_A, SUPER)) {
    uint32_t start = b->start, end = b->end;

    b->start = 0;
    b->end = b->count;
    selection_changed(b, SELECT_ALL, start, end, time);
    relayout(b, time);
    return true;
  }

  if (is_key(e, CIRFACE_KEY_C, SUPER) || is_key(e, CIRFACE_KEY_X, SUPER)) {
    if (b->flags & TEXTBOX_PASSWORD) {
      return false;
    }

    if (chosen) {
      copy_selection(b);

      if (e->key == CIRFACE_KEY_X) {
        delete_by(b, 0, time);
      }
    }

    return true;
  }

  if (is_key(e, CIRFACE_KEY_V, SUPER)) {
    char *pasted = civue_clipboard_text();

    if (pasted) {
      insert(b, pasted, time, time);
      relayout(b, time);
      free(pasted);
    }

    return true;
  }

  if (!e->text[0] || (e->mods & (CIRFACE_MOD_SUPER | CIRFACE_MOD_CONTROL))) {
    return false;
  }

  uint32_t cp = decode(e->text);

  if (cp < 0x20 || cp == 0x7f) {
    return false;
  }

  // lazer's OnUserTextAdded: capitals sound apart.
  bool caps = false;

  for (const char *s = e->text; *s && !(b->flags & TEXTBOX_PASSWORD);
       s += utf8_size((unsigned char)*s)) {
    caps |= is_upper(decode(s));
  }

  if (insert(b, e->text, time, time)) {
    feedback(b, caps ? TEXTBOX_SOUND_CAPS : TEXTBOX_SOUND_TYPE, time);
  }

  relayout(b, time);
  return true;
}

static uint32_t closest(const textbox *b, float x) {
  uint32_t i = 0;

  while (i < b->count && b->letters[i].x + b->letters[i].w / 2 <= x) {
    i++;
  }

  return i;
}

// the run of letters or of other characters around `at`, as lazer's
// findSeparatorIndex finds it.
static void word_around(const textbox *b, uint32_t at, uint32_t out[2]) {
  bool letters = is_word(code_at(b, at));
  uint32_t from = at, to = at;

  while (from > 0 && is_word(code_at(b, from - 1)) == letters) {
    from--;
  }

  while (to < b->count && is_word(code_at(b, to)) == letters) {
    to++;
  }

  out[0] = from;
  out[1] = to;
}

// lazer's TextBox OnMouseDown, then OnDoubleClick when it is the second.
// `x` is in units from the start of its text.
void textbox_press(textbox *b, float x, bool shift, double time) {
  uint32_t start = b->start, end = b->end;

  b->words = false;

  if (time - b->doubled < DOUBLE_CLICK) {
    b->doubled = -INFINITY;
    b->start = 0;
    b->end = b->count;
    selection_changed(b, SELECT_ALL, start, end, time);
  }
  else if (shift) {
    uint32_t was = start > end ? start - end : end - start;
    uint32_t now;

    b->end = closest(b, x);
    now = b->start > b->end ? b->start - b->end : b->end - b->start;
    selection_changed(
      b,
      (was > now ? was - now : now - was) > 1 ? SELECT_WORD : SELECT_CHARACTER,
      start, end, time);
  }
  else {
    b->start = b->end = closest(b, x);
    deselected(b, start, end, time);

    if (time - b->clicked < DOUBLE_CLICK && b->count) {
      uint32_t at = closest(b, x);

      word_around(b, at < b->count ? at : b->count - 1, b->word);
      start = b->start;
      end = b->end;
      b->start = b->word[0];
      b->end = b->word[1];
      b->words = true;
      b->doubled = time;
      selection_changed(b, SELECT_WORD, start, end, time);
    }
  }

  relayout(b, time);
}

// lazer's OnDrag: the selection follows the pointer, by words after a
// double click.
void textbox_drag(textbox *b, float x, double time) {
  if (!b->count) {
    return;
  }

  uint32_t start = b->start, end = b->end;
  uint32_t at = closest(b, x);

  if (b->words) {
    if (at > b->word[1]) {
      b->start = b->word[0];
      b->end = at;
    }
    else if (at < b->word[0]) {
      b->start = b->word[1];
      b->end = at;
    }
    else {
      b->start = b->word[0];
      b->end = b->word[1];
    }
  }
  else {
    b->end = at;
  }

  selection_changed(b, b->words ? SELECT_WORD : SELECT_CHARACTER, start, end,
                    time);
  relayout(b, time);
}

// a character of lazer's OsuSpriteText, its shadow under it when `shadow`.
static void letters(canvas *c, const char *text, aoku_vec2 at, float size,
                    civue_color color, bool shadow, float alpha) {
  canvas_text(c, text, at,
              (canvas_style){.size = size, .weight = 500, .shadow = shadow},
              fade(color, alpha));
}

// lazer's PasswordMaskChar with its left at `x`: a mark four fifths of its
// box, round at both ends, which grows from nothing as it comes.
static void mark(canvas *c, float x, float y, float size, civue_color color,
                 float grown, float alpha) {
  float wide = size / 2 * 0.8f;
  float high = size * 0.8f * grown;
  float cx = x + size / 4;

  civue_dl_fill(
    &c->list,
    (civue_rect){cx - wide / 2, y - high / 2, cx + wide / 2, y + high / 2},
    fminf(wide, high) / 2, fade(color, alpha));
}

void textbox_draw(textbox *b, const textbox_look *look, civue_rect r, float u,
                  double time) {
  canvas *c = b->c;
  float wide = (float)(r.x1 - r.x0) / u;
  float corner = look->corner * u;
  civue_color back =
    mix(look->unfocused, look->focused, tween_at(&b->lit, time));
  float erred = (float)((time - b->error) / 200);

  if (erred >= 0 && erred < 1) {
    back = mix(rgb(0xff0000, 1), back, erred);
  }

  if (wide != b->width) {
    b->width = wide;
    relayout(b, time);
  }

  civue_dl_fill(&c->list, r, corner, back);
  civue_dl_push_round(&c->list, r, (float[4]){corner, corner, corner, corner});
  civue_dl_push_clip(&c->list, r);

  float size = b->size * u;
  float x0 = (float)r.x0 + tween_at(&b->slide, time) * u;
  float y = (float)r.y0 + look->middle * u;

  if (!b->count && look->placeholder) {
    float at = x0 + 2 * u;

    if (look->shadow) {
      canvas_label_italic(c, look->placeholder,
                          (aoku_vec2){at, y + size * 0.06f}, size, 500,
                          rgb(0x000000, 0.2f), 0);
    }

    canvas_label_italic(c, look->placeholder, (aoku_vec2){at, y}, size, 500,
                        look->placeholder_color, 0);
  }

  // the caret, under the text.
  float shown =
    tween_at(&b->caret_shown, time) * tween_at(&b->caret_fade, time);

  if (shown > 0) {
    float inner =
      b->selecting || floor(time / BEAT) == floor(b->deselected / BEAT)
        ? tween_at(&b->caret_alpha, time)
        : caret_beat(time);
    civue_color color =
      mix(CANVAS_WHITE, look->selection, tween_at(&b->caret_tint, time));
    float cx = x0 + tween_at(&b->caret_x, time) * u;
    float high = size * 0.9f;

    civue_dl_fill(&c->list,
                  (civue_rect){cx, y - high / 2,
                               cx + tween_at(&b->caret_w, time) * u,
                               y + high / 2},
                  u, fade(color, shown * inner));
  }

  // lazer's FallingDownContainer: a new character fades in, one taken
  // away falls.
  bool settled = true;

  for (uint32_t i = 0; i < b->count && settled; i++) {
    settled = time - b->letters[i].born >= 120;
  }

  if (b->flags & TEXTBOX_PASSWORD) {
    for (uint32_t i = 0; i < b->count; i++) {
      const textbox_letter *l = &b->letters[i];
      float along =
        eased(EASE_OUT_QUINT, clampf((float)((time - l->born) / 500), 0, 1));

      mark(c, x0 + l->x * u, y, size, look->text, along, along);
    }
  }
  else if (settled && b->count) {
    letters(c, b->text, (aoku_vec2){x0, y}, size, look->text, look->shadow, 1);
  }
  else {
    for (uint32_t i = 0; i < b->count; i++) {
      const textbox_letter *l = &b->letters[i];
      float along = clampf((float)((time - l->born) / 120), 0, 1);

      letters(c, l->bytes, (aoku_vec2){x0 + l->x * u, y}, size, look->text,
              look->shadow, eased(EASE_OUT, along));
    }
  }

  for (uint32_t i = 0; i < b->nfalls;) {
    const textbox_fallen *f = &b->falls[i];
    float along = (float)((time - f->gone) / 200);

    if (along >= 1) {
      b->falls[i] = b->falls[--b->nfalls];
      continue;
    }

    float fallen = y + eased(EASE_IN, along) * size;

    if (b->flags & TEXTBOX_PASSWORD) {
      mark(c, x0 + f->x * u, fallen, size, look->text, 1, 1 - along);
    }
    else {
      letters(c, f->bytes, (aoku_vec2){x0 + f->x * u, fallen}, size, look->text,
              look->shadow, 1 - along);
    }

    i++;
  }

  if (look->icon) {
    canvas_icon(c, ICON_SEARCH, (aoku_vec2){(float)r.x1 - 20 * u, y}, 20 * u,
                CANVAS_WHITE);
  }

  civue_dl_pop_clip(&c->list);
  civue_dl_pop_round(&c->list);

  // lazer's border is drawn over what it holds.
  if (look->border && b->focused) {
    civue_dl_rect(&c->list, r, (float[4]){corner, corner, corner, corner},
                  (civue_color){}, look->border_color, 3 * u);
  }
}

void textbox_focus(textbox *b, bool focused, double time) {
  if (focused == b->focused) {
    return;
  }

  b->focused = focused;

  if (focused) {
    tween_set(&b->lit, 0);
    tween_to(&b->lit, time, 1, 0, 200, EASE_OUT);
    tween_set(&b->caret_shown, 1);
    relayout(b, time);
    return;
  }

  // lazer's OnFocusLost: the background goes back from focused, which the
  // flash of a commit does not outlive.
  tween_set(&b->lit, 1);
  tween_to(&b->lit, time, 0, 0, 200, EASE_OUT_EXPO);
  tween_to(&b->caret_shown, time, 0, 0, 200, EASE_NONE);
}

void textbox_select_all(textbox *b, double time) {
  uint32_t start = b->start, end = b->end;

  b->start = 0;
  b->end = b->count;
  selection_changed(b, SELECT_ALL, start, end, time);
  relayout(b, time);
}

void textbox_feedback(textbox *b, uint32_t sound, double time) {
  feedback(b, sound, time);
}

void textbox_error(textbox *b, double time) {
  input_error(b, time);
}

uint32_t textbox_sounds(textbox *b) {
  uint32_t sounds = b->sounds;

  b->sounds = 0;
  return sounds;
}

#include "keys.h"

#include <stdcountof.h>
#include <stdlib.h>
#include <string.h>

// the keys of lazer, its InputKey.
enum {
  IK_SHIFT = 1,
  IK_CONTROL = 3,
  IK_ALT = 5,
  IK_SUPER = 7,
  IK_F1 = 10,
  IK_UP = 45,
  IK_DOWN,
  IK_LEFT,
  IK_RIGHT,
  IK_ENTER,
  IK_ESCAPE,
  IK_SPACE,
  IK_TAB,
  IK_BACKSPACE,
  IK_DELETE = 55,
  IK_PAGE_UP,
  IK_PAGE_DOWN,
  IK_HOME,
  IK_END,
  IK_CAPS_LOCK,
  IK_KEYPAD_0 = 67,
  IK_KEYPAD_DIVIDE = 77,
  IK_KEYPAD_MULTIPLY,
  IK_KEYPAD_SUBTRACT,
  IK_KEYPAD_ADD,
  IK_KEYPAD_DECIMAL,
  IK_KEYPAD_ENTER,
  IK_A = 83,
  IK_NUMBER_0 = 109,
  IK_TILDE = 119,
  IK_MINUS,
  IK_PLUS,
  IK_BRACKET_LEFT,
  IK_BRACKET_RIGHT,
  IK_SEMICOLON,
  IK_QUOTE,
  IK_COMMA,
  IK_PERIOD,
  IK_SLASH,
  IK_BACKSLASH,
  IK_NON_US_BACKSLASH,
  IK_MOUSE_LEFT = 132,
  IK_MOUSE_MIDDLE,
  IK_MOUSE_RIGHT,
  IK_MOUSE_EXTRA,
  IK_LSHIFT = 263,
  IK_RSHIFT,
  IK_LCONTROL,
  IK_RCONTROL,
  IK_LALT,
  IK_RALT,
  IK_LSUPER,
  IK_RSUPER,
};

// its actions, of GlobalAction and of OsuAction.
enum {
  GLOBAL_SETTINGS = 4,
  GLOBAL_LOUDER = 6,
  GLOBAL_QUIETER = 7,
  GLOBAL_MUTE = 8,
  GLOBAL_SKIP = 9,
  GLOBAL_RETRY = 10,
  GLOBAL_BACK = 13,
  GLOBAL_SELECT = 16,
  GLOBAL_NEXT_SONG = 18,
  GLOBAL_PREVIOUS_SONG = 19,
  GLOBAL_PLAY_SONG = 20,
  GLOBAL_NOW_PLAYING = 21,
  GLOBAL_SELECT_PREVIOUS = 22,
  GLOBAL_SELECT_NEXT = 23,
  GLOBAL_PAUSE = 26,
  GLOBAL_SAVE_REPLAY = 63,
  GLOBAL_EXPORT_REPLAY = 64,
  GLOBAL_PREVIOUS_METER = 43,
  GLOBAL_NEXT_METER = 44,
  GLOBAL_FPS = 58,
  GLOBAL_OFFSET_UP = 68,
  GLOBAL_OFFSET_DOWN = 69,
  OSU_LEFT = 0,
  OSU_RIGHT = 1,
};

// what lazer binds before the player changes anything.
static const keys_binding DEFAULTS[] = {
  {{IK_A + 25}, 1, KEYS_LEFT, true, false},
  {{IK_A + 23}, 1, KEYS_RIGHT, true, false},
  {{IK_MOUSE_LEFT}, 1, KEYS_LEFT, true, false},
  {{IK_MOUSE_RIGHT}, 1, KEYS_RIGHT, true, false},
  {{IK_ESCAPE}, 1, KEYS_BACK, false, false},
  {{IK_MOUSE_EXTRA}, 1, KEYS_BACK, false, false},
  {{IK_ENTER}, 1, KEYS_SELECT, false, false},
  {{IK_KEYPAD_ENTER}, 1, KEYS_SELECT, false, false},
  {{IK_SPACE}, 1, KEYS_SELECT, false, false},
  {{IK_F1 + 4}, 1, KEYS_NEXT_SONG, false, false},
  {{IK_F1}, 1, KEYS_PREVIOUS_SONG, false, false},
  {{IK_F1 + 2}, 1, KEYS_PLAY_SONG, false, false},
  {{IK_F1 + 5}, 1, KEYS_NOW_PLAYING, false, false},
  {{IK_TILDE}, 1, KEYS_RETRY, false, false},
  {{IK_CONTROL, IK_A + 17}, 2, KEYS_RETRY, false, false},
  {{IK_SPACE}, 1, KEYS_SKIP, false, false},
  {{IK_ALT, IK_UP}, 2, KEYS_LOUDER, false, false},
  {{IK_ALT, IK_DOWN}, 2, KEYS_QUIETER, false, false},
  {{IK_ALT, IK_LEFT}, 2, KEYS_PREVIOUS_METER, false, false},
  {{IK_ALT, IK_RIGHT}, 2, KEYS_NEXT_METER, false, false},
  {{IK_CONTROL, IK_F1 + 3}, 2, KEYS_MUTE, false, false},
  {{IK_PLUS}, 1, KEYS_OFFSET_UP, false, false},
  {{IK_MINUS}, 1, KEYS_OFFSET_DOWN, false, false},
  {{IK_CONTROL, IK_A + 14}, 2, KEYS_SETTINGS, false, false},
  {{IK_UP}, 1, KEYS_SELECT_PREVIOUS, false, false},
  {{IK_DOWN}, 1, KEYS_SELECT_NEXT, false, false},
  {{IK_MOUSE_MIDDLE}, 1, KEYS_PAUSE, false, false},
  {{IK_F1}, 1, KEYS_SAVE_REPLAY, false, false},
  {{IK_F1 + 1}, 1, KEYS_EXPORT_REPLAY, false, false},
};

static keys_action action_of(const library_binding *b) {
  if (b->ruleset) {
    return b->action == OSU_LEFT    ? KEYS_LEFT
           : b->action == OSU_RIGHT ? KEYS_RIGHT
                                    : KEYS_NONE;
  }

  switch (b->action) {
    case GLOBAL_LOUDER:
      return KEYS_LOUDER;

    case GLOBAL_QUIETER:
      return KEYS_QUIETER;

    case GLOBAL_MUTE:
      return KEYS_MUTE;

    case GLOBAL_SKIP:
      return KEYS_SKIP;

    case GLOBAL_RETRY:
      return KEYS_RETRY;

    case GLOBAL_BACK:
      return KEYS_BACK;

    case GLOBAL_SELECT:
      return KEYS_SELECT;

    case GLOBAL_NEXT_SONG:
      return KEYS_NEXT_SONG;

    case GLOBAL_PREVIOUS_SONG:
      return KEYS_PREVIOUS_SONG;

    case GLOBAL_PLAY_SONG:
      return KEYS_PLAY_SONG;

    case GLOBAL_NOW_PLAYING:
      return KEYS_NOW_PLAYING;

    case GLOBAL_PREVIOUS_METER:
      return KEYS_PREVIOUS_METER;

    case GLOBAL_NEXT_METER:
      return KEYS_NEXT_METER;

    case GLOBAL_FPS:
      return KEYS_FPS;

    case GLOBAL_OFFSET_UP:
      return KEYS_OFFSET_UP;

    case GLOBAL_OFFSET_DOWN:
      return KEYS_OFFSET_DOWN;

    case GLOBAL_SETTINGS:
      return KEYS_SETTINGS;

    case GLOBAL_SELECT_PREVIOUS:
      return KEYS_SELECT_PREVIOUS;

    case GLOBAL_SELECT_NEXT:
      return KEYS_SELECT_NEXT;

    case GLOBAL_PAUSE:
      return KEYS_PAUSE;

    case GLOBAL_SAVE_REPLAY:
      return KEYS_SAVE_REPLAY;

    case GLOBAL_EXPORT_REPLAY:
      return KEYS_EXPORT_REPLAY;

    default:
      return KEYS_NONE;
  }
}

// the key of lazer a key of the keyboard is, 0 when lazer has none for it.
static uint16_t input_key(uint16_t key) {
  if (key >= CIRFACE_KEY_A && key <= CIRFACE_KEY_Z) {
    return (uint16_t)(IK_A + key - CIRFACE_KEY_A);
  }

  if (key >= CIRFACE_KEY_1 && key <= CIRFACE_KEY_9) {
    return (uint16_t)(IK_NUMBER_0 + 1 + key - CIRFACE_KEY_1);
  }

  if (key >= CIRFACE_KEY_F1 && key <= CIRFACE_KEY_F12) {
    return (uint16_t)(IK_F1 + key - CIRFACE_KEY_F1);
  }

  if (key >= CIRFACE_KEY_PAD_1 && key <= CIRFACE_KEY_PAD_9) {
    return (uint16_t)(IK_KEYPAD_0 + 1 + key - CIRFACE_KEY_PAD_1);
  }

  switch (key) {
    case CIRFACE_KEY_0:
      return IK_NUMBER_0;

    case CIRFACE_KEY_PAD_0:
      return IK_KEYPAD_0;

    case CIRFACE_KEY_ENTER:
      return IK_ENTER;

    case CIRFACE_KEY_ESCAPE:
      return IK_ESCAPE;

    case CIRFACE_KEY_BACKSPACE:
      return IK_BACKSPACE;

    case CIRFACE_KEY_TAB:
      return IK_TAB;

    case CIRFACE_KEY_SPACE:
      return IK_SPACE;

    case CIRFACE_KEY_MINUS:
      return IK_MINUS;

    case CIRFACE_KEY_EQUAL:
      return IK_PLUS;

    case CIRFACE_KEY_LEFT_BRACKET:
      return IK_BRACKET_LEFT;

    case CIRFACE_KEY_RIGHT_BRACKET:
      return IK_BRACKET_RIGHT;

    case CIRFACE_KEY_BACKSLASH:
      return IK_BACKSLASH;

    case CIRFACE_KEY_SEMICOLON:
      return IK_SEMICOLON;

    case CIRFACE_KEY_QUOTE:
      return IK_QUOTE;

    case CIRFACE_KEY_GRAVE:
      return IK_TILDE;

    case CIRFACE_KEY_COMMA:
      return IK_COMMA;

    case CIRFACE_KEY_PERIOD:
      return IK_PERIOD;

    case CIRFACE_KEY_SLASH:
      return IK_SLASH;

    case CIRFACE_KEY_CAPS_LOCK:
      return IK_CAPS_LOCK;

    case CIRFACE_KEY_HOME:
      return IK_HOME;

    case CIRFACE_KEY_PAGE_UP:
      return IK_PAGE_UP;

    case CIRFACE_KEY_DELETE:
      return IK_DELETE;

    case CIRFACE_KEY_END:
      return IK_END;

    case CIRFACE_KEY_PAGE_DOWN:
      return IK_PAGE_DOWN;

    case CIRFACE_KEY_RIGHT:
      return IK_RIGHT;

    case CIRFACE_KEY_LEFT:
      return IK_LEFT;

    case CIRFACE_KEY_DOWN:
      return IK_DOWN;

    case CIRFACE_KEY_UP:
      return IK_UP;

    case CIRFACE_KEY_PAD_DIVIDE:
      return IK_KEYPAD_DIVIDE;

    case CIRFACE_KEY_PAD_MULTIPLY:
      return IK_KEYPAD_MULTIPLY;

    case CIRFACE_KEY_PAD_MINUS:
      return IK_KEYPAD_SUBTRACT;

    case CIRFACE_KEY_PAD_PLUS:
      return IK_KEYPAD_ADD;

    case CIRFACE_KEY_PAD_ENTER:
      return IK_KEYPAD_ENTER;

    case CIRFACE_KEY_PAD_PERIOD:
      return IK_KEYPAD_DECIMAL;

    case CIRFACE_KEY_ISO:
      return IK_NON_US_BACKSLASH;

    case CIRFACE_KEY_LEFT_CONTROL:
      return IK_LCONTROL;

    case CIRFACE_KEY_LEFT_SHIFT:
      return IK_LSHIFT;

    case CIRFACE_KEY_LEFT_ALT:
      return IK_LALT;

    case CIRFACE_KEY_LEFT_SUPER:
      return IK_LSUPER;

    case CIRFACE_KEY_RIGHT_CONTROL:
      return IK_RCONTROL;

    case CIRFACE_KEY_RIGHT_SHIFT:
      return IK_RSHIFT;

    case CIRFACE_KEY_RIGHT_ALT:
      return IK_RALT;

    case CIRFACE_KEY_RIGHT_SUPER:
      return IK_RSUPER;

    default:
      return 0;
  }
}

static uint16_t input_button(uint8_t button) {
  return button == 0   ? IK_MOUSE_LEFT
         : button == 1 ? IK_MOUSE_RIGHT
         : button == 2 ? IK_MOUSE_MIDDLE
                       : (uint16_t)(IK_MOUSE_EXTRA + button - 3);
}

uint16_t keys_lazer_key(uint16_t key) {
  return input_key(key);
}

uint16_t keys_lazer_button(uint8_t button) {
  return input_button(button);
}

// the modifier a key is whichever its side, 0 for the other keys.
static uint16_t modifier(uint16_t key) {
  switch (key) {
    case IK_SHIFT:
    case IK_LSHIFT:
    case IK_RSHIFT:
      return IK_SHIFT;

    case IK_CONTROL:
    case IK_LCONTROL:
    case IK_RCONTROL:
      return IK_CONTROL;

    case IK_ALT:
    case IK_LALT:
    case IK_RALT:
      return IK_ALT;

    case IK_SUPER:
    case IK_LSUPER:
    case IK_RSUPER:
      return IK_SUPER;

    default:
      return 0;
  }
}

static bool is_down(const keys *k, uint16_t key) {
  return key < 512 && k->down[key / 64] >> (key % 64) & 1;
}

static void set_down(keys *k, uint16_t key, bool down) {
  if (key >= 512) {
    return;
  }

  if (down) {
    k->down[key / 64] |= 1ull << (key % 64);
  }
  else {
    k->down[key / 64] &= ~(1ull << (key % 64));
  }
}

// a modifier is held when either of its sides is.
static bool modifier_down(const keys *k, uint16_t kind) {
  uint16_t left = kind == IK_SHIFT     ? IK_LSHIFT
                  : kind == IK_CONTROL ? IK_LCONTROL
                  : kind == IK_ALT     ? IK_LALT
                                       : IK_LSUPER;

  return is_down(k, left) || is_down(k, left + 1);
}

static bool wants(const keys_binding *b, uint16_t key) {
  for (uint32_t i = 0; i < b->nkeys; i++) {
    if (b->keys[i] == key || (modifier(key) && b->keys[i] == modifier(key))) {
      return true;
    }
  }

  return false;
}

// every key of a binding is held. one of the game itself also wants no
// modifier it does not name, one of the ruleset does not mind, as in lazer.
static bool matches(const keys *k, const keys_binding *b) {
  static const uint16_t KINDS[] = {IK_SHIFT, IK_CONTROL, IK_ALT, IK_SUPER};

  for (uint32_t i = 0; i < b->nkeys; i++) {
    uint16_t kind = modifier(b->keys[i]);
    bool down = kind && b->keys[i] == kind ? modifier_down(k, kind)
                                           : is_down(k, b->keys[i]);
    bool mouse = b->keys[i] >= IK_MOUSE_LEFT && b->keys[i] < IK_MOUSE_LEFT + 16;

    if (!down || (mouse && b->ruleset && !k->mouse_plays)) {
      return false;
    }
  }

  for (uint32_t i = 0; !b->ruleset && i < countof(KINDS); i++) {
    if (modifier_down(k, KINDS[i]) && !wants(b, KINDS[i])) {
      return false;
    }
  }

  return true;
}

bool keys_init(keys *k, const library *l) {
  uint32_t count = l ? l->nbindings : 0;
  uint32_t room = count > countof(DEFAULTS) ? count : countof(DEFAULTS);

  *k =
    (keys){.bindings = calloc(room, sizeof *k->bindings), .mouse_plays = true};

  if (!k->bindings) {
    return false;
  }

  for (uint32_t i = 0; i < count; i++) {
    const library_binding *b = &l->bindings[i];
    keys_binding *out = &k->bindings[k->nbindings];

    out->action = action_of(b);

    if (out->action == KEYS_NONE) {
      continue;
    }

    memcpy(out->keys, b->keys, sizeof out->keys);
    out->nkeys = b->nkeys;
    out->ruleset = b->ruleset;
    k->nbindings++;
  }

  if (!k->nbindings) {
    memcpy(k->bindings, DEFAULTS, sizeof DEFAULTS);
    k->nbindings = countof(DEFAULTS);
  }

  return true;
}

void keys_free(keys *k) {
  free(k->bindings);
  *k = (keys){};
}

uint32_t keys_event(keys *k, const cirface_event *e, keys_change *out,
                    uint32_t room) {
  uint16_t key;
  bool down;
  uint32_t n = 0;

  switch (e->kind) {
    case CIRFACE_EVENT_KEY_DOWN:
    case CIRFACE_EVENT_KEY_UP:
      key = input_key(e->key);
      down = e->kind == CIRFACE_EVENT_KEY_DOWN;
      break;

    case CIRFACE_EVENT_BUTTON_DOWN:
    case CIRFACE_EVENT_BUTTON_UP:
      key = input_button(e->button);
      down = e->kind == CIRFACE_EVENT_BUTTON_DOWN;
      break;

    default:
      return 0;
  }

  if (!key) {
    return 0;
  }

  // a key typed again presses the volume bindings it is held in again.
  if (e->repeat) {
    for (uint32_t i = 0; i < k->nbindings && n < room && down; i++) {
      keys_binding *b = &k->bindings[i];

      if (b->held && wants(b, key) &&
          (b->action == KEYS_LOUDER || b->action == KEYS_QUIETER)) {
        out[n++] =
          (keys_change){.action = b->action, .down = true, .repeat = true};
      }
    }

    return n;
  }

  if (is_down(k, key) == down) {
    return 0;
  }

  set_down(k, key, down);

  for (uint32_t i = 0; i < k->nbindings && n < room; i++) {
    keys_binding *b = &k->bindings[i];

    if (!wants(b, key)) {
      continue;
    }

    bool held = down && matches(k, b);

    if (held == b->held) {
      continue;
    }

    b->held = held;

    if (held ? !k->held[b->action]++ : !--k->held[b->action]) {
      out[n++] = (keys_change){.action = b->action, .down = held};
    }
  }

  return n;
}

void keys_release(keys *k) {
  memset(k->down, 0, sizeof k->down);
  memset(k->held, 0, sizeof k->held);

  for (uint32_t i = 0; i < k->nbindings; i++) {
    k->bindings[i].held = false;
  }
}

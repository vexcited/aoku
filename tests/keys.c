#include "keys.h"

#include <stdio.h>

static int failures;

#define CHECK(what)                                     \
  do {                                                  \
    if (!(what)) {                                      \
      printf("%s:%d: %s\n", __FILE__, __LINE__, #what); \
      failures++;                                       \
    }                                                   \
  } while (0)

static keys k;

static cirface_event key(uint16_t code, bool down) {
  return (cirface_event){
    .kind = down ? CIRFACE_EVENT_KEY_DOWN : CIRFACE_EVENT_KEY_UP, .key = code};
}

static cirface_event button(uint8_t which, bool down) {
  return (cirface_event){.kind = down ? CIRFACE_EVENT_BUTTON_DOWN
                                      : CIRFACE_EVENT_BUTTON_UP,
                         .button = which};
}

// what an event starts or ends, KEYS_NONE when nothing or more than a thing.
static keys_change one(cirface_event e) {
  keys_change changes[8];

  return keys_event(&k, &e, changes, 8) == 1 ? changes[0] : (keys_change){};
}

static bool is(keys_change c, keys_action action, bool down) {
  return c.action == action && c.down == down;
}

int main(void) {
  CHECK(keys_init(&k, nullptr));

  // the buttons of osu!: two keys of one are one press.
  CHECK(is(one(key(CIRFACE_KEY_Z, true)), KEYS_LEFT, true));
  CHECK(one(button(0, true)).action == KEYS_NONE);
  CHECK(one(key(CIRFACE_KEY_Z, false)).action == KEYS_NONE);
  CHECK(is(one(button(0, false)), KEYS_LEFT, false));
  CHECK(is(one(key(CIRFACE_KEY_X, true)), KEYS_RIGHT, true));
  CHECK(is(one(key(CIRFACE_KEY_X, false)), KEYS_RIGHT, false));

  // a key held that the system types again is one press.
  cirface_event again = key(CIRFACE_KEY_Z, true);

  CHECK(is(one(again), KEYS_LEFT, true));
  again.repeat = true;
  CHECK(one(again).action == KEYS_NONE);
  CHECK(is(one(key(CIRFACE_KEY_Z, false)), KEYS_LEFT, false));

  // a button of osu! does not mind what else is held.
  one(key(CIRFACE_KEY_LEFT_SHIFT, true));
  CHECK(is(one(key(CIRFACE_KEY_X, true)), KEYS_RIGHT, true));
  CHECK(is(one(key(CIRFACE_KEY_X, false)), KEYS_RIGHT, false));

  // a key of the game does: escape with shift is not back.
  CHECK(one(key(CIRFACE_KEY_ESCAPE, true)).action == KEYS_NONE);
  one(key(CIRFACE_KEY_ESCAPE, false));
  one(key(CIRFACE_KEY_LEFT_SHIFT, false));
  CHECK(is(one(key(CIRFACE_KEY_ESCAPE, true)), KEYS_BACK, true));
  CHECK(is(one(key(CIRFACE_KEY_ESCAPE, false)), KEYS_BACK, false));

  // keys held together, either side of the keyboard.
  CHECK(is(one(key(CIRFACE_KEY_UP, true)), KEYS_SELECT_PREVIOUS, true));
  one(key(CIRFACE_KEY_UP, false));
  one(key(CIRFACE_KEY_RIGHT_ALT, true));
  CHECK(is(one(key(CIRFACE_KEY_UP, true)), KEYS_LOUDER, true));
  CHECK(is(one(key(CIRFACE_KEY_UP, false)), KEYS_LOUDER, false));
  CHECK(is(one(key(CIRFACE_KEY_DOWN, true)), KEYS_QUIETER, true));
  one(key(CIRFACE_KEY_DOWN, false));
  one(key(CIRFACE_KEY_RIGHT_ALT, false));
  CHECK(one(key(CIRFACE_KEY_R, true)).action == KEYS_NONE);
  one(key(CIRFACE_KEY_R, false));
  one(key(CIRFACE_KEY_LEFT_CONTROL, true));
  CHECK(is(one(key(CIRFACE_KEY_R, true)), KEYS_RETRY, true));
  one(key(CIRFACE_KEY_R, false));
  one(key(CIRFACE_KEY_LEFT_CONTROL, false));

  // a key bound twice is both actions, f1 the song before and the keeping
  // of a failed play.
  keys_change both[8];
  cirface_event f1 = key(CIRFACE_KEY_F1, true);

  CHECK(keys_event(&k, &f1, both, 8) == 2);
  CHECK(is(both[0], KEYS_PREVIOUS_SONG, true));
  CHECK(is(both[1], KEYS_SAVE_REPLAY, true));
  one(key(CIRFACE_KEY_F1, false));
  CHECK(is(one(key(CIRFACE_KEY_F2, true)), KEYS_EXPORT_REPLAY, true));
  one(key(CIRFACE_KEY_F2, false));
  // plus and minus move the offset of the beatmap.
  CHECK(is(one(key(CIRFACE_KEY_EQUAL, true)), KEYS_OFFSET_UP, true));
  one(key(CIRFACE_KEY_EQUAL, false));
  CHECK(is(one(key(CIRFACE_KEY_MINUS, true)), KEYS_OFFSET_DOWN, true));

  // letting go of everything forgets what was held.
  keys_release(&k);
  CHECK(is(one(key(CIRFACE_KEY_Z, true)), KEYS_LEFT, true));
  keys_release(&k);

  // the mouse stops being buttons of osu! when the player says so.
  k.mouse_plays = false;
  CHECK(one(button(0, true)).action == KEYS_NONE);
  CHECK(one(button(0, false)).action == KEYS_NONE);
  CHECK(is(one(key(CIRFACE_KEY_Z, true)), KEYS_LEFT, true));

  // the bindings of a player take the place of lazer's: a and s, as osu!
  // numbers its keys and its actions.
  library l = {
    .bindings = (library_binding[]){{{83}, 1, true, 0},
                                    {{101}, 1, true, 1},
                                    {{3, 14}, 2, false, 18}},
    .nbindings = 3,
  };

  keys_free(&k);
  CHECK(keys_init(&k, &l));
  CHECK(one(key(CIRFACE_KEY_Z, true)).action == KEYS_NONE);
  CHECK(is(one(key(CIRFACE_KEY_A, true)), KEYS_LEFT, true));
  CHECK(is(one(key(CIRFACE_KEY_S, true)), KEYS_RIGHT, true));
  CHECK(one(key(CIRFACE_KEY_F5, true)).action == KEYS_NONE);
  one(key(CIRFACE_KEY_F5, false));
  one(key(CIRFACE_KEY_LEFT_CONTROL, true));
  CHECK(is(one(key(CIRFACE_KEY_F5, true)), KEYS_NEXT_SONG, true));
  keys_free(&k);

  if (failures) {
    printf("%d checks failed\n", failures);
    return 1;
  }

  puts("keys: ok");
  return 0;
}

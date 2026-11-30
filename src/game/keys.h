#ifndef AOKU_KEYS_H
#define AOKU_KEYS_H

#include "library/library.h"

#include <cirface/cirface.h>

typedef enum : uint8_t {
  KEYS_NONE,
  // the two buttons of osu!.
  KEYS_LEFT,
  KEYS_RIGHT,
  KEYS_BACK,
  KEYS_SELECT,
  KEYS_NEXT_SONG,
  KEYS_PREVIOUS_SONG,
  // pauses the song or plays it again.
  KEYS_PLAY_SONG,
  // opens the player of the song, and closes it.
  KEYS_NOW_PLAYING,
  KEYS_RETRY,
  KEYS_SKIP,
  KEYS_LOUDER,
  KEYS_QUIETER,
  KEYS_MUTE,
  // the meter of the volume after or before the one chosen.
  KEYS_NEXT_METER,
  KEYS_PREVIOUS_METER,
  KEYS_FPS,
  // lazer's IncreaseOffset and DecreaseOffset, of the beatmap played.
  KEYS_OFFSET_UP,
  KEYS_OFFSET_DOWN,
  // opens the settings, and closes them.
  KEYS_SETTINGS,
  // lazer's SelectPrevious, SelectNext, PauseGameplay, SaveReplay and
  // ExportReplay.
  KEYS_SELECT_PREVIOUS,
  KEYS_SELECT_NEXT,
  KEYS_PAUSE,
  KEYS_SAVE_REPLAY,
  KEYS_EXPORT_REPLAY,
  KEYS_COUNT,
} keys_action;

typedef struct {
  keys_action action;
  bool down;
  // the keys are held and the system types them again, which only the
  // volume heeds, as in lazer.
  bool repeat;
} keys_change;

typedef struct {
  uint16_t keys[4];
  uint8_t nkeys;
  keys_action action;
  bool ruleset;
  // every key of it is held.
  bool held;
} keys_binding;

typedef struct {
  keys_binding *bindings;
  uint32_t nbindings;
  // the keys of lazer that are held, a bit each.
  uint64_t down[8];
  // how many bindings hold each action: two keys of one action are one
  // press, as in lazer.
  uint8_t held[KEYS_COUNT];
  // the buttons of the mouse are buttons of osu! when bound to be. lazer
  // lets a player have them do nothing in a play.
  bool mouse_plays;
} keys;

// the bindings of `l`, lazer's own when it is nullptr or has none.
bool keys_init(keys *k, const library *l);
void keys_free(keys *k);
// what a key or a button going down or up starts and ends, at most `room`
// of them. returns how many.
uint32_t keys_event(keys *k, const cirface_event *e, keys_change *out,
                    uint32_t room);
// lets go of everything, for when the window loses the keyboard.
void keys_release(keys *k);
// the key of lazer's InputKey a key of the keyboard is, 0 when lazer has
// none for it, and the one a button of the mouse is.
[[gnu::const]] uint16_t keys_lazer_key(uint16_t key);
[[gnu::const]] uint16_t keys_lazer_button(uint8_t button);

#endif

#ifndef AOKU_VOLUME_H
#define AOKU_VOLUME_H

#include "canvas.h"

#include <cirface/cirface.h>

// lazer's VolumeOverlay: its four meters along the left of the screen, shown
// while the volume changes. it reads no clock, every call is given the time
// it happens at, in milliseconds.

typedef struct volume volume;

// its meters, from the top.
typedef enum : uint8_t {
  VOLUME_MASTER,
  VOLUME_MUSIC,
  VOLUME_EFFECT,
  VOLUME_HITSOUND,
  VOLUME_COUNT,
} volume_meter;

// lazer's GlobalAction for it.
typedef enum : uint8_t {
  VOLUME_UP,
  VOLUME_DOWN,
  VOLUME_NEXT,
  VOLUME_PREVIOUS,
  VOLUME_MUTE,
} volume_action;

// what it wants heard, a bit each.
enum {
  // a meter chosen, or the mute button under the pointer.
  VOLUME_SOUND_HOVER = 1 << 0,
  // the mute button clicked.
  VOLUME_SOUND_SELECT = 1 << 1,
  // a meter's number changed.
  VOLUME_SOUND_NOTCH = 1 << 2,
  VOLUME_SOUND_COUNT = 3,
};

// the names of the samples of the sounds, in the order of their bits.
extern const char *const VOLUME_SAMPLES[VOLUME_SOUND_COUNT];

volume *volume_new(canvas *c);
void volume_free(volume *v);
// how loud a meter is, from 0 to 1, set without showing it.
void volume_set(volume *v, volume_meter m, float level);
[[gnu::pure]] float volume_level(const volume *v, volume_meter m);
[[gnu::pure]] bool volume_muted(const volume *v);
// pixels to a unit of lazer, before anything else of a frame.
void volume_unit(volume *v, float unit);
// lazer's Adjust: up and down by `amount` of a hundredth, the meters after
// and before the one chosen, and the mute. `precise` is a wheel of a
// trackpad. false when it was not for it.
bool volume_adjust(volume *v, volume_action a, float amount, bool precise,
                   double time);
// lazer's FocusMasterVolume.
void volume_focus(volume *v, double time);
// a move or a button of the pointer. true when it pressed one of its meters
// or its button, which nothing else is to hear of.
bool volume_event(volume *v, const cirface_event *e, double time);
// the wheel went by `amount` with the pointer where it last was. false when
// it is not over one of its meters.
bool volume_scroll(volume *v, float amount, bool precise, double time);
// adds it at `time` to the list of the canvas.
void volume_draw(volume *v, double time);
// the meters whose level changed since the last call, a bit each in the
// order of volume_meter, and 1 << VOLUME_COUNT when the mute did.
uint32_t volume_changed(volume *v);
// the VOLUME_SOUND bits asked since the last call, and how fast each is to
// be played.
uint32_t volume_sounds(volume *v, float rates[VOLUME_SOUND_COUNT]);

#endif

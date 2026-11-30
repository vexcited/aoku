#ifndef AOKU_COLLECTIONS_H
#define AOKU_COLLECTIONS_H

#include "canvas.h"
#include "dialog.h"

#include <cirface/cirface.h>
#include <library/library.h>

// lazer's ManageCollectionsDialog: the collections of the library, named,
// renamed, made and deleted. it writes them to the library at once. it
// reads no clock, every call is given the time it happens at.

typedef struct collections collections;

// what the dialog wants heard, a bit each.
enum {
  COLLECTIONS_SOUND_SHOW = 1 << 0,
  COLLECTIONS_SOUND_HIDE = 1 << 1,
  COLLECTIONS_SOUND_HOVER = 1 << 2,
  COLLECTIONS_SOUND_CLICK = 1 << 3,
  COLLECTIONS_SOUND_TYPE = 1 << 4,
  COLLECTIONS_SOUND_ERASE = 1 << 5,
  // its close button, and the other keys of lazer's text boxes.
  COLLECTIONS_SOUND_BUTTON_HOVER = 1 << 6,
  COLLECTIONS_SOUND_BUTTON_CLICK = 1 << 7,
  COLLECTIONS_SOUND_CAPS = 1 << 8,
  COLLECTIONS_SOUND_CONFIRM = 1 << 9,
  COLLECTIONS_SOUND_INVALID = 1 << 10,
  COLLECTIONS_SOUND_MOVE = 1 << 11,
  COLLECTIONS_SOUND_SELECT = 1 << 12,
  COLLECTIONS_SOUND_SELECT_WORD = 1 << 13,
  COLLECTIONS_SOUND_SELECT_ALL = 1 << 14,
  COLLECTIONS_SOUND_DESELECT = 1 << 15,
  COLLECTIONS_SOUND_COUNT = 16,
};

extern const char *const COLLECTIONS_SAMPLES[COLLECTIONS_SOUND_COUNT];

// a dialog drawing on `c` the collections of `l`, written to `s`. it asks
// before deleting one through `d`. all must outlive it.
collections *collections_new(canvas *c, library *l, const storage *s,
                             dialog *d);
void collections_free(collections *m);
void collections_show(collections *m, bool shown, double time);
[[gnu::pure]] bool collections_shown(const collections *m);
// a key, a button, the wheel or a move of the pointer. false when it is not
// for it.
bool collections_event(collections *m, const cirface_event *e,
                       const dialog_place *at, double time);
void collections_draw(collections *m, const dialog_place *at, double time);
// whether the collections of the library changed since the last call.
bool collections_changed(collections *m);
uint32_t collections_sounds(collections *m);

#endif

#ifndef AOKU_BINDINGS_H
#define AOKU_BINDINGS_H

#include "canvas.h"

#include <library/library.h>
#include <cirface/cirface.h>

// lazer's KeyBindingPanel: the key configuration the settings open beside
// them, binding what the database keeps. it reads no clock either, every
// call is given the time it happens at, in milliseconds.
typedef struct bindings bindings;

// where it is drawn: `unit` pixels to a unit of lazer, under a toolbar
// ending at `top` pixels, from the right of the settings at `left` pixels.
typedef struct {
  float unit, top, left;
} bindings_place;

// a panel drawing on `c`, binding in `l` and `s`, all of which must outlive
// it.
bindings *bindings_new(canvas *c, library *l, const storage *s);
void bindings_free(bindings *b);
// opens it at `time`, every binding read again, or closes it.
void bindings_show(bindings *b, bool open, double time);
[[gnu::pure]] bool bindings_shown(const bindings *b);
// lets go of the binding pressed and of the conflict asked, as the settings
// close over it.
void bindings_leave(bindings *b, double time);
// a key, a button, the wheel or a move of the pointer. false when it is not
// for it.
bool bindings_event(bindings *b, const cirface_event *e,
                    const bindings_place *at, double time);
void bindings_draw(bindings *b, const bindings_place *at, double time);
// a binding was written since the last call.
bool bindings_changed(bindings *b);
// the SETTINGS_SOUND bits asked since the last call.
uint32_t bindings_sounds(bindings *b);

#endif

#ifndef AOKU_SETTINGS_H
#define AOKU_SETTINGS_H

#include "canvas.h"
#include "dialog.h"

#include <library/library.h>
#include <cirface/cirface.h>

// lazer's SettingsOverlay: the panel on the left the toolbar opens, with
// every setting of lazer kept where lazer keeps it, game.ini, framework.ini,
// input.json and the database. it reads no clock, every call is given the
// time it happens at, in milliseconds.
typedef struct settings settings;

// where it is drawn: `unit` pixels to a unit of lazer, under a toolbar
// ending at `top` pixels.
typedef struct {
  float unit, top;
} settings_place;

// what it wants heard, a bit each, in the order of SETTINGS_SAMPLES.
enum {
  SETTINGS_SOUND_POP_IN = 1 << 0,
  SETTINGS_SOUND_POP_OUT = 1 << 1,
  SETTINGS_SOUND_SIDEBAR_HOVER = 1 << 2,
  SETTINGS_SOUND_SIDEBAR_SELECT = 1 << 3,
  SETTINGS_SOUND_HOVER = 1 << 4,
  SETTINGS_SOUND_SELECT = 1 << 5,
  SETTINGS_SOUND_BUTTON_HOVER = 1 << 6,
  SETTINGS_SOUND_BUTTON_SELECT = 1 << 7,
  SETTINGS_SOUND_CHECK_ON = 1 << 8,
  SETTINGS_SOUND_CHECK_OFF = 1 << 9,
  // played at the rate settings_sounds gives.
  SETTINGS_SOUND_NOTCH = 1 << 10,
  SETTINGS_SOUND_OPEN = 1 << 11,
  SETTINGS_SOUND_CLOSE = 1 << 12,
  // those of its text boxes, in the order of the TEXTBOX_SOUND bits.
  SETTINGS_SOUND_TYPE = 1 << 13,
  // a binding of the key configuration conflicts with another.
  SETTINGS_SOUND_ERROR = 1 << 23,
  SETTINGS_SOUND_COUNT = 24,
};

extern const char *const SETTINGS_SAMPLES[SETTINGS_SOUND_COUNT];

// where lazer keeps a setting.
typedef enum : uint8_t {
  SETTINGS_NOWHERE,
  SETTINGS_GAME,
  SETTINGS_FRAMEWORK,
  SETTINGS_INPUT,
  SETTINGS_RULESET,
} settings_store;

// what a button asks of the game, which the overlay cannot do itself.
typedef enum : uint8_t {
  SETTINGS_ACTION_NONE,
  SETTINGS_ACTION_WIZARD,
  SETTINGS_ACTION_REPORT,
  SETTINGS_ACTION_EXPORT_LOGS,
  SETTINGS_ACTION_SKIN_EDITOR,
  SETTINGS_ACTION_SKIN_RENAME,
  SETTINGS_ACTION_SKIN_EXPORT,
  SETTINGS_ACTION_SKIN_DELETE,
  SETTINGS_ACTION_BINDINGS,
  SETTINGS_ACTION_IMPORT,
  SETTINGS_ACTION_LATENCY,
  SETTINGS_ACTION_DELETE_BEATMAPS,
  SETTINGS_ACTION_DELETE_VIDEOS,
  SETTINGS_ACTION_RESET_OFFSETS,
  SETTINGS_ACTION_RESTORE_HIDDEN,
  SETTINGS_ACTION_UNDELETE_BEATMAPS,
  SETTINGS_ACTION_DELETE_SKINS,
  SETTINGS_ACTION_DELETE_COLLECTIONS,
  SETTINGS_ACTION_DELETE_SCORES,
  SETTINGS_ACTION_DELETE_PRESETS,
  SETTINGS_ACTION_UNDELETE_PRESETS,
  SETTINGS_ACTION_APPLY_OFFSET,
  // a link was clicked, the request's text.
  SETTINGS_ACTION_LINK,
  SETTINGS_ACTION_COUNT,
} settings_action;

typedef enum : uint8_t {
  // a setting changed, and is written already.
  SETTINGS_CHANGED,
  // a button was pressed, and what it does was done when it could be.
  SETTINGS_PRESSED,
  // the database changed under the song select.
  SETTINGS_LIBRARY,
  // a key binding changed, and is written already.
  SETTINGS_KEYS,
} settings_ask;

typedef struct {
  settings_ask ask;
  settings_store store;
  // the key it is kept under, and the ruleset or the input handler it is
  // of, nullptr for neither.
  const char *key, *owner;
  // what it is now: a number, or the name lazer writes.
  double number;
  const char *text;
  settings_action action;
} settings_request;

// an overlay drawing on `c`, reading and writing what `l` and `s` have,
// all of which must outlive it.
settings *settings_new(canvas *c, library *l, const storage *s);
void settings_free(settings *s);
// opens it at `time`, every setting read again, or closes it.
void settings_show(settings *s, bool open, double time);
[[gnu::pure]] bool settings_shown(const settings *s);
// writes at once what it was to write a moment later.
void settings_save(settings *s);
// how far it is there, from 0 to 1, for what moves aside with it.
[[gnu::pure]] float settings_presence(const settings *s, double time);
// a setting changed somewhere else, the volume or the loader, that it is to
// show as it is now.
void settings_put(settings *s, settings_store store, const char *key,
                  const char *value);
// a key, a button, the wheel or a move of the pointer. false when it is not
// for it.
bool settings_event(settings *s, const cirface_event *e,
                    const settings_place *at, double time);
// adds it at `time` to the list of the canvas.
void settings_draw(settings *s, const settings_place *at, double time);
// what it asked since the last call, one at a time.
bool settings_asked(settings *s, settings_request *r);
// a number of the input handler `handler` in input.json, `otherwise` when
// it has none.
double settings_input_number(const storage *st, const char *handler,
                             const char *field, double otherwise);
// the SETTINGS_SOUND bits asked since the last call, and the rate of the
// notch.
uint32_t settings_sounds(settings *s, float *notch_rate);
// the dialogs it asks its questions with.
[[gnu::pure]] dialog *settings_dialog(const settings *s);
// what AudioOffsetAdjustControl knows of the plays since aoku started: the
// global offset each of them suggests, the last one last.
void settings_offsets(settings *s, const double *suggested, uint32_t count);
// whether the system writes the time on 24 hours, lazer's Prefer24HourTime
// when it was never set.
bool settings_clock24(void);

#endif

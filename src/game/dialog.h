#ifndef AOKU_DIALOG_H
#define AOKU_DIALOG_H

#include "canvas.h"

#include <cirface/cirface.h>

// lazer's DialogOverlay and its PopupDialog: a question over everything,
// answered with one of its buttons. it reads no clock, every call is given
// the time it happens at, in milliseconds.

typedef struct dialog dialog;

typedef enum : uint8_t {
  // lazer's PopupDialogOkButton.
  DIALOG_OK,
  // lazer's PopupDialogCancelButton.
  DIALOG_CANCEL,
  // lazer's PopupDialogDangerousButton, held to be pressed.
  DIALOG_DANGEROUS,
} dialog_kind;

typedef struct {
  const char *text;
  dialog_kind kind;
} dialog_button;

// what is done once a button of a dialog is pressed, `button` being its
// place among them. escape and a click beside it press the last cancel
// button, if any.
typedef void dialog_done(void *ctx, uint32_t button);

typedef struct {
  // the icon over the header, from canvas.h.
  canvas_icon_kind icon;
  const char *header, *body;
  const dialog_button *buttons;
  uint32_t nbuttons;
  dialog_done *done;
  void *ctx;
} dialog_spec;

// where it is drawn: `unit` pixels to a unit of lazer, 768 of them high,
// under a toolbar ending at `top` pixels.
typedef struct {
  float unit, top;
} dialog_place;

// what the dialogs want heard, a bit each.
enum {
  DIALOG_SOUND_SHOW = 1 << 0,
  DIALOG_SOUND_HIDE = 1 << 1,
  DIALOG_SOUND_HOVER = 1 << 2,
  DIALOG_SOUND_CLICK = 1 << 3,
  DIALOG_SOUND_CONFIRM = 1 << 4,
  // a cancel button clicked, a dangerous one under the pointer, and the
  // ticks of holding it.
  DIALOG_SOUND_CANCEL = 1 << 5,
  DIALOG_SOUND_HOVER_DANGEROUS = 1 << 6,
  DIALOG_SOUND_TICK = 1 << 7,
  DIALOG_SOUND_COUNT = 8,
};

// the names of the samples of the sounds, in the order of their bits.
extern const char *const DIALOG_SAMPLES[DIALOG_SOUND_COUNT];

dialog *dialog_new(canvas *c);
void dialog_free(dialog *d);
// lazer's Push: the texts are copied, the one shown before is dismissed.
void dialog_push(dialog *d, const dialog_spec *spec, double time);
// whether a dialog is there, taking the input.
[[gnu::pure]] bool dialog_shown(const dialog *d);
// lazer's PerformAction: button `button` of the dialog there is pressed, as
// a key presses it.
void dialog_press(dialog *d, uint32_t button, double time);
// a key, a button, the wheel or a move of the pointer. false when it is not
// for a dialog.
bool dialog_event(dialog *d, const cirface_event *e, const dialog_place *at,
                  double time);
// adds it at `time` to the list of the canvas.
void dialog_draw(dialog *d, const dialog_place *at, double time);
// the DIALOG_SOUND bits asked since the last call.
uint32_t dialog_sounds(dialog *d);
// how far the dangerous button was held at the last DIALOG_SOUND_TICK, from
// 0 to 1. lazer plays it louder the further it is.
[[gnu::pure]] float dialog_tick(const dialog *d);

#endif

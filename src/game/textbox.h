#ifndef AOKU_TEXTBOX_H
#define AOKU_TEXTBOX_H

#include "canvas.h"
#include "tween.h"

#include <cirface/cirface.h>

// lazer's OsuTextBox: its text, typed, selected and erased with the keys of
// macOS, its caret and its letters falling away. it reads no clock, every
// call is given the time it happens at, in milliseconds. sizes are in units
// of lazer, the caller giving how many pixels one is when it draws.

static constexpr uint32_t TEXTBOX_FALLS = 64;

// what a text box wants heard, a bit each, in the order of lazer's
// FeedbackSampleType.
enum {
  // Keyboard/key-press-1 to 4, one of them at random.
  TEXTBOX_SOUND_TYPE = 1 << 0,
  TEXTBOX_SOUND_CAPS = 1 << 1,
  TEXTBOX_SOUND_ERASE = 1 << 2,
  TEXTBOX_SOUND_CONFIRM = 1 << 3,
  TEXTBOX_SOUND_INVALID = 1 << 4,
  TEXTBOX_SOUND_MOVE = 1 << 5,
  TEXTBOX_SOUND_SELECT = 1 << 6,
  TEXTBOX_SOUND_SELECT_WORD = 1 << 7,
  TEXTBOX_SOUND_SELECT_ALL = 1 << 8,
  TEXTBOX_SOUND_DESELECT = 1 << 9,
  TEXTBOX_SOUND_COUNT = 10,
};

// the names of the samples of the sounds, in the order of their bits.
extern const char *const TEXTBOX_SAMPLES[TEXTBOX_SOUND_COUNT];

// what the keys of a box may not do.
enum {
  // lazer's SearchTextBox: no lines and no forward delete.
  TEXTBOX_SEARCH = 1 << 0,
  // lazer's SeekLimitedSearchTextBox: the arrows alone are not its own.
  TEXTBOX_NO_ARROWS = 1 << 1,
  // a number box: only what a number is written with.
  TEXTBOX_NUMBER = 1 << 2,
  // the same with a point.
  TEXTBOX_DECIMAL = 1 << 3,
  // lazer's OsuPasswordTextBox: every character is drawn as the same mark,
  // none sounds apart, and nothing of it is copied.
  TEXTBOX_PASSWORD = 1 << 4,
};

// a character of a text box, and where it is from the start of its text.
typedef struct {
  char bytes[5];
  float x, w;
  double born;
} textbox_letter;

// one taken away, falling where it was.
typedef struct {
  char bytes[5];
  float x;
  double gone;
} textbox_fallen;

typedef struct {
  canvas *c;
  textbox_letter *letters;
  uint32_t count, room;
  // all of it, for drawing it whole and for whoever reads it.
  char *text;
  // lazer's selectionStart and selectionEnd, the caret being at the end.
  uint32_t start, end;
  textbox_fallen falls[TEXTBOX_FALLS];
  uint32_t nfalls;
  // the size of its font, its LeftRightPadding, what its flow leaves on
  // the right, and how wide it was drawn last.
  float size, pad, flow_pad, width;
  // lazer's LengthLimit, and the TEXTBOX flags of what its keys may not do.
  uint32_t limit, flags;
  // lazer's textContainerPosX, and where the text is moved to.
  float scroll;
  tween slide;
  // from unfocused to focused.
  tween lit;
  double error;
  bool focused;
  // the caret: where, how wide, how much of the selection colour, its
  // first fade in, whether it is shown, and its alpha with a selection.
  bool displayed, selecting;
  tween caret_x, caret_w, caret_tint, caret_fade, caret_shown, caret_alpha;
  double deselected;
  // lazer's selectionStarted, and when it last played a sound.
  bool started;
  double sampled;
  // the last click and double click, and the word a double click chose.
  double clicked, doubled;
  bool words;
  uint32_t word[2];
  // the TEXTBOX_SOUND bits asked since they were last taken.
  uint32_t sounds;
} textbox;

// how it is drawn.
typedef struct {
  civue_color unfocused, focused;
  // the colour of its text, of its placeholder, of a selection and of its
  // border while focused.
  civue_color text, placeholder_color, selection, border_color;
  float corner;
  // how far down the middle of its text is, in units.
  float middle;
  // its border is drawn while focused, and lazer's search icon on its right.
  bool border, icon;
  // its text has lazer's shadow under it.
  bool shadow;
  const char *placeholder;
} textbox_look;

// lazer's colours of an OsuTextBox outside an overlay.
static const textbox_look TEXTBOX_LOOK = {
  .text = {1, 1, 1, 1},
  .placeholder_color = {180 / 255.0f, 180 / 255.0f, 180 / 255.0f, 1},
  .selection = {249 / 255.0f, 90 / 255.0f, 1, 1},
  .border_color = {1, 0xcc / 255.0f, 0x22 / 255.0f, 1},
  .corner = 5,
  .shadow = true,
};

// a box of text measured on `c`, its font `size` units high.
void textbox_init(textbox *b, canvas *c, float size, float pad, float flow_pad);
void textbox_free(textbox *b);
// the text set at once, what was there falling away when `animated`.
void textbox_set(textbox *b, const char *s, bool animated, double time);
// lazer's OnFocus and OnFocusLost.
void textbox_focus(textbox *b, bool focused, double time);
// lazer's SelectAll.
void textbox_select_all(textbox *b, double time);
// a sound asked by its owner, as lazer's PlayFeedbackSample.
void textbox_feedback(textbox *b, uint32_t sound, double time);
// lazer's NotifyInputError: the box flashes red.
void textbox_error(textbox *b, double time);
// a key typed into it. false when it is not for it.
bool textbox_key(textbox *b, const cirface_event *e, double time);
// a button down on it, `x` units from the start of its text, and the
// pointer moving while it is held.
void textbox_press(textbox *b, float x, bool shift, double time);
void textbox_drag(textbox *b, float x, double time);
// adds it over `r` to the list of the canvas, `u` pixels a unit.
void textbox_draw(textbox *b, const textbox_look *look, civue_rect r, float u,
                  double time);
// the TEXTBOX_SOUND bits asked since the last call.
uint32_t textbox_sounds(textbox *b);

#endif

#ifndef AOKU_DIALOGBUTTON_H
#define AOKU_DIALOGBUTTON_H

#include "canvas.h"
#include "tween.h"

// lazer's DialogButton: a colour leaning about its middle, wider and
// glowing while it is selected, its text spreading out, outlines of
// triangles rising in it. it reads no clock, every call is given the time
// it happens at, in milliseconds.

static constexpr uint32_t DIALOGBUTTON_OUTLINES = 32;

typedef struct {
  float x, y, speed;
} dialogbutton_outline;

typedef struct {
  // how high it is, in units of lazer.
  float height;
  bool selected;
  // lazer's clickAnimating: a change of selection waits for the click to
  // end.
  bool clicking;
  double click_end, flash, moved;
  tween width, glow, glow_alpha, spacing, scale;
  dialogbutton_outline outlines[DIALOGBUTTON_OUTLINES];
  uint32_t noutlines;
  uint64_t seed;
} dialogbutton;

// the glow of the buttons of one owner, kept in the atlas.
typedef struct {
  float uv[4];
  uint64_t generation;
  bool placed;
} dialogbutton_glow;

// a button `width` by `height` units, not selected, its outlines anywhere
// in it.
void dialogbutton_init(dialogbutton *b, float width, float height,
                       uint64_t seed, double time);
// lazer's selectionChanged.
void dialogbutton_select(dialogbutton *b, bool on, double time);
// lazer's OnMouseDown and OnMouseUp.
void dialogbutton_press(dialogbutton *b, double time);
void dialogbutton_release(dialogbutton *b, double time);
// lazer's OnClick: a flash and a jolt wider.
void dialogbutton_click(dialogbutton *b, double time);
// what ends by `time`, and the outlines rising, `width` units wide.
void dialogbutton_step(dialogbutton *b, float width, double time);
// adds it over `r`, `unit` pixels a unit of lazer, its text `size` units
// high. `progress` of it is lit from the left, lazer's hold to confirm.
void dialogbutton_draw(canvas *c, dialogbutton_glow *glow,
                       const dialogbutton *b, civue_rect r, float unit,
                       civue_color color, const char *text, float size,
                       float progress, double time);

#endif

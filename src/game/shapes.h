#ifndef AOKU_SHAPES_H
#define AOKU_SHAPES_H

#include "canvas.h"

// what lazer draws that civue has no quad for: shapes that lean, their
// shadows, and colors that fade. each is coverage worked out once for a
// size and kept in the atlas, tinted like a glyph.

// lazer's shear: every pixel down, a shape goes this many pixels left.
static constexpr float SHEAR = 0.2f;

enum {
  SHAPE_LEFT = 1 << 0,
  SHAPE_RIGHT = 1 << 1,
  SHAPE_BOTH = SHAPE_LEFT | SHAPE_RIGHT,
};

shapes *shapes_new(void);
void shapes_free(shapes *s);

// `r` leaning by `shear`: its top is where the top of `r` is, and its
// bottom `shear` times its height further left. the ends named in `ends`
// lean and have corners of `radius`, the others are cut straight at `r`.
void shape_lean(canvas *c, civue_rect r, float shear, float radius,
                uint8_t ends, civue_color color);
// the same with only the ends in `round` round, the others cut along its
// lean.
void shape_lean_cut(canvas *c, civue_rect r, float shear, float radius,
                    uint8_t round, civue_color color);
// the same with `color` fading down it, from `from` of it at the top to
// `to` at the bottom.
void shape_lean_fade(canvas *c, civue_rect r, float shear, float radius,
                     uint8_t ends, civue_color color, float from, float to);
// the same with its ends round and `color` fading across it along its
// lean, from `from` of it on its left edge to `to` on its right one, as
// lazer's horizontal gradients on what leans are. `bend` times how far
// along it is and how far from its right edge is added, for two of those
// over each other. its middle is drawn in bands `band` pixels high.
void shape_lean_ramp(canvas *c, civue_rect r, float shear, float radius,
                     civue_color color, float from, float to, float bend,
                     float band);
// only the border of that shape, `width` pixels thick inside it.
void shape_lean_border(canvas *c, civue_rect r, float shear, float radius,
                       float width, civue_color color);
// lazer's shadow of that shape: darkest against it and gone `reach` pixels
// away. `hollow` leaves what is under the shape alone.
void shape_shadow(canvas *c, civue_rect r, float shear, float radius,
                  float reach, bool hollow, civue_color color);
// `r` in `color`, `from` of it on its left to `to` on its right, or from
// its top to its bottom when `down`.
void shape_fade(canvas *c, civue_rect r, civue_color color, float from,
                float to, bool down);
// `r` going from one color to another the same way.
void shape_blend(canvas *c, civue_rect r, civue_color first, civue_color last,
                 bool down);
// a triangle filling `r`, its point at the middle of the top, as lazer's
// Triangles draw them.
void shape_triangle(canvas *c, civue_rect r, civue_color color);

// `r` with `by` pixels taken off every side of it before it leans.
static inline civue_rect shape_inset(civue_rect r, float shear, float by) {
  return (civue_rect){r.x0 + by - shear * by, r.y0 + by, r.x1 - by - shear * by,
                      r.y1 - by};
}

// where the top of a shape is when it leans about `pivot`, a height of the
// surface, as lazer leans one about its origin: `r` is where it is before.
static inline civue_rect shape_about(civue_rect r, float shear, float pivot) {
  float moved = shear * (float)(pivot - r.y0);

  return (civue_rect){r.x0 + moved, r.y0, r.x1 + moved, r.y1};
}

#endif

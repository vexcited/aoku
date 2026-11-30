#ifndef AOKU_BITMAPS_H
#define AOKU_BITMAPS_H

#include <civue/draw.h>

// what lazer draws from bitmaps: its fonts and its icons. all are white
// pictures, shrunk to the size they are shown at and kept in the coverage
// atlas, to be tinted like any glyph.

typedef struct bitmaps bitmaps;

typedef enum : uint8_t {
  FACE_LIGHT,
  FACE_REGULAR,
  FACE_SEMIBOLD,
  FACE_BOLD,
  // Torus-Alternate, the face of lazer's titles and buttons.
  FACE_ALT_LIGHT,
  FACE_ALT_REGULAR,
  FACE_ALT_SEMIBOLD,
  FACE_ALT_BOLD,
  // Venera, the face of its ranks, then its two other weights.
  FACE_VENERA,
  FACE_VENERA_LIGHT,
  FACE_VENERA_BLACK,
  // Inter's other weights, its regular being the first written with below.
  FACE_INTER_LIGHT,
  FACE_INTER_SEMIBOLD,
  FACE_INTER_BOLD,
  // what none of them can write is written with these, in this order.
  FACE_INTER,
  FACE_NOTO,
  FACE_NOTO_BOPOMOFO,
  FACE_NOTO_CJK,
  FACE_NOTO_CJK_MORE,
  FACE_NOTO_THAI,
  FACE_NOTO_HANGUL,
  // Font Awesome, read for its icons only.
  FACE_AWESOME,
  FACE_AWESOME_LINES,
  FACE_COUNT,
} bitmap_face;

typedef struct {
  // the height of a line, in pixels.
  float size;
  bitmap_face face;
  // pixels added between two characters.
  float spacing;
  // every character is as wide as an m, as lazer's fixed width.
  bool fixed;
} bitmap_style;

bitmaps *bitmaps_new(void);
void bitmaps_free(bitmaps *b);

// reads the faces from the resources built in, each a file of BMFont and
// its pages, which are read when a character of theirs is first written.
// false when Torus cannot be read.
bool bitmaps_load_faces(bitmaps *b);
// the icon numbered `id`, from a png built in, by its name there. false
// when it cannot be read.
bool bitmaps_load_icon(bitmaps *b, uint32_t id, const char *name);
// the same from the character `code` of a face, as lazer takes the icons of
// Font Awesome.
bool bitmaps_load_glyph(bitmaps *b, uint32_t id, bitmap_face face,
                        uint32_t code);
[[gnu::pure]] bool bitmaps_has_icon(const bitmaps *b, uint32_t id);
// how wide the picture of an icon is against how high, 1 without one.
[[gnu::pure]] float bitmaps_icon_aspect(const bitmaps *b, uint32_t id);
// the coverage of the picture of an icon, a byte a pixel, `width` by
// `height`. nullptr without one.
const uint8_t *bitmaps_icon_cover(const bitmaps *b, uint32_t id,
                                  uint32_t *width, uint32_t *height);
// the pages read so far of the faces only icons were taken from are let go.
void bitmaps_settle(bitmaps *b);

// the pages of Torus read ahead on a thread of their own, each taking a few
// milliseconds otherwise as a weight is first written with.
typedef struct bitmaps_ahead bitmaps_ahead;

bitmaps_ahead *bitmaps_read_ahead(const bitmaps *b);
// gives them to their faces once all are read, and frees what reads them.
// false until then.
bool bitmaps_take_ahead(bitmaps *b, bitmaps_ahead *a);
void bitmaps_ahead_free(bitmaps_ahead *a);

// `text`, its character `i` in the face `faces[i]` and `spacing[i]` pixels
// of the face after the one before it, `scale` times as large as the face
// is drawn: its coverage, a byte a pixel, from malloc. larger than the face
// it is kept sharp. nullptr when it cannot be written.
uint8_t *bitmaps_render(bitmaps *b, const char *text, const bitmap_face *faces,
                        const float *spacing, float scale, uint32_t *width,
                        uint32_t *height);
[[gnu::pure]] float bitmaps_width(const bitmaps *b, const char *text,
                                  bitmap_style style);
// what the glyphs of `text` cover, from the top left of its line, nothing
// when it has none.
[[gnu::pure]] civue_rect bitmaps_ink(const bitmaps *b, const char *text,
                                     bitmap_style style);
// whether the atlas had no room for something since the last call: it is
// to start over before the next frame.
bool bitmaps_full(bitmaps *b);
// writes `text` with the top left of its line at `at`.
void bitmaps_text(bitmaps *b, civue_draw_list *d, civue_atlas *atlas,
                  const char *text, civue_vec2 at, bitmap_style style,
                  civue_color color);
// draws an icon over `r`.
void bitmaps_icon(bitmaps *b, civue_draw_list *d, civue_atlas *atlas,
                  uint32_t id, civue_rect r, civue_color color);

#endif

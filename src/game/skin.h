#ifndef AOKU_SKIN_H
#define AOKU_SKIN_H

#include "canvas.h"
#include "library/library.h"

// a skin as lazer reads one made for osu!: images by the names osu! gave
// them, and skin.ini. what the skin of the player lacks comes from lazer's
// classic skin, which is built in.

// whose image it is: lazer asks the skin of the player, then its classic
// skin. some of what it draws asks one of them only.
typedef enum : uint8_t {
  SKIN_OWN = 1,
  SKIN_CLASSIC = 2,
  SKIN_ANY = 3,
} skin_from;

typedef struct {
  canvas_image image;
  // pixels of the image a pixel of the skin: 2 for an image made @2x.
  float density;
  // the part of it shown, lazer cuts what is past a largest size.
  float uv[4];
  // how big it is shown, in pixels of the skin.
  float width, height;
  // it is of lazer's classic skin.
  bool classic;
} skin_texture;

typedef struct {
  char *key, *value;
} skin_setting;

typedef struct {
  char *name;
  skin_texture texture;
  bool tried;
} skin_entry;

typedef struct {
  canvas *c;
  const library *l;
  const storage *st;
  // the player has a skin of their own, or lazer's classic: everything is
  // drawn the way lazer draws a skin of osu!.
  bool legacy;
  // the images asked for so far, each of them twice: of the player and of
  // the classic skin.
  skin_entry *entries;
  uint32_t nentries, room;
  // what skin.ini sets outside of its colors, and its colors by their names.
  skin_setting *settings;
  uint32_t nsettings;

  struct {
    char *key;
    uint32_t rgb;
  } *named;

  uint32_t nnamed;
  // lazer's LegacyVersion.
  double version;
  // the colors of combos, of the border of sliders and of their inside.
  uint32_t colors[8];
  uint32_t ncolors;
  uint32_t border, track;
  bool has_border, has_track;
  // the color of the lights of the main screen.
  uint32_t glow;
  bool has_glow;
} skin;

// the skin the player uses in lazer.
void skin_load(skin *s, canvas *c, const library *l, const storage *st);
void skin_free(skin *s, canvas *c);
// where a file of the skin is, by its name without what kind of file it is:
// the first of `kinds` it has, each like ".png". false when it has none.
bool skin_path(const library *l, const storage *st, const char *name,
               const char *const *kinds, char *out, size_t size);
// an image by the name osu! gave it, nullptr when `from` has none. it stays
// until the skin is freed.
const skin_texture *skin_image(skin *s, const char *name, skin_from from);
// the frames of what may move: `name` then `between` then a number from 0,
// or `name` alone. as lazer, all of them are of the first skin of `from`
// that has any. returns how many, at most `max`, and whether they are of
// the classic skin.
uint32_t skin_frames(skin *s, const char *name, skin_from from, bool moving,
                     const char *between, skin_texture *out, uint32_t max,
                     bool *classic);
// an image no bigger than `width` by `height` pixels of the skin: its
// middle is kept, as lazer's WithMaximumSize.
skin_texture skin_fit(skin_texture t, float width, float height);
// what skin.ini sets `key` to, nullptr when it does not.
[[gnu::pure]] const char *skin_set(const skin *s, const char *key);
// a color skin.ini names, false when it does not.
bool skin_color(const skin *s, const char *key, uint32_t *rgb);

// the digits of one of osu!'s fonts and what it writes around them, as
// lazer's LegacySpriteText lays them out.
typedef enum : uint8_t {
  SKIN_GLYPH_COMMA = 10,
  SKIN_GLYPH_DOT,
  SKIN_GLYPH_PERCENT,
  SKIN_GLYPH_X,
  // the "pp" after a performance, written as a p.
  SKIN_GLYPH_PP,
  SKIN_GLYPHS,
} skin_glyph;

typedef struct {
  skin_texture glyphs[SKIN_GLYPHS];
  bool has[SKIN_GLYPHS];
  // pixels of the skin two glyphs overlap by.
  float overlap;
} skin_font;

// the font whose images start with `prefix`, no glyph of it bigger than
// `width` by `height` pixels of the skin, any size when 0. false when it
// has no 0.
bool skin_font_load(skin *s, skin_font *f, const char *prefix, float overlap,
                    float width, float height);
// how big `text` is written, in pixels of the skin. `fixed` gives every
// digit the width of a 5.
aoku_vec2 skin_text_size(const skin_font *f, const char *text, bool fixed);
// `text` with its point `ax`, `ay` at `at`, a pixel of the skin being `k`
// pixels of the surface. `added` adds it to what is under it.
void skin_text(canvas *c, const skin_font *f, const char *text, aoku_vec2 at,
               float ax, float ay, float k, civue_color tint, float alpha,
               bool fixed, bool added);

// an image with its point `ax`, `ay` of 0 to 1 at `at`, a pixel of the skin
// being `kx` by `ky` pixels of the surface, in `tint` at `alpha`. `added`
// adds it to what is under it.
void skin_put(canvas *c, const skin_texture *t, aoku_vec2 at, float ax,
              float ay, float kx, float ky, civue_color tint, float alpha,
              bool added);

// the same about its middle, untinted.
static inline void skin_stamp(canvas *c, const skin_texture *t, aoku_vec2 at,
                              float k, float alpha) {
  skin_put(c, t, at, 0.5f, 0.5f, k, k, CANVAS_WHITE, alpha, false);
}

#endif

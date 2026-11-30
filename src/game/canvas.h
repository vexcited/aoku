#ifndef AOKU_CANVAS_H
#define AOKU_CANVAS_H

#include "bitmaps.h"
#include "tween.h"

#include <aoku/beatmap.h>
#include <civue/gfx.h>

// what every screen draws with: the renderer, lazer's fonts and icons, the
// list of a frame and the image behind it all. everything is in pixels of
// the surface.

typedef enum : uint8_t {
  ICON_GEAR,
  ICON_HOME,
  ICON_OSU,
  ICON_TAIKO,
  ICON_CATCH,
  ICON_MANIA,
  ICON_NEWS,
  ICON_CODE,
  ICON_BOOK,
  ICON_PODIUM,
  ICON_MAPLIST,
  ICON_CHAT,
  ICON_SOCIAL,
  ICON_MUSIC,
  ICON_BELL,
  ICON_BACK,
  ICON_PENCIL,
  ICON_X,
  ICON_PEOPLE,
  ICON_TROPHY,
  ICON_PLAYER,
  ICON_LOGO,
  ICON_DAILY,
  ICON_PLAY,
  ICON_CLOCK,
  ICON_METRONOME,
  ICON_HEART,
  ICON_HEART_LINE,
  ICON_BULB,
  ICON_STAR,
  ICON_EYE,
  ICON_PREVIOUS,
  ICON_NEXT,
  ICON_PLAY_ROUND,
  ICON_PAUSE_ROUND,
  ICON_SHUFFLE,
  ICON_LINES,
  ICON_SEARCH,
  ICON_DOWN,
  ICON_LEFT,
  ICON_RIGHT,
  ICON_SWAP,
  ICON_COG,
  ICON_WARNING,
  ICON_USER_LOCK,
  ICON_PLUS,
  ICON_MINUS,
  ICON_PLUS_SQUARE,
  ICON_MINUS_SQUARE,
  ICON_TRASH,
  ICON_PENCIL_ALT,
  ICON_CHECK,
  ICON_CHECK_CIRCLE,
  ICON_TIMES,
  ICON_TIMES_CIRCLE,
  ICON_ERASER,
  ICON_BOOK_SOLID,
  ICON_EXCLAMATION,
  ICON_QUESTION,
  ICON_UNDO,
  ICON_SYNC,
  ICON_UP,
  ICON_EYE_SLASH,
  ICON_LINK,
  ICON_COPY,
  ICON_CIRCLE,
  ICON_DOT_CIRCLE,
  ICON_SORT_UP,
  ICON_SORT_DOWN,
  ICON_VOLUME_UP,
  ICON_VOLUME_MUTE,
  ICON_NOTCH,
  ICON_LEFT_CIRCLE,
  ICON_SKIN,
  ICON_INPUT,
  ICON_INTERFACE,
  ICON_GAMEPLAY,
  ICON_AUDIO,
  ICON_GRAPHICS,
  ICON_MAINTENANCE,
  ICON_TRIANGLE,
  ICON_INFO,
  ICON_GLOBE,
  ICON_EDITOR_SELECT,
  ICON_DOWNLOAD,
  ICON_REDO,
  ICON_KEY,
  ICON_COUNT,
} canvas_icon_kind;

// the faces of lazer: Torus for what it writes, its alternate for titles
// and buttons, Venera for ranks, and Inter a layout can ask for.
typedef enum : uint8_t {
  FONT_TORUS,
  FONT_ALTERNATE,
  FONT_VENERA,
  FONT_INTER,
} canvas_font;

typedef struct {
  // the height of a line, in pixels.
  float size;
  float weight;
  // pixels added between two characters.
  float spacing;
  // where of its width it is put: 0 its left, 0.5 its middle, 1 its right.
  float anchor;
  canvas_font font;
  // every digit as wide as the others.
  bool fixed;
  // lazer's shadow under it.
  bool shadow;
  // laid out at `size` and shown this many times as large, 1 when 0. a size
  // that moves is to move through it, as with canvas_label_scaled.
  float scale;
} canvas_style;

// an image on the gpu, `texture` is 0 when there is none.
typedef struct {
  civue_texture texture;
  uint32_t width, height;
  // what of it the texture holds, each side from 0 to 1, when the rest of
  // it is empty and was cut away. all of it when `part[2]` is 0.
  float part[4];
} canvas_image;

// an image blurred as osu!framework blurs what is behind lazer's screens:
// the image it is of, its pixels on the gpu, the two textures it is blurred
// through, and the one shown. how blurred it was last drawn, at which
// frame it was last asked for, and at which it was last drawn. the second
// texture is only kept while the blur changes.
typedef struct {
  civue_texture of, shown;
  void *source, *target, *scratch;
  uint32_t width, height;
  float sigma;
  uint64_t frame, drawn;
} canvas_blur;

typedef struct shapes shapes;

// whose pointer a play shows: lazer's own for argon and triangles, or the
// images of a legacy skin.
typedef enum : uint8_t {
  CANVAS_CURSOR_ARGON,
  CANVAS_CURSOR_TRIANGLES,
  CANVAS_CURSOR_LEGACY,
} canvas_cursor_kind;

typedef struct {
  civue_gfx *gfx;
  // the fonts and the icons of lazer.
  bitmaps *bitmaps;
  // the shapes of <shapes.h> kept in the atlas.
  struct shapes *shapes;
  civue_draw_list list;
  // id<MTLDevice> and the id<MTLCommandQueue> frames are committed to.
  void *device, *queue;
  uint32_t width, height;
  // the pixels of the surface a point is.
  float density;

  // the image behind the screens, and the one it took the place of.
  canvas_image backdrop, previous;
  // lazer's pointer of a play for the skin in use: argon's, triangles' or
  // the images of a legacy skin, its cursor and the middle over it, with the
  // pixels of each a pixel of the skin is. a legacy one is about its middle
  // or its top left, and may turn. any may grow on a press.
  canvas_cursor_kind cursor_kind;
  const canvas_image *cursor, *cursor_middle;
  float cursor_density, cursor_middle_density;
  bool cursor_centred, cursor_spins, cursor_expands;
  // the pointer lazer has on its screens, and the light a press puts on
  // it.
  canvas_image pointer, pointer_light;

  // what blurs, the images blurred, one for each of two that fade into
  // one another, and the frames drawn so far.
  void *blurs;
  canvas_blur blurred[2];
  uint64_t frame;

  // how far each atlas was filled by the frame after it last started over,
  // and whether that frame is the one being drawn.
  uint32_t fresh[2];
  bool restarted[2];
  // the atlas of masks had no room for a shape of the frame.
  bool full;
} canvas;

static constexpr civue_color CANVAS_WHITE = {1, 1, 1, 1};

// a canvas drawing on `device` with command buffers of `queue`, or of the
// renderer's own when nullptr.
canvas *canvas_new(void *device, void *queue);
void canvas_free(canvas *c);
void canvas_resize(canvas *c, uint32_t width, uint32_t height);

// an image from a file or from `width` by `height` pixels of rgba, to be
// freed. one that cannot be read has no texture.
canvas_image canvas_image_load(canvas *c, const char *path);
// a picture of osu-resources built into aoku, by its name there.
canvas_image canvas_image_built(canvas *c, const char *name);

// one of them that is seldom shown, read when it first is.
typedef struct {
  const char *name;
  canvas_image image;
  bool read;
} canvas_spare;

// its picture, nullptr when there is none or it cannot be read.
const canvas_image *canvas_spare_image(canvas *c, canvas_spare *s);
canvas_image canvas_image_of(canvas *c, const uint8_t *rgba, uint32_t width,
                             uint32_t height);
// the same without what is empty around it: a skin has pictures as large
// as the screen for a thing in their middle. it is as large as it was, and
// drawn by canvas_image_put alone.
canvas_image canvas_image_cut(canvas *c, const uint8_t *rgba, uint32_t width,
                              uint32_t height);
// the part `uv` of an image over `r`, each of its pixels times `tint` as
// civue_dl_image_tinted has it.
void canvas_image_put(canvas *c, const canvas_image *image, civue_rect r,
                      const float uv[4], const float tint[4]);
void canvas_image_free(canvas *c, canvas_image *image);
// a light of one color, added to what is under it where an image is laid
// over it. its four pixels are the color at the top left and nothing else:
// CANVAS_LIGHT_FLAT is the color all over, the two others fade it away.
canvas_image canvas_light(canvas *c, uint32_t rgb);
// the same of a whole picture, premultiplied rgba8.
canvas_image canvas_light_of(canvas *c, const uint8_t *rgba, uint32_t width,
                             uint32_t height);
// the same of a picture of osu-resources, in the color `rgb`.
canvas_image canvas_light_built(canvas *c, const char *name, uint32_t rgb);

static const float CANVAS_LIGHT_FLAT[4] = {0.25f, 0.25f, 0.25f, 0.25f};
static const float CANVAS_LIGHT_RIGHT[4] = {0.25f, 0.25f, 0.75f, 0.25f};
static const float CANVAS_LIGHT_LEFT[4] = {0.75f, 0.25f, 0.25f, 0.25f};
// the image behind the screens from now on, none when nullptr. the one
// before it is kept until the next, for one to fade into the other.
void canvas_load_backdrop(canvas *c, const char *path);
void canvas_set_backdrop(canvas *c, canvas_image image);

// starts the list of a frame over.
void canvas_clear(canvas *c);
// lazer's additive blending for what was pushed since `first`: with no
// alpha left, a premultiplied colour only adds its light.
void canvas_added_since(canvas *c, uint32_t first);
// draws the list over `target`, id<MTLTexture>, in `commands`,
// id<MTLCommandBuffer>.
void canvas_encode(canvas *c, void *commands, void *target);
// draws it into a png instead, without a window.
bool canvas_shot(canvas *c, const char *path);

// the backdrop covering the surface, `light` of its light kept, grown by
// `zoom` and moved by `dx` and `dy` pixels.
void canvas_backdrop(canvas *c, float light, float zoom, float dx, float dy);
// any image the same way.
void canvas_cover(canvas *c, const canvas_image *image, float light, float zoom,
                  float dx, float dy);
// the same blurred by a gaussian of `sigma` pixels of the surface, as
// lazer's Background.BlurTo does. the blur is kept until `sigma` changes.
void canvas_cover_blurred(canvas *c, const canvas_image *image, float light,
                          float zoom, float dx, float dy, float sigma);
// what was pushed since `first` drawn `k` times as large about `p`, as
// lazer scales a drawable about its origin, and faded to `alpha` of it.
void canvas_scale_since(canvas *c, uint32_t first, aoku_vec2 p, float k);
void canvas_fade_since(canvas *c, uint32_t first, float alpha);
// text with its middle at `at`. `anchor` is where of its width `at` is: 0
// its left, 0.5 its middle, 1 its right. returns its width.
float canvas_label(canvas *c, const char *text, aoku_vec2 at, float size,
                   float weight, civue_color color, float anchor);
// the same with every digit as wide as the others, as lazer writes its
// clock, and `spacing` pixels between two characters.
float canvas_label_fixed(canvas *c, const char *text, aoku_vec2 at, float size,
                         float weight, civue_color color, float anchor,
                         float spacing);
// how wide canvas_label would write it.
float canvas_measure(canvas *c, const char *text, float size, float weight);
// the same, in italics. lazer's font has none and is written upright.
float canvas_label_italic(canvas *c, const char *text, aoku_vec2 at, float size,
                          float weight, civue_color color, float anchor);
// the same, laid out at `size` and shown `scale` times as large. a size
// that moves is to move through `scale`: every size laid out leaves its
// glyphs in the atlas, which starts over once full.
float canvas_label_scaled(canvas *c, const char *text, aoku_vec2 at, float size,
                          float scale, float weight, civue_color color,
                          float anchor);
// text in any face of lazer, the middle of its line at `at`. returns its
// width, and draws nothing when `color` is clear.
float canvas_text(canvas *c, const char *text, aoku_vec2 at, canvas_style style,
                  civue_color color);
// what the glyphs of `text` cover as canvas_text would write it, nothing
// when it has none.
[[gnu::pure]] civue_rect canvas_ink(canvas *c, const char *text, aoku_vec2 at,
                                    canvas_style style);
// a picture of osu-resources drawn as an icon numbered `id`, from
// ICON_COUNT on. false when it cannot be read.
bool canvas_icon_load(canvas *c, uint32_t id, const char *name);
// an icon fitted in a square of `size` pixels with its middle at `at`.
void canvas_icon(canvas *c, canvas_icon_kind icon, aoku_vec2 at, float size,
                 civue_color color);
// the same, shown `scale` times as large.
void canvas_icon_scaled(canvas *c, canvas_icon_kind icon, aoku_vec2 at,
                        float size, float scale, civue_color color);
// an icon over `r`, squeezed when it is not a square.
void canvas_icon_in(canvas *c, canvas_icon_kind icon, civue_rect r,
                    civue_color color);
// the picture of an icon in white, for one smooth however it is turned or
// grown as lazer's are, which the caller frees. none without one.
canvas_image canvas_icon_image(canvas *c, canvas_icon_kind icon);
// lazer's OsuCursor of the skin at `at`, a unit of the playfield `k` pixels
// and the pointer `scale` times as big as it is made. what a press grows of
// it is `grown` times that, a legacy cursor is turned `turn` radians, and
// each of its pixels is times `tint`, as lazer colours a drawable.
void canvas_play_cursor(canvas *c, aoku_vec2 at, float k, float scale,
                        float grown, float turn, civue_color tint);
// how far lazer's pointer of a play turned in the `since` milliseconds it was
// there, in radians: the cursor of a legacy skin goes round in 10 seconds.
[[gnu::pure]] float canvas_cursor_turn(const canvas *c, double since);
// a press of lazer's OsuCursorContainer at `time` grows what it grows of the
// pointer as the skin has it, and `grown` shrinks back once nothing is held.
void canvas_cursor_expand(const canvas *c, tween *grown, double time);
void canvas_cursor_contract(const canvas *c, tween *grown, double time);
// what was pushed since `first` turned by `angle` radians about `p`, as
// lazer rotates a drawable about its origin. what is turned already turns
// further, and the clips turn with it.
void canvas_turn_since(canvas *c, uint32_t first, aoku_vec2 p, float angle);
// the pointer of lazer's screens with its tip at `at`, `unit` pixels to one
// of lazer's, `scale` times as large and turned by `turn` radians about its
// tip. `alpha` of it is there, and `light` of the light of a press.
void canvas_pointer(canvas *c, aoku_vec2 at, float unit, float scale,
                    float turn, float alpha, float light);

static inline float clampf(float x, float lo, float hi) {
  return x < lo ? lo : x > hi ? hi : x;
}

static inline civue_color rgb(uint32_t hex, float alpha) {
  return (civue_color){((hex >> 16) & 255) / 255.0f,
                       ((hex >> 8) & 255) / 255.0f, (hex & 255) / 255.0f,
                       alpha};
}

static inline civue_color fade(civue_color c, float alpha) {
  c.a *= alpha;
  return c;
}

static inline civue_color darken(civue_color c, float by) {
  return (civue_color){c.r * by, c.g * by, c.b * by, c.a};
}

// a disc of `radius` at `at`, with a border inside it.
static inline void disc(civue_draw_list *d, aoku_vec2 at, float radius,
                        civue_color fill, civue_color border,
                        float border_width) {
  civue_dl_rect(
    d, (civue_rect){at.x - radius, at.y - radius, at.x + radius, at.y + radius},
    (float[4]){radius, radius, radius, radius}, fill, border, border_width);
}

static inline void ring(civue_draw_list *d, aoku_vec2 at, float radius,
                        civue_color color, float width) {
  disc(d, at, radius, (civue_color){}, color, width);
}

#endif

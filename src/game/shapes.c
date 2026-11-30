#include "shapes.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static constexpr uint32_t KEPT_MOST = 2048;
// where a piece is among the kept ones is found by what it is of.
static constexpr uint32_t FOUND_ROOM = 8192;
// a piece higher than a band and a half is kept in bands this high: a
// shelf of the atlas is as high as what it holds, and one piece as high as
// a wedge would take a shelf to itself.
static constexpr uint32_t BAND = 64;
// how many texels a fade is long, and how many it is thick: the middle one
// is read, the two others keep what is next to it in the atlas out.
static constexpr uint32_t RAMP = 64;
static constexpr uint32_t RAMP_THICK = 3;
// samples a side of a pixel when coverage is worked out.
static constexpr uint32_t SAMPLES = 4;
// how wide a shape is taken to be when only one of its ends is worked out.
static constexpr float ENDLESS = 16384;

typedef enum : uint32_t {
  PIECE_SOLID,
  PIECE_FADE,
  PIECE_SHADOW,
  PIECE_HOLLOW,
  PIECE_BORDER,
  PIECE_RAMP_ACROSS,
  PIECE_RAMP_DOWN,
  PIECE_RAMP_LEAN,
  PIECE_TRIANGLE,
} piece_kind;

// what a piece is of: a shape `width` by `height` leaning by `shear` with
// corners of `radius`, from `x0` to `x1` of it and `reach` over and under.
typedef struct {
  piece_kind kind;
  float width, height, shear, radius, reach, x0, x1, from, to;
  // what a ramp along a lean adds to a straight one, times how far along
  // it is and how far from its end.
  float bend;
  // the rows of it a band holds, from `first`, all of them when none.
  int32_t first;
  uint32_t rows;
} piece;

typedef struct {
  piece what;
  float uv[4];
  uint32_t w, h;
} kept_piece;

struct shapes {
  kept_piece kept[KEPT_MOST];
  // the place of each kept piece and one more, 0 for none.
  uint16_t found[FOUND_ROOM];
  uint32_t count;
  uint64_t generation;
};

static void forget(shapes *s) {
  s->count = 0;
  memset(s->found, 0, sizeof s->found);
}

static uint32_t hash_of(const piece *p) {
  const uint8_t *bytes = (const uint8_t *)p;
  uint32_t h = 2166136261u;

  for (size_t i = 0; i < sizeof *p; i++) {
    h = (h ^ bytes[i]) * 16777619u;
  }

  return h;
}

// how many rows a piece is worked out on.
static uint32_t rows_of(const piece *p) {
  if (p->kind == PIECE_RAMP_ACROSS) {
    return RAMP_THICK;
  }

  if (p->kind == PIECE_RAMP_DOWN) {
    return RAMP;
  }

  return (uint32_t)lroundf(p->height + 2 * p->reach);
}

// how far outside a box `w` by `h` with corners of `r` a point is, under 0
// inside it.
static float outside(float x, float y, float w, float h, float r) {
  float qx = fabsf(x - w / 2) - w / 2 + r;
  float qy = fabsf(y - h / 2) - h / 2 + r;

  return hypotf(fmaxf(qx, 0), fmaxf(qy, 0)) + fminf(fmaxf(qx, qy), 0) - r;
}

static float value(const piece *p, float x, float y) {
  if (p->kind == PIECE_TRIANGLE) {
    return y >= 0 && y <= p->height &&
           fabsf(x - p->width / 2) <= p->width / 2 * y / p->height;
  }

  // where the point is before the shape leans.
  float far = outside(x + p->shear * y, y, p->width, p->height, p->radius);

  switch (p->kind) {
    case PIECE_SOLID:
      return far <= 0;
    case PIECE_FADE:
      return far <= 0 ? p->from + (p->to - p->from) * y / p->height : 0;
    case PIECE_RAMP_LEAN: {
      float along = clampf((x + p->shear * y) / p->width, 0, 1);

      return far <= 0 ? p->from + (p->to - p->from) * along +
                          p->bend * along * (1 - along)
                      : 0;
    }
    case PIECE_BORDER:
      return far <= 0 && far > -p->from;
    case PIECE_SHADOW:
    case PIECE_HOLLOW: {
      if (far <= 0) {
        return p->kind == PIECE_SHADOW;
      }

      // lazer's edge effect: the square of what is left of its reach.
      float left = fmaxf(1 - far / p->reach, 0);

      return left * left;
    }
    default:
      return 0;
  }
}

// whether a pixel in the middle of which the shape is `x` and `y` in may
// be cut by an edge of it: within a pixel and a half of one, leaning or
// not.
static bool on_edge(const piece *p, float x, float y) {
  if (p->kind == PIECE_TRIANGLE) {
    return true;
  }

  float far = outside(x + p->shear * y, y, p->width, p->height, p->radius);

  return fabsf(far) < 1.5f ||
         (p->kind == PIECE_BORDER && fabsf(far + p->from) < 1.5f);
}

static const kept_piece *piece_of(canvas *c, const piece *p) {
  civue_atlas *atlas = civue_gfx_atlas(c->gfx);
  shapes *s = c->shapes;

  if (s->generation != atlas->generation) {
    forget(s);
    s->generation = atlas->generation;
  }

  uint32_t at = hash_of(p) % FOUND_ROOM;

  for (; s->found[at]; at = (at + 1) % FOUND_ROOM) {
    kept_piece *k = &s->kept[s->found[at] - 1];

    if (!memcmp(&k->what, p, sizeof *p)) {
      return k;
    }
  }

  bool ramp = p->kind == PIECE_RAMP_ACROSS || p->kind == PIECE_RAMP_DOWN;
  uint32_t w = p->kind == PIECE_RAMP_ACROSS ? RAMP
               : p->kind == PIECE_RAMP_DOWN ? RAMP_THICK
                                            : (uint32_t)lroundf(p->x1 - p->x0);
  uint32_t h = p->rows ? p->rows : rows_of(p);

  if (!w || !h || w > CIVUE_ATLAS_SIZE / 2 || h > CIVUE_ATLAS_SIZE / 2) {
    return nullptr;
  }

  uint8_t *pixels = malloc((size_t)w * h);

  if (!pixels) {
    return nullptr;
  }

  for (uint32_t j = 0; j < h; j++) {
    for (uint32_t i = 0; i < w; i++) {
      float sum = 0;
      // where the pixel is in the shape, from its top left.
      float px = p->x0 + (float)i;
      float py = (float)((int32_t)j + p->first) - p->reach;

      if (ramp) {
        uint32_t along = p->kind == PIECE_RAMP_ACROSS ? i : j;

        sum = 1 - (float)along / (float)(RAMP - 1);
      }
      else if (!on_edge(p, px + 0.5f, py + 0.5f)) {
        // far from an edge its middle says what all of it is.
        sum = value(p, px + 0.5f, py + 0.5f);
      }
      else {
        for (uint32_t k = 0; k < SAMPLES * SAMPLES; k++) {
          float x = px + ((float)(k % SAMPLES) + 0.5f) / SAMPLES;
          float y = py + ((float)(k / SAMPLES) + 0.5f) / SAMPLES;

          sum += value(p, x, y);
        }

        sum /= SAMPLES * SAMPLES;
      }

      pixels[(size_t)j * w + i] = (uint8_t)lroundf(clampf(sum, 0, 1) * 255);
    }
  }

  float uv[4];
  bool placed = civue_atlas_insert(atlas, w, h, pixels, uv);

  free(pixels);

  // a full atlas is left as it is: what the frame drew from it is still
  // to be shown. it starts over before the next one.
  if (!placed) {
    c->full = true;
    return nullptr;
  }

  if (s->count == KEPT_MOST) {
    forget(s);
    at = hash_of(p) % FOUND_ROOM;
  }

  kept_piece *k = &s->kept[s->count++];

  *k = (kept_piece){.what = *p, .w = w, .h = h};
  memcpy(k->uv, uv, sizeof uv);
  s->found[at] = (uint16_t)s->count;
  return k;
}

// a size worked out is of whole pixels and of a tenth of a pixel for what
// does not change how large it is.
static float tenth(float v) {
  return roundf(v * 10) / 10;
}

// draws a piece of a shape whose top is at `y`, `tall` times as high as it
// was worked out, from `x0` to `x1`: as wide as it is, or its middle
// column all along when `column`. a high one is drawn in bands, each with
// a row of the ones next to it, which meet on a pixel: two soft edges one
// over the other would let a line of what is under them through.
static void put_rows(canvas *c, const piece *p, float x0, float x1, float y,
                     float tall, bool column, civue_color color) {
  uint32_t h = rows_of(p);
  float top = y - p->reach * tall;

  for (uint32_t b0 = 0; b0 < h;) {
    uint32_t b1 = h - b0 <= BAND + BAND / 2 ? h : b0 + BAND;
    piece band = *p;

    if (b0 || b1 < h) {
      band.first = (int32_t)b0 - 1;
      band.rows = b1 - b0 + 2;

      // a band holds the columns the shape is in along its rows only:
      // the rest of a leaning one is empty.
      if (!column) {
        float ya = fmaxf((float)band.first - p->reach, 0);
        float yb =
          fminf((float)(band.first + (int32_t)band.rows) - p->reach, p->height);

        band.x0 = fmaxf(p->x0, floorf(-p->shear * yb - p->reach) - 2);
        band.x1 = fminf(p->x1, ceilf(p->width - p->shear * ya + p->reach) + 2);

        if (band.x1 <= band.x0) {
          b0 = b1;
          continue;
        }
      }
    }

    const kept_piece *k = piece_of(c, &band);
    float y0 = b0 ? roundf(top + (float)b0 * tall) : top;
    float y1 = b1 < h ? roundf(top + (float)b1 * tall) : top + (float)h * tall;

    b0 = b1;

    if (!k || y1 <= y0) {
      continue;
    }

    float du = (k->uv[2] - k->uv[0]) / (float)k->w;
    float dv = (k->uv[3] - k->uv[1]) / (float)k->h;
    float middle = k->uv[0] + du * 1.5f;
    float uv[4] = {
      column ? middle : k->uv[0],
      k->uv[1] + dv * ((y0 - top) / tall - (float)band.first),
      column ? middle : k->uv[2],
      k->uv[1] + dv * ((y1 - top) / tall - (float)band.first),
    };

    // what a band left out is not drawn either.
    float left = column ? x0 : x0 + band.x0 - p->x0;
    float right = column ? x1 : x0 + band.x1 - p->x0;

    civue_dl_mask(&c->list, (civue_rect){left, y0, right, y1}, uv, color, 1);
  }
}

// draws a piece of a shape whose top left is at `x` and `y`.
static void put(canvas *c, const piece *p, float x, float y, float tall,
                civue_color color) {
  float x0 = x + p->x0;

  put_rows(c, p, x0, x0 + roundf(p->x1 - p->x0), y, tall, false, color);
}

// every tenth of a lean is a whole number of pixels after this many rows:
// what is that many rows down an edge is the same, moved sideways.
static constexpr int32_t PERIOD = 10;
// how high the shape is that a band is worked out of when only one of its
// ends matters, and how far down it a band of its middle is taken.
static constexpr int32_t LONG = 8000;
static constexpr int32_t DEEP = 2000;

static int32_t wrapped(int32_t v, int32_t by) {
  int32_t left = v % by;

  return left < 0 ? left + by : left;
}

// draws one end of a shape whose top left is at `x` and `y`, the columns
// of `p` from its x0 to its x1. a high one would fill the atlas kept
// whole, so only what is along its edge is kept, in bands: past it, inside
// the shape, every column is the same, and the last one is drawn all
// along. the top and the bottom hold the corners. between them the edge is
// straight, and its bands are the same for every shape, whatever its
// height: the one worked out is of a shape long enough to have no end.
static void put_end(canvas *c, const piece *p, float x, float y, float tall,
                    civue_color color) {
  uint32_t h = rows_of(p);
  int32_t reach = (int32_t)p->reach;
  uint32_t edge = (uint32_t)ceilf(p->radius + 2 * p->reach) + 4;

  if (h <= BAND + BAND / 2 || h < 2 * edge + 2) {
    put(c, p, x, y, tall, color);
    return;
  }

  // a fade is of its own height all along.
  bool shared = p->kind != PIECE_FADE &&
                fabsf(p->shear * PERIOD - roundf(p->shear * PERIOD)) < 1e-3f;
  bool right = p->x1 > ENDLESS / 2;
  float corner = right ? ENDLESS : 0;
  float border = p->kind == PIECE_BORDER ? p->from : 0;
  float top = y - p->reach * tall;

  for (uint32_t b0 = 0; b0 < h;) {
    uint32_t b1 = !b0                    ? edge
                  : b0 >= h - edge       ? h
                  : b0 + BAND < h - edge ? b0 + BAND
                                         : h - edge;
    bool middle = b0 && b1 < h;
    // the rows it holds, one more where another band is next to it.
    int32_t first = (int32_t)b0 - (b0 ? 1 : 0);
    piece band = *p;
    // how far up and aside the shape it is worked out of is.
    int32_t down = 0;

    band.first = first;
    band.rows = b1 - b0 + (b0 ? 1 : 0) + (b1 < h ? 1 : 0);

    if (shared && middle) {
      int32_t row = first - reach;

      down = row - (DEEP + wrapped(row, PERIOD));
      band.height = LONG;
      band.radius = 0;
      band.rows = BAND + 2;
    }
    else if (shared && !b0) {
      band.height = LONG;
    }
    else if (shared) {
      int32_t height = (int32_t)p->height;

      band.height = (float)(LONG + wrapped(height, PERIOD));
      down = height - (int32_t)band.height;
    }

    float aside = roundf(p->shear * (float)down);

    band.first = first - down;

    // the columns its edge crosses, and one inside the shape.
    float inner = fmaxf(middle ? 0 : p->radius, border);
    float ya = fmaxf((float)(band.first - reach), 0);
    float yb =
      fminf((float)(band.first + (int32_t)band.rows - reach), band.height);
    float lo = corner - band.shear * yb - p->reach - 2 - (right ? inner : 0);
    float hi = corner - band.shear * ya + p->reach + 2 + (right ? 0 : inner);

    band.x0 = floorf(lo) - (right ? 1 : 0);
    band.x1 = ceilf(hi) + (right ? 0 : 1);

    const kept_piece *k = piece_of(c, &band);
    float y0 = b0 ? roundf(top + (float)b0 * tall) : top;
    float y1 = b1 < h ? roundf(top + (float)b1 * tall) : top + (float)h * tall;

    b0 = b1;

    if (!k || y1 <= y0) {
      continue;
    }

    // where its columns are in the end, and what of them is in it.
    float from = band.x0 - aside;
    float to = band.x1 - aside;
    float a = fmaxf(from, p->x0);
    float b = fminf(to, p->x1);
    float du = (k->uv[2] - k->uv[0]) / (float)k->w;
    float dv = (k->uv[3] - k->uv[1]) / (float)k->h;
    float v0 = k->uv[1] + dv * ((y0 - top) / tall - (float)first);
    float v1 = k->uv[1] + dv * ((y1 - top) / tall - (float)first);

    if (b > a) {
      float uv[4] = {k->uv[0] + du * (a - from), v0, k->uv[0] + du * (b - from),
                     v1};

      civue_dl_mask(&c->list, (civue_rect){x + a, y0, x + b, y1}, uv, color, 1);
    }

    // the column inside the shape, all along what is left of the end.
    float inside = k->uv[0] + du * (right ? 0.5f : (float)k->w - 0.5f);
    float s0 = right ? p->x0 : fmaxf(to, p->x0);
    float s1 = right ? fminf(from, p->x1) : p->x1;

    if (s1 > s0) {
      float uv[4] = {inside, v0, inside, v1};

      civue_dl_mask(&c->list, (civue_rect){x + s0, y0, x + s1, y1}, uv, color,
                    1);
    }
  }
}

// the ends of a shape and how much of `r` they leave between them: what
// the caller fills. returns false when the shape is drawn whole instead.
static bool ends_of(canvas *c, piece p, civue_rect r, uint8_t ends,
                    civue_color color, civue_rect *between) {
  // the ends meet the middle on a pixel: two soft edges side by side would
  // let a line of what is under them through.
  r.x0 = roundf((float)r.x0);
  r.x1 = roundf((float)r.x1);

  float w = (float)(r.x1 - r.x0);
  float h = (float)(r.y1 - r.y0);

  if (w <= 0 || h <= 0 || color.a <= 0) {
    return false;
  }

  p.height = fmaxf(roundf(h), 1);
  p.shear = tenth(p.shear);
  p.radius = fminf(tenth(p.radius), p.height / 2);
  p.reach = ceilf(p.reach);

  float tall = h / p.height;
  float lean = p.shear * p.height;
  // how wide an end is: its lean, its corner, and a pixel each side.
  float end = ceilf(lean + p.radius + 2 * p.reach) + 2;
  float left = ends & SHAPE_LEFT ? end : 0;
  float right = ends & SHAPE_RIGHT ? end : 0;

  // too narrow for two ends: all of it at once.
  if (left + right > w + lean || !ends) {
    if (!ends) {
      p.shear = 0;
      p.radius = 0;
      lean = 0;
    }

    p.width = roundf(w);
    p.x0 = -ceilf(lean + p.reach) - 1;
    p.x1 = p.width + ceilf(p.reach) + 1;
    put(c, &p, (float)r.x0, (float)r.y0, tall, color);
    return false;
  }

  p.width = ENDLESS;
  *between = r;

  if (ends & SHAPE_LEFT) {
    p.x0 = -ceilf(lean + p.reach) - 1;
    p.x1 = p.x0 + end;
    put_end(c, &p, (float)r.x0, (float)r.y0, tall, color);
    between->x0 = r.x0 + p.x1;
  }

  if (ends & SHAPE_RIGHT) {
    p.x1 = ENDLESS + ceilf(p.reach) + 1;
    p.x0 = p.x1 - end;
    put_end(c, &p, (float)r.x1 - ENDLESS, (float)r.y0, tall, color);
    between->x1 = r.x1 - ENDLESS + p.x0;
  }

  return between->x1 > between->x0;
}

void shape_lean(canvas *c, civue_rect r, float shear, float radius,
                uint8_t ends, civue_color color) {
  civue_rect between;

  if (ends_of(c, (piece){.kind = PIECE_SOLID, .shear = shear, .radius = radius},
              r, ends, color, &between)) {
    civue_dl_fill(&c->list, between, 0, color);
  }
}

void shape_lean_cut(canvas *c, civue_rect r, float shear, float radius,
                    uint8_t round, civue_color color) {
  civue_rect between, middle;

  if (!ends_of(c,
               (piece){.kind = PIECE_SOLID, .shear = shear, .radius = radius},
               r, round, color, &between)) {
    return;
  }

  if (ends_of(c, (piece){.kind = PIECE_SOLID, .shear = shear}, between,
              SHAPE_BOTH & ~round, color, &middle)) {
    civue_dl_fill(&c->list, middle, 0, color);
  }
}

void shape_lean_fade(canvas *c, civue_rect r, float shear, float radius,
                     uint8_t ends, civue_color color, float from, float to) {
  float most = fmaxf(from, to);
  civue_rect between;

  if (most <= 0) {
    return;
  }

  piece p = {.kind = PIECE_FADE,
             .shear = shear,
             .radius = radius,
             .from = roundf(from / most * 100) / 100,
             .to = roundf(to / most * 100) / 100};

  if (ends_of(c, p, r, ends, fade(color, most), &between)) {
    shape_fade(c, between, color, from, to, true);
  }
}

// where a ramp is along it.
static float ramp_at(float from, float to, float bend, float along) {
  return from + (to - from) * along + bend * along * (1 - along);
}

void shape_lean_ramp(canvas *c, civue_rect r, float shear, float radius,
                     civue_color color, float from, float to, float bend,
                     float band) {
  // most at its ends, or where it bows the most.
  float peak = bend != 0 ? clampf(0.5f + (to - from) / (2 * bend), 0, 1) : 0;
  float most = fmaxf(fmaxf(from, to), ramp_at(from, to, bend, peak));

  r.x0 = roundf((float)r.x0);
  r.x1 = roundf((float)r.x1);

  float w = (float)(r.x1 - r.x0);
  float h = (float)(r.y1 - r.y0);

  if (most <= 0 || color.a <= 0 || w <= 0 || h <= 0) {
    return;
  }

  piece p = {.kind = PIECE_RAMP_LEAN,
             .width = w,
             .height = fmaxf(roundf(h), 1),
             .shear = tenth(shear),
             .from = roundf(from / most * 100) / 100,
             .to = roundf(to / most * 100) / 100,
             .bend = roundf(bend / most * 100) / 100};

  p.radius = fminf(tenth(radius), p.height / 2);

  float tall = h / p.height;
  float lean = p.shear * p.height;
  float end = ceilf(lean + p.radius) + 2;
  civue_color tint = fade(color, most);

  p.x0 = -ceilf(lean) - 1;

  // too narrow for two ends: all of it at once.
  if (2 * end > w + lean) {
    p.x1 = w + 1;
    put(c, &p, (float)r.x0, (float)r.y0, tall, tint);
    return;
  }

  // its ends know where they are along it, the ramp is in them.
  p.x1 = p.x0 + end;
  put(c, &p, (float)r.x0, (float)r.y0, tall, tint);

  float m0 = (float)r.x0 + p.x1;

  p.x1 = w + 1;
  p.x0 = p.x1 - end;
  put(c, &p, (float)r.x0, (float)r.y0, tall, tint);

  float m1 = (float)r.x0 + p.x0;
  uint32_t n = (uint32_t)fmaxf(roundf(h / fmaxf(band, 1)), 1);
  // one that bows is straight enough in eighths.
  uint32_t parts = p.bend != 0 ? 8 : 1;

  // between them every row is inside it, and straight: bands of the ramp
  // where they are along it at their middle, meeting on whole pixels.
  for (uint32_t k = 0; k < n; k++) {
    float y0 = k ? roundf((float)r.y0 + h * (float)k / (float)n) : (float)r.y0;
    float y1 = k + 1 < n ? roundf((float)r.y0 + h * (float)(k + 1) / (float)n)
                         : (float)r.y1;
    float mid = ((y0 + y1) / 2 - (float)r.y0) / tall;

    if (y1 <= y0) {
      continue;
    }

    for (uint32_t j = 0; j < parts; j++) {
      float x0 = j ? roundf(lerp(m0, m1, (float)j / (float)parts)) : m0;
      float x1 = j + 1 < parts
                   ? roundf(lerp(m0, m1, (float)(j + 1) / (float)parts))
                   : m1;
      float a = (x0 - (float)r.x0 + p.shear * mid) / w;
      float b = (x1 - (float)r.x0 + p.shear * mid) / w;

      if (x1 > x0) {
        shape_fade(c, (civue_rect){x0, y0, x1, y1}, tint,
                   ramp_at(p.from, p.to, p.bend, a),
                   ramp_at(p.from, p.to, p.bend, b), false);
      }
    }
  }
}

void shape_lean_border(canvas *c, civue_rect r, float shear, float radius,
                       float width, civue_color color) {
  piece p = {.kind = PIECE_BORDER,
             .shear = shear,
             .radius = radius,
             .from = tenth(width)};
  civue_rect between;

  if (width <= 0 || !ends_of(c, p, r, SHAPE_BOTH, color, &between)) {
    return;
  }

  // between its ends only its top and its bottom are there.
  civue_dl_fill(&c->list,
                (civue_rect){between.x0, r.y0, between.x1, r.y0 + width}, 0,
                color);
  civue_dl_fill(&c->list,
                (civue_rect){between.x0, r.y1 - width, between.x1, r.y1}, 0,
                color);
}

void shape_shadow(canvas *c, civue_rect r, float shear, float radius,
                  float reach, bool hollow, civue_color color) {
  piece p = {.kind = hollow ? PIECE_HOLLOW : PIECE_SHADOW,
             .shear = shear,
             .radius = radius,
             .reach = reach};
  civue_rect between;

  if (reach <= 0 || !ends_of(c, p, r, SHAPE_BOTH, color, &between)) {
    return;
  }

  // between its ends it is the same all along: one column of it, widened.
  p.height = fmaxf(roundf((float)(r.y1 - r.y0)), 1);
  p.shear = 0;
  p.radius = 0;
  p.reach = ceilf(reach);
  p.width = ENDLESS;
  p.x0 = ENDLESS / 2;
  p.x1 = p.x0 + RAMP_THICK;

  put_rows(c, &p, (float)between.x0, (float)between.x1, (float)r.y0,
           (float)(r.y1 - r.y0) / p.height, true, color);
}

void shape_fade(canvas *c, civue_rect r, civue_color color, float from,
                float to, bool down) {
  float most = fmaxf(from, to);

  if (most <= 0 || color.a <= 0 || r.x1 <= r.x0 || r.y1 <= r.y0) {
    return;
  }

  if (from == to) {
    civue_dl_fill(&c->list, r, 0, fade(color, most));
    return;
  }

  piece p = {.kind = down ? PIECE_RAMP_DOWN : PIECE_RAMP_ACROSS};
  const kept_piece *k = piece_of(c, &p);

  if (!k) {
    return;
  }

  // along the ramp, where it is as much there as each end asks.
  float u = k->uv[0], v = k->uv[1];
  float du = (k->uv[2] - k->uv[0]) / (float)k->w;
  float dv = (k->uv[3] - k->uv[1]) / (float)k->h;
  float first = 0.5f + (1 - from / most) * (RAMP - 1);
  float last = 0.5f + (1 - to / most) * (RAMP - 1);
  float uv[4];

  if (down) {
    uv[0] = uv[2] = u + du * 1.5f;
    uv[1] = v + dv * first;
    uv[3] = v + dv * last;
  }
  else {
    uv[1] = uv[3] = v + dv * 1.5f;
    uv[0] = u + du * first;
    uv[2] = u + du * last;
  }

  civue_dl_mask(&c->list, r, uv, fade(color, most), 1);
}

void shape_blend(canvas *c, civue_rect r, civue_color first, civue_color last,
                 bool down) {
  civue_dl_fill(&c->list, r, 0, last);
  shape_fade(c, r, first, 1, 0, down);
}

shapes *shapes_new(void) {
  return calloc(1, sizeof(shapes));
}

// one size of it is kept, a texel around it left empty, and drawn as large
// as it is asked.
void shape_triangle(canvas *c, civue_rect r, civue_color color) {
  static constexpr float WIDE = 128;
  static constexpr float HIGH = 111;
  piece p = {.kind = PIECE_TRIANGLE,
             .width = WIDE,
             .height = HIGH,
             .reach = 1,
             .x0 = -1,
             .x1 = WIDE + 1};
  const kept_piece *k = piece_of(c, &p);

  if (!k) {
    return;
  }

  float sx = (float)(r.x1 - r.x0) / WIDE, sy = (float)(r.y1 - r.y0) / HIGH;

  civue_dl_mask(&c->list,
                (civue_rect){r.x0 - sx, r.y0 - sy, r.x1 + sx, r.y1 + sy}, k->uv,
                color, 1);
}

void shapes_free(shapes *s) {
  free(s);
}

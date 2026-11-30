#include "intro.h"

#include "archive.h"
#include "gpu.h"
#include "menu.h"
#include "resources.h"
#include "risers.h"
#include "spectrum.h"

#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// sizes are in the units of lazer, the screen being 1024 by 768 of them
// at least.
static constexpr float SCREEN_WIDTH = 1024;
static constexpr float SCREEN_HEIGHT = 768;

// lazer's LoadingSpinner with its box, in the corner of its Loader.
static constexpr float SPINNER = 60;
static constexpr float SPINNER_MARGIN = 40;
static constexpr double SPINNER_IN = 500;
static constexpr double SPIN = 3150;
static constexpr double SPINNER_BEAT = 1000;
// its TrianglesV2: twice as many as lazer's, rising at 0.8 of its speed.
static constexpr float RISE_RATIO = 2;
static constexpr float RISE = 0.8f;

// lazer's IntroTriangles.
static constexpr double TEXT_1 = 200;
static constexpr double TEXT_2 = 400;
static constexpr double TEXT_3 = 700;
static constexpr double TEXT_4 = 900;
static constexpr double GLITCH = 1060;
static constexpr double GLITCH_EVERY = 22;
static constexpr double GLITCH_FADE = 120;
static constexpr double RULESETS_1 = 1450;
static constexpr double RULESETS_2 = 1650;
static constexpr double RULESETS_3 = 1850;
static constexpr double LOGO_1 = 2080;
static constexpr double LOGO_LENGTH = 920;
static constexpr double LOGO_2 = LOGO_1 + LOGO_LENGTH;
static constexpr double FLASH = 1000;
static constexpr float LAZER = 960;
static constexpr uint32_t GLITCHES = 8;
// the pictures of its LazerLogo, 1295 pixels wide: the radius of their
// ring, how wide the lines of their letters are, and how far from the
// middle what is in the ring is taken out for aoku's name.
static constexpr float PICTURE = 1295;
static constexpr float PICTURE_RING = 643.5f;
static constexpr float PICTURE_LINE = 5.25f;
static constexpr float PICTURE_WORD = 540;

// the IntroSequence of lazer's logo, which IntroCircles plays.
static constexpr double CIRCLES = 3150;
static constexpr double CIRCLES_GONE = CIRCLES + 200;
static constexpr float CIRCLES_LOGO = 460;

// lazer's IntroWelcome, and the LogoVisualisation in it.
static constexpr double WELCOME = 2142;
static constexpr float WELCOME_SIZE = 480;
static constexpr uint32_t BARS = 200;
static constexpr uint32_t ROUNDS = 5;
static constexpr float BAR_LENGTH = 600;
static constexpr double BARS_EVERY = 50;

static constexpr civue_color WHITE = CANVAS_WHITE;
static constexpr civue_color BLACK = {0, 0, 0, 1};

// the .osz of each intro in osu-resources, and its pictures.
static const char *const TRACKS[] = {
  [INTRO_CIRCLES] = "Tracks/circles.osz",
  [INTRO_WELCOME] = "Tracks/welcome.osz",
  [INTRO_TRIANGLES] = "Tracks/triangles.osz",
};

static const char *const PICTURES[][2] = {
  [INTRO_WELCOME] = {"Textures/Intro/Welcome/welcome_text.png"},
  [INTRO_TRIANGLES] = {"Textures/Intro/Triangles/logo-highlight.png",
                       "Textures/Intro/Triangles/logo-background.png"},
};

// a triangle of the glitch, the `index`th to come: its picture, and the
// pixel it is laid at.
typedef struct {
  uint32_t index;
  canvas_image image;
  float x, y;
} glitch;

struct intro {
  canvas *c;
  intro_kind kind;

  // what is read on a thread of its own, `read` once it is all there: the
  // pictures, their pixels until they are on the gpu, the beatmap and the
  // file of its song.
  pthread_t reader;
  bool apart, uploaded;
  _Atomic bool read;
  uint8_t *pixels[2];
  uint32_t widths[2], heights[2];
  canvas_image pictures[2];
  aoku_beatmap map;
  bool has_map;
  uint8_t *song;
  size_t song_size;
  // aoku's name as the menu's logo has it, rendered for the pictures.
  menu_name name;
  uint8_t *name_cover;
  uint32_t name_width, name_height;
  // the piano of the welcome, which its bars hear, and their color.
  spectrum *piano;
  canvas_image blue;

  // the spinner: how much of it there is in two steps, how large it is and
  // how far it turned in degrees, the beat it turned on, and since when it
  // spins.
  tween alpha[2], scale, turn;
  canvas_image notch;
  float target;
  int64_t beat;
  bool beating;
  double spun;
  risers triangles;

  // the glitches there are and the next to come.
  glitch glitches[GLITCHES];
  uint32_t nglitches, next_glitch;

  // the bars of the welcome, the notes they are at and when they last went
  // down and heard the piano.
  float bars[BARS];
  uint32_t bars_turn;
  double bars_drawn, bars_heard;
};

static float random01(void) {
  return (float)(arc4random() >> 8) / 16777216.0f;
}

static float clamp01(double t) {
  return (float)(t < 0 ? 0 : t > 1 ? 1 : t);
}

// `kind` eased `t` of the way through what takes `length` from `start`.
static float along(ease kind, double at, double start, double length) {
  return eased(kind, clamp01((at - start) / length));
}

/* ========================================================================== */
/* the name.                                                                  */
/* ========================================================================== */

// a line around what the name covers or around a hole in it, the covered
// side on its left, and what it is in.
typedef struct {
  aoku_vec2 *at;
  uint32_t count;
  bool hole, holds;
  aoku_vec2 low, high;
} outline;

enum {
  TOP,
  RIGHT,
  BOTTOM,
  LEFT
};

// the edges of a square of four pixels a line crosses, from and to, by
// which of its corners are covered: its top left, top right, bottom right
// and bottom left, a bit each.
typedef struct {
  uint8_t count;
  uint8_t edges[4];
} crossing;

static const crossing CROSSINGS[16] = {
  [1] = {1, {LEFT, TOP}},
  [2] = {1, {TOP, RIGHT}},
  [3] = {1, {LEFT, RIGHT}},
  [4] = {1, {RIGHT, BOTTOM}},
  [5] = {2, {LEFT, TOP, RIGHT, BOTTOM}},
  [6] = {1, {TOP, BOTTOM}},
  [7] = {1, {LEFT, BOTTOM}},
  [8] = {1, {BOTTOM, LEFT}},
  [9] = {1, {BOTTOM, TOP}},
  [10] = {2, {TOP, RIGHT, BOTTOM, LEFT}},
  [11] = {1, {BOTTOM, RIGHT}},
  [12] = {1, {RIGHT, LEFT}},
  [13] = {1, {RIGHT, TOP}},
  [14] = {1, {TOP, LEFT}},
};

// two covered corners facing each other, when what is between them is
// covered too.
static const crossing JOINED[16] = {
  [5] = {2, {RIGHT, TOP, LEFT, BOTTOM}},
  [10] = {2, {TOP, LEFT, BOTTOM, RIGHT}},
};

static constexpr float HALF_COVERED = 127.5f;

// the edges of the pixels: those along a row first, then those down.
static uint32_t edge_of(uint32_t w, uint32_t h, uint32_t x, uint32_t y,
                        uint8_t side) {
  switch (side) {
    case TOP:
      return y * w + x;
    case BOTTOM:
      return (y + 1) * w + x;
    case LEFT:
      return w * h + y * w + x;
    default:
      return w * h + y * w + x + 1;
  }
}

// where half of a pixel is covered along an edge, the middle of a pixel
// being half a pixel from its corner.
static aoku_vec2 crossing_at(const uint8_t *cover, uint32_t w, uint32_t h,
                             uint32_t edge) {
  bool down = edge >= w * h;
  uint32_t at = down ? edge - w * h : edge;
  float from = cover[at];
  float t = (HALF_COVERED - from) / ((float)cover[at + (down ? w : 1)] - from);
  float x = (float)(at % w) + 0.5f;
  float y = (float)(at / w) + 0.5f;

  return down ? (aoku_vec2){x, y + t} : (aoku_vec2){x + t, y};
}

// a piece of a line, crossing a square of four pixels.
typedef struct {
  uint32_t from, to;
} piece;

// the lines around what `cover` covers more than half of, its pixels
// `w` by `h`, by marching squares.
static uint32_t outlines_of(const uint8_t *cover, uint32_t w, uint32_t h,
                            outline **out) {
  piece *pieces = nullptr;
  uint32_t count = 0, room = 0, lines = 0;
  int32_t *starting = malloc((size_t)w * h * 2 * sizeof *starting);

  *out = nullptr;

  if (!starting || w < 2 || h < 2) {
    free(starting);
    return 0;
  }

  memset(starting, 0xff, (size_t)w * h * 2 * sizeof *starting);

  for (uint32_t y = 0; y + 1 < h; y++) {
    for (uint32_t x = 0; x + 1 < w; x++) {
      const uint8_t *row = &cover[(size_t)y * w + x];
      uint8_t corners[4] = {row[0], row[1], row[w + 1], row[w]};
      uint32_t kind = 0;
      float middle = 0;

      for (uint32_t c = 0; c < 4; c++) {
        kind |= (uint32_t)(corners[c] > HALF_COVERED) << c;
        middle += (float)corners[c] / 4;
      }

      const crossing *k = (kind == 5 || kind == 10) && middle > HALF_COVERED
                            ? &JOINED[kind]
                            : &CROSSINGS[kind];

      for (uint32_t p = 0; p < k->count; p++) {
        if (count == room) {
          uint32_t more = room ? room * 2 : 4096;
          piece *grown = realloc(pieces, more * sizeof *pieces);

          if (!grown) {
            free(pieces);
            free(starting);
            return 0;
          }

          pieces = grown;
          room = more;
        }

        pieces[count] = (piece){edge_of(w, h, x, y, k->edges[p * 2]),
                                edge_of(w, h, x, y, k->edges[p * 2 + 1])};
        starting[pieces[count].from] = (int32_t)count;
        count++;
      }
    }
  }

  bool *walked = calloc(count + 1, sizeof *walked);
  outline *made = calloc(count + 1, sizeof *made);

  for (uint32_t first = 0; walked && made && first < count; first++) {
    if (walked[first]) {
      continue;
    }

    outline o = {.at = malloc(count * sizeof *o.at)};
    int32_t at = (int32_t)first;

    if (!o.at) {
      break;
    }

    do {
      walked[at] = true;
      o.at[o.count++] = crossing_at(cover, w, h, pieces[at].from);
      at = starting[pieces[at].to];
    } while (at >= 0 && !walked[at]);

    // one that runs out of the picture is not around anything.
    if (at != (int32_t)first || o.count < 3) {
      free(o.at);
      continue;
    }

    aoku_vec2 *fit = realloc(o.at, o.count * sizeof *o.at);

    o.at = fit ? fit : o.at;
    made[lines++] = o;
  }

  if (!made) {
    lines = 0;
  }

  free(walked);
  free(pieces);
  free(starting);
  *out = made;
  return lines;
}

// when a pixel of a line `f` of the way around comes, out of 255, as in
// lazer's pictures: a line around from 5, or from 33 once its holes are
// drawn, to 237, its highlight ahead from 5 to 211. a hole is drawn from 4
// to 29 and never highlighted, as the hole of lazer's o.
static float when(const outline *o, float f, bool highlight) {
  if (o->hole) {
    return highlight ? 41 : 4 + 25 * f;
  }

  if (highlight) {
    return 5 + 206 * powf(f, 3.5f);
  }

  float from = o->holds ? 33 : 5;

  return from + (237 - from) * powf(f, 1.8f);
}

// the point of a line most toward `toward` from the middle of what it is in.
static uint32_t start_of(const outline *o, aoku_vec2 toward) {
  aoku_vec2 mid = {(o->low.x + o->high.x) / 2, (o->low.y + o->high.y) / 2};
  uint32_t best = 0;
  float most = -INFINITY;

  for (uint32_t p = 0; p < o->count; p++) {
    float along =
      (o->at[p].x - mid.x) * toward.x + (o->at[p].y - mid.y) * toward.y;

    if (along > most) {
      most = along;
      best = p;
    }
  }

  return best;
}

// lazer's logo writes its name, aoku's its own: lazer's letters are taken
// out of its pictures, and the lines around the letters of the menu's
// logo are drawn in their place, as wide as lazer's. each goes around from
// its top right, a hole from its bottom right the other way, as lazer's o.
static void write_name(intro *i) {
  uint32_t w = i->widths[0], h = i->heights[0];
  outline *lines = nullptr;
  uint32_t count =
    w == i->widths[1] && h == i->heights[1]
      ? outlines_of(i->name_cover, i->name_width, i->name_height, &lines)
      : 0;
  float k = (float)w / PICTURE;
  float line = PICTURE_LINE * k;
  float reach = line / 2 + 2;
  aoku_vec2 low = {INFINITY, INFINITY}, high = {-INFINITY, -INFINITY};

  for (uint32_t l = 0; l < count; l++) {
    outline *o = &lines[l];
    float area = 0;

    o->low = (aoku_vec2){INFINITY, INFINITY};
    o->high = (aoku_vec2){-INFINITY, -INFINITY};

    for (uint32_t p = 0; p < o->count; p++) {
      aoku_vec2 *a = &o->at[p];

      a->x =
        (PICTURE / 2 + i->name.at.x * PICTURE_RING + a->x * i->name.wide) * k;
      a->y = (PICTURE / 2 + i->name.at.y * PICTURE_RING + a->y) * k;
      o->low = (aoku_vec2){fminf(o->low.x, a->x), fminf(o->low.y, a->y)};
      o->high = (aoku_vec2){fmaxf(o->high.x, a->x), fmaxf(o->high.y, a->y)};
    }

    for (uint32_t p = 0; p < o->count; p++) {
      aoku_vec2 a = o->at[p], b = o->at[(p + 1) % o->count];

      area += a.x * b.y - b.x * a.y;
    }

    // down the screen, the covered side on the left goes around a hole the
    // way of the clock.
    o->hole = area > 0;
    low = (aoku_vec2){fminf(low.x, o->low.x), fminf(low.y, o->low.y)};
    high = (aoku_vec2){fmaxf(high.x, o->high.x), fmaxf(high.y, o->high.y)};
  }

  for (uint32_t l = 0; l < count; l++) {
    for (uint32_t m = 0; m < count && !lines[l].hole; m++) {
      aoku_vec2 mid = {(lines[m].low.x + lines[m].high.x) / 2,
                       (lines[m].low.y + lines[m].high.y) / 2};

      lines[l].holds |= lines[m].hole && mid.x > lines[l].low.x &&
                        mid.x < lines[l].high.x && mid.y > lines[l].low.y &&
                        mid.y < lines[l].high.y;
    }
  }

  int32_t x0 = (int32_t)fmaxf(floorf(low.x - reach), 0);
  int32_t y0 = (int32_t)fmaxf(floorf(low.y - reach), 0);
  int32_t x1 = (int32_t)fminf(ceilf(high.x + reach), (float)w);
  int32_t y1 = (int32_t)fminf(ceilf(high.y + reach), (float)h);
  size_t rw = x1 > x0 ? (size_t)(x1 - x0) : 0;
  size_t rh = y1 > y0 ? (size_t)(y1 - y0) : 0;
  float *near = count ? malloc(rw * rh * sizeof *near) : nullptr;
  float *at = near ? malloc(rw * rh * 2 * sizeof *at) : nullptr;

  for (size_t p = 0; at && p < rw * rh; p++) {
    near[p] = INFINITY;
  }

  for (uint32_t l = 0; at && l < count; l++) {
    const outline *o = &lines[l];
    uint32_t first = start_of(o, o->hole ? (aoku_vec2){0.766f, 0.643f}
                                         : (aoku_vec2){0.5f, -0.866f});
    float total = 0, run = 0;

    for (uint32_t p = 0; p < o->count; p++) {
      aoku_vec2 a = o->at[p], b = o->at[(p + 1) % o->count];

      total += hypotf(b.x - a.x, b.y - a.y);
    }

    for (uint32_t p = 0; p < o->count; p++) {
      aoku_vec2 a = o->at[(first + p) % o->count];
      aoku_vec2 b = o->at[(first + p + 1) % o->count];
      aoku_vec2 d = {b.x - a.x, b.y - a.y};
      float long2 = d.x * d.x + d.y * d.y;
      float f0 = run / total;

      run += sqrtf(long2);

      float f1 = run / total;
      int32_t px0 = (int32_t)floorf(fminf(a.x, b.x) - reach) - x0;
      int32_t py0 = (int32_t)floorf(fminf(a.y, b.y) - reach) - y0;
      int32_t px1 = (int32_t)ceilf(fmaxf(a.x, b.x) + reach) - x0;
      int32_t py1 = (int32_t)ceilf(fmaxf(a.y, b.y) + reach) - y0;

      for (int32_t y = py0 > 0 ? py0 : 0; y < py1 && y < (int32_t)rh; y++) {
        for (int32_t x = px0 > 0 ? px0 : 0; x < px1 && x < (int32_t)rw; x++) {
          float cx = (float)(x + x0) + 0.5f - a.x;
          float cy = (float)(y + y0) + 0.5f - a.y;
          float t =
            long2 > 0 ? fminf(fmaxf((cx * d.x + cy * d.y) / long2, 0), 1) : 0;
          float far = hypotf(cx - t * d.x, cy - t * d.y);
          size_t q = (size_t)y * rw + (size_t)x;

          if (far < near[q]) {
            float f = lerp(f0, f1, t);

            near[q] = far;
            at[q * 2] = when(o, f, true);
            at[q * 2 + 1] = when(o, f, false);
          }
        }
      }
    }
  }

  // lazer's letters go, its rings stay.
  for (uint32_t y = 0; at && y < h; y++) {
    for (uint32_t x = 0; x < w; x++) {
      float dx = (float)x + 0.5f - (float)w / 2;
      float dy = (float)y + 0.5f - (float)h / 2;

      if (dx * dx + dy * dy >= PICTURE_WORD * k * PICTURE_WORD * k) {
        continue;
      }

      for (uint32_t p = 0; p < 2; p++) {
        uint8_t *px = &i->pixels[p][((size_t)y * w + x) * 4];

        px[0] = 255, px[1] = 0, px[2] = 0;
      }
    }
  }

  // the red of a pixel is when it comes, a little past the line too, which
  // its neighbors are sampled with.
  for (size_t y = 0; at && y < rh; y++) {
    for (size_t x = 0; x < rw; x++) {
      size_t q = y * rw + x;
      float cover = fminf(fmaxf(line / 2 + 0.5f - near[q], 0), 1);

      if (near[q] >= reach) {
        continue;
      }

      for (uint32_t p = 0; p < 2; p++) {
        uint8_t *px =
          &i->pixels[p][(((size_t)y0 + y) * w + (size_t)x0 + x) * 4];

        px[0] = (uint8_t)lroundf(at[q * 2 + p]);
        px[1] = (uint8_t)lroundf(cover * 255);
      }
    }
  }

  for (uint32_t l = 0; l < count; l++) {
    free(lines[l].at);
  }

  free(lines);
  free(near);
  free(at);
}

/* ========================================================================== */
/* reading.                                                                   */
/* ========================================================================== */

static void *read_all(void *ctx) {
  intro *i = ctx;
  const resource *zip = resource_find(TRACKS[i->kind]);
  size_t size = 0;
  uint8_t *text =
    zip ? archive_read(zip->data, zip->size, ".osu", &size) : nullptr;

  if (text &&
      aoku_beatmap_decode(&i->map, (const char *)text, size) == AOKU_OK) {
    char name[256];

    aoku_beatmap_prepare(&i->map);
    i->has_map = true;
    snprintf(name, sizeof name, "%.*s", (int)i->map.audio.len, i->map.audio.at);
    i->song = name[0] ? archive_read(zip->data, zip->size, name, &i->song_size)
                      : nullptr;
  }

  free(text);

  for (uint32_t p = 0; p < 2; p++) {
    const char *named = PICTURES[i->kind][p];
    const resource *r = named ? resource_find(named) : nullptr;

    if (r && !gpu_decode_image_of(r->data, r->size, 4096, &i->pixels[p],
                                  &i->widths[p], &i->heights[p])) {
      i->pixels[p] = nullptr;
    }
  }

  if (i->name_cover && i->pixels[0] && i->pixels[1]) {
    write_name(i);
  }

  free(i->name_cover);
  i->name_cover = nullptr;

  if (i->kind == INTRO_WELCOME) {
    const resource *r =
      resource_find("Samples/Intro/Welcome/welcome_piano.mp3");

    i->piano = r ? spectrum_load_bytes(r->data, r->size, 0) : nullptr;
  }

  atomic_store(&i->read, true);
  return nullptr;
}

intro *intro_new(canvas *c, intro_kind kind) {
  intro *i = calloc(1, sizeof *i);

  if (!i) {
    return nullptr;
  }

  if (kind >= INTRO_RANDOM) {
    kind = (intro_kind)arc4random_uniform(INTRO_RANDOM);
  }

  i->c = c;
  i->kind = kind;
  i->notch = canvas_icon_image(c, ICON_NOTCH);

  // its face is read here, the thread only reads what it has.
  if (kind == INTRO_TRIANGLES) {
    i->name = menu_name_of(c->bitmaps);
    i->name_cover =
      i->name.scale > 0
        ? menu_name_render(c->bitmaps, i->name.scale * PICTURE_RING,
                           &i->name_width, &i->name_height)
        : nullptr;
  }
  i->alpha[1].start = INFINITY;
  tween_set(&i->scale, 0.6f);
  i->bars_drawn = -INFINITY;
  i->bars_heard = -INFINITY;
  i->spun = NAN;

  i->apart = !pthread_create(&i->reader, nullptr, read_all, i);

  if (!i->apart) {
    read_all(i);
  }

  return i;
}

static void wait_read(intro *i) {
  if (i->apart) {
    pthread_join(i->reader, nullptr);
    i->apart = false;
  }
}

void intro_free(intro *i) {
  if (!i) {
    return;
  }

  wait_read(i);

  for (uint32_t p = 0; p < 2; p++) {
    free(i->pixels[p]);
    canvas_image_free(i->c, &i->pictures[p]);
  }

  for (uint32_t g = 0; g < i->nglitches; g++) {
    canvas_image_free(i->c, &i->glitches[g].image);
  }

  if (i->has_map) {
    aoku_beatmap_free(&i->map);
  }

  canvas_image_free(i->c, &i->blue);
  canvas_image_free(i->c, &i->notch);
  free(i->name_cover);
  spectrum_free(i->piano);
  free(i->song);
  free(i);
}

intro_kind intro_kind_of(const intro *i) {
  return i->kind;
}

intro_plan intro_plan_of(intro_kind kind, bool themed) {
  switch (kind) {
    case INTRO_CIRCLES:
      return (intro_plan){
        .song = 600,
        .menu = 2900,
        .logo = CIRCLES,
        .logo_fade = 200,
        .behind_fade = 200,
        .ends = CIRCLES_GONE,
        .voice = "Samples/Intro/welcome.mp3",
        .seeya = "Samples/Intro/seeya.mp3",
      };

    // the theme starts as the logo comes, and loops.
    case INTRO_WELCOME:
      return (intro_plan){
        .song = themed ? WELCOME : 0,
        .loops = themed,
        .menu = WELCOME,
        .logo = WELCOME,
        .logo_fade = 100,
        .logo_ease = EASE_OUT_QUINT,
        .behind_fade = 200,
        .ends = WELCOME,
        .voice = "Samples/Intro/Welcome/welcome.mp3",
        .piano = "Samples/Intro/Welcome/welcome_piano.mp3",
        .seeya = "Samples/Intro/Welcome/seeya.mp3",
      };

    // the voice is in the theme, the player's song comes as for circles.
    default:
      return (intro_plan){
        .song = themed ? 0 : 600,
        .menu = LOGO_2,
        .logo = LOGO_2,
        .ends = LOGO_2,
        .voice = themed ? nullptr : "Samples/Intro/welcome.mp3",
        .seeya = "Samples/Intro/seeya.mp3",
      };
  }
}

bool intro_ready(intro *i) {
  if (i->uploaded) {
    return true;
  }

  if (!atomic_load(&i->read)) {
    return false;
  }

  wait_read(i);

  for (uint32_t p = 0; p < 2; p++) {
    if (i->pixels[p]) {
      i->pictures[p] =
        canvas_image_of(i->c, i->pixels[p], i->widths[p], i->heights[p]);
      free(i->pixels[p]);
      i->pixels[p] = nullptr;
    }
  }

  if (i->kind == INTRO_WELCOME) {
    // osu!framework's Color4.DarkBlue.
    i->blue = canvas_light(i->c, 0x00008b);
  }
  // its letters are made before they show, they take a frame or two at the
  // size of a large screen. drawn out of it, nearly clear.
  else {
    canvas *c = i->c;
    float u =
      fminf((float)c->width / SCREEN_WIDTH, (float)c->height / SCREEN_HEIGHT);

    canvas_text(c, "welcome to aoku!", (aoku_vec2){-(float)c->width, -100 * u},
                (canvas_style){.size = 42 * u, .weight = 300},
                fade(WHITE, 0.01f));
  }

  i->uploaded = true;
  return true;
}

bool intro_take(intro *i, aoku_beatmap *out, uint8_t **song, size_t *size) {
  if (!intro_ready(i) || !i->has_map || !i->song) {
    return false;
  }

  *out = i->map;
  *song = i->song;
  *size = i->song_size;
  i->has_map = false;
  i->song = nullptr;
  return true;
}

/* ========================================================================== */
/* the spinner.                                                               */
/* ========================================================================== */

static float spinner_alpha(const intro *i, double time) {
  return time < i->alpha[1].start ? tween_at(&i->alpha[0], time)
                                  : tween_at(&i->alpha[1], time);
}

void intro_spinner(intro *i, bool shown, double time) {
  float alpha = spinner_alpha(i, time);

  if (shown) {
    // it starts upright when it was barely there.
    if (alpha < 0.5f) {
      i->target = 0;
      tween_set(&i->turn, 0);
    }

    tween_to(&i->scale, time, 1, 0, SPINNER_IN, EASE_OUT_QUINT);
    // a moment nearly not there, against a flicker for what loads quickly.
    i->alpha[0] = (tween){alpha, 0.01f, time, 50, EASE_NONE};
    i->alpha[1] = (tween){0.01f, 1, time + 50, SPINNER_IN, EASE_OUT_QUINT};
  }
  else {
    tween_to(&i->scale, time, 0.6f, 0, SPINNER_IN, EASE_OUT_QUINT);
    i->alpha[0] = (tween){alpha, 0, time, SPINNER_IN / 2, EASE_OUT_QUINT};
    i->alpha[1] = (tween){.start = INFINITY};
  }
}

// lazer's BeatSyncedContainer without a song: a beat every second, a third
// of it early. its triangles rise meanwhile.
static void spinner_moves(intro *i, double time) {
  int64_t beat = (int64_t)floor((time + SPINNER_BEAT / 3) / SPINNER_BEAT);

  if (i->beating && beat != i->beat) {
    i->target += 90;
    tween_to(&i->turn, time, i->target, 0, SPINNER_BEAT, EASE_IN_OUT_QUART);
  }

  risers_rise(&i->triangles, SPINNER, SPINNER, RISE_RATIO, RISE, time);
  i->beat = beat;
  i->beating = true;
}

static void draw_spinner(intro *i, double time) {
  canvas *c = i->c;
  civue_draw_list *d = &c->list;
  float w = (float)c->width;
  float h = (float)c->height;
  float u = fminf(w / SCREEN_WIDTH, h / SCREEN_HEIGHT);
  float alpha = spinner_alpha(i, time);

  // nothing of it moves while it is not there.
  if (alpha <= 0) {
    i->beating = false;
    risers_rest(&i->triangles);
    return;
  }

  spinner_moves(i, time);

  float k = u * tween_at(&i->scale, time);
  float side = SPINNER * k;
  float corner = side / 4;
  civue_vec2 at = {w - (SPINNER_MARGIN + SPINNER / 2) * u,
                   h - (SPINNER_MARGIN + SPINNER / 2) * u};
  civue_rect box = {at.x - side / 2, at.y - side / 2, at.x + side / 2,
                    at.y + side / 2};
  float angle = tween_at(&i->turn, time) * (float)M_PI / 180;
  float spun = (float)fmod((time - i->spun) / SPIN, 1) * 2 * (float)M_PI;

  civue_dl_set_turn(d, angle, at);
  civue_dl_fill(d, box, corner, fade(WHITE, 0.7f * alpha));
  // a rounded clip only cuts corners, its sides are those of a clip.
  civue_dl_push_clip(d, box);
  civue_dl_push_round(d, box, (float[4]){corner, corner, corner, corner});
  risers_draw(c, &i->triangles, at, SPINNER, SPINNER, k, angle,
              fade(WHITE, 0.2f * alpha), 1);
  civue_dl_pop_round(d);
  civue_dl_pop_clip(d);
  civue_dl_set_turn(d, angle + spun, at);

  // from its picture, smooth however it turns as lazer's is.
  const canvas_image *n = &i->notch;
  float most = side * 0.6f;

  if (n->texture) {
    float aspect = (float)n->width / (float)n->height;
    float hw = (aspect > 1 ? most : most * aspect) / 2;
    float hh = (aspect > 1 ? most / aspect : most) / 2;

    civue_dl_image_tinted(
      d, n->texture, (civue_rect){at.x - hw, at.y - hh, at.x + hw, at.y + hh},
      (float[4]){0, 0, 1, 1}, (float[4]){0, 0, 0, alpha}, false);
  }
  else {
    canvas_icon(c, ICON_NOTCH, (aoku_vec2){(float)at.x, (float)at.y}, most,
                fade(BLACK, alpha));
  }

  civue_dl_set_turn(d, 0, at);
}

void intro_draw_loader(intro *i, double time) {
  canvas *c = i->c;

  if (!isfinite(i->spun)) {
    i->spun = time;
  }

  civue_dl_fill(&c->list, (civue_rect){0, 0, c->width, c->height}, 0, BLACK);
  draw_spinner(i, time);
}

/* ========================================================================== */
/* the triangles.                                                             */
/* ========================================================================== */

// how far outside a triangle a point is along each of its sides: n·p + d.
typedef struct {
  float nx, ny, d;
} side;

static void sides_of(const float v[6], side out[3]) {
  for (uint32_t k = 0; k < 3; k++) {
    const float *p = v + 2 * k, *q = v + 2 * ((k + 1) % 3);
    const float *r = v + 2 * ((k + 2) % 3);
    float nx = q[1] - p[1], ny = p[0] - q[0];
    float length = hypotf(nx, ny);

    nx /= length;
    ny /= length;

    float dd = -(nx * p[0] + ny * p[1]);

    // the corner across is inside.
    if (nx * r[0] + ny * r[1] + dd > 0) {
      nx = -nx;
      ny = -ny;
      dd = -dd;
    }

    out[k] = (side){nx, ny, dd};
  }
}

static float covered(const side s[3], float x, float y) {
  float far = -INFINITY;

  for (uint32_t k = 0; k < 3; k++) {
    far = fmaxf(far, s[k].nx * x + s[k].ny * y + s[k].d);
  }

  return clampf(0.5f - far, 0, 1);
}

// osu!framework's Triangle in a square of `size` pixels from `dx` and `dy`,
// as white light. an outline has one `inset` pixels smaller taken out of
// its middle, as lazer draws one in black over it.
static canvas_image glitch_image(canvas *c, float size, float dx, float dy,
                                 float inset) {
  uint32_t w = (uint32_t)ceilf(dx + size) + 1;
  uint32_t h = (uint32_t)ceilf(dy + size) + 1;
  uint8_t *rgba = malloc((size_t)w * h * 4);
  float half = inset / 2;
  float outer[6] = {dx + size / 2, dy, dx, dy + size, dx + size, dy + size};
  float inner[6] = {dx + size / 2,    dy + half,        dx + half,
                    dy + size - half, dx + size - half, dy + size - half};
  side out[3], in[3];

  if (!rgba) {
    return (canvas_image){};
  }

  sides_of(outer, out);
  sides_of(inner, in);

  for (uint32_t y = 0; y < h; y++) {
    for (uint32_t x = 0; x < w; x++) {
      float px = (float)x + 0.5f, py = (float)y + 0.5f;
      float v = covered(out, px, py);

      if (inset > 0 && v > 0) {
        v *= 1 - covered(in, px, py);
      }

      uint8_t b = (uint8_t)lrintf(v * 255);

      memset(rgba + ((size_t)y * w + x) * 4, b, 4);
    }
  }

  canvas_image image = canvas_image_of(c, rgba, w, h);

  free(rgba);
  return image;
}

// lazer's GlitchingTriangles: one every 22 ms somewhere in a box of the
// middle of the screen, gone in 120.
static void glitches(intro *i, double at, float u) {
  canvas *c = i->c;
  float w = (float)c->width, h = (float)c->height;
  float bw = 0.4f * w, bh = 0.16f * h;
  float x0 = (w - bw) / 2, y0 = (h - bh) / 2;
  bool on = at >= GLITCH && at < RULESETS_1;

  for (uint32_t g = 0; g < i->nglitches;) {
    double came = GLITCH + i->glitches[g].index * GLITCH_EVERY;

    if (!on || at < came || at - came >= GLITCH_FADE) {
      canvas_image_free(c, &i->glitches[g].image);
      i->glitches[g] = i->glitches[--i->nglitches];
      continue;
    }

    g++;
  }

  if (!on) {
    return;
  }

  uint32_t due = (uint32_t)((at - GLITCH) / GLITCH_EVERY) + 1;

  for (; i->next_glitch < due; i->next_glitch++) {
    double came = GLITCH + i->next_glitch * GLITCH_EVERY;

    if (at - came >= GLITCH_FADE || i->nglitches == GLITCHES) {
      continue;
    }

    bool outline = arc4random_uniform(2);
    float size = (random01() + 0.2f) * 80 * u;
    float x = x0 + random01() * bw;
    float y = y0 + random01() * bh;
    glitch *g = &i->glitches[i->nglitches++];

    *g = (glitch){.index = i->next_glitch, .x = floorf(x), .y = floorf(y)};
    g->image = glitch_image(c, size, x - g->x, y - g->y, outline ? 5 * u : 0);
  }

  uint32_t first = c->list.quads.len;

  for (uint32_t g = 0; g < i->nglitches; g++) {
    const glitch *t = &i->glitches[g];
    double came = GLITCH + t->index * GLITCH_EVERY;

    if (t->image.texture) {
      civue_dl_image(&c->list, t->image.texture,
                     (civue_rect){t->x, t->y, t->x + (float)t->image.width,
                                  t->y + (float)t->image.height},
                     (float[4]){0, 0, 1, 1},
                     1 - clamp01((at - came) / GLITCH_FADE), 0, false);
    }
  }

  canvas_added_since(c, first);
}

static void welcome_text(intro *i, double at, aoku_vec2 mid, float u) {
  const char *text = at < TEXT_1   ? nullptr
                     : at < TEXT_2 ? "wel"
                     : at < TEXT_3 ? "welcome"
                     : at < TEXT_4 ? "welcome to"
                                   : "welcome to aoku!";

  if (!text || at >= RULESETS_1) {
    return;
  }

  // its spacing goes from 5 to 50 over five seconds, the last line on.
  float spacing = 5 + 45 * clamp01((at - TEXT_4) / 5000);

  // a padding of 10 under it.
  canvas_text(
    i->c, text, (aoku_vec2){mid.x, mid.y - 5 * u},
    (canvas_style){
      .size = 42 * u, .weight = 300, .spacing = spacing * u, .anchor = 0.5f},
    WHITE);
}

// the icons of the four rulesets in a row, which grows twice and goes.
static void rulesets(intro *i, double at, aoku_vec2 mid, float u) {
  if (at < RULESETS_1 || at >= LOGO_1) {
    return;
  }

  float flow = at < RULESETS_2 ? 1 : at < RULESETS_3 ? 2 : 4;
  float spacing = at < RULESETS_2 ? 200 : at < RULESETS_3 ? 30 : 10;
  // what they are in shrinks, then grows from wherever it got.
  tween first = {1, 0.8f, RULESETS_1, 1000, EASE_NONE};
  tween then = {tween_at(&first, RULESETS_3), 1.3f, RULESETS_3, 1000,
                EASE_NONE};
  float scale = flow * tween_at(at < RULESETS_3 ? &first : &then, at);
  float wide = 4 * 30 + 3 * spacing;

  for (uint32_t r = 0; r < 4; r++) {
    float x = -wide / 2 + 15 + (float)r * (30 + spacing);

    canvas_icon_scaled(i->c, (canvas_icon_kind)(ICON_OSU + r),
                       (aoku_vec2){mid.x + x * scale * u, mid.y}, 30 * u, scale,
                       WHITE);
  }
}

// lazer's LazerLogo: its highlight in white and its picture in gray over
// it, each pixel coming as the red of its picture says.
static void lazer(intro *i, double at, aoku_vec2 mid, float u) {
  if (at < LOGO_1 || at >= LOGO_2 || !i->pictures[1].texture) {
    return;
  }

  double t = at - LOGO_1;
  // lazer's flyte curve: y = 0.25x^2 + (max(0, x - 0.7) / 0.3)^5.
  float own = lerp(
    1.2f, 0.4f, along(EASE_IN_QUINT, t, LOGO_LENGTH * 0.7, LOGO_LENGTH * 0.3));
  float outer = lerp(1.2f, 1, along(EASE_IN, t, 0, LOGO_LENGTH));
  float half = LAZER / 2 * own * outer * u;
  float progress = clamp01(t / LOGO_LENGTH);
  civue_rect r = {mid.x - half, mid.y - half, mid.x + half, mid.y + half};
  const float uv[4] = {0, 0, 1, 1};

  if (i->pictures[0].texture) {
    civue_dl_image_reveal(&i->c->list, i->pictures[0].texture, r, uv,
                          (float[4]){1, 1, 1, 1}, progress);
  }

  civue_dl_image_reveal(&i->c->list, i->pictures[1].texture, r, uv,
                        (float[4]){0.6f, 0.6f, 0.6f, 1}, progress);
}

static void triangles(intro *i, double at, aoku_vec2 mid, float u) {
  glitches(i, at, u);
  welcome_text(i, at, mid, u);
  rulesets(i, at, mid, u);
  lazer(i, at, mid, u);
}

void intro_flash(intro *i, double at) {
  canvas *c = i->c;

  if (i->kind != INTRO_TRIANGLES || at < LOGO_2 || at >= LOGO_2 + FLASH) {
    return;
  }

  uint32_t first = c->list.quads.len;

  civue_dl_fill(&c->list, (civue_rect){0, 0, c->width, c->height}, 0,
                fade(WHITE, 1 - along(EASE_OUT, at, LOGO_2, FLASH)));
  canvas_added_since(c, first);
}

/* ========================================================================== */
/* the circles.                                                               */
/* ========================================================================== */

// lazer's Ring: a circle of `color` a little smaller than `size`, and a
// black one of `inside` of it over it.
static void ring_of(civue_draw_list *d, aoku_vec2 o, float k, float size,
                    float inside, civue_color color) {
  if (size <= 0) {
    return;
  }

  disc(d, o, size * 0.98f / 2 * k, color, (civue_color){}, 0);
  disc(d, o, size * inside / 2 * k, BLACK, (civue_color){}, 0);
}

static void circles(intro *i, double at, aoku_vec2 o, float unit) {
  // where each line starts, which side it goes from, and how much of it
  // there is out of 255.
  static const float LINES[4][3] = {
    {-1, -1, 180},
    {1, -1, 80},
    {-1, 1, 230},
    {1, 1, 130},
  };

  // each circle that closes in: its color, which way from the middle it
  // starts, and how long after the first it comes.
  static const struct {
    uint32_t color;
    float x, y;
    double after;
  } DOTS[4] = {
    {0xaa92ff, 0, 1, 0},
    {0x8fe5fe, -1, 0, 160},
    {0xffd64c, 0, -1, 80},
    {0xe967a1, 1, 0, 240},
  };

  civue_draw_list *d = &i->c->list;
  double fills = 250 + CIRCLES * 0.56 + 250;

  if (at < 0 || at >= CIRCLES_GONE) {
    return;
  }

  float k =
    unit * lerp(0.5f, 1, along(EASE_IN_OUT_CUBIC, at, fills, CIRCLES - fills));

  if (at >= 250) {
    float wide = 105 * (1 - along(EASE_OUT_QUINT, at, 250, 550));
    float apart = lerp(80, 120, along(EASE_OUT_QUINT, at, 250, 700));
    float shown = clamp01((at - 250) / 40);

    for (uint32_t l = 0; l < 4 && wide > 0; l++) {
      float sx = LINES[l][0], sy = LINES[l][1];
      civue_vec2 from = {o.x + sx * apart * k, o.y + sy * apart * k};
      float in = wide / (float)M_SQRT2 * k;

      civue_dl_line(d, from, (civue_vec2){from.x - sx * in, from.y - sy * in},
                    1.5f * k, fade(WHITE, LINES[l][2] / 255 * shown), true);
    }
  }

  double big = 250 + CIRCLES * 0.56;

  ring_of(d, o, k, CIRCLES_LOGO * along(EASE_IN_OUT_QUINT, at, big, 500),
          lerp(0.85f, 1, along(EASE_OUT_QUINT, at, big + 250, 850)),
          rgb(0xb6c5e9, 1));
  ring_of(d, o, k, 130 * along(EASE_OUT, at, 0, 340),
          lerp(0.7f, 1, along(EASE_OUT, at, 0, 880)),
          fade(WHITE, 130.0f / 255));

  float lit = 1 - clamp01((at - 650) / 300);

  ring_of(d, o, k, CIRCLES_LOGO * 0.086f * along(EASE_IN_OUT_QUINT, at, 0, 400),
          lerp(0.6f, 1, along(EASE_OUT_QUINT, at, 250, 700)),
          (civue_color){lit, lit, lit, 1});

  if (at >= 250) {
    float spacing = lerp(5, 20, along(EASE_OUT, at, 250, CIRCLES - 250));

    canvas_text(i->c, "welcome", (aoku_vec2){o.x, o.y - 5 * k},
                (canvas_style){.size = 42 * unit,
                               .weight = 300,
                               .spacing = spacing * unit,
                               .anchor = 0.5f,
                               .scale = k / unit},
                fade(WHITE, clamp01((at - 250) / 700)));
  }

  // the two fills of the logo, in a circle, turning a quarter as they grow.
  if (at >= fills) {
    float r = CIRCLES_LOGO / 2 * k;
    float tall = along(EASE_IN_OUT_QUART, at, fills, CIRCLES - fills);

    civue_dl_push_round(d, (civue_rect){o.x - r, o.y - r, o.x + r, o.y + r},
                        (float[4]){r, r, r, r});
    civue_dl_set_turn(d, -tall * (float)M_PI / 2, (civue_vec2){o.x, o.y});
    civue_dl_fill(
      d, (civue_rect){o.x - r, o.y - r * tall, o.x + r, o.y + r * tall}, 0,
      rgb(0xc6d8ff, 160.0f / 255));

    if (at >= fills + 50) {
      float wide =
        along(EASE_IN_OUT_QUART, at, fills + 50, CIRCLES - fills - 50);

      civue_dl_set_turn(d, -wide * (float)M_PI / 2, (civue_vec2){o.x, o.y});
      civue_dl_fill(
        d, (civue_rect){o.x - r * wide, o.y - r, o.x + r * wide, o.y + r}, 0,
        WHITE);
    }

    civue_dl_set_turn(d, 0, (civue_vec2){o.x, o.y});
    civue_dl_pop_round(d);
  }

  // four circles closing in on the logo, each turning half about where it
  // hangs from.
  for (uint32_t c = 0; c < 4; c++) {
    double start = fills + DOTS[c].after;
    double left = CIRCLES - start;

    if (at < start) {
      continue;
    }

    float e = along(EASE_IN_OUT_QUART, at, start, left);
    float size = CIRCLES_LOGO * 0.9f * e;
    float from = lerp(250, CIRCLES_LOGO * 0.9f / 2, e);
    float angle =
      -(float)M_PI * along(EASE_IN_OUT_QUART, at, start + 110, left - 110);
    float hx = DOTS[c].x * size / 2, hy = DOTS[c].y * size / 2;
    float cx = DOTS[c].x * from + hx * cosf(angle) - hy * sinf(angle);
    float cy = DOTS[c].y * from + hx * sinf(angle) + hy * cosf(angle);

    disc(d, (aoku_vec2){o.x + cx * k, o.y + cy * k}, size / 2 * k,
         rgb(DOTS[c].color, 1), (civue_color){}, 0);
  }
}

/* ========================================================================== */
/* the welcome.                                                               */
/* ========================================================================== */

// lazer's LogoVisualisation hearing the piano, as the main screen's hears
// the song.
static void welcome_bars(intro *i, double at, aoku_vec2 o, float k,
                         float alpha) {
  civue_draw_list *d = &i->c->list;
  float notes[SPECTRUM_NOTES] = {};
  float elapsed =
    isfinite(i->bars_drawn) ? clampf((float)(at - i->bars_drawn), 0, 100) : 0;

  i->bars_drawn = at;

  if (at - i->bars_heard >= BARS_EVERY) {
    i->bars_heard = at;

    if (i->piano) {
      spectrum_at(i->piano, at / 1000, notes);
    }

    // not in a kiai, every note is half as loud.
    for (uint32_t b = 0; b < BARS; b++) {
      i->bars[b] = fmaxf(i->bars[b], notes[(b + i->bars_turn) % BARS] * 0.5f);
    }

    i->bars_turn = (i->bars_turn + 5) % BARS;
  }

  for (uint32_t b = 0; b < BARS; b++) {
    i->bars[b] =
      fmaxf(i->bars[b] - elapsed * 0.0024f * (i->bars[b] + 0.03f), 0);
  }

  if (alpha <= 0 || !i->blue.texture) {
    return;
  }

  float from = 0.94f * WELCOME_SIZE / 2 * k;
  float half = from * sinf((float)M_PI / BARS);

  for (uint32_t round = 0; round < ROUNDS; round++) {
    for (uint32_t b = 0; b < BARS; b++) {
      if (i->bars[b] < 1 / BAR_LENGTH) {
        continue;
      }

      float angle = ((float)b / BARS + (float)round / ROUNDS) * 2 * (float)M_PI;

      civue_dl_set_turn(d, angle, (civue_vec2){o.x, o.y});
      civue_dl_image(d, i->blue.texture,
                     (civue_rect){o.x + from, o.y - half,
                                  o.x + from + BAR_LENGTH * i->bars[b] * k,
                                  o.y + half},
                     CANVAS_LIGHT_FLAT, 0.2f * alpha, 0, false);
    }
  }

  civue_dl_set_turn(d, 0, (civue_vec2){});
}

static void welcome(intro *i, double at, aoku_vec2 o, float u) {
  if (at < 0 || at >= WELCOME) {
    return;
  }

  float k = u * lerp(0.9f, 1, clamp01(at / WELCOME));
  float alpha = clamp01(at / 1800);
  const canvas_image *text = &i->pictures[0];

  welcome_bars(i, at, o, k, alpha);
  disc(&i->c->list, o, WELCOME_SIZE / 2 * k, fade(BLACK, alpha),
       (civue_color){}, 0);

  if (text->texture) {
    // the picture is drawn at half its pixels, and opens from its middle.
    float half_w = (float)text->width / 4 * k;
    float half_h = (float)text->height / 4 * k * along(EASE_OUT, at, 0, 400);

    civue_dl_image(
      &i->c->list, text->texture,
      (civue_rect){o.x - half_w, o.y - half_h, o.x + half_w, o.y + half_h},
      (float[4]){0, 0, 1, 1}, alpha, 0, false);
  }
}

void intro_draw(intro *i, double at, aoku_vec2 centre, float unit) {
  switch (i->kind) {
    case INTRO_CIRCLES:
      circles(i, at, centre, unit);
      break;

    case INTRO_WELCOME:
      welcome(i, at, centre, unit);
      break;

    default:
      triangles(i, at, centre, unit);
      break;
  }
}

#include "bitmaps.h"

#include "gpu.h"
#include "resources.h"

#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdcountof.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// the height a face is drawn at in its page. lazer counts every measure of
// a glyph in hundredths of the size of the text.
static constexpr float FACE_SIZE = 100;
static constexpr uint32_t ICONS_MOST = 256;
// a size is kept to this part of a pixel, for one that moves not to fill
// the atlas.
static constexpr float TEXT_STEP = 0.25f;
static constexpr float ICON_STEP = 0.5f;
// what is shown larger than it is in its picture is drawn again at its
// size up to this many pixels, and stretched past it: the atlas has no
// room for more.
static constexpr float GROWN_MOST = 512;

// where each face is among the resources, without its ending.
static const char *const FACES[FACE_COUNT] = {
  [FACE_LIGHT] = "Fonts/Torus/Torus-Light.bin",
  [FACE_REGULAR] = "Fonts/Torus/Torus-Regular.bin",
  [FACE_SEMIBOLD] = "Fonts/Torus/Torus-SemiBold.bin",
  [FACE_BOLD] = "Fonts/Torus/Torus-Bold.bin",
  [FACE_ALT_LIGHT] = "Fonts/Torus-Alternate/Torus-Alternate-Light.fnt",
  [FACE_ALT_REGULAR] = "Fonts/Torus-Alternate/Torus-Alternate-Regular.fnt",
  [FACE_ALT_SEMIBOLD] = "Fonts/Torus-Alternate/Torus-Alternate-SemiBold.fnt",
  [FACE_ALT_BOLD] = "Fonts/Torus-Alternate/Torus-Alternate-Bold.fnt",
  [FACE_VENERA] = "Fonts/Venera/Venera-Bold.bin",
  [FACE_VENERA_LIGHT] = "Fonts/Venera/Venera-Light.bin",
  [FACE_VENERA_BLACK] = "Fonts/Venera/Venera-Black.bin",
  [FACE_INTER_LIGHT] = "Fonts/Inter/Inter-Light.bin",
  [FACE_INTER_SEMIBOLD] = "Fonts/Inter/Inter-SemiBold.bin",
  [FACE_INTER_BOLD] = "Fonts/Inter/Inter-Bold.bin",
  [FACE_INTER] = "Fonts/Inter/Inter-Regular.bin",
  [FACE_NOTO] = "Fonts/Noto/Noto-Basic.bin",
  [FACE_NOTO_BOPOMOFO] = "Fonts/Noto/Noto-Bopomofo.bin",
  [FACE_NOTO_CJK] = "Fonts/Noto/Noto-CJK-Basic.bin",
  [FACE_NOTO_CJK_MORE] = "Fonts/Noto/Noto-CJK-Compatibility.bin",
  [FACE_NOTO_THAI] = "Fonts/Noto/Noto-Thai.bin",
  [FACE_NOTO_HANGUL] = "Fonts/Noto/Noto-Hangul.bin",
  [FACE_AWESOME] = "Fonts/FontAwesome5/FontAwesome-Solid.fnt",
  [FACE_AWESOME_LINES] = "Fonts/FontAwesome5/FontAwesome-Regular.fnt",
};

// the faces in the order OsuGameBase adds them, which is the order lazer's
// FontStore goes through them for a character the one asked cannot write.
static const bitmap_face STORES[] = {
  FACE_REGULAR,       FACE_LIGHT,          FACE_SEMIBOLD,
  FACE_BOLD,          FACE_ALT_REGULAR,    FACE_ALT_LIGHT,
  FACE_ALT_SEMIBOLD,  FACE_ALT_BOLD,       FACE_INTER,
  FACE_INTER_LIGHT,   FACE_INTER_SEMIBOLD, FACE_INTER_BOLD,
  FACE_NOTO,          FACE_NOTO_BOPOMOFO,  FACE_NOTO_CJK,
  FACE_NOTO_CJK_MORE, FACE_NOTO_HANGUL,    FACE_NOTO_THAI,
  FACE_VENERA_LIGHT,  FACE_VENERA,         FACE_VENERA_BLACK,
};
// what lazer writes for a character no face has, SpriteText's
// FallbackCharacter.
static constexpr uint32_t FALLBACK = 0x2022;

typedef struct {
  uint32_t id;
  uint16_t x, y, w, h;
  int16_t dx, dy, advance;
  uint8_t page;
} glyph;

// the coverage of a picture, a byte a pixel.
typedef struct {
  uint8_t *cover;
  uint32_t width, height;
  // it could not be read, and is not asked again.
  bool missing;
  // how far inside its edge each of its pixels is, for an icon shown
  // larger than it is. made the first time it is.
  float *field;
} picture;

static void free_picture(picture *p) {
  free(p->cover);
  free(p->field);
  *p = (picture){};
}

typedef struct {
  // the folder it is in, and the names of its pages, one after the other.
  char folder[64];
  char *names;
  picture *pages;
  uint32_t npages;
  // by their id.
  glyph *glyphs;
  uint32_t count;
  // how far inside its edge each pixel of a glyph is, for those shown
  // larger than their page has them. made the first time one is.
  float **fields;
  // how far under the top of a line its characters stand.
  float base;
} face;

// a part of a picture shrunk to a size, where the atlas has it. a key of 0
// is none.
typedef struct {
  uint64_t key;
  float uv[4];
  uint16_t w, h;
} slot;

struct bitmaps {
  face faces[FACE_COUNT];
  bool written;
  picture icons[ICONS_MOST];

  slot *slots;
  uint32_t room, used;
  // the generation of the atlas the slots are in.
  uint64_t generation;
  // the atlas had no room for something asked.
  bool full;
};

/* ========================================================================== */
/* reading.                                                                   */
/* ========================================================================== */

static bool read_picture(const char *name, picture *out) {
  const resource *r = resource_find(name);
  uint8_t *rgba;
  uint32_t width, height;

  if (!r ||
      !gpu_decode_image_of(r->data, r->size, 4096, &rgba, &width, &height)) {
    return false;
  }

  uint8_t *cover = malloc((size_t)width * height);

  if (!cover) {
    free(rgba);
    return false;
  }

  for (size_t i = 0; i < (size_t)width * height; i++) {
    cover[i] = rgba[i * 4 + 3];
  }

  free(rgba);
  *out = (picture){.cover = cover, .width = width, .height = height};
  return true;
}

static uint32_t u16(const uint8_t *p) {
  return p[0] | (uint32_t)p[1] << 8;
}

static uint32_t u32(const uint8_t *p) {
  return u16(p) | u16(p + 2) << 16;
}

static int by_id(const void *a, const void *b) {
  uint32_t x = ((const glyph *)a)->id;
  uint32_t y = ((const glyph *)b)->id;

  return (x > y) - (x < y);
}

// a binary BMFont file: the base of its lines in its second block, the
// names of its pages in its third and its characters in its fourth.
static bool read_face(const char *name, face *f) {
  static constexpr size_t CHAR = 20;
  static constexpr size_t NAME = 14;
  const resource *r = resource_find(name);
  const char *slash = strrchr(name, '/');

  if (!r || r->size < 4 || memcmp(r->data, "BMF", 3) || !slash ||
      (size_t)(slash - name) >= sizeof f->folder) {
    return false;
  }

  memcpy(f->folder, name, (size_t)(slash - name));
  f->folder[slash - name] = 0;

  const uint8_t *data = r->data;
  size_t size = r->size;

  for (size_t at = 4; at + 5 <= size;) {
    uint8_t kind = data[at];
    size_t length = u32(data + at + 1);
    const uint8_t *block = data + at + 5;

    // some of lazer's Noto faces say their first block is a byte longer
    // than it is: it ends where the name of the face does, 14 bytes in.
    if (kind == 1 && at + 5 + NAME < size) {
      const uint8_t *end = memchr(block + NAME, 0, size - at - 5 - NAME);

      length = end ? (size_t)(end - block) + 1 : length;
    }

    at += 5 + length;

    if (at > size) {
      break;
    }

    if (kind == 2 && length >= 10) {
      f->base = (float)u16(block + 2);
      f->npages = u16(block + 8);
    }

    if (kind == 3 && length && !f->names) {
      f->names = malloc(length + 1);

      if (f->names) {
        memcpy(f->names, block, length);
        f->names[length] = 0;
      }
    }

    if (kind != 4 || f->glyphs) {
      continue;
    }

    f->count = (uint32_t)(length / CHAR);
    f->glyphs = calloc(f->count ? f->count : 1, sizeof *f->glyphs);

    if (!f->glyphs) {
      break;
    }

    for (uint32_t i = 0; i < f->count; i++) {
      const uint8_t *c = block + i * CHAR;

      f->glyphs[i] = (glyph){
        .id = u32(c),
        .x = (uint16_t)u16(c + 4),
        .y = (uint16_t)u16(c + 6),
        .w = (uint16_t)u16(c + 8),
        .h = (uint16_t)u16(c + 10),
        .dx = (int16_t)u16(c + 12),
        .dy = (int16_t)u16(c + 14),
        .advance = (int16_t)u16(c + 16),
        .page = c[18],
      };
    }

    qsort(f->glyphs, f->count, sizeof *f->glyphs, by_id);
  }

  if (f->npages && f->names) {
    f->pages = calloc(f->npages, sizeof *f->pages);
  }

  return f->glyphs && f->count && f->pages;
}

// the page a glyph is in, read the first time it is asked. nullptr when it
// cannot be, or when the glyph goes past it.
static const picture *page_of(face *f, const glyph *g) {
  if (g->page >= f->npages) {
    return nullptr;
  }

  picture *p = &f->pages[g->page];

  if (!p->cover && !p->missing) {
    const char *name = f->names;
    char path[160];

    for (uint32_t i = 0; i < g->page; i++) {
      name += strlen(name) + 1;
    }

    snprintf(path, sizeof path, "%s/%s", f->folder, name);
    p->missing = !read_picture(path, p);
  }

  if (!p->cover || g->x + g->w > p->width || g->y + g->h > p->height) {
    return nullptr;
  }

  return p;
}

static void free_pages(face *f) {
  for (uint32_t i = 0; f->pages && i < f->npages; i++) {
    free(f->pages[i].cover);
    f->pages[i] = (picture){};
  }
}

static void free_face(face *f) {
  free_pages(f);
  free(f->pages);
  free(f->names);

  for (uint32_t i = 0; f->fields && i < f->count; i++) {
    free(f->fields[i]);
  }

  free(f->fields);
  free(f->glyphs);
  *f = (face){};
}

// the faces lazer writes its screens with.
static const bitmap_face AHEAD[] = {FACE_LIGHT, FACE_REGULAR, FACE_SEMIBOLD,
                                    FACE_BOLD};

struct bitmaps_ahead {
  const bitmaps *b;
  pthread_t reader;
  bool apart;
  _Atomic bool read;
  picture *pages[countof(AHEAD)];
};

// what tells a face where its pages are is only written as it is loaded.
static void *read_ahead(void *ctx) {
  bitmaps_ahead *a = ctx;

  for (uint32_t i = 0; i < countof(AHEAD); i++) {
    const face *f = &a->b->faces[AHEAD[i]];
    const char *name = f->names;

    a->pages[i] = f->npages ? calloc(f->npages, sizeof *a->pages[i]) : nullptr;

    for (uint32_t p = 0; a->pages[i] && p < f->npages; p++) {
      char path[160];

      snprintf(path, sizeof path, "%s/%s", f->folder, name);
      a->pages[i][p].missing = !read_picture(path, &a->pages[i][p]);
      name += strlen(name) + 1;
    }
  }

  atomic_store(&a->read, true);
  return nullptr;
}

bitmaps_ahead *bitmaps_read_ahead(const bitmaps *b) {
  bitmaps_ahead *a = calloc(1, sizeof *a);

  if (!a) {
    return nullptr;
  }

  a->b = b;
  a->apart = !pthread_create(&a->reader, nullptr, read_ahead, a);

  if (!a->apart) {
    read_ahead(a);
  }

  return a;
}

void bitmaps_ahead_free(bitmaps_ahead *a) {
  if (!a) {
    return;
  }

  if (a->apart) {
    pthread_join(a->reader, nullptr);
  }

  for (uint32_t i = 0; i < countof(AHEAD); i++) {
    const face *f = &a->b->faces[AHEAD[i]];

    for (uint32_t p = 0; a->pages[i] && p < f->npages; p++) {
      free(a->pages[i][p].cover);
    }

    free(a->pages[i]);
  }

  free(a);
}

bool bitmaps_take_ahead(bitmaps *b, bitmaps_ahead *a) {
  if (!atomic_load(&a->read)) {
    return false;
  }

  // those written with meanwhile have theirs already.
  for (uint32_t i = 0; i < countof(AHEAD); i++) {
    face *f = &b->faces[AHEAD[i]];

    for (uint32_t p = 0; a->pages[i] && f->pages && p < f->npages; p++) {
      if (!f->pages[p].cover && !f->pages[p].missing) {
        f->pages[p] = a->pages[i][p];
        a->pages[i][p] = (picture){};
      }
    }
  }

  bitmaps_ahead_free(a);
  return true;
}

bitmaps *bitmaps_new(void) {
  return calloc(1, sizeof(bitmaps));
}

void bitmaps_free(bitmaps *b) {
  if (!b) {
    return;
  }

  for (uint32_t i = 0; i < FACE_COUNT; i++) {
    free_face(&b->faces[i]);
  }

  for (uint32_t i = 0; i < ICONS_MOST; i++) {
    free_picture(&b->icons[i]);
  }

  free(b->slots);
  free(b);
}

bool bitmaps_load_faces(bitmaps *b) {
  b->written = true;

  for (uint32_t i = 0; i < FACE_COUNT; i++) {
    // lazer's own must all be there, the others are gone without.
    if (!read_face(FACES[i], &b->faces[i])) {
      free_face(&b->faces[i]);
      b->written = b->written && i > FACE_BOLD;
    }
  }

  return b->written;
}

bool bitmaps_load_icon(bitmaps *b, uint32_t id, const char *name) {
  if (id >= ICONS_MOST) {
    return false;
  }

  free_picture(&b->icons[id]);
  return read_picture(name, &b->icons[id]);
}

static const glyph *glyph_of(const face *f, uint32_t id) {
  glyph key = {.id = id};

  return f->count ? bsearch(&key, f->glyphs, f->count, sizeof key, by_id)
                  : nullptr;
}

bool bitmaps_load_glyph(bitmaps *b, uint32_t id, bitmap_face from,
                        uint32_t code) {
  if (id >= ICONS_MOST || from >= FACE_COUNT) {
    return false;
  }

  face *f = &b->faces[from];
  const glyph *g = glyph_of(f, code);
  const picture *p = g ? page_of(f, g) : nullptr;

  if (!p || !g->w || !g->h) {
    return false;
  }

  uint8_t *cover = malloc((size_t)g->w * g->h);

  if (!cover) {
    return false;
  }

  for (uint32_t y = 0; y < g->h; y++) {
    memcpy(cover + (size_t)y * g->w,
           p->cover + (size_t)(g->y + y) * p->width + g->x, g->w);
  }

  free_picture(&b->icons[id]);
  b->icons[id] = (picture){.cover = cover, .width = g->w, .height = g->h};
  return true;
}

bool bitmaps_has_icon(const bitmaps *b, uint32_t id) {
  return id < ICONS_MOST && b->icons[id].cover;
}

float bitmaps_icon_aspect(const bitmaps *b, uint32_t id) {
  return bitmaps_has_icon(b, id)
           ? (float)b->icons[id].width / (float)b->icons[id].height
           : 1;
}

const uint8_t *bitmaps_icon_cover(const bitmaps *b, uint32_t id,
                                  uint32_t *width, uint32_t *height) {
  if (!bitmaps_has_icon(b, id)) {
    return nullptr;
  }

  *width = b->icons[id].width;
  *height = b->icons[id].height;
  return b->icons[id].cover;
}

void bitmaps_settle(bitmaps *b) {
  free_pages(&b->faces[FACE_AWESOME]);
  free_pages(&b->faces[FACE_AWESOME_LINES]);
}

/* ========================================================================== */
/* the atlas.                                                                 */
/* ========================================================================== */

// `w` by `h` pixels of `from`, `scale` times as large, into `to`: `tw` by
// `th` pixels with an empty one all around, for what is next to it in the
// atlas to stay out of it. every pixel is the mean of what it covers.
static void shrink(const uint8_t *from, size_t stride, uint32_t w, uint32_t h,
                   float scale_x, float scale_y, uint8_t *to, uint32_t tw,
                   uint32_t th) {
  float *rows = calloc((size_t)tw * h, sizeof *rows);

  memset(to, 0, (size_t)(tw + 2) * (th + 2));

  if (!rows) {
    return;
  }

  for (uint32_t y = 0; y < h; y++) {
    for (uint32_t x = 0; x < tw; x++) {
      float from_x = (float)x / scale_x;
      float to_x = fminf((float)(x + 1) / scale_x, (float)w);
      float sum = 0;

      for (uint32_t i = (uint32_t)from_x; (float)i < to_x; i++) {
        float part = fminf((float)(i + 1), to_x) - fmaxf((float)i, from_x);

        sum += (float)from[y * stride + i] * part;
      }

      rows[(size_t)y * tw + x] = sum * scale_x;
    }
  }

  for (uint32_t x = 0; x < tw; x++) {
    for (uint32_t y = 0; y < th; y++) {
      float from_y = (float)y / scale_y;
      float to_y = fminf((float)(y + 1) / scale_y, (float)h);
      float sum = 0;

      for (uint32_t i = (uint32_t)from_y; (float)i < to_y; i++) {
        float part = fminf((float)(i + 1), to_y) - fmaxf((float)i, from_y);

        sum += rows[(size_t)i * tw + x] * part;
      }

      to[(size_t)(y + 1) * (tw + 2) + x + 1] =
        (uint8_t)fminf(sum * scale_y + 0.5f, 255);
    }
  }

  free(rows);
}

static uint64_t mix(uint64_t x) {
  x ^= x >> 33;
  x *= 0xff51afd7ed558ccdull;
  x ^= x >> 33;
  x *= 0xc4ceb9fe1a85ec53ull;
  x ^= x >> 33;
  return x;
}

static slot *find(bitmaps *b, uint64_t key) {
  for (uint32_t i = (uint32_t)mix(key) & (b->room - 1);;
       i = (i + 1) & (b->room - 1)) {
    if (!b->slots[i].key || b->slots[i].key == key) {
      return &b->slots[i];
    }
  }
}

static bool grow(bitmaps *b) {
  uint32_t room = b->room ? b->room * 2 : 1024;
  slot *old = b->slots;
  uint32_t had = b->room;
  slot *slots = calloc(room, sizeof *slots);

  if (!slots) {
    return false;
  }

  b->slots = slots;
  b->room = room;

  for (uint32_t i = 0; i < had; i++) {
    if (old[i].key) {
      *find(b, old[i].key) = old[i];
    }
  }

  free(old);
  return true;
}

static float *field_of(const uint8_t *from, size_t stride, uint32_t w,
                       uint32_t h);
static void swell(const float *field, uint32_t w, uint32_t h, float scale,
                  uint8_t *to, uint32_t tw, uint32_t th);

// where the atlas has `w` by `h` pixels of `p` from `x` and `y`, `scale`
// times as large. `key` names them at that size. one larger than it is in
// `p` is drawn from `*field`, made here when there is none yet.
static const slot *kept(bitmaps *b, civue_atlas *atlas, uint64_t key,
                        const picture *p, uint32_t x, uint32_t y, uint32_t w,
                        uint32_t h, float scale, float **field) {
  if (b->generation != atlas->generation) {
    if (b->slots) {
      memset(b->slots, 0, b->room * sizeof *b->slots);
    }

    b->used = 0;
    b->generation = atlas->generation;
  }

  if (b->used * 2 >= b->room && !grow(b)) {
    return nullptr;
  }

  slot *s = find(b, key);

  if (s->key) {
    return s;
  }

  uint32_t tw = (uint32_t)ceilf((float)w * scale);
  uint32_t th = (uint32_t)ceilf((float)h * scale);

  if (!tw || !th) {
    return nullptr;
  }

  uint8_t *pixels = malloc((size_t)(tw + 2) * (th + 2));

  if (!pixels) {
    return nullptr;
  }

  const uint8_t *from = p->cover + (size_t)y * p->width + x;

  if (scale > 1 && field && !*field) {
    *field = field_of(from, p->width, w, h);
  }

  if (scale > 1 && field && *field) {
    swell(*field, w, h, scale, pixels, tw, th);
  }
  else {
    shrink(from, p->width, w, h, scale, scale, pixels, tw, th);
  }

  float uv[4];
  bool placed = civue_atlas_insert(atlas, tw + 2, th + 2, pixels, uv);

  free(pixels);

  // a full atlas is left as it is: what the frame drew from it is still
  // to be shown. it starts over before the next one.
  if (!placed) {
    b->full = true;
    return nullptr;
  }

  *s = (slot){.key = key, .w = (uint16_t)tw, .h = (uint16_t)th};
  memcpy(s->uv, uv, sizeof uv);
  b->used++;
  return s;
}

// draws a slot with the top left of what it holds at `x` and `y`, a pixel
// of it `grown` pixels wide and `tall` high.
static void put(civue_draw_list *d, const slot *s, float x, float y,
                float grown, float tall, civue_color color) {
  // half of the empty pixel around is left out. the atlas is read at its
  // nearest pixel, and an edge of the slot falling on the middle of a pixel
  // of the screen read the one next to the slot, which an atlas that
  // started over leaves as it was.
  float du = (s->uv[2] - s->uv[0]) / (float)(s->w + 2) / 2;
  float dv = (s->uv[3] - s->uv[1]) / (float)(s->h + 2) / 2;
  float uv[4] = {s->uv[0] + du, s->uv[1] + dv, s->uv[2] - du, s->uv[3] - dv};

  civue_dl_mask(d,
                (civue_rect){x - grown / 2, y - tall / 2,
                             x + ((float)s->w + 0.5f) * grown,
                             y + ((float)s->h + 0.5f) * tall},
                uv, color, 1);
}

/* ========================================================================== */
/* text.                                                                      */
/* ========================================================================== */

// the character at `*text`, which moves past it. 0 at the end.
static uint32_t next(const char **text) {
  const uint8_t *p = (const uint8_t *)*text;
  uint32_t c = *p;
  uint32_t more = 0;

  if (!c) {
    return 0;
  }

  if (c >= 0xf0) {
    c &= 0x07;
    more = 3;
  }
  else if (c >= 0xe0) {
    c &= 0x0f;
    more = 2;
  }
  else if (c >= 0xc0) {
    c &= 0x1f;
    more = 1;
  }

  p++;

  for (; more && (*p & 0xc0) == 0x80; more--, p++) {
    c = c << 6 | (*p & 0x3f);
  }

  *text = (const char *)p;
  return more ? 0xfffd : c;
}

// whether two faces are of the same weight: their names end alike from
// the last dash, lazer's FontNameNoFamily.
static bool same_weight(bitmap_face a, bitmap_face b) {
  const char *wa = strrchr(FACES[a], '-'), *wb = strrchr(FACES[b], '-');
  size_t na = wa ? strcspn(wa, ".") : 0, nb = wb ? strcspn(wb, ".") : 0;

  return na && na == nb && !memcmp(wa, wb, na);
}

// the glyph of `c` in the face `*which`, or in the first of lazer's other
// faces that has it, which `*which` is then. as TextBuilder looks for it:
// the faces of the same weight first, then all of them. the narrow space
// some languages group digits with is only in Venera.
static const glyph *glyph_in(const bitmaps *b, uint32_t c, bitmap_face *which) {
  bitmap_face asked = *which;
  const glyph *g = glyph_of(&b->faces[asked], c);

  for (uint32_t pass = 0; !g && pass < 2; pass++) {
    for (uint32_t i = 0; !g && i < countof(STORES); i++) {
      if (pass || same_weight(asked, STORES[i])) {
        g = glyph_of(&b->faces[STORES[i]], c);
        *which = g ? STORES[i] : asked;
      }
    }
  }

  return g;
}

// lazer keeps these as wide as they are in a text of fixed width.
static bool never_fixed(uint32_t c) {
  return c == '.' || c == ',' || c == ':' || c == ' ' || c == 0xa0 ||
         c == 0x202f;
}

// what .NET's char.IsWhiteSpace calls a space, which lazer's TextBuilder
// leaves out of how high a line is.
static bool blank(uint32_t c) {
  return c == ' ' || (c >= '\t' && c <= '\r') || c == 0x85 || c == 0xa0 ||
         c == 0x1680 || (c >= 0x2000 && c <= 0x200a) || c == 0x2028 ||
         c == 0x2029 || c == 0x202f || c == 0x205f || c == 0x3000;
}

// goes through `text` as lazer's TextBuilder lays it out, drawing it when
// there is a list to draw on. returns its width.
static float lay(bitmaps *b, civue_draw_list *d, civue_atlas *atlas,
                 const char *text, civue_vec2 at, bitmap_style style,
                 civue_color color, civue_rect *ink) {
  bitmap_face asked = style.face < FACE_COUNT ? style.face : 0;
  const face *f = &b->faces[asked];

  if (!b->written || !f->count || style.size <= 0) {
    return 0;
  }

  float scale = style.size / FACE_SIZE;
  // what is kept is of a size near this one, and shown at this one.
  float near = fmaxf(roundf(style.size / TEXT_STEP), 1) * TEXT_STEP;
  float kept_scale = fminf(near, fmaxf(GROWN_MOST, FACE_SIZE)) / FACE_SIZE;
  float grown = scale / kept_scale;
  const glyph *m = glyph_of(f, 'm');
  float x = 0;
  bool first = true;

  for (uint32_t c; (c = next(&text));) {
    bitmap_face from = asked;
    const glyph *g = glyph_in(b, c, &from);

    if (!g && !(g = glyph_in(b, FALLBACK, &from))) {
      continue;
    }

    face *in = &b->faces[from];
    // one of another face stands on the line of the face asked.
    float lower = from == asked ? 0 : f->base - in->base;
    bool fixed = style.fixed && m && !never_fixed(c);
    float dx = fixed ? (float)(m->w - g->w) / 2 : (float)g->dx;
    float advance = fixed ? (float)m->w : (float)g->advance;

    if (!first) {
      x += style.spacing;
    }

    if (ink && g->w && g->h && !blank(c)) {
      civue_rect r = {
        at.x + x + dx * scale,
        at.y + ((float)g->dy + lower) * scale,
        at.x + x + (dx + (float)g->w) * scale,
        at.y + ((float)g->dy + lower + (float)g->h) * scale,
      };
      bool none = ink->x1 <= ink->x0;

      *ink = none ? r
                  : (civue_rect){fmin(ink->x0, r.x0), fmin(ink->y0, r.y0),
                                 fmax(ink->x1, r.x1), fmax(ink->y1, r.y1)};
    }

    if (d && g->w && g->h) {
      uint64_t key = 1ull << 63 | (uint64_t)from << 56 |
                     (uint64_t)(uint32_t)(near / TEXT_STEP) << 32 | g->id;
      const picture *p = page_of(in, g);

      if (!in->fields) {
        in->fields = calloc(in->count, sizeof *in->fields);
      }

      float **field = in->fields ? &in->fields[g - in->glyphs] : nullptr;
      const slot *s =
        p ? kept(b, atlas, key, p, g->x, g->y, g->w, g->h, kept_scale, field)
          : nullptr;

      if (s) {
        put(d, s, (float)at.x + x + dx * scale,
            (float)at.y + ((float)g->dy + lower) * scale, grown, grown, color);
      }
    }

    x += advance * scale;
    first = false;
  }

  return x;
}

// a glyph grown is drawn from its edge, found again in the coverage of its
// pixels: a point of it in each pixel it crosses, with the way into what
// it covers. a pixel of what is grown takes the line of the nearest point,
// blended with the ones about as near, this many pixels of the face apart,
// and those nearer than REACH.
static constexpr float EDGE_SOFT = 0.5f;
static constexpr float EDGE_REACH = 1.5f;

typedef struct {
  float x, y, nx, ny;
} edge_point;

static float cover_at(const uint8_t *c, int32_t w, int32_t h, int32_t x,
                      int32_t y) {
  bool in = x >= 0 && y >= 0 && x < w && y < h;

  return in ? (float)c[(size_t)y * (size_t)w + (size_t)x] / 255 : 0;
}

// how far the edge is from the middle of a pixel covering `a` of it, the
// way into what it covers being `nx` and `ny`: a straight edge cuts a
// triangle near a corner of the pixel, or a band across it. Gustavson's.
static float edge_from(float nx, float ny, float a) {
  float big = fmaxf(fabsf(nx), fabsf(ny));
  float small = fminf(fabsf(nx), fabsf(ny));
  float corner = 0.5f * small / big;

  if (a < corner) {
    return 0.5f * (big + small) - sqrtf(2 * big * small * a);
  }

  if (a > 1 - corner) {
    return sqrtf(2 * big * small * (1 - a)) - 0.5f * (big + small);
  }

  return (0.5f - a) * big;
}

// the points of the edge of `c`, by the pixel each falls in: those of the
// pixel `i` go from `starts[i]` to `starts[i + 1]`. the middle of a pixel
// is half a pixel in. an edge between a pixel covered and one not passes
// between them.
static edge_point *edges_of(const uint8_t *c, int32_t w, int32_t h,
                            uint32_t **starts) {
  size_t pixels = (size_t)w * (size_t)h;
  edge_point *found = malloc(pixels * 3 * sizeof *found);
  edge_point *points = malloc(pixels * 3 * sizeof *points);
  uint32_t *start = calloc(pixels + 1, sizeof *start);
  uint32_t count = 0;

  if (!found || !points || !start) {
    free(found);
    free(points);
    free(start);
    return nullptr;
  }

  float root = sqrtf(2);

  for (int32_t y = 0; y < h; y++) {
    for (int32_t x = 0; x < w; x++) {
      uint8_t v = c[(size_t)y * (size_t)w + (size_t)x];
      float right = cover_at(c, w, h, x + 1, y);
      float below = cover_at(c, w, h, x, y + 1);

      if (v > 0 && v < 255) {
        float up_left = cover_at(c, w, h, x - 1, y - 1);
        float up = cover_at(c, w, h, x, y - 1);
        float up_right = cover_at(c, w, h, x + 1, y - 1);
        float left = cover_at(c, w, h, x - 1, y);
        float down_left = cover_at(c, w, h, x - 1, y + 1);
        float down_right = cover_at(c, w, h, x + 1, y + 1);
        // Sobel's, weighed for it to be the same whichever way the edge
        // goes.
        float gx = up_right + root * right + down_right - up_left -
                   root * left - down_left;
        float gy = down_left + root * below + down_right - up_left - root * up -
                   up_right;
        float length = hypotf(gx, gy);

        if (length > 1e-4f) {
          float nx = gx / length, ny = gy / length;
          float far = edge_from(nx, ny, (float)v / 255);

          found[count++] = (edge_point){(float)x + 0.5f + nx * far,
                                        (float)y + 0.5f + ny * far, nx, ny};
        }
      }

      bool full = v == 255, empty = v == 0;

      if ((full && right == 0) || (empty && right == 1)) {
        found[count++] =
          (edge_point){(float)x + 1, (float)y + 0.5f, full ? -1 : 1, 0};
      }

      if ((full && below == 0) || (empty && below == 1)) {
        found[count++] =
          (edge_point){(float)x + 0.5f, (float)y + 1, 0, full ? -1 : 1};
      }
    }
  }

  // sorted by the pixel each falls in.
  for (uint32_t i = 0; i < count; i++) {
    int32_t x = (int32_t)found[i].x, y = (int32_t)found[i].y;

    x = x < 0 ? 0 : x >= w ? w - 1 : x;
    y = y < 0 ? 0 : y >= h ? h - 1 : y;
    start[(size_t)y * (size_t)w + (size_t)x + 1]++;
  }

  for (size_t i = 0; i < pixels; i++) {
    start[i + 1] += start[i];
  }

  for (uint32_t i = 0; i < count; i++) {
    int32_t x = (int32_t)found[i].x, y = (int32_t)found[i].y;

    x = x < 0 ? 0 : x >= w ? w - 1 : x;
    y = y < 0 ? 0 : y >= h ? h - 1 : y;
    points[start[(size_t)y * (size_t)w + (size_t)x]++] = found[i];
  }

  // each start was moved to the end of its pixel.
  memmove(start + 1, start, pixels * sizeof *start);
  start[0] = 0;
  free(found);
  *starts = start;
  return points;
}

// how far inside the edge `x` and `y` are, in pixels of the face, or NAN
// when no point of it is as near as EDGE_REACH.
static float inside_edge(const edge_point *points, const uint32_t *starts,
                         int32_t w, int32_t h, float x, float y) {
  int32_t cx = (int32_t)x, cy = (int32_t)y;
  int32_t x0 = cx - 2 < 0 ? 0 : cx - 2, x1 = cx + 2 >= w ? w - 1 : cx + 2;
  int32_t y0 = cy - 2 < 0 ? 0 : cy - 2, y1 = cy + 2 >= h ? h - 1 : cy + 2;
  float nearest = EDGE_REACH * EDGE_REACH;

  for (int32_t j = y0; j <= y1; j++) {
    for (int32_t i = x0; i <= x1; i++) {
      size_t at = (size_t)j * (size_t)w + (size_t)i;

      for (uint32_t k = starts[at]; k < starts[at + 1]; k++) {
        float dx = x - points[k].x, dy = y - points[k].y;

        nearest = fminf(nearest, dx * dx + dy * dy);
      }
    }
  }

  if (nearest >= EDGE_REACH * EDGE_REACH) {
    return NAN;
  }

  float sum = 0, weights = 0;

  for (int32_t j = y0; j <= y1; j++) {
    for (int32_t i = x0; i <= x1; i++) {
      size_t at = (size_t)j * (size_t)w + (size_t)i;

      for (uint32_t k = starts[at]; k < starts[at + 1]; k++) {
        float dx = x - points[k].x, dy = y - points[k].y;
        float far = dx * dx + dy * dy;

        if (far < EDGE_REACH * EDGE_REACH) {
          float weight = expf((nearest - far) / (EDGE_SOFT * EDGE_SOFT));

          sum += weight * (dx * points[k].nx + dy * points[k].ny);
          weights += weight;
        }
      }
    }
  }

  return sum / weights;
}

// how far inside its edge the middle of each pixel of `w` by `h` of `from`
// is, in pixels, with a pixel of nothing all around. one too far from the
// edge is as far as the edge is looked for.
static float *field_of(const uint8_t *from, size_t stride, uint32_t w,
                       uint32_t h) {
  int32_t sw = (int32_t)w + 2, sh = (int32_t)h + 2;
  uint8_t *flat = calloc((size_t)sw * (size_t)sh, 1);
  float *field =
    flat ? malloc((size_t)sw * (size_t)sh * sizeof *field) : nullptr;

  if (!field) {
    free(flat);
    return nullptr;
  }

  for (uint32_t y = 0; y < h; y++) {
    memcpy(flat + (size_t)(y + 1) * (size_t)sw + 1, from + y * stride, w);
  }

  uint32_t *starts = nullptr;
  edge_point *points = edges_of(flat, sw, sh, &starts);

  for (int32_t y = 0; y < sh; y++) {
    for (int32_t x = 0; x < sw; x++) {
      float in = points ? inside_edge(points, starts, sw, sh, (float)x + 0.5f,
                                      (float)y + 0.5f)
                        : NAN;
      float far = (cover_at(flat, sw, sh, x, y) - 0.5f) * 2 * EDGE_REACH;

      field[(size_t)y * (size_t)sw + (size_t)x] = isnan(in) ? far : in;
    }
  }

  free(points);
  free(starts);
  free(flat);
  return field;
}

// the `w` by `h` pixels a field is of, `scale` times as large, into `to`
// as shrink leaves it. the edge is a pixel wide again once grown.
static void swell(const float *field, uint32_t w, uint32_t h, float scale,
                  uint8_t *to, uint32_t tw, uint32_t th) {
  uint32_t sw = w + 2, sh = h + 2;

  memset(to, 0, (size_t)(tw + 2) * (th + 2));

  for (uint32_t j = 0; j < th; j++) {
    // the middle of the first pixel of the field is half a pixel in, and
    // the first one is the nothing around.
    float y = fminf(((float)j + 0.5f) / scale + 0.5f, (float)sh - 1);
    uint32_t y0 = y < (float)sh - 1 ? (uint32_t)y : sh - 2;
    float fy = y - (float)y0;
    const float *above = field + (size_t)y0 * sw;
    const float *below = above + sw;

    for (uint32_t i = 0; i < tw; i++) {
      float x = fminf(((float)i + 0.5f) / scale + 0.5f, (float)sw - 1);
      uint32_t x0 = x < (float)sw - 1 ? (uint32_t)x : sw - 2;
      float fx = x - (float)x0;
      float top = above[x0] + (above[x0 + 1] - above[x0]) * fx;
      float bottom = below[x0] + (below[x0 + 1] - below[x0]) * fx;
      float in = top + (bottom - top) * fy;
      float v = fminf(fmaxf(in * scale + 0.5f, 0), 1);

      to[(size_t)(j + 1) * (tw + 2) + i + 1] = (uint8_t)lroundf(v * 255);
    }
  }
}

// the face of the character `i` of a text, and how much lower than the
// first it stands.
static face *face_at(bitmaps *b, const bitmap_face *faces, uint32_t i,
                     float *lower) {
  face *f = faces[i] < FACE_COUNT ? &b->faces[faces[i]] : nullptr;
  face *first = faces[0] < FACE_COUNT ? &b->faces[faces[0]] : nullptr;

  *lower = f && first ? first->base - f->base : 0;
  return f && f->count ? f : nullptr;
}

uint8_t *bitmaps_render(bitmaps *b, const char *text, const bitmap_face *faces,
                        const float *spacing, float scale, uint32_t *width,
                        uint32_t *height) {
  float x = 0, left = 0, right = 0, top = 0, bottom = 0;
  bool any = false;

  if (scale <= 0) {
    return nullptr;
  }

  uint32_t n = 0;

  // what it covers, in pixels of the face.
  for (const char *t = text; *t;) {
    float lower = 0;
    face *f = face_at(b, faces, n++, &lower);
    uint32_t c = next(&t);
    const glyph *g = f ? glyph_of(f, c) : nullptr;

    if (!g) {
      continue;
    }

    x += any ? spacing[n - 1] : 0;

    float x0 = x + (float)g->dx;
    float y0 = (float)g->dy + lower;

    left = any ? fminf(left, x0) : x0;
    right = any ? fmaxf(right, x0 + (float)g->w) : x0 + (float)g->w;
    top = any ? fminf(top, y0) : y0;
    bottom = any ? fmaxf(bottom, y0 + (float)g->h) : y0 + (float)g->h;
    any = true;
    x += (float)g->advance;
  }

  if (!any) {
    return nullptr;
  }

  int32_t sw = (int32_t)ceilf(right - left) + 2;
  int32_t sh = (int32_t)ceilf(bottom - top) + 2;
  uint8_t *flat = calloc((size_t)sw * (size_t)sh, 1);
  uint32_t w = (uint32_t)ceilf((float)sw * scale);
  uint32_t h = (uint32_t)ceilf((float)sh * scale);
  uint8_t *out = flat ? malloc((size_t)w * h) : nullptr;

  if (!out) {
    free(flat);
    return nullptr;
  }

  x = 0;
  n = 0;

  bool drawn = false;

  for (const char *t = text; *t;) {
    float lower = 0;
    face *f = face_at(b, faces, n++, &lower);
    uint32_t c = next(&t);
    const glyph *g = f ? glyph_of(f, c) : nullptr;
    const picture *p = g ? page_of(f, g) : nullptr;

    if (!g) {
      continue;
    }

    x += drawn ? spacing[n - 1] : 0;
    drawn = true;

    int32_t gx = (int32_t)lroundf(x + (float)g->dx - left) + 1;
    int32_t gy = (int32_t)lroundf((float)g->dy + lower - top) + 1;

    for (uint32_t j = 0; p && j < g->h; j++) {
      for (uint32_t i = 0; i < g->w; i++) {
        uint8_t v = p->cover[(size_t)(g->y + j) * p->width + g->x + i];
        uint8_t *to =
          &flat[(size_t)(gy + (int32_t)j) * (size_t)sw + (size_t)gx + i];

        *to = v > *to ? v : *to;
      }
    }

    x += (float)g->advance;
  }

  // the edge of a glyph is a pixel wide in the face, and made a pixel wide
  // again when grown.
  float edge = fmaxf(scale, 1);
  uint32_t *starts = nullptr;
  edge_point *points = edges_of(flat, sw, sh, &starts);

  for (uint32_t j = 0; j < h; j++) {
    for (uint32_t i = 0; i < w; i++) {
      float x = ((float)i + 0.5f) / scale, y = ((float)j + 0.5f) / scale;
      float in = points ? inside_edge(points, starts, sw, sh, x, y) : NAN;
      float v = isnan(in) ? cover_at(flat, sw, sh, (int32_t)x, (int32_t)y)
                          : in * edge + 0.5f;

      out[(size_t)j * w + i] = (uint8_t)lroundf(fminf(fmaxf(v, 0), 1) * 255);
    }
  }

  free(points);
  free(starts);
  free(flat);
  *width = w;
  *height = h;
  return out;
}

float bitmaps_width(const bitmaps *b, const char *text, bitmap_style style) {
  // nothing is drawn, and nothing of it changes then.
  return lay((bitmaps *)b, nullptr, nullptr, text, (civue_vec2){}, style,
             (civue_color){}, nullptr);
}

civue_rect bitmaps_ink(const bitmaps *b, const char *text, bitmap_style style) {
  civue_rect ink = {};

  lay((bitmaps *)b, nullptr, nullptr, text, (civue_vec2){}, style,
      (civue_color){}, &ink);
  return ink;
}

bool bitmaps_full(bitmaps *b) {
  bool full = b->full;

  b->full = false;
  return full;
}

void bitmaps_text(bitmaps *b, civue_draw_list *d, civue_atlas *atlas,
                  const char *text, civue_vec2 at, bitmap_style style,
                  civue_color color) {
  lay(b, d, atlas, text, at, style, color, nullptr);
}

/* ========================================================================== */
/* icons.                                                                     */
/* ========================================================================== */

void bitmaps_icon(bitmaps *b, civue_draw_list *d, civue_atlas *atlas,
                  uint32_t id, civue_rect r, civue_color color) {
  if (!bitmaps_has_icon(b, id)) {
    return;
  }

  picture *p = &b->icons[id];
  float width = (float)(r.x1 - r.x0);
  float height = (float)(r.y1 - r.y0);
  float side = fmaxf(width, height);

  if (side <= 0) {
    return;
  }

  // kept at the larger of its sides, for one squeezed to stay sharp.
  float near = fmaxf(roundf(side / ICON_STEP), 1) * ICON_STEP;
  float most = (float)(p->width > p->height ? p->width : p->height);
  float scale = fminf(near, fmaxf(GROWN_MOST, most)) / most;
  uint64_t key =
    1ull << 62 | (uint64_t)id << 32 | (uint32_t)(scale * most / ICON_STEP);
  const slot *s =
    kept(b, atlas, key, p, 0, 0, p->width, p->height, scale, &p->field);

  if (s) {
    put(d, s, (float)r.x0, (float)r.y0, width / ((float)p->width * scale),
        height / ((float)p->height * scale), color);
  }
}

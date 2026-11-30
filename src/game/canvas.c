#include "canvas.h"

#include "gpu.h"
#include "resources.h"
#include "shapes.h"

#include <math.h>
#include <stdcountof.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static constexpr civue_color BACKDROP = {0.035f, 0.035f, 0.06f, 1};
static constexpr uint32_t ATLAS_FULL = CIVUE_ATLAS_SIZE / 2;
static constexpr uint32_t ATLAS_GAIN = CIVUE_ATLAS_SIZE / 8;

// where lazer has each of them, in the order of canvas_icon_kind: a picture
// of its own, or a character of Font Awesome.
typedef struct {
  const char *picture;
  bitmap_face face;
  uint32_t code;
} icon_source;

static const icon_source SOURCES[ICON_COUNT] = {
  [ICON_GEAR] = {.picture = "settings"},
  [ICON_HOME] = {.picture = "home"},
  [ICON_OSU] = {.picture = "RulesetOsu"},
  [ICON_TAIKO] = {.picture = "RulesetTaiko"},
  [ICON_CATCH] = {.picture = "RulesetCatch"},
  [ICON_MANIA] = {.picture = "RulesetMania"},
  [ICON_NEWS] = {.picture = "news"},
  [ICON_CODE] = {.picture = "changelog-b"},
  [ICON_BOOK] = {.picture = "wiki"},
  [ICON_PODIUM] = {.picture = "ranking"},
  [ICON_MAPLIST] = {.picture = "beatmap"},
  [ICON_CHAT] = {.picture = "chat"},
  [ICON_SOCIAL] = {.picture = "global"},
  [ICON_MUSIC] = {.picture = "music"},
  [ICON_BELL] = {.picture = "notification"},
  [ICON_BACK] = {.picture = "prev-circle"},
  [ICON_PENCIL] = {.picture = "EditCircle"},
  [ICON_X] = {.picture = "cross-circle"},
  [ICON_PEOPLE] = {.picture = "online"},
  [ICON_TROPHY] = {.picture = "tournament"},
  [ICON_PLAYER] = {.picture = "player"},
  [ICON_LOGO] = {.picture = "Logo"},
  [ICON_DAILY] = {.picture = "daily-challenge"},
  [ICON_PLAY] = {.picture = "play"},
  [ICON_CLOCK] = {.picture = "clock"},
  [ICON_METRONOME] = {.picture = "metronome"},
  [ICON_HEART] = {.face = FACE_AWESOME, .code = 0xf004},
  [ICON_HEART_LINE] = {.face = FACE_AWESOME_LINES, .code = 0xf004},
  [ICON_BULB] = {.face = FACE_AWESOME, .code = 0xf0eb},
  [ICON_STAR] = {.face = FACE_AWESOME, .code = 0xf005},
  [ICON_EYE] = {.face = FACE_AWESOME, .code = 0xf06e},
  [ICON_PREVIOUS] = {.face = FACE_AWESOME, .code = 0xf048},
  [ICON_NEXT] = {.face = FACE_AWESOME, .code = 0xf051},
  [ICON_PLAY_ROUND] = {.face = FACE_AWESOME_LINES, .code = 0xf144},
  [ICON_PAUSE_ROUND] = {.face = FACE_AWESOME_LINES, .code = 0xf28b},
  [ICON_SHUFFLE] = {.face = FACE_AWESOME, .code = 0xf074},
  [ICON_LINES] = {.face = FACE_AWESOME, .code = 0xf0c9},
  [ICON_SEARCH] = {.face = FACE_AWESOME, .code = 0xf002},
  [ICON_DOWN] = {.face = FACE_AWESOME, .code = 0xf078},
  [ICON_LEFT] = {.face = FACE_AWESOME, .code = 0xf053},
  [ICON_RIGHT] = {.face = FACE_AWESOME, .code = 0xf054},
  [ICON_SWAP] = {.face = FACE_AWESOME, .code = 0xf362},
  [ICON_COG] = {.face = FACE_AWESOME, .code = 0xf013},
  [ICON_WARNING] = {.face = FACE_AWESOME, .code = 0xf06a},
  [ICON_USER_LOCK] = {.face = FACE_AWESOME, .code = 0xf502},
  [ICON_PLUS] = {.face = FACE_AWESOME, .code = 0xf067},
  [ICON_MINUS] = {.face = FACE_AWESOME, .code = 0xf068},
  [ICON_PLUS_SQUARE] = {.face = FACE_AWESOME, .code = 0xf0fe},
  [ICON_MINUS_SQUARE] = {.face = FACE_AWESOME, .code = 0xf146},
  [ICON_TRASH] = {.face = FACE_AWESOME, .code = 0xf1f8},
  [ICON_PENCIL_ALT] = {.face = FACE_AWESOME, .code = 0xf303},
  [ICON_CHECK] = {.face = FACE_AWESOME, .code = 0xf00c},
  [ICON_DOWNLOAD] = {.face = FACE_AWESOME, .code = 0xf019},
  [ICON_CHECK_CIRCLE] = {.face = FACE_AWESOME, .code = 0xf058},
  [ICON_TIMES] = {.face = FACE_AWESOME, .code = 0xf00d},
  [ICON_TIMES_CIRCLE] = {.face = FACE_AWESOME, .code = 0xf057},
  [ICON_ERASER] = {.face = FACE_AWESOME, .code = 0xf12d},
  [ICON_BOOK_SOLID] = {.face = FACE_AWESOME, .code = 0xf02d},
  [ICON_EXCLAMATION] = {.face = FACE_AWESOME, .code = 0xf071},
  [ICON_QUESTION] = {.face = FACE_AWESOME, .code = 0xf059},
  [ICON_UNDO] = {.face = FACE_AWESOME, .code = 0xf0e2},
  [ICON_SYNC] = {.face = FACE_AWESOME, .code = 0xf2f1},
  [ICON_UP] = {.face = FACE_AWESOME, .code = 0xf077},
  [ICON_EYE_SLASH] = {.face = FACE_AWESOME, .code = 0xf070},
  [ICON_LINK] = {.face = FACE_AWESOME, .code = 0xf0c1},
  [ICON_COPY] = {.face = FACE_AWESOME, .code = 0xf0c5},
  [ICON_CIRCLE] = {.face = FACE_AWESOME, .code = 0xf111},
  [ICON_DOT_CIRCLE] = {.face = FACE_AWESOME, .code = 0xf192},
  [ICON_SORT_UP] = {.face = FACE_AWESOME, .code = 0xf0de},
  [ICON_SORT_DOWN] = {.face = FACE_AWESOME, .code = 0xf0dd},
  [ICON_VOLUME_UP] = {.face = FACE_AWESOME, .code = 0xf028},
  [ICON_VOLUME_MUTE] = {.face = FACE_AWESOME, .code = 0xf6a9},
  [ICON_NOTCH] = {.face = FACE_AWESOME, .code = 0xf1ce},
  [ICON_LEFT_CIRCLE] = {.picture = "LeftCircle"},
  [ICON_SKIN] = {.picture = "skin-b"},
  [ICON_INPUT] = {.picture = "input"},
  [ICON_INTERFACE] = {.picture = "user-interface"},
  [ICON_GAMEPLAY] = {.picture = "gameplay-c"},
  [ICON_AUDIO] = {.picture = "audio"},
  [ICON_GRAPHICS] = {.picture = "graphics"},
  [ICON_MAINTENANCE] = {.picture = "maintenance"},
  [ICON_TRIANGLE] = {.face = FACE_AWESOME, .code = 0xf071},
  [ICON_INFO] = {.face = FACE_AWESOME, .code = 0xf05a},
  [ICON_GLOBE] = {.face = FACE_AWESOME, .code = 0xf0ac},
  [ICON_EDITOR_SELECT] = {.picture = "Editor/select"},
  [ICON_REDO] = {.face = FACE_AWESOME, .code = 0xf01e},
  [ICON_KEY] = {.face = FACE_AWESOME, .code = 0xf084},
};

static void dress(canvas *c) {
  char name[128];

  bitmaps_load_faces(c->bitmaps);

  for (uint32_t i = 0; i < ICON_COUNT; i++) {
    if (SOURCES[i].picture) {
      snprintf(name, sizeof name, "Textures/Icons/%s.png", SOURCES[i].picture);
      bitmaps_load_icon(c->bitmaps, i, name);
    }
    else {
      bitmaps_load_glyph(c->bitmaps, i, SOURCES[i].face, SOURCES[i].code);
    }
  }

  bitmaps_settle(c->bitmaps);

  c->pointer = canvas_image_built(c, "Textures/Cursor/menu-cursor.png");
  // lazer's is pink, aoku's is the blue of its logo.
  c->pointer_light =
    canvas_light_built(c, "Textures/Cursor/menu-cursor-additive.png", 0x66abff);
}

canvas *canvas_new(void *device, void *queue) {
  canvas *c = calloc(1, sizeof *c);

  if (!c) {
    return nullptr;
  }

  c->device = device;
  c->density = 1;
  c->gfx = civue_gfx_new(device);
  c->bitmaps = bitmaps_new();
  c->shapes = shapes_new();

  if (!c->gfx || !c->bitmaps || !c->shapes) {
    canvas_free(c);
    return nullptr;
  }

  // what is drawn into a texture is drawn before the frame that shows it
  // when both go through the same queue.
  c->queue = queue ? queue : civue_gfx_queue(c->gfx);
  c->blurs = gpu_blurs(c->device);
  dress(c);

  return c;
}

// frames a blur stays as it is before it counts as still.
static constexpr uint64_t BLUR_STILL = 120;

static void blur_free(canvas *c, canvas_blur *b) {
  if (b->shown) {
    civue_gfx_free_texture(c->gfx, b->shown);
  }

  gpu_release(b->source);
  gpu_release(b->target);
  gpu_release(b->scratch);
  *b = (canvas_blur){};
}

void canvas_free(canvas *c) {
  if (!c) {
    return;
  }

  civue_dl_free(&c->list);
  bitmaps_free(c->bitmaps);
  shapes_free(c->shapes);

  if (c->gfx) {
    for (uint32_t i = 0; i < countof(c->blurred); i++) {
      blur_free(c, &c->blurred[i]);
    }

    canvas_image_free(c, &c->backdrop);
    canvas_image_free(c, &c->previous);
    canvas_image_free(c, &c->pointer);
    canvas_image_free(c, &c->pointer_light);
    civue_gfx_free(c->gfx);
  }

  gpu_release(c->blurs);
  free(c);
}

void canvas_resize(canvas *c, uint32_t width, uint32_t height) {
  c->width = width;
  c->height = height;
}

canvas_image canvas_image_of(canvas *c, const uint8_t *rgba, uint32_t width,
                             uint32_t height) {
  return (canvas_image){
    .texture = civue_gfx_upload_image(c->gfx, width, height, rgba),
    .width = width,
    .height = height,
  };
}

// a picture is cut when that spares it this much of itself.
static constexpr float CUT_WORTH = 0.25f;

canvas_image canvas_image_cut(canvas *c, const uint8_t *rgba, uint32_t width,
                              uint32_t height) {
  uint32_t x0 = width, y0 = height, x1 = 0, y1 = 0;

  for (uint32_t y = 0; y < height; y++) {
    const uint8_t *row = rgba + (size_t)y * width * 4;
    uint32_t pixel;
    uint32_t first = 0, last = width;

    for (; first < width; first++) {
      memcpy(&pixel, row + (size_t)first * 4, sizeof pixel);

      if (pixel) {
        break;
      }
    }

    if (first == width) {
      continue;
    }

    for (; last > first; last--) {
      memcpy(&pixel, row + (size_t)(last - 1) * 4, sizeof pixel);

      if (pixel) {
        break;
      }
    }

    x0 = first < x0 ? first : x0;
    x1 = last > x1 ? last : x1;
    y0 = y < y0 ? y : y0;
    y1 = y + 1;
  }

  // nothing of it is drawn: one pixel of it stands for it.
  if (x1 <= x0) {
    x0 = y0 = 0;
    x1 = width ? 1 : 0;
    y1 = height ? 1 : 0;
  }

  // an empty pixel is kept around it, for its edge to fade as it did.
  x0 -= x0 ? 1 : 0;
  y0 -= y0 ? 1 : 0;
  x1 += x1 < width ? 1 : 0;
  y1 += y1 < height ? 1 : 0;

  uint32_t w = x1 - x0;
  uint32_t h = y1 - y0;
  size_t whole = (size_t)width * height;
  uint8_t *kept = nullptr;

  if (!whole || (float)((size_t)w * h) > (1 - CUT_WORTH) * (float)whole ||
      !(kept = malloc((size_t)w * h * 4))) {
    return canvas_image_of(c, rgba, width, height);
  }

  for (uint32_t y = 0; y < h; y++) {
    memcpy(kept + (size_t)y * w * 4, rgba + ((size_t)(y0 + y) * width + x0) * 4,
           (size_t)w * 4);
  }

  canvas_image image = {
    .texture = civue_gfx_upload_image(c->gfx, w, h, kept),
    .width = width,
    .height = height,
    .part = {(float)x0 / (float)width, (float)y0 / (float)height,
             (float)x1 / (float)width, (float)y1 / (float)height},
  };

  free(kept);
  return image;
}

void canvas_image_put(canvas *c, const canvas_image *image, civue_rect r,
                      const float uv[4], const float tint[4]) {
  const float *p = image->part;

  if (p[2] <= 0) {
    civue_dl_image_tinted(&c->list, image->texture, r, uv, tint, false);
    return;
  }

  // what is asked of it and kept, the rest of it is empty.
  float u0 = fmaxf(uv[0], p[0]);
  float v0 = fmaxf(uv[1], p[1]);
  float u1 = fminf(uv[2], p[2]);
  float v1 = fminf(uv[3], p[3]);

  if (u0 >= u1 || v0 >= v1) {
    return;
  }

  double kx = (r.x1 - r.x0) / (double)(uv[2] - uv[0]);
  double ky = (r.y1 - r.y0) / (double)(uv[3] - uv[1]);

  civue_dl_image_tinted(
    &c->list, image->texture,
    (civue_rect){
      r.x0 + (double)(u0 - uv[0]) * kx, r.y0 + (double)(v0 - uv[1]) * ky,
      r.x0 + (double)(u1 - uv[0]) * kx, r.y0 + (double)(v1 - uv[1]) * ky},
    (float[4]){(u0 - p[0]) / (p[2] - p[0]), (v0 - p[1]) / (p[3] - p[1]),
               (u1 - p[0]) / (p[2] - p[0]), (v1 - p[1]) / (p[3] - p[1])},
    tint, false);
}

canvas_image canvas_light_of(canvas *c, const uint8_t *rgba, uint32_t width,
                             uint32_t height) {
  size_t count = (size_t)width * height;
  uint8_t *light = malloc(count * 4);
  canvas_image image = {};

  if (!light) {
    return image;
  }

  // a premultiplied color that covers nothing is added to what is under.
  for (size_t i = 0; i < count; i++) {
    memcpy(&light[i * 4], &rgba[i * 4], 3);
    light[i * 4 + 3] = 0;
  }

  image = canvas_image_of(c, light, width, height);
  free(light);
  return image;
}

canvas_image canvas_light_built(canvas *c, const char *name, uint32_t rgb) {
  const resource *r = resource_find(name);
  canvas_image image = {};
  uint8_t *rgba;
  uint32_t width, height;

  if (!r ||
      !gpu_decode_image_of(r->data, r->size, 1920, &rgba, &width, &height)) {
    return image;
  }

  for (size_t i = 0; i < (size_t)width * height; i++) {
    rgba[i * 4] = (uint8_t)(rgba[i * 4] * (rgb >> 16 & 255) / 255);
    rgba[i * 4 + 1] = (uint8_t)(rgba[i * 4 + 1] * (rgb >> 8 & 255) / 255);
    rgba[i * 4 + 2] = (uint8_t)(rgba[i * 4 + 2] * (rgb & 255) / 255);
  }

  image = canvas_light_of(c, rgba, width, height);
  free(rgba);
  return image;
}

canvas_image canvas_light(canvas *c, uint32_t rgb) {
  uint8_t pixels[16] = {(uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8),
                        (uint8_t)rgb};

  return canvas_image_of(c, pixels, 2, 2);
}

canvas_image canvas_image_load(canvas *c, const char *path) {
  canvas_image image = {};
  uint8_t *rgba;
  uint32_t width, height;

  if (path && gpu_decode_image(path, 1920, &rgba, &width, &height)) {
    image = canvas_image_of(c, rgba, width, height);
    free(rgba);
  }

  return image;
}

canvas_image canvas_image_built(canvas *c, const char *name) {
  const resource *r = resource_find(name);
  canvas_image image = {};
  uint8_t *rgba;
  uint32_t width, height;

  if (r &&
      gpu_decode_image_of(r->data, r->size, 1920, &rgba, &width, &height)) {
    image = canvas_image_of(c, rgba, width, height);
    free(rgba);
  }

  return image;
}

const canvas_image *canvas_spare_image(canvas *c, canvas_spare *s) {
  if (!s || !s->name) {
    return nullptr;
  }

  if (!s->read) {
    s->read = true;
    s->image = canvas_image_built(c, s->name);
  }

  return s->image.texture ? &s->image : nullptr;
}

void canvas_image_free(canvas *c, canvas_image *image) {
  if (image->texture) {
    civue_gfx_free_texture(c->gfx, image->texture);
  }

  *image = (canvas_image){};
}

void canvas_set_backdrop(canvas *c, canvas_image image) {
  canvas_image_free(c, &c->previous);
  c->previous = c->backdrop;
  c->backdrop = image;
}

void canvas_load_backdrop(canvas *c, const char *path) {
  canvas_set_backdrop(c, canvas_image_load(c, path));
}

static void atlases_of(canvas *c, civue_atlas *out[2]) {
  out[0] = civue_gfx_atlas(c->gfx);
  out[1] = civue_gfx_color_atlas(c->gfx);
}

void canvas_clear(canvas *c) {
  civue_atlas *atlases[2];

  atlases_of(c, atlases);

  // an atlas never starts over while a frame is drawn: what the frame had
  // drawn from it would show what came after. one half full starts over
  // here instead, where no frame holds any of it, as long as that frees
  // something, and so does the one of masks when the last frame had no
  // room in it.
  bool full = bitmaps_full(c->bitmaps) || c->full;

  c->full = false;

  for (uint32_t i = 0; i < 2; i++) {
    civue_atlas *a = atlases[i];

    if ((!i && full) ||
        (a->top > ATLAS_FULL && a->top >= c->fresh[i] + ATLAS_GAIN)) {
      civue_atlas_clear(a);
      c->restarted[i] = true;
    }
  }

  // a blur nothing asked for at the last frame is let go of, and one that
  // stays as it is needs nothing to be blurred through.
  for (uint32_t i = 0; i < countof(c->blurred); i++) {
    canvas_blur *b = &c->blurred[i];

    if (b->of && b->frame != c->frame) {
      blur_free(c, b);
    }
    else if (b->scratch && c->frame - b->drawn > BLUR_STILL) {
      gpu_release(b->scratch);
      b->scratch = nullptr;
    }
  }

  c->frame++;
  civue_dl_clear(&c->list);
}

// what a frame alone needs of an atlas, once it drew on an empty one.
static void measure(canvas *c) {
  civue_atlas *atlases[2];

  atlases_of(c, atlases);

  for (uint32_t i = 0; i < 2; i++) {
    if (c->restarted[i]) {
      c->fresh[i] = atlases[i]->top;
      c->restarted[i] = false;
    }
  }
}

void canvas_encode(canvas *c, void *commands, void *target) {
  measure(c);
  civue_gfx_encode(c->gfx, commands, target, c->width, c->height, &c->list,
                   &BACKDROP);
}

bool canvas_shot(canvas *c, const char *path) {
  civue_bytes pixels = {};

  measure(c);

  bool drawn = civue_gfx_snapshot(c->gfx, &c->list, c->width, c->height,
                                  BACKDROP, &pixels);

  drawn = drawn && gpu_write_png(path, pixels.v, c->width, c->height);
  free(pixels.v);
  return drawn;
}

void canvas_cover(canvas *c, const canvas_image *image, float light, float zoom,
                  float dx, float dy) {
  if (!image->texture || light <= 0) {
    return;
  }

  float w = (float)c->width;
  float h = (float)c->height;
  float scale = fmaxf(w / (float)image->width, h / (float)image->height) * zoom;
  float iw = (float)image->width * scale;
  float ih = (float)image->height * scale;

  civue_dl_image(&c->list, image->texture,
                 (civue_rect){(w - iw) / 2 + dx, (h - ih) / 2 + dy,
                              (w + iw) / 2 + dx, (h + ih) / 2 + dy},
                 (float[4]){0, 0, 1, 1}, light, 0, false);
}

// osu!framework's Background.calculateBlurDownscale: how much smaller than
// the screen a picture is blurred, in steps of a fifth.
static float blur_scale(float sigma) {
  if (sigma <= 1) {
    return 1;
  }

  return fmaxf(roundf(-0.18f * logf(0.004f * sigma) / 0.2f) * 0.2f, 0.2f);
}

// the blur of `image`, the one asked for longest ago making room for it.
static canvas_blur *blur_of(canvas *c, const canvas_image *image) {
  canvas_blur *oldest = &c->blurred[0];
  civue_pixels pixels;

  for (uint32_t i = 0; i < countof(c->blurred); i++) {
    if (c->blurred[i].of == image->texture) {
      return &c->blurred[i];
    }

    if (c->blurred[i].frame < oldest->frame) {
      oldest = &c->blurred[i];
    }
  }

  if (!civue_gfx_pixels(c->gfx, image->texture, &pixels)) {
    return nullptr;
  }

  blur_free(c, oldest);
  oldest->source = gpu_texture(c->device, pixels.pixels, pixels.width,
                               pixels.height, pixels.stride);
  oldest->of = oldest->source ? image->texture : 0;
  return oldest->of ? oldest : nullptr;
}

void canvas_cover_blurred(canvas *c, const canvas_image *image, float light,
                          float zoom, float dx, float dy, float sigma) {
  float fit = image->width && image->height
                ? fmaxf((float)c->width / (float)image->width,
                        (float)c->height / (float)image->height)
                : 1;
  // lazer blurs the picture as large as it is on the screen, so a blur is
  // as many pixels of the screen however large the picture is drawn. a
  // picture smaller than the screen is blurred no larger than it is, it
  // has nothing more to show.
  float shrink = fminf(blur_scale(sigma), 1 / fit);
  float within = roundf(sigma * shrink / zoom * 20) / 20;
  canvas_blur *b = c->blurs && image->texture && light > 0 && within > 0
                     ? blur_of(c, image)
                     : nullptr;

  if (!b) {
    canvas_cover(c, image, light, zoom, dx, dy);
    return;
  }

  uint32_t width = (uint32_t)ceilf((float)image->width * fit * shrink);
  uint32_t height = (uint32_t)ceilf((float)image->height * fit * shrink);

  if (b->width != width || b->height != height) {
    if (b->shown) {
      civue_gfx_free_texture(c->gfx, b->shown);
    }

    gpu_release(b->target);
    gpu_release(b->scratch);
    b->target = gpu_target(c->device, width, height);
    b->scratch = nullptr;
    b->shown = b->target ? civue_gfx_register_texture(c->gfx, b->target) : 0;
    b->width = width;
    b->height = height;
    b->sigma = 0;
  }

  b->frame = c->frame;

  if (!b->shown) {
    canvas_cover(c, image, light, zoom, dx, dy);
    return;
  }

  if (b->sigma != within && !b->scratch) {
    b->scratch = gpu_target(c->device, width, height);
  }

  if (b->sigma != within && b->scratch) {
    // committed before the frame is, which samples it.
    void *commands = gpu_begin(c->queue);

    gpu_blurs_draw(c->blurs, commands, b->source, b->target, b->scratch,
                   within);
    gpu_commit(commands, false);
    b->sigma = within;
    b->drawn = c->frame;
  }

  canvas_cover(c,
               &(canvas_image){.texture = b->shown,
                               .width = image->width,
                               .height = image->height},
               light, zoom, dx, dy);
}

void canvas_backdrop(canvas *c, float light, float zoom, float dx, float dy) {
  canvas_cover(c, &c->backdrop, light, zoom, dx, dy);
}

// the face lazer writes a weight with. it has no italics and writes them
// with its regular one.
static bitmap_face face_of(canvas_font font, float weight, bool italic) {
  // venera has a light, a bold and a black, its bold standing for the
  // others.
  if (font == FONT_VENERA) {
    return weight < 350   ? FACE_VENERA_LIGHT
           : weight > 800 ? FACE_VENERA_BLACK
                          : FACE_VENERA;
  }

  uint32_t step = italic         ? 1
                  : weight < 350 ? 0
                  : weight < 550 ? 1
                  : weight < 650 ? 2
                                 : 3;

  if (font == FONT_INTER) {
    static const bitmap_face INTER[] = {FACE_INTER_LIGHT, FACE_INTER,
                                        FACE_INTER_SEMIBOLD, FACE_INTER_BOLD};

    return INTER[step];
  }

  return (font == FONT_ALTERNATE ? FACE_ALT_LIGHT : FACE_LIGHT) + step;
}

typedef struct {
  float size, scale, weight, spacing, anchor;
  bool italic, fixed;
  canvas_font font;
} lettering;

// text laid out at a size and shown `scale` times as large, the middle of
// its line at `at`. a line is as high as its size.
static float label(canvas *c, const char *text, aoku_vec2 at, lettering l,
                   civue_color color) {
  bitmap_style style = {
    .size = l.size * l.scale,
    .face = face_of(l.font, l.weight, l.italic),
    .spacing = l.spacing * l.scale,
    .fixed = l.fixed,
  };

  float width = bitmaps_width(c->bitmaps, text, style);

  if (color.a > 0) {
    bitmaps_text(c->bitmaps, &c->list, civue_gfx_atlas(c->gfx), text,
                 (civue_vec2){at.x - width * l.anchor, at.y - style.size / 2},
                 style, color);
  }

  return width;
}

float canvas_text(canvas *c, const char *text, aoku_vec2 at, canvas_style style,
                  civue_color color) {
  lettering l = {
    .size = style.size,
    .scale = style.scale > 0 ? style.scale : 1,
    .weight = style.weight,
    .spacing = style.spacing,
    .anchor = style.anchor,
    .fixed = style.fixed,
    .font = style.font,
  };

  if (style.shadow && color.a > 0) {
    label(c, text, (aoku_vec2){at.x, at.y + style.size * l.scale * 0.06f}, l,
          rgb(0x000000, 0.2f * color.a));
  }

  return label(c, text, at, l, color);
}

civue_rect canvas_ink(canvas *c, const char *text, aoku_vec2 at,
                      canvas_style style) {
  float scale = style.scale > 0 ? style.scale : 1;
  bitmap_style s = {
    .size = style.size * scale,
    .face = face_of(style.font, style.weight, false),
    .spacing = style.spacing * scale,
    .fixed = style.fixed,
  };
  float width = bitmaps_width(c->bitmaps, text, s);
  civue_rect ink = bitmaps_ink(c->bitmaps, text, s);
  float x = at.x - width * style.anchor;
  float y = at.y - s.size / 2;

  if (ink.x1 <= ink.x0) {
    return (civue_rect){at.x, at.y, at.x, at.y};
  }

  return (civue_rect){ink.x0 + x, ink.y0 + y, ink.x1 + x, ink.y1 + y};
}

float canvas_label(canvas *c, const char *text, aoku_vec2 at, float size,
                   float weight, civue_color color, float anchor) {
  return label(
    c, text, at,
    (lettering){.size = size, .scale = 1, .weight = weight, .anchor = anchor},
    color);
}

float canvas_label_fixed(canvas *c, const char *text, aoku_vec2 at, float size,
                         float weight, civue_color color, float anchor,
                         float spacing) {
  return label(c, text, at,
               (lettering){.size = size,
                           .scale = 1,
                           .weight = weight,
                           .anchor = anchor,
                           .spacing = spacing,
                           .fixed = true},
               color);
}

float canvas_measure(canvas *c, const char *text, float size, float weight) {
  return label(c, text, (aoku_vec2){},
               (lettering){.size = size, .scale = 1, .weight = weight},
               (civue_color){});
}

float canvas_label_italic(canvas *c, const char *text, aoku_vec2 at, float size,
                          float weight, civue_color color, float anchor) {
  return label(c, text, at,
               (lettering){.size = size,
                           .scale = 1,
                           .weight = weight,
                           .anchor = anchor,
                           .italic = true},
               color);
}

float canvas_label_scaled(canvas *c, const char *text, aoku_vec2 at, float size,
                          float scale, float weight, civue_color color,
                          float anchor) {
  return label(
    c, text, at,
    (lettering){
      .size = size, .scale = scale, .weight = weight, .anchor = anchor},
    color);
}

bool canvas_icon_load(canvas *c, uint32_t id, const char *name) {
  return id >= ICON_COUNT && bitmaps_load_icon(c->bitmaps, id, name);
}

void canvas_icon_in(canvas *c, canvas_icon_kind icon, civue_rect r,
                    civue_color color) {
  bitmaps_icon(c->bitmaps, &c->list, civue_gfx_atlas(c->gfx), icon, r, color);
}

canvas_image canvas_icon_image(canvas *c, canvas_icon_kind icon) {
  uint32_t width, height;
  const uint8_t *cover = bitmaps_icon_cover(c->bitmaps, icon, &width, &height);
  uint8_t *rgba = cover ? malloc((size_t)width * height * 4) : nullptr;
  canvas_image image = {};

  if (!rgba) {
    return image;
  }

  // white, premultiplied.
  for (size_t i = 0; i < (size_t)width * height; i++) {
    memset(rgba + i * 4, cover[i], 4);
  }

  image = canvas_image_of(c, rgba, width, height);
  free(rgba);
  return image;
}

void canvas_icon(canvas *c, canvas_icon_kind icon, aoku_vec2 at, float size,
                 civue_color color) {
  // lazer fits the picture in the square: one that is not square keeps its
  // shape.
  float aspect = bitmaps_icon_aspect(c->bitmaps, icon);
  float w = (aspect > 1 ? size : size * aspect) / 2;
  float h = (aspect > 1 ? size / aspect : size) / 2;

  canvas_icon_in(c, icon, (civue_rect){at.x - w, at.y - h, at.x + w, at.y + h},
                 color);
}

void canvas_added_since(canvas *c, uint32_t first) {
  for (uint32_t i = first; i < c->list.quads.len; i++) {
    c->list.quads.v[i].color[3] = 0;
  }
}

static void scale_point(float *x, float *y, aoku_vec2 p, float k) {
  *x = p.x + (*x - p.x) * k;
  *y = p.y + (*y - p.y) * k;
}

void canvas_scale_since(canvas *c, uint32_t first, aoku_vec2 p, float k) {
  for (uint32_t i = first; i < c->list.quads.len; i++) {
    civue_quad *q = &c->list.quads.v[i];

    scale_point(&q->rect[0], &q->rect[1], p, k);
    q->rect[2] *= k;
    q->rect[3] *= k;
    scale_point(&q->clip[0], &q->clip[1], p, k);
    scale_point(&q->clip[2], &q->clip[3], p, k);
    scale_point(&q->round[0], &q->round[1], p, k);
    q->round[2] *= k;
    q->round[3] *= k;

    for (uint32_t j = 0; j < 4; j++) {
      q->round_radii[j] *= k;
    }

    if (q->turn[0] != 0 || q->turn[1] != 0) {
      scale_point(&q->turn[2], &q->turn[3], p, k);
    }

    switch ((uint32_t)q->params[1]) {
      case CIVUE_QUAD_RECT:
      case CIVUE_QUAD_SHADOW:
        for (uint32_t j = 0; j < 4; j++) {
          q->radii[j] *= k;
        }

        q->params[0] = q->params[0] > 0 ? q->params[0] * k : q->params[0];
        q->params[2] *= q->params[1] == CIVUE_QUAD_SHADOW ? k : 1;
        break;

      case CIVUE_QUAD_LINE:
        scale_point(&q->radii[0], &q->radii[1], p, k);
        scale_point(&q->radii[2], &q->radii[3], p, k);
        q->params[0] *= k;
        break;

      default:
        break;
    }
  }
}

// moves a quad and what it is cut by, as it is before it is turned.
static void shift_quad(civue_quad *q, float dx, float dy) {
  q->rect[0] += dx;
  q->rect[1] += dy;
  q->clip[0] += dx;
  q->clip[1] += dy;
  q->clip[2] += dx;
  q->clip[3] += dy;
  q->round[0] += dx;
  q->round[1] += dy;
  q->turn[2] += dx;
  q->turn[3] += dy;

  if ((uint32_t)q->params[1] == CIVUE_QUAD_LINE) {
    q->radii[0] += dx;
    q->radii[1] += dy;
    q->radii[2] += dx;
    q->radii[3] += dy;
  }
}

void canvas_turn_since(canvas *c, uint32_t first, aoku_vec2 p, float angle) {
  float cs = cosf(angle), sn = sinf(angle);

  if (angle == 0) {
    return;
  }

  for (uint32_t i = first; i < c->list.quads.len; i++) {
    civue_quad *q = &c->list.quads.v[i];
    float was_c = q->turn[0], was_s = q->turn[1];

    if (was_c == 0 && was_s == 0) {
      q->turn[0] = cs;
      q->turn[1] = sn;
      q->turn[2] = p.x;
      q->turn[3] = p.y;
      continue;
    }

    // one turned about its own pivot turns about it the sum of both, the
    // pivot carried where the new turn takes it.
    float dx = q->turn[2] - p.x, dy = q->turn[3] - p.y;

    shift_quad(q, p.x + dx * cs - dy * sn - q->turn[2],
               p.y + dx * sn + dy * cs - q->turn[3]);
    q->turn[0] = was_c * cs - was_s * sn;
    q->turn[1] = was_s * cs + was_c * sn;
  }
}

void canvas_fade_since(canvas *c, uint32_t first, float alpha) {
  for (uint32_t i = first; i < c->list.quads.len; i++) {
    for (uint32_t j = 0; j < 4; j++) {
      c->list.quads.v[i].color[j] *= alpha;
      c->list.quads.v[i].border[j] *= alpha;
    }
  }
}

void canvas_icon_scaled(canvas *c, canvas_icon_kind icon, aoku_vec2 at,
                        float size, float scale, civue_color color) {
  uint32_t first = c->list.quads.len;

  canvas_icon(c, icon, at, size, color);

  for (uint32_t i = first; i < c->list.quads.len; i++) {
    float *r = c->list.quads.v[i].rect;

    r[0] = at.x + (r[0] - at.x) * scale;
    r[1] = at.y + (r[1] - at.y) * scale;
    r[2] *= scale;
    r[3] *= scale;
  }
}

// lazer's OsuCursor is 28 units of the playfield across.
static constexpr float CURSOR_SIZE = 28;

static civue_color tinted(civue_color color, civue_color tint) {
  return (civue_color){color.r * tint.r, color.g * tint.g, color.b * tint.b,
                       color.a * tint.a};
}

static civue_rect around(aoku_vec2 at, float r) {
  return (civue_rect){at.x - r, at.y - r, at.x + r, at.y + r};
}

// a dot of lazer's cursors, `glow` of its own size glowing about it in
// `light`, which osu!framework only fades with what it is in.
static void glowing_dot(canvas *c, aoku_vec2 at, float r, float glow,
                        civue_color fill, civue_color light, float alpha) {
  uint32_t first = c->list.quads.len;

  shape_shadow(c, around(at, r), 0, r, glow, false, fade(light, alpha));
  canvas_added_since(c, first);
  disc(&c->list, at, r, fill, (civue_color){}, 0);
}

// lazer's DefaultCursor, of triangles: a white ring in two borders over the
// pink shadow of its edge, and a blue dot. `u` pixels are a unit of it.
static void triangles_cursor(canvas *c, aoku_vec2 at, float u, float grown,
                             civue_color tint) {
  float r = CURSOR_SIZE / 2 * u * grown;

  shape_shadow(c, around(at, r), 0, r, 5 * u * grown, false,
               rgb(0xffc0cb, 0.5f * tint.a));
  ring(&c->list, at, r, tinted(rgb(0xffffff, 0.5f), tint),
       CURSOR_SIZE / 3 * u * grown);
  ring(&c->list, at, r, tint, CURSOR_SIZE / 6 * u * grown);
  glowing_dot(c, at, CURSOR_SIZE / 2 * 0.14f * u, 8 * 0.14f * u,
              tinted(rgb(0x225dcc, 1), tint), rgb(0xffffff, 1), tint.a);
}

// lazer's ArgonCursor: a dark pink inside, a border going from one pink to
// another down it with a white line round its edge, and a white dot.
static void argon_cursor(canvas *c, aoku_vec2 at, float u, float grown,
                         civue_color tint) {
  float r = CURSOR_SIZE / 2 * u * grown;
  float border = 6 * u * grown;

  // osu!framework darkens by 0.6 dividing by 1.6. the border takes the
  // place of the inside where they meet.
  disc(&c->list, at, r - border + 1,
       tinted(darken(rgb(0xfc618f, 0.4f), 1 / 1.6f), tint), (civue_color){}, 0);
  civue_dl_arc(&c->list, (civue_vec2){at.x, at.y}, r, border / r, 0, 1,
               tinted(rgb(0xfc618f, 1), tint), tinted(rgb(0xbb1a41, 1), tint));
  ring(&c->list, at, r, tinted(rgb(0xffffff, 0.8f), tint), 2 * u * grown);
  glowing_dot(c, at, CURSOR_SIZE / 2 * 0.2f * u, 20 * 0.2f * u, tint,
              rgb(0xabffff, 100.0f / 255), tint.a);
}

// an image of a legacy cursor, a pixel of the skin `k` pixels, its point
// `anchor` of the way in at `at` and turned `turn` radians about it.
static void cursor_image(canvas *c, const canvas_image *image, float density,
                         aoku_vec2 at, float k, float anchor, float turn,
                         civue_color tint) {
  if (!image || !image->texture) {
    return;
  }

  float w = (float)image->width / density * k;
  float h = (float)image->height / density * k;

  civue_dl_set_turn(&c->list, turn, (civue_vec2){at.x, at.y});
  canvas_image_put(
    c, image,
    (civue_rect){at.x - w * anchor, at.y - h * anchor, at.x + w * (1 - anchor),
                 at.y + h * (1 - anchor)},
    (float[4]){0, 0, 1, 1},
    (float[4]){tint.r * tint.a, tint.g * tint.a, tint.b * tint.a, tint.a});
  civue_dl_set_turn(&c->list, 0, (civue_vec2){});
}

void canvas_play_cursor(canvas *c, aoku_vec2 at, float k, float scale,
                        float grown, float turn, civue_color tint) {
  float u = k * scale;

  if (tint.a <= 0 || u <= 0) {
    return;
  }

  if (c->cursor_kind == CANVAS_CURSOR_ARGON) {
    argon_cursor(c, at, u, grown, tint);
    return;
  }

  if (c->cursor_kind == CANVAS_CURSOR_TRIANGLES || !c->cursor ||
      !c->cursor->texture) {
    triangles_cursor(c, at, u, grown, tint);
    return;
  }

  // lazer's LegacyCursor: stable's images are 1.6 times as large as lazer's,
  // and only the cursor grows and turns, not its middle.
  float anchor = c->cursor_centred ? 0.5f : 0;

  cursor_image(c, c->cursor, c->cursor_density, at, u / 1.6f * grown, anchor,
               turn, tint);
  cursor_image(c, c->cursor_middle, c->cursor_middle_density, at, u / 1.6f,
               anchor, 0, tint);
}

float canvas_cursor_turn(const canvas *c, double since) {
  static constexpr double REVOLUTION = 10000;

  if (c->cursor_kind != CANVAS_CURSOR_LEGACY || !c->cursor_spins) {
    return 0;
  }

  return (float)(fmod(since, REVOLUTION) / REVOLUTION * 2 * M_PI);
}

void canvas_cursor_expand(const canvas *c, tween *grown, double time) {
  bool legacy = c->cursor_kind == CANVAS_CURSOR_LEGACY;

  if (c->cursor_expands) {
    *grown = (tween){1, legacy ? 1.3f : 1.2f, time, legacy ? 100 : 400,
                     legacy ? EASE_OUT : EASE_OUT_ELASTIC_HALF};
  }
}

void canvas_cursor_contract(const canvas *c, tween *grown, double time) {
  bool legacy = c->cursor_kind == CANVAS_CURSOR_LEGACY;

  tween_to(grown, time, 1, 0, legacy ? 100 : 400,
           legacy ? EASE_OUT : EASE_OUT_QUAD);
}

void canvas_pointer(canvas *c, aoku_vec2 at, float unit, float scale,
                    float turn, float alpha, float light) {
  // lazer shows it at 0.15 of its picture, itself made for twice its size.
  static constexpr float SHOWN = 0.15f / 2;

  if (alpha <= 0) {
    return;
  }

  if (!c->pointer.texture) {
    canvas_play_cursor(c, at, unit, scale, 1, 0, fade(CANVAS_WHITE, alpha));
    return;
  }

  float w = (float)c->pointer.width * SHOWN * unit * scale;
  float h = (float)c->pointer.height * SHOWN * unit * scale;
  civue_rect r = {at.x, at.y, at.x + w, at.y + h};

  civue_dl_set_turn(&c->list, turn, (civue_vec2){at.x, at.y});
  civue_dl_image(&c->list, c->pointer.texture, r, (float[4]){0, 0, 1, 1}, alpha,
                 0, false);

  if (light > 0 && c->pointer_light.texture) {
    civue_dl_image(&c->list, c->pointer_light.texture, r,
                   (float[4]){0, 0, 1, 1}, light * alpha, 0, false);
  }

  civue_dl_set_turn(&c->list, 0, (civue_vec2){});
}

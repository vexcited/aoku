#include "skin.h"

#include "gpu.h"
#include "resources.h"

#include <ctype.h>
#include <math.h>
#include <stdcountof.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static const char *const IMAGES[] = {".png", ".jpg", nullptr};
// lazer's SkinConfiguration.LATEST_VERSION.
static constexpr double LATEST = 2.7;
// no side of an image is kept over this many pixels.
static constexpr uint32_t LARGEST = 4096;

bool skin_path(const library *l, const storage *st, const char *name,
               const char *const *kinds, char *out, size_t size) {
  char file[160];

  for (; *kinds; kinds++) {
    snprintf(file, sizeof file, "%s%s", name, *kinds);

    const char *hash = library_skin_file(l, file);

    if (hash && storage_file(st, hash, out, size)) {
      return true;
    }
  }

  return false;
}

static bool decode_built(const char *folder, const char *name, uint8_t **pixels,
                         uint32_t *width, uint32_t *height) {
  char file[200];

  for (const char *const *kind = IMAGES; *kind; kind++) {
    snprintf(file, sizeof file, "%s%s%s", folder, name, *kind);

    const resource *r = resource_find(file);

    if (r &&
        gpu_decode_image_of(r->data, r->size, LARGEST, pixels, width, height)) {
      return true;
    }
  }

  return false;
}

// what the skin has, then for the retro one what lazer keeps of it.
static bool decode_own(const skin *s, const char *name, uint8_t **pixels,
                       uint32_t *width, uint32_t *height) {
  library_skin_kind kind = s->l->skin_kind;
  char path[1200];

  if (s->l->nskin &&
      (kind == LIBRARY_SKIN_LEGACY || kind == LIBRARY_SKIN_RETRO) &&
      skin_path(s->l, s->st, name, IMAGES, path, sizeof path) &&
      gpu_decode_image(path, LARGEST, pixels, width, height)) {
    return true;
  }

  return kind == LIBRARY_SKIN_RETRO &&
         decode_built("Skins/Retro/", name, pixels, width, height);
}

// lazer's LegacySkin.GetTexture: the image made for dense screens first.
static void read_texture(skin *s, skin_texture *t, const char *name,
                         bool classic) {
  static const struct {
    const char *suffix;
    float density;
  } MADE[] = {{"@2x", 2}, {"", 1}};

  char file[128];

  for (size_t i = 0; i < countof(MADE) && !t->image.texture; i++) {
    uint8_t *pixels;
    uint32_t width, height;

    snprintf(file, sizeof file, "%s%s", name, MADE[i].suffix);

    if (!(classic
            ? decode_built("Skins/Legacy/", file, &pixels, &width, &height)
            : decode_own(s, file, &pixels, &width, &height))) {
      continue;
    }

    t->image = canvas_image_cut(s->c, pixels, width, height);
    free(pixels);
    t->density = MADE[i].density;
    t->uv[0] = t->uv[1] = 0;
    t->uv[2] = t->uv[3] = 1;
    t->width = (float)width / t->density;
    t->height = (float)height / t->density;
    t->classic = classic;
  }
}

static const skin_texture *image_of(skin *s, const char *name, bool classic) {
  char key[136];

  snprintf(key, sizeof key, "%c%s", classic ? 'c' : 'o', name);

  for (char *p = key + 1; *p; p++) {
    *p = (char)tolower((unsigned char)*p);
  }

  for (uint32_t i = 0; i < s->nentries; i++) {
    if (!strcmp(s->entries[i].name, key)) {
      return s->entries[i].texture.image.texture ? &s->entries[i].texture
                                                 : nullptr;
    }
  }

  if (s->nentries == s->room) {
    // an image is handed out by its place here, which must not move.
    return nullptr;
  }

  skin_entry *e = &s->entries[s->nentries++];

  *e = (skin_entry){.name = strdup(key), .tried = true};
  read_texture(s, &e->texture, key + 1, classic);
  return e->texture.image.texture ? &e->texture : nullptr;
}

const skin_texture *skin_image(skin *s, const char *name, skin_from from) {
  const skin_texture *t = nullptr;

  if (!s || !s->legacy) {
    return nullptr;
  }

  if (from & SKIN_OWN) {
    t = image_of(s, name, false);
  }

  if (!t && (from & SKIN_CLASSIC)) {
    t = image_of(s, name, true);
  }

  return t;
}

uint32_t skin_frames(skin *s, const char *name, skin_from all, bool moving,
                     const char *between, skin_texture *out, uint32_t max,
                     bool *classic) {
  static const skin_from SOURCES[] = {SKIN_OWN, SKIN_CLASSIC};
  char frame[128];

  if (classic) {
    *classic = false;
  }

  for (uint32_t n = 0; n < countof(SOURCES); n++) {
    skin_from from = SOURCES[n];

    if (!(all & from)) {
      continue;
    }

    snprintf(frame, sizeof frame, "%s%s0", name, between);

    bool frames = moving && skin_image(s, frame, from);

    if (!frames && !skin_image(s, name, from)) {
      continue;
    }

    if (classic) {
      *classic = from == SKIN_CLASSIC;
    }

    uint32_t count = 0;

    while (frames && count < max) {
      snprintf(frame, sizeof frame, "%s%s%u", name, between, count);

      const skin_texture *t = skin_image(s, frame, from);

      if (!t) {
        break;
      }

      out[count++] = *t;
    }

    if (!count && max) {
      out[count++] = *skin_image(s, name, from);
    }

    return count;
  }

  return 0;
}

skin_texture skin_fit(skin_texture t, float width, float height) {
  if (t.width <= width && t.height <= height) {
    return t;
  }

  float w = fminf(t.width, width);
  float h = fminf(t.height, height);
  float u = (t.uv[2] - t.uv[0]) * (1 - w / t.width) / 2;
  float v = (t.uv[3] - t.uv[1]) * (1 - h / t.height) / 2;

  t.uv[0] += u;
  t.uv[2] -= u;
  t.uv[1] += v;
  t.uv[3] -= v;
  t.width = w;
  t.height = h;
  return t;
}

const char *skin_set(const skin *s, const char *key) {
  // the last one written is the one kept, as in lazer's dictionary.
  for (uint32_t i = s ? s->nsettings : 0; i > 0; i--) {
    if (!strcmp(s->settings[i - 1].key, key)) {
      return s->settings[i - 1].value;
    }
  }

  return nullptr;
}

bool skin_color(const skin *s, const char *key, uint32_t *rgb) {
  for (uint32_t i = s ? s->nnamed : 0; i > 0; i--) {
    if (!strcmp(s->named[i - 1].key, key)) {
      *rgb = s->named[i - 1].rgb;
      return true;
    }
  }

  return false;
}

// `r,g,b` as osu! writes a color, with an alpha lazer reads and aoku
// leaves.
static bool parse_color(const char *text, uint32_t *out) {
  unsigned r, g, b;

  if (sscanf(text, "%u , %u , %u", &r, &g, &b) != 3 || r > 255 || g > 255 ||
      b > 255) {
    return false;
  }

  *out = r << 16 | g << 8 | b;
  return true;
}

// skin.ini, as lazer's LegacySkinDecoder reads it: sections, lines of
// `Key: Value`, and what follows // left out.
static void read_config(skin *s, FILE *f) {
  char line[512];
  bool colours = false, combos = false;
  uint32_t room = s->nsettings, named = s->nnamed;

  while (fgets(line, sizeof line, f)) {
    char *key = line;

    // the mark some editors start a file with.
    if (!strncmp(key, "\xef\xbb\xbf", 3)) {
      key += 3;
    }

    char *comment = strstr(key, "//");

    if (comment && comment > key) {
      *comment = 0;
    }

    size_t length = strlen(key);

    while (length && isspace((unsigned char)key[length - 1])) {
      key[--length] = 0;
    }

    if (!length || !strncmp(key, "//", 2)) {
      continue;
    }

    if (key[0] == '[' && key[length - 1] == ']') {
      colours = !strcmp(key, "[Colours]");
      continue;
    }

    char *colon = strchr(key, ':');
    char *value = colon ? colon + 1 : key + length;

    if (colon) {
      *colon = 0;
    }

    while (isspace((unsigned char)*key)) {
      key++;
    }

    for (char *end = key + strlen(key);
         end > key && isspace((unsigned char)end[-1]);) {
      *--end = 0;
    }

    value += strspn(value, " \t");

    if (!*key) {
      continue;
    }

    if (colours) {
      uint32_t rgb;
      char *rest;
      long index = !strncmp(key, "Combo", 5) ? strtol(key + 5, &rest, 10) : 0;

      if (!parse_color(value, &rgb)) {
        continue;
      }

      // the colors of combos are kept in the order they are written, those
      // of a config read before replaced.
      if (index >= 1 && index <= 8 && !*rest) {
        if (!combos) {
          combos = true;
          s->ncolors = 0;
        }

        if (s->ncolors < countof(s->colors)) {
          s->colors[s->ncolors++] = rgb;
        }

        continue;
      }

      if (s->nnamed == named) {
        named = named ? named * 2 : 16;
        s->named = realloc(s->named, named * sizeof *s->named);
      }

      s->named[s->nnamed].key = strdup(key);
      s->named[s->nnamed++].rgb = rgb;
      continue;
    }

    if (!strcmp(key, "Version")) {
      char *end;
      double version = strtod(value, &end);

      if (!strcmp(value, "latest")) {
        s->version = LATEST;
      }
      else if (end != value && !*end) {
        s->version = version;
      }

      continue;
    }

    if (s->nsettings == room) {
      room = room ? room * 2 : 32;
      s->settings = realloc(s->settings, room * sizeof *s->settings);
    }

    s->settings[s->nsettings].key = strdup(key);
    s->settings[s->nsettings++].value = strdup(value);
  }

  fclose(f);
  s->has_border = skin_color(s, "SliderBorder", &s->border);
  s->has_track = skin_color(s, "SliderTrackOverride", &s->track);
  s->has_glow = skin_color(s, "MenuGlow", &s->glow);
}

static void read_ini(skin *s) {
  static const char *const INI[] = {".ini", nullptr};
  char path[1200];

  if (!skin_path(s->l, s->st, "skin", INI, path, sizeof path)) {
    return;
  }

  FILE *f = fopen(path, "r");

  if (f) {
    // a skin.ini that names no version is of the first one.
    s->version = 1;
    read_config(s, f);
  }
}

void skin_load(skin *s, canvas *c, const library *l, const storage *st) {
  // lazer's RetroSkin.SetDefaultConfiguration.
  static const char RETRO[] = "[General]\n"
                              "SliderBallFlip: 0\n"
                              "SliderBallFrames: 10\n"
                              "AllowSliderBallTint: 0\n"
                              "CursorTrailRotate: 0\n"
                              "Version: 1\n"
                              "CursorRotate: 1\n"
                              "CursorExpand: 1\n"
                              "CursorCentre: 1\n"
                              "HitCircleOverlayAboveNumber: 1\n"
                              "SpinnerFrequencyModulate: 1\n"
                              "LayeredHitSounds: 1\n"
                              "SpinnerFadePlayfield: 1\n"
                              "SpinnerNoBlink: 0\n"
                              "ComboBurstRandom: 0\n"
                              "SliderStyle: 1\n"
                              "HitCircleOverlap: 3\n"
                              "ScoreOverlap: 3\n"
                              "ComboOverlap: 3\n"
                              "[Colours]\n"
                              "SpinnerApproachCircle: 77,139,217\n"
                              "Combo1: 255,150,0\n"
                              "Combo2: 5,240,5\n"
                              "Combo3: 5,5,240\n"
                              "Combo4: 240,5,5\n";
  constexpr uint32_t ROOM = 1024;
  bool own = l->nskin && l->skin_kind == LIBRARY_SKIN_LEGACY;
  bool retro = l->skin_kind == LIBRARY_SKIN_RETRO;

  *s = (skin){
    .c = c,
    .l = l,
    .st = st,
    .legacy = own || retro || l->skin_kind == LIBRARY_SKIN_CLASSIC,
    .version = LATEST,
    .entries = calloc(ROOM, sizeof *s->entries),
    .room = ROOM,
  };

  if (retro) {
    FILE *f = fmemopen((void *)RETRO, sizeof RETRO - 1, "r");

    if (f) {
      read_config(s, f);
    }
  }

  if (own || (retro && l->nskin)) {
    read_ini(s);
  }
}

void skin_free(skin *s, canvas *c) {
  for (uint32_t i = 0; i < s->nentries; i++) {
    canvas_image_free(c, &s->entries[i].texture.image);
    free(s->entries[i].name);
  }

  for (uint32_t i = 0; i < s->nsettings; i++) {
    free(s->settings[i].key);
    free(s->settings[i].value);
  }

  for (uint32_t i = 0; i < s->nnamed; i++) {
    free(s->named[i].key);
  }

  free(s->entries);
  free(s->settings);
  free(s->named);
  *s = (skin){};
}

void skin_put(canvas *c, const skin_texture *t, aoku_vec2 at, float ax,
              float ay, float kx, float ky, civue_color tint, float alpha,
              bool added) {
  if (!t || !t->image.texture || alpha <= 0) {
    return;
  }

  float w = t->width * kx;
  float h = t->height * ky;
  float x = at.x - w * ax;
  float y = at.y - h * ay;

  // the pixels have their alpha in them already, a tint only scales them.
  canvas_image_put(c, &t->image, (civue_rect){x, y, x + w, y + h}, t->uv,
                   (float[4]){tint.r * alpha, tint.g * alpha, tint.b * alpha,
                              added ? 0 : alpha});
}

bool skin_font_load(skin *s, skin_font *f, const char *prefix, float overlap,
                    float width, float height) {
  static const char *const NAMES[SKIN_GLYPHS] = {
    "0", "1", "2",     "3",   "4",       "5", "6", "7",
    "8", "9", "comma", "dot", "percent", "x", "pp"};
  char name[96];

  *f = (skin_font){.overlap = overlap};

  for (uint32_t i = 0; i < SKIN_GLYPHS; i++) {
    snprintf(name, sizeof name, "%s-%s", prefix, NAMES[i]);

    const skin_texture *t = skin_image(s, name, SKIN_ANY);

    if (t) {
      f->glyphs[i] = width > 0 ? skin_fit(*t, width, height) : *t;
      f->has[i] = true;
    }
  }

  return f->has[0];
}

static int32_t glyph_of(char c) {
  switch (c) {
    case ',':
      return SKIN_GLYPH_COMMA;

    case '.':
      return SKIN_GLYPH_DOT;

    case '%':
      return SKIN_GLYPH_PERCENT;

    case 'x':
      return SKIN_GLYPH_X;

    case 'p':
      return SKIN_GLYPH_PP;

    default:
      return c >= '0' && c <= '9' ? c - '0' : -1;
  }
}

// calls `each` with every glyph of `text` and where its cell starts.
// returns the size of the whole.
static aoku_vec2 lay(const skin_font *f, const char *text, bool fixed,
                     canvas *c, aoku_vec2 at, float k, civue_color tint,
                     float alpha, bool added) {
  float x = 0;
  float tall = 0;
  bool first = true;

  for (; *text; text++) {
    int32_t g = glyph_of(*text);

    if (g < 0 || !f->has[g]) {
      continue;
    }

    const skin_texture *t = &f->glyphs[g];
    // a digit takes the room of a 5 and sits in its middle.
    float cell = fixed && g < 10 && f->has[5] ? f->glyphs[5].width : t->width;

    if (!first) {
      x -= f->overlap;
    }

    if (c) {
      skin_put(c, t, (aoku_vec2){at.x + (x + (cell - t->width) / 2) * k, at.y},
               0, 0, k, k, tint, alpha, added);
    }

    x += cell;
    tall = fmaxf(tall, t->height);
    first = false;
  }

  return (aoku_vec2){x, tall};
}

aoku_vec2 skin_text_size(const skin_font *f, const char *text, bool fixed) {
  return lay(f, text, fixed, nullptr, (aoku_vec2){}, 1, CANVAS_WHITE, 1, false);
}

void skin_text(canvas *c, const skin_font *f, const char *text, aoku_vec2 at,
               float ax, float ay, float k, civue_color tint, float alpha,
               bool fixed, bool added) {
  aoku_vec2 size = skin_text_size(f, text, fixed);

  if (alpha <= 0) {
    return;
  }

  lay(f, text, fixed, c,
      (aoku_vec2){at.x - size.x * ax * k, at.y - size.y * ay * k}, k, tint,
      alpha, added);
}

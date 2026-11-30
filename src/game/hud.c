#include "gpu.h"
#include "hud_parts.h"
#include "resources.h"

#include <math.h>
#include <stdcountof.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ========================================================================== */
/* the layout of a skin, as lazer writes it.                                  */
/* ========================================================================== */

typedef struct {
  const char *at, *end;
} json;

static void blank(json *j) {
  while (j->at < j->end && strchr(" \n\r\t", *j->at)) {
    j->at++;
  }
}

static bool took(json *j, char c) {
  blank(j);

  if (j->at < j->end && *j->at == c) {
    j->at++;
    return true;
  }

  return false;
}

static bool word(json *j, char *out, size_t size) {
  size_t n = 0;

  if (!took(j, '"')) {
    return false;
  }

  while (j->at < j->end && *j->at != '"') {
    if (*j->at == '\\' && j->at + 1 < j->end) {
      j->at++;
    }

    if (n + 1 < size) {
      out[n++] = *j->at;
    }

    j->at++;
  }

  out[n] = 0;
  return took(j, '"');
}

static bool skip(json *j) {
  char text[8];

  blank(j);

  if (j->at >= j->end) {
    return false;
  }

  if (*j->at == '"') {
    return word(j, text, sizeof text);
  }

  if (*j->at != '{' && *j->at != '[') {
    while (j->at < j->end && !strchr(",}] \n\r\t", *j->at)) {
      j->at++;
    }

    return true;
  }

  bool object = *j->at == '{';
  char close = object ? '}' : ']';

  j->at++;

  if (took(j, close)) {
    return true;
  }

  do {
    if (object && (!word(j, text, sizeof text) || !took(j, ':'))) {
      return false;
    }

    if (!skip(j)) {
      return false;
    }
  } while (took(j, ','));

  return took(j, close);
}

// a number, or whatever else is there left alone: lazer writes null too.
static bool number(json *j, float *out) {
  char *end;

  blank(j);

  // the text ends with a zero, strtod stops there.
  double v = strtod(j->at, &end);

  if (end == j->at) {
    return skip(j);
  }

  *out = (float)v;
  j->at = end;
  return true;
}

static bool truth(json *j, bool *out) {
  blank(j);

  for (uint32_t i = 0; i < 2; i++) {
    const char *name = i ? "false" : "true";
    size_t length = strlen(name);

    if ((size_t)(j->end - j->at) >= length && !strncmp(j->at, name, length)) {
      j->at += length;
      *out = !i;
      return true;
    }
  }

  return false;
}

static bool pair(json *j, float *x, float *y) {
  char name[8];

  if (!took(j, '{')) {
    return skip(j);
  }

  if (took(j, '}')) {
    return true;
  }

  do {
    if (!word(j, name, sizeof name) || !took(j, ':')) {
      return false;
    }

    if (!number(j, !strcmp(name, "x") ? x : y)) {
      return false;
    }
  } while (took(j, ','));

  return took(j, '}');
}

static piece piece_of(const char *type) {
  static const char *const NAMES[] = {
    [PIECE_LEGACY_SCORE] = "LegacyScoreCounter",
    [PIECE_LEGACY_ACCURACY] = "LegacyAccuracyCounter",
    [PIECE_LEGACY_PROGRESS] = "LegacySongProgress",
    [PIECE_LEGACY_HEALTH] = "LegacyHealthDisplay",
    [PIECE_LEGACY_COMBO] = "LegacyDefaultComboCounter",
    [PIECE_LEGACY_KEYS] = "LegacyKeyCounterDisplay",
    [PIECE_LEGACY_ERRORS] = "LegacyBarHitErrorMeter",
    [PIECE_ARGON_WEDGE] = "ArgonWedgePiece",
    [PIECE_ARGON_SCORE] = "ArgonScoreCounter",
    [PIECE_ARGON_ACCURACY] = "ArgonAccuracyCounter",
    [PIECE_ARGON_COMBO] = "ArgonComboCounter",
    [PIECE_ARGON_PP] = "ArgonPerformancePointsCounter",
    [PIECE_ARGON_HEALTH] = "ArgonHealthDisplay",
    [PIECE_ARGON_PROGRESS] = "ArgonSongProgress",
    [PIECE_ARGON_KEYS] = "ArgonKeyCounterDisplay",
    [PIECE_DEFAULT_SCORE] = "DefaultScoreCounter",
    [PIECE_DEFAULT_ACCURACY] = "DefaultAccuracyCounter",
    [PIECE_DEFAULT_COMBO] = "DefaultComboCounter",
    [PIECE_DEFAULT_HEALTH] = "DefaultHealthDisplay",
    [PIECE_DEFAULT_PROGRESS] = "DefaultSongProgress",
    [PIECE_DEFAULT_KEYS] = "DefaultKeyCounterDisplay",
    [PIECE_TRIANGLES_PP] = "TrianglesPerformancePointsCounter",
    [PIECE_BOX] = "BoxElement",
    [PIECE_ERRORS] = "BarHitErrorMeter",
    [PIECE_LEADERBOARD] = "DrawableGameplayLeaderboard",
    [PIECE_SPECTATORS] = "SpectatorList",
    [PIECE_ARGON_UR] = "ArgonUnstableRateCounter",
    [PIECE_ARGON_JUDGEMENTS] = "ArgonJudgementCounterDisplay",
    [PIECE_TRIANGLES_UR] = "TrianglesUnstableRateCounter",
    [PIECE_LEGACY_PP] = "LegacyPerformancePointsCounter",
    [PIECE_LEGACY_RANK] = "LegacyRankDisplay",
    [PIECE_DEFAULT_RANK] = "DefaultRankDisplay",
    [PIECE_BPM] = "BPMCounter",
    [PIECE_CPS] = "ClicksPerSecondCounter",
    [PIECE_LONGEST_COMBO] = "LongestComboCounter",
    [PIECE_JUDGEMENTS] = "JudgementCounterDisplay",
    [PIECE_COLOUR_ERRORS] = "ColourHitErrorMeter",
    [PIECE_AIM_ERRORS] = "AimErrorMeter",
    [PIECE_TEXT] = "TextElement",
    [PIECE_BEATMAP_TEXT] = "BeatmapAttributeText",
    [PIECE_PLAYER_NAME] = "PlayerName",
    [PIECE_BIG_BLACK_BOX] = "BigBlackBox",
    [PIECE_SPRITE] = "SkinnableSprite",
    [PIECE_MODS] = "SkinnableModDisplay",
    [PIECE_AVATAR] = "PlayerAvatar",
    [PIECE_FLAG] = "PlayerFlag",
    [PIECE_TEAM_FLAG] = "PlayerTeamFlag",
  };

  // what lazer's Skin renames as it reads a layout, classes that were
  // moved or renamed since layouts were first written.
  static const struct {
    const char *from, *to;
  } RENAMED[] = {
    {"osu.Game.Screens.Play.SongProgress", "DefaultSongProgress"},
    {"osu.Game.Screens.Play.HUD.LegacyComboCounter",
     "LegacyDefaultComboCounter"},
    {"osu.Game.Skinning.LegacyComboCounter", "LegacyDefaultComboCounter"},
    {"osu.Game.Screens.Play.HUD.PerformancePointsCounter",
     "TrianglesPerformancePointsCounter"},
    {"osu.Game.Screens.Play.HUD.UnstableRateCounter",
     "TrianglesUnstableRateCounter"},
  };

  // the name of the class is the last of what comes before the assembly.
  size_t length = strcspn(type, ",");

  while (length && type[length - 1] == ' ') {
    length--;
  }

  for (uint32_t i = 0; i < countof(RENAMED); i++) {
    if (strlen(RENAMED[i].from) == length &&
        !strncmp(type, RENAMED[i].from, length)) {
      type = RENAMED[i].to;
      length = strlen(type);
      break;
    }
  }

  const char *name = type + length;

  while (name > type && name[-1] != '.') {
    name--;
  }

  length -= (size_t)(name - type);

  for (uint32_t i = 0; i < countof(NAMES); i++) {
    if (strlen(NAMES[i]) == length && !strncmp(name, NAMES[i], length)) {
      return (piece)i;
    }
  }

  return PIECE_NONE;
}

placed hud_made(piece kind) {
  placed p = {
    .kind = kind,
    .sx = 1,
    .sy = 1,
    .set =
      {
        .wireframe_opacity = 0.25f,
        .bar_height = 20,
        .corner_radius = 0.25f,
        .judgement_line_thickness = 4,
        .accent_colour = CANVAS_WHITE,
        .centre_marker_style = 1,
        .label_style = 1,
        .show_label = true,
        .use_relative_size = true,
        .colour_bar_visibility = true,
        .show_moving_average = true,
        .show_graph = true,
        .show_time = true,
        .collapse_during_gameplay = true,
        .text_colour = CANVAS_WHITE,
        .font = 1,
        .text_weight = 400,
        .opacity = 1,
        .attribute = 4,
        .show_judgement_names = true,
        .show_max_judgement = true,
        .judgement_count = 20,
        .judgement_spacing = 2,
        .hit_marker_size = 7,
        .average_marker_size = 12,
        .average_marker_style = 1,
        .play_samples = true,
        .show_extended_information = true,
      },
  };

  switch (kind) {
    case PIECE_ARGON_WEDGE:
      p.set.accent_colour = rgb(0x66ccff, 1);
      break;

    case PIECE_TEXT:
      snprintf(p.set.text, sizeof p.set.text, "Circles!");
      break;

    case PIECE_BEATMAP_TEXT:
      snprintf(p.set.text, sizeof p.set.text, "{Label}: {Value}");
      break;

    default:
      break;
  }

  return p;
}

static civue_color colour_of(const char *text) {
  size_t length = strlen(text);
  uint32_t value = (uint32_t)strtoul(text + (*text == '#'), nullptr, 16);

  if (length == 9) {
    return rgb(value >> 8, (float)(value & 0xff) / 255);
  }

  return rgb(value, 1);
}

// a string of json as utf-8, cut to what fits.
static bool string(json *j, char *out, size_t size) {
  size_t n = 0;

  if (!took(j, '"')) {
    return false;
  }

  while (j->at < j->end && *j->at != '"') {
    char c = *j->at++;
    char bytes[4] = {c};
    uint32_t count = 1;

    if (c == '\\' && j->at < j->end) {
      char e = *j->at++;
      uint32_t code = 0;

      switch (e) {
        case 'b':
          bytes[0] = '\b';
          break;

        case 'f':
          bytes[0] = '\f';
          break;

        case 'n':
          bytes[0] = '\n';
          break;

        case 'r':
          bytes[0] = '\r';
          break;

        case 't':
          bytes[0] = '\t';
          break;

        case 'u':
          for (uint32_t k = 0; k < 4 && j->at < j->end; k++, j->at++) {
            char h = *j->at;

            code = code * 16 + (uint32_t)(h >= 'a'   ? h - 'a' + 10
                                          : h >= 'A' ? h - 'A' + 10
                                                     : h - '0');
          }

          // a pair of surrogates is one character.
          if (code >= 0xd800 && code < 0xdc00 && j->end - j->at >= 6 &&
              j->at[0] == '\\' && j->at[1] == 'u') {
            uint32_t low = (uint32_t)strtoul(
              (char[5]){j->at[2], j->at[3], j->at[4], j->at[5], 0}, nullptr,
              16);

            j->at += 6;
            code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
          }

          if (code < 0x80) {
            bytes[0] = (char)code;
          }
          else if (code < 0x800) {
            bytes[0] = (char)(0xc0 | code >> 6);
            bytes[1] = (char)(0x80 | (code & 0x3f));
            count = 2;
          }
          else if (code < 0x10000) {
            bytes[0] = (char)(0xe0 | code >> 12);
            bytes[1] = (char)(0x80 | (code >> 6 & 0x3f));
            bytes[2] = (char)(0x80 | (code & 0x3f));
            count = 3;
          }
          else {
            bytes[0] = (char)(0xf0 | code >> 18);
            bytes[1] = (char)(0x80 | (code >> 12 & 0x3f));
            bytes[2] = (char)(0x80 | (code >> 6 & 0x3f));
            bytes[3] = (char)(0x80 | (code & 0x3f));
            count = 4;
          }

          break;

        default:
          bytes[0] = e;
          break;
      }
    }

    if (n + count < size) {
      memcpy(out + n, bytes, count);
      n += count;
    }
  }

  out[n] = 0;
  return took(j, '"');
}

typedef enum : uint8_t {
  SETTING_FLOAT,
  SETTING_FLAG,
  SETTING_BYTE,
  SETTING_COLOUR,
  SETTING_TEXT,
} setting_kind;

#define SETTING(name, kind) {#name, offsetof(piece_settings, name), kind}

static bool settings(json *j, piece_settings *s) {
  static const struct {
    const char *name;
    size_t at;
    setting_kind kind;
  } KNOWN[] = {
    SETTING(wireframe_opacity, SETTING_FLOAT),
    SETTING(bar_height, SETTING_FLOAT),
    SETTING(corner_radius, SETTING_FLOAT),
    SETTING(judgement_line_thickness, SETTING_FLOAT),
    SETTING(text_weight, SETTING_FLOAT),
    SETTING(opacity, SETTING_FLOAT),
    SETTING(judgement_count, SETTING_FLOAT),
    SETTING(judgement_spacing, SETTING_FLOAT),
    SETTING(hit_marker_size, SETTING_FLOAT),
    SETTING(average_marker_size, SETTING_FLOAT),
    SETTING(show_label, SETTING_FLAG),
    SETTING(use_relative_size, SETTING_FLAG),
    SETTING(invert_shear, SETTING_FLAG),
    SETTING(colour_bar_visibility, SETTING_FLAG),
    SETTING(show_moving_average, SETTING_FLAG),
    SETTING(show_graph, SETTING_FLAG),
    SETTING(show_time, SETTING_FLAG),
    SETTING(collapse_during_gameplay, SETTING_FLAG),
    SETTING(show_judgement_names, SETTING_FLAG),
    SETTING(show_max_judgement, SETTING_FLAG),
    SETTING(play_samples, SETTING_FLAG),
    SETTING(text_spin, SETTING_FLAG),
    SETTING(show_extended_information, SETTING_FLAG),
    SETTING(centre_marker_style, SETTING_BYTE),
    SETTING(label_style, SETTING_BYTE),
    SETTING(accuracy_display, SETTING_BYTE),
    SETTING(font, SETTING_BYTE),
    SETTING(attribute, SETTING_BYTE),
    SETTING(mode, SETTING_BYTE),
    SETTING(flow_direction, SETTING_BYTE),
    SETTING(judgement_shape, SETTING_BYTE),
    SETTING(hit_marker_style, SETTING_BYTE),
    SETTING(average_marker_style, SETTING_BYTE),
    SETTING(position_display_style, SETTING_BYTE),
    SETTING(expansion_mode_setting, SETTING_BYTE),
    SETTING(direction, SETTING_BYTE),
    SETTING(accent_colour, SETTING_COLOUR),
    SETTING(text_colour, SETTING_COLOUR),
    // the one string each piece has, under the name its piece gives it.
    {"text", offsetof(piece_settings, text), SETTING_TEXT},
    {"template", offsetof(piece_settings, text), SETTING_TEXT},
    {"sprite_name", offsetof(piece_settings, text), SETTING_TEXT},
  };

  char name[48];

  if (!took(j, '{')) {
    return skip(j);
  }

  if (took(j, '}')) {
    return true;
  }

  do {
    if (!word(j, name, sizeof name) || !took(j, ':')) {
      return false;
    }

    int32_t known = -1;

    for (uint32_t i = 0; i < countof(KNOWN); i++) {
      if (!strcmp(name, KNOWN[i].name)) {
        known = (int32_t)i;
        break;
      }
    }

    blank(j);

    char *field = known >= 0 ? (char *)s + KNOWN[known].at : nullptr;
    setting_kind kind = known >= 0 ? KNOWN[known].kind : SETTING_FLOAT;
    char text[sizeof s->text];
    bool flag;
    float value = NAN;

    if (j->at < j->end && *j->at == '"') {
      if (!string(j, text, sizeof text)) {
        return false;
      }

      if (kind == SETTING_COLOUR && field) {
        *(civue_color *)field = colour_of(text);
      }
      else if (kind == SETTING_TEXT && field) {
        memcpy(field, text, sizeof text);
      }

      continue;
    }

    if (truth(j, &flag)) {
      if (kind == SETTING_FLAG && field) {
        *(bool *)field = flag;
      }

      continue;
    }

    if (!number(j, &value)) {
      return false;
    }

    if (isnan(value) || !field) {
      continue;
    }

    if (kind == SETTING_FLOAT) {
      *(float *)field = value;
    }
    else if (kind == SETTING_BYTE) {
      *(uint8_t *)field = (uint8_t)clampf(value, 0, 255);
    }
  } while (took(j, ','));

  return took(j, '}');
}

#undef SETTING

static bool drawable(json *j, placed *out) {
  char name[32], type[256];
  float anchor = 0, origin = 0;
  // what is read before the type is known is kept for after.
  placed read = hud_made(PIECE_NONE);
  const char *settings_at = nullptr;

  if (!took(j, '{')) {
    return false;
  }

  if (took(j, '}')) {
    *out = read;
    return true;
  }

  do {
    if (!word(j, name, sizeof name) || !took(j, ':')) {
      return false;
    }

    bool ok;

    if (!strcmp(name, "Type")) {
      ok = word(j, type, sizeof type);
      read.kind = ok ? piece_of(type) : PIECE_NONE;
    }
    else if (!strcmp(name, "Position")) {
      ok = pair(j, &read.x, &read.y);
    }
    else if (!strcmp(name, "Scale")) {
      ok = pair(j, &read.sx, &read.sy);
    }
    else if (!strcmp(name, "Rotation")) {
      ok = number(j, &read.turn);
    }
    else if (!strcmp(name, "Width")) {
      ok = number(j, &read.width);
    }
    else if (!strcmp(name, "Height")) {
      ok = number(j, &read.height);
    }
    else if (!strcmp(name, "Anchor")) {
      ok = number(j, &anchor);
    }
    else if (!strcmp(name, "Origin")) {
      ok = number(j, &origin);
    }
    else if (!strcmp(name, "Settings")) {
      blank(j);
      settings_at = j->at;
      ok = skip(j);
    }
    else {
      ok = skip(j);
    }

    if (!ok) {
      return false;
    }
  } while (took(j, ','));

  // the defaults of its settings are those of its kind.
  *out = hud_made(read.kind);
  out->x = read.x;
  out->y = read.y;
  out->sx = read.sx;
  out->sy = read.sy;
  out->turn = read.turn;
  out->width = read.width;
  out->height = read.height;
  out->anchor = (uint32_t)anchor;
  out->origin = (uint32_t)origin;

  if (settings_at) {
    json at = {settings_at, j->end};

    settings(&at, &out->set);
  }

  return took(j, '}');
}

void hud_add(hud *h, placed one) {
  if (h->nplaced < countof(h->placed)) {
    h->placed[h->nplaced++] = one;
  }
}

// what a layout has for every ruleset and for osu!, and which of the two it
// has at all.
typedef struct {
  placed list[2][PLACED_MOST];
  uint32_t count[2];
  bool found[2];
} sections;

static bool drawables(json *j, placed *list, uint32_t *count) {
  if (!took(j, '[')) {
    return false;
  }

  if (took(j, ']')) {
    return true;
  }

  do {
    placed one;

    if (!drawable(j, &one)) {
      return false;
    }

    if (one.kind != PIECE_NONE && *count < PLACED_MOST) {
      list[(*count)++] = one;
    }
  } while (took(j, ','));

  return took(j, ']');
}

static bool drawable_info(json *j, sections *out) {
  char name[32];

  if (!took(j, '{')) {
    return skip(j);
  }

  if (took(j, '}')) {
    return true;
  }

  do {
    if (!word(j, name, sizeof name) || !took(j, ':')) {
      return false;
    }

    bool global = !strcmp(name, "global");

    if (!global && strcmp(name, "osu")) {
      if (!skip(j)) {
        return false;
      }

      continue;
    }

    uint32_t at = global ? 0 : 1;

    out->count[at] = 0;

    if (!drawables(j, out->list[at], &out->count[at])) {
      return false;
    }

    out->found[at] = true;
  } while (took(j, ','));

  return took(j, '}');
}

// a layout as lazer's Skin reads it, brought to the version lazer writes.
// one it cannot read is as if there were none.
static void layout_read(const char *text, size_t length, sections *out) {
  json j = {text, text + length};
  float version = 0;
  char name[32];
  bool read = true;

  blank(&j);

  // the first layouts were a list of what every ruleset shows.
  if (j.at < j.end && *j.at == '[') {
    read = drawables(&j, out->list[0], &out->count[0]);
    out->found[0] = read;
  }
  else if (!took(&j, '{')) {
    read = false;
  }
  else if (!took(&j, '}')) {
    do {
      if (!word(&j, name, sizeof name) || !took(&j, ':')) {
        read = false;
        break;
      }

      if (!strcmp(name, "Version")) {
        read = number(&j, &version);
      }
      else if (!strcmp(name, "DrawableInfo")) {
        read = drawable_info(&j, out);
      }
      else {
        read = skip(&j);
      }
    } while (read && took(&j, ','));

    read = read && took(&j, '}');
  }

  if (!read) {
    *out = (sections){};
    return;
  }

  // the version lazer leaves out is 0. its first change moved the combo
  // counters from every ruleset to each one, which makes one for osu! even
  // when there was none to move.
  if (version < 1 && out->found[0]) {
    uint32_t kept = 0;

    for (uint32_t i = 0; i < out->count[0]; i++) {
      placed *one = &out->list[0][i];
      bool combo = one->kind == PIECE_LEGACY_COMBO ||
                   one->kind == PIECE_DEFAULT_COMBO ||
                   one->kind == PIECE_ARGON_COMBO;

      if (!combo) {
        out->list[0][kept++] = *one;
      }
      else if (out->count[1] < PLACED_MOST) {
        out->list[1][out->count[1]++] = *one;
      }
    }

    out->count[0] = kept;
    out->found[1] = true;
  }
}

static char *slurp(const char *path, size_t *length) {
  FILE *f = fopen(path, "rb");
  char *text = nullptr;

  if (!f) {
    return nullptr;
  }

  if (!fseek(f, 0, SEEK_END)) {
    long size = ftell(f);

    rewind(f);

    if (size > 0 && size < 1 << 20) {
      text = malloc((size_t)size + 1);
    }

    if (text) {
      *length = fread(text, 1, (size_t)size, f);
      text[*length] = 0;
    }
  }

  fclose(f);
  return text;
}

// where lazer puts what the kind of skin shows, for every ruleset or for
// osu! alone.
static void layout_default(hud *h, const hud_frame *f, bool global) {
  switch (h->s->l ? h->s->l->skin_kind : LIBRARY_SKIN_ARGON) {
    case LIBRARY_SKIN_TRIANGLES:
      triangles_layout(h, f, global);
      break;

    case LIBRARY_SKIN_ARGON:
    case LIBRARY_SKIN_ARGON_PRO:
      argon_layout(h, global);
      break;

    default:
      if (h->s->legacy) {
        legacy_layout(h, global);
      }

      break;
  }
}

static void layout(hud *h, const hud_frame *f) {
  static const char *const KINDS[] = {".json", nullptr};
  sections *read = calloc(1, sizeof *read);
  char path[1024];

  h->nplaced = 0;
  h->laid = true;
  memset(h->live, 0, sizeof h->live);

  if (read && h->s->l && h->s->st &&
      skin_path(h->s->l, h->s->st, "mainhudcomponents", KINDS, path,
                sizeof path)) {
    size_t length = 0;
    char *text = slurp(path, &length);

    if (text) {
      layout_read(text, length, read);
      free(text);
    }
  }

  // what the layout has of a ruleset takes the place of lazer's own, what
  // every ruleset shows first.
  for (uint32_t at = 0; at < 2; at++) {
    if (!read || !read->found[at]) {
      layout_default(h, f, at == 0);
      continue;
    }

    for (uint32_t i = 0; i < read->count[at]; i++) {
      hud_add(h, read->list[at][i]);
    }
  }

  free(read);
}

/* ========================================================================== */
/* where things are.                                                          */
/* ========================================================================== */

float hud_unit(const hud_frame *f) {
  return fminf((float)f->width / 1024, (float)f->height / 768) *
         (f->scale > 0 ? f->scale : 1);
}

float hud_along(uint32_t anchor, uint32_t first) {
  return anchor & first ? 0 : anchor & (first << 1) ? 0.5f : 1;
}

// where the origin of a piece is on the surface.
static aoku_vec2 origin_of(const hud_frame *f, const placed *at) {
  float u = hud_unit(f);

  return (aoku_vec2){
    (hud_along(at->anchor, X0) * (float)f->width / u + at->x) * u,
    (hud_along(at->anchor, Y0) * (float)f->height / u + at->y) * u,
  };
}

// osu!framework puts the origin of a drawable on its anchor, the origin
// being of the drawable with its margins, which its scale grows too.
spot hud_put(const hud_frame *f, const placed *at, float w, float h, float left,
             float top, float right, float bottom) {
  float u = hud_unit(f);
  aoku_vec2 o = origin_of(f, at);
  float ox = hud_along(at->origin, X0) * (w + left + right) - left;
  float oy = hud_along(at->origin, Y0) * (h + top + bottom) - top;

  return (spot){
    .x = o.x - ox * at->sx * u,
    .y = o.y - oy * at->sy * u,
    .kx = at->sx * u,
    .ky = at->sy * u,
  };
}

float hud_wide(const hud_frame *f, const placed *at, float own) {
  float width = at->width != 0 ? at->width : own;

  return at->set.use_relative_size ? width * (float)f->width / hud_unit(f)
                                   : width;
}

static aoku_vec2 rotated(aoku_vec2 p, float turn, aoku_vec2 pivot) {
  float c = cosf(turn);
  float s = sinf(turn);
  float dx = p.x - pivot.x;
  float dy = p.y - pivot.y;

  return (aoku_vec2){pivot.x + dx * c - dy * s, pivot.y + dx * s + dy * c};
}

aoku_vec2 hud_turned(const hud *h, aoku_vec2 at) {
  return h->turn != 0 ? rotated(at, h->turn, h->pivot) : at;
}

// a turn about `q` then the piece's about its pivot are one turn by both
// about another point, unless they undo each other and only move it.
aoku_vec2 hud_turn(hud *h, float turn, aoku_vec2 q) {
  float total = h->turn + turn;
  float c = cosf(total);
  float s = sinf(total);
  aoku_vec2 moved = hud_turned(h, q);
  // where q goes, less where the whole turn alone would take it.
  aoku_vec2 t = {moved.x - (q.x * c - q.y * s), moved.y - (q.x * s + q.y * c)};
  float det = 2 - 2 * c;

  if (det < 1e-6f) {
    civue_dl_set_turn(&h->c->list, 0, (civue_vec2){});
    return t;
  }

  aoku_vec2 pivot = {((1 - c) * t.x - s * t.y) / det,
                     (s * t.x + (1 - c) * t.y) / det};

  civue_dl_set_turn(&h->c->list, total, (civue_vec2){pivot.x, pivot.y});
  return (aoku_vec2){};
}

void hud_unturn(hud *h) {
  civue_dl_set_turn(&h->c->list, h->turn, (civue_vec2){h->pivot.x, h->pivot.y});
}

civue_rect hud_rect(spot s, float x, float y, float w, float tall) {
  float x0 = s.x + x * s.kx;
  float x1 = s.x + (x + w) * s.kx;
  float y0 = s.y + y * s.ky;
  float y1 = s.y + (y + tall) * s.ky;

  return (civue_rect){fminf(x0, x1), fminf(y0, y1), fmaxf(x0, x1),
                      fmaxf(y0, y1)};
}

void hud_fill(hud *h, civue_rect r, civue_color c, bool added) {
  civue_dl_image_tinted(
    &h->c->list, h->white.texture, r, (float[4]){0, 0, 1, 1},
    (float[4]){c.r * c.a, c.g * c.a, c.b * c.a, added ? 0 : c.a}, true);
}

void hud_round(hud *h, civue_rect r, float radius, civue_color c) {
  if (c.a > 0 && r.x1 > r.x0 && r.y1 > r.y0) {
    civue_dl_fill(&h->c->list, r, radius, c);
  }
}

void hud_image(hud *h, const canvas_image *image, civue_rect r, civue_color c,
               bool added) {
  if (image->texture && c.a > 0) {
    civue_dl_image_tinted(
      &h->c->list, image->texture, r, (float[4]){0, 0, 1, 1},
      (float[4]){c.r * c.a, c.g * c.a, c.b * c.a, added ? 0 : c.a}, false);
  }
}

float hud_text(hud *h, const char *text, aoku_vec2 at, float ax, float ay,
               canvas_style style, civue_color color) {
  bool upright = h->turn != 0;

  if (upright) {
    at = hud_turned(h, at);
    civue_dl_set_turn(&h->c->list, 0, (civue_vec2){});
  }

  style.anchor = ax;

  float width =
    canvas_text(h->c, text, (aoku_vec2){at.x, at.y + (0.5f - ay) * style.size},
                style, color);

  if (upright) {
    hud_unturn(h);
  }

  return width;
}

void hud_text_in(hud *h, spot s, float x, float y, const char *text,
                 canvas_style style, civue_color color) {
  hud_text(h, text, (aoku_vec2){s.x + x * s.kx, s.y + y * s.ky},
           s.kx < 0 ? 1 : 0, s.ky < 0 ? 1 : 0, style, color);
}

/* ========================================================================== */
/* what the pieces share.                                                     */
/* ========================================================================== */

double hud_roll_at(const roll *r, double time) {
  if (r->length <= 0 || time >= r->start + r->length) {
    return r->to;
  }

  if (time <= r->start) {
    return r->from;
  }

  float t = (float)((time - r->start) / r->length);

  return r->from + (r->to - r->from) * eased(r->kind, t);
}

void hud_roll_to(roll *r, double time, double to, double length, ease kind) {
  if (to == r->to) {
    return;
  }

  *r = (roll){hud_roll_at(r, time), to, time, length, kind};
}

static civue_color mixed(civue_color a, civue_color b, float t) {
  return (civue_color){lerp(a.r, b.r, t), lerp(a.g, b.g, t), lerp(a.b, b.b, t),
                       lerp(a.a, b.a, t)};
}

static civue_color one_paint(const paint *p, double time) {
  if (p->length <= 0 || time >= p->start + p->length) {
    return p->to;
  }

  if (time <= p->start) {
    return p->from;
  }

  return mixed(p->from, p->to,
               eased(p->kind, (float)((time - p->start) / p->length)));
}

civue_color hud_paint_at(const paint pair[2], double time) {
  return pair[1].length > 0 && time >= pair[1].start
           ? one_paint(&pair[1], time)
           : one_paint(&pair[0], time);
}

void hud_paint_to(paint pair[2], double time, civue_color to, double length,
                  ease kind, civue_color then, double then_length,
                  ease then_kind) {
  civue_color from = hud_paint_at(pair, time);

  pair[0] = (paint){from, to, time, length, kind};
  pair[1] = then_length > 0
              ? (paint){to, then, time + length, then_length, then_kind}
              : (paint){};
}

uint32_t hud_result_rgb(aoku_result r) {
  switch (r) {
    case AOKU_RESULT_MEH:
      return 0xffcc22;

    case AOKU_RESULT_OK:
      return 0x88b300;

    default:
      return 0x66ccff;
  }
}

bool hud_landed(aoku_result r) {
  switch (r) {
    case AOKU_RESULT_MEH:
    case AOKU_RESULT_OK:
    case AOKU_RESULT_GREAT:
    case AOKU_RESULT_TICK_HIT:
    case AOKU_RESULT_TAIL_HIT:
    case AOKU_RESULT_SPIN:
    case AOKU_RESULT_SPIN_BONUS:
    case AOKU_RESULT_SMALL_TICK_HIT:
      return true;

    default:
      return false;
  }
}

uint64_t hud_display(const hud *h, const hud_frame *f, uint64_t total) {
  if (!f->classic || !h->map) {
    return total;
  }

  // lazer's way of making a score look like the ones osu! used to give: it
  // grows with the square of how many objects there are.
  double objects = h->map->nobjects;

  return (uint64_t)llround((objects * objects * 32.57 + 100000) *
                           (double)total / 1000000);
}

void hud_grouped(char *out, size_t size, uint64_t n) {
  char digits[32];
  int length = snprintf(digits, sizeof digits, "%llu", (unsigned long long)n);
  size_t at = 0;

  for (int i = 0; i < length && at + 2 < size; i++) {
    if (i && (length - i) % 3 == 0) {
      out[at++] = ',';
    }

    out[at++] = digits[i];
  }

  out[at] = 0;
}

double hud_progress(const hud *h, const hud_frame *f, bool *intro) {
  const aoku_beatmap *b = h->map;

  *intro = false;

  if (!b || !b->nobjects) {
    return 0;
  }

  double first = b->objects[0].time;
  double last = b->objects[b->nobjects - 1].end_time;
  double time = fmin(f->time, last);

  if (time < first) {
    *intro = true;
    return first > f->start ? (time - f->start) / (first - f->start) : 1;
  }

  return last > first ? (time - first) / (last - first) : 0;
}

void hud_health(hud *h, const aoku_play *p, const hud_frame *f) {
  if (h->filling) {
    // a twentieth more every 150 milliseconds as the play starts, each
    // flashing, until the health is reached or moves.
    double steps = (f->time - h->began) / 150;

    if (p->health != h->health_first || 0.05 * floor(steps) >= p->health) {
      h->filling = false;
    }
    else {
      h->health = 0.05 * fmax(steps - 1, 0);
    }

    if (floor(steps) > h->fills) {
      h->fills = (uint32_t)floor(steps);
      h->bulge = h->flash = f->time;
      h->epic = h->health >= 0.5;
      argon_flash(h, f->time);
      triangles_flash(h, f->time);
    }
  }

  if (!h->filling) {
    h->health = p->health;
  }

  if (fabs(h->health - h->health_last) > 0.001) {
    if (h->health > h->health_last) {
      h->bulge = f->time;
    }

    h->health_last = h->health;
  }
}

void hud_keys(hud *h, const aoku_play *p, double time) {
  static const uint32_t BITS[KEYS] = {AOKU_KEY_LEFT, AOKU_KEY_RIGHT, 0};

  for (uint32_t i = 0; i < KEYS; i++) {
    key *k = &h->keys[i];
    bool down = p->keys & BITS[i];

    if (down == k->down) {
      continue;
    }

    k->down = down;

    // the legacy one gives way, and its name to how many times it was
    // pressed.
    tween_to(&k->size, time, down ? 0.8f : 1, 0, 160, EASE_OUT);

    float glow = tween_at(&k->glow, time);

    if (down) {
      k->presses++;

      // lazer's ClicksPerSecondController hears every action of the
      // ruleset.
      if (h->nclicks == countof(h->clicks)) {
        memmove(h->clicks, h->clicks + 1, sizeof h->clicks - sizeof *h->clicks);
        h->nclicks--;
      }

      h->clicks[h->nclicks++] = time;

      if (!k->once) {
        k->once = true;
        tween_to(&k->counted, time, 1, 0, 160, EASE_OUT);
      }

      tween_to(&k->lit, time, 1, 0, 10, EASE_OUT_QUINT);
      tween_to(&k->line, time, 1, 0, 10, EASE_OUT_QUINT);
      k->drop = (tween){0, 4, time + 10, 60, EASE_OUT_QUINT};
      tween_to(&k->glow, time, 1, 0, 80 * (1 - glow), EASE_OUT_QUINT);
    }
    else {
      tween_to(&k->lit, time, 0, 0, 200, EASE_OUT_QUART);
      tween_to(&k->line, time, 0.5f, 0, 250, EASE_OUT_QUART);
      tween_to(&k->drop, time, 0, 0, 250, EASE_OUT_QUART);
      tween_to(&k->glow, time, 0, 0, 640 * glow, EASE_OUT_QUINT);
    }
  }
}

void hud_times(const hud *h, const hud_frame *f, char *played, char *left,
               size_t size) {
  const aoku_beatmap *b = h->map;
  double first = b->objects[0].time;
  double length = b->objects[b->nobjects - 1].end_time - first;
  // lazer stops counting once the song is over, and counts the time left
  // when a second starts, a frame or so after it.
  double since = fmin(f->time - first, fmax(length - 1, 0));
  double second = floor(since / 1000);
  double remaining = length - second * 1000 - 1;
  double shown = fabs(second);
  double out = floor(fabs(remaining) / 1000);

  snprintf(played, size, "%s%.0f:%02.0f", second < 0 ? "-" : "",
           floor(shown / 60), fmod(shown, 60));
  snprintf(left, size, "%s%.0f:%02.0f", remaining < 0 ? "-" : "",
           floor(out / 60), fmod(out, 60));
}

piece_live *hud_live(hud *h, const placed *at) {
  return &h->live[at - h->placed];
}

double hud_rolled(hud *h, const placed *at, double time, double to,
                  double length, ease kind) {
  piece_live *live = hud_live(h, at);

  if (!live->rolled) {
    live->roll = (roll){to, to, time, 0, kind};
    live->rolled = true;
  }

  hud_roll_to(&live->roll, time, to, length, kind);
  return hud_roll_at(&live->roll, time);
}

double hud_accuracy(const aoku_play *p, const placed *at) {
  switch (at->set.accuracy_display) {
    case 1:
      return aoku_play_accuracy_most(p);

    case 2:
      return aoku_play_accuracy_least(p);

    default:
      return aoku_play_accuracy(p);
  }
}

uint32_t hud_digit_count(uint64_t n) {
  uint32_t count = 1;

  while ((n /= 10) > 0) {
    count++;
  }

  return count;
}

void hud_wire(char *out, size_t size, uint32_t count) {
  uint32_t n = count < size ? count : (uint32_t)size - 1;

  memset(out, '#', n);
  out[n] = 0;
}

canvas_style hud_font(const placed *at, float size) {
  static const canvas_font FONTS[] = {FONT_VENERA, FONT_TORUS, FONT_ALTERNATE,
                                      FONT_INTER};

  return (canvas_style){
    .size = size,
    .weight = at->set.text_weight,
    .font = FONTS[at->set.font < countof(FONTS) ? at->set.font : 1],
    .shadow = true,
  };
}

uint32_t hud_judgement_rgb(aoku_result r) {
  switch (r) {
    case AOKU_RESULT_SMALL_TICK_MISS:
    case AOKU_RESULT_TAIL_MISS:
    case AOKU_RESULT_IGNORE_MISS:
      return 0x808080;

    case AOKU_RESULT_MISS:
    case AOKU_RESULT_TICK_MISS:
      return 0xed1121;

    case AOKU_RESULT_MEH:
      return 0xffcc22;

    case AOKU_RESULT_OK:
      return 0x88b300;

    case AOKU_RESULT_GREAT:
    case AOKU_RESULT_TICK_HIT:
    case AOKU_RESULT_TAIL_HIT:
    case AOKU_RESULT_SMALL_TICK_HIT:
      return 0x66ccff;

    default:
      return 0x99eeff;
  }
}

/* ========================================================================== */
/* the performance of the play.                                               */
/* ========================================================================== */

static void *rate(void *arg) {
  hud *h = arg;
  aoku_timed_attributes *timed = nullptr;
  uint32_t count = 0;

  if (aoku_difficulty_timed(&h->pp.map, &h->pp.mods, &h->pp.stop, &timed,
                            &count)) {
    h->pp.timed = timed;
    h->pp.ntimed = count;
  }

  atomic_store(&h->pp.done, true);
  return nullptr;
}

static void pp_stop(hud *h) {
  if (h->pp.running) {
    h->pp.stop = true;
    pthread_join(h->pp.thread, nullptr);
    h->pp.running = false;
    aoku_beatmap_free(&h->pp.map);
  }

  free(h->pp.timed);
  h->pp.timed = nullptr;
  h->pp.ntimed = 0;
}

static void pp_start(hud *h, const aoku_beatmap *b, const aoku_mods *m) {
  aoku_mods none;

  pp_stop(h);
  h->pp.judged = NAN;
  h->pp.counted = false;
  h->pp.valid = false;
  h->pp.valid_at = -INFINITY;
  h->pp.total = h->pp.most = h->pp.stars = 0;
  h->pp.stop = false;
  atomic_store(&h->pp.done, false);

  if (!b) {
    return;
  }

  // the thread rates a beatmap of its own, read again from the text.
  aoku_mods_init(&none);
  h->pp.map = (aoku_beatmap){};

  if (aoku_beatmap_playable(&h->pp.map, b, &none) != AOKU_OK) {
    aoku_beatmap_free(&h->pp.map);
    return;
  }

  h->pp.mods = *m;
  h->pp.running = !pthread_create(&h->pp.thread, nullptr, rate, h);

  if (!h->pp.running) {
    aoku_beatmap_free(&h->pp.map);
  }
}

void hud_pp(hud *h, const aoku_play *p, const hud_frame *f) {
  bool done = h->pp.running && atomic_load(&h->pp.done);

  if (!done || !h->pp.ntimed) {
    return;
  }

  if (!h->pp.valid) {
    h->pp.valid = true;
    h->pp.valid_at = f->time;
    h->pp.counted = false;

    // the whole map as lazer's difficulty cache rates it, and what a play
    // with every hit perfect is worth.
    const aoku_difficulty_attributes *all =
      &h->pp.timed[h->pp.ntimed - 1].attributes;
    aoku_score_state best = {
      .accuracy = 1,
      .max_combo = all->max_combo,
      .great = h->pp.map.nobjects,
      .slider_tail_hit = h->pp.map.nsliders,
    };
    aoku_performance most;

    aoku_performance_of(&h->pp.map, &h->pp.mods, all, &best, &most);
    h->pp.stars = all->stars;
    h->pp.most = isfinite(most.total) ? most.total : 0;
  }

  if (h->pp.counted || isnan(h->pp.judged)) {
    return;
  }

  const aoku_timed_attributes *at =
    aoku_timed_at(h->pp.timed, h->pp.ntimed, h->pp.judged);
  aoku_score_state score;
  aoku_performance out;

  aoku_score_of(p, &score);
  aoku_performance_of(&h->pp.map, &h->pp.mods, &at->attributes, &score, &out);
  h->pp.counted = true;

  double total = isfinite(out.total) ? round(out.total) : 0;

  h->pp.total = total;
  hud_roll_to(&h->rolls[ROLL_ARGON_PP], f->time, total, 250, EASE_OUT);
  hud_roll_to(&h->rolls[ROLL_TRIANGLES_PP], f->time, total, 500, EASE_OUT);
}

/* ========================================================================== */
/* the hud.                                                                   */
/* ========================================================================== */

const char *const HUD_SAMPLES[HUD_SOUND_COUNT] = {
  "Gameplay/rank-up",
  "Gameplay/rank-down",
};

uint32_t hud_sounds(hud *h) {
  uint32_t asked = h->sounds;

  h->sounds = 0;
  return asked;
}

void hud_details(hud *h, const library_map *m) {
  h->details = m;
}

void hud_mod_icons(hud *h, mod_select *m) {
  h->mod_icons = m;
}

void hud_set(hud *h, skin *s) {
  h->s = s;
  h->nplaced = 0;
  h->laid = false;

  if (s && s->legacy) {
    legacy_load(h);
  }
  else {
    argon_glyphs(h);
  }
}

hud *hud_new(canvas *c) {
  static const uint8_t WHITE[4] = {255, 255, 255, 255};
  hud *h = calloc(1, sizeof *h);

  if (!h) {
    return nullptr;
  }

  h->c = c;
  h->white = canvas_image_of(c, WHITE, 1, 1);
  h->fresh = true;
  h->pp.judged = NAN;

  // a white disc, its edge soft over a pixel.
  uint8_t disc[64 * 64 * 4];

  for (uint32_t y = 0; y < 64; y++) {
    for (uint32_t x = 0; x < 64; x++) {
      float far = hypotf((float)x + 0.5f - 32, (float)y + 0.5f - 32);

      memset(&disc[(y * 64 + x) * 4],
             (uint8_t)lroundf(clampf(32 - far, 0, 1) * 255), 4);
    }
  }

  h->disc = canvas_image_of(c, disc, 64, 64);

  const resource *guest = resource_find("Textures/Online/avatar-guest.png");
  uint32_t gw, gh;

  if (guest &&
      gpu_decode_image_of(guest->data, guest->size, 512, &h->guest, &gw, &gh)) {
    // the picture is square.
    h->guest_size = gw < gh ? gw : gh;
  }

  h->key_up = canvas_image_built(c, "Textures/KeyCounter/key-up.png");
  h->key_glow = canvas_image_built(c, "Textures/KeyCounter/key-glow.png");
  h->icons = canvas_icon_load(c, ICON_HARE, "Textures/Icons/hare.png") &&
             canvas_icon_load(c, ICON_TORTOISE, "Textures/Icons/tortoise.png");
  return h;
}

void hud_free(hud *h) {
  if (!h) {
    return;
  }

  pp_stop(h);
  argon_free(h);
  texts_free(h);
  canvas_image_free(h->c, &h->white);
  canvas_image_free(h->c, &h->disc);
  canvas_image_free(h->c, &h->face);
  canvas_image_free(h->c, &h->pie);
  canvas_image_free(h->c, &h->key_up);
  canvas_image_free(h->c, &h->key_glow);

  for (uint32_t i = 0; i < countof(h->argon); i++) {
    canvas_image_free(h->c, &h->argon[i]);
  }

  free(h->board);
  free(h->guest);
  free(h);
}

void hud_start(hud *h, const aoku_beatmap *original, const aoku_mods *mods,
               const aoku_beatmap *played) {
  h->map = played;
  h->fresh = true;
  h->mods = *mods;
  memset(h->busy, 0, sizeof h->busy);

  // how many objects are in each 200th of the map, for the graphs of the
  // song progress.
  if (played && played->nobjects) {
    double first = played->objects[0].time;
    double last = played->objects[played->nobjects - 1].end_time;
    double step = (last - first + 1) / countof(h->busy);

    for (uint32_t i = 0; i < played->nobjects; i++) {
      const aoku_object *o = &played->objects[i];
      int32_t from = (int32_t)((o->time - first) / step);
      int32_t to = (int32_t)((o->end_time - first) / step);

      for (int32_t at = from; at <= to; at++) {
        if (at >= 0 && at < (int32_t)countof(h->busy)) {
          h->busy[at]++;
        }
      }
    }
  }

  pp_start(h, original, mods);
}

void hud_scores(hud *h, const hud_score *scores, uint32_t count, bool partial,
                const char *player, const char *country) {
  snprintf(h->player, sizeof h->player, "%s", player ? player : "Guest");
  snprintf(h->country, sizeof h->country, "%s", country ? country : "");

  free(h->board);
  h->board = calloc(count + 1, sizeof *h->board);
  h->nboard = 0;
  h->partial = partial;

  if (!h->board) {
    return;
  }

  for (uint32_t i = 0; i < count; i++) {
    board_score *b = &h->board[h->nboard++];

    snprintf(b->user, sizeof b->user, "%s", scores[i].user);
    b->total = scores[i].total;
    b->accuracy = scores[i].accuracy;
    b->combo = scores[i].combo;
    b->date = scores[i].date;
  }

  board_score *own = &h->board[h->nboard++];

  snprintf(own->user, sizeof own->user, "%s", player ? player : "Guest");
  own->tracked = true;
  own->accuracy = 1;
}

void hud_judged(hud *h, const aoku_play *p, const aoku_judgement *j) {
  if (j->shake) {
    return;
  }

  // lazer rates the play up to the end of what was judged.
  h->pp.judged = aoku_judgement_end(p, j);
  h->pp.counted = false;

  legacy_judged(h, j);
  argon_judged(h, p, j);
  triangles_judged(h, j);
  errors_judged(h, j);
  counters_judged(h, p, j);
  meters_judged(h, p, j);
}

static void restart(hud *h, const aoku_play *p, const hud_frame *f) {
  h->fresh = false;
  h->began = f->time;

  h->score_from = h->score_to = (double)f->score;
  h->score_start = f->time;
  memset(h->live, 0, sizeof h->live);

  h->health = h->health_last = 0;
  h->health_first = p->health;
  h->filling = true;
  h->fills = 0;
  h->filled = 0;
  h->bulge = h->flash = INFINITY;

  for (uint32_t i = 0; i < countof(h->rolls); i++) {
    h->rolls[i] = (roll){};
  }

  for (uint32_t i = 0; i < KEYS; i++) {
    h->keys[i] = (key){};
    tween_set(&h->keys[i].size, 1);
    tween_set(&h->keys[i].line, 0.5f);
  }

  h->nlines = 0;
  h->floating = 0;
  h->bar_floating = 0;
  tween_set(&h->arrow, 0);
  tween_set(&h->bar_arrow, 0.5f);

  h->pp.counted = isnan(h->pp.judged);
  board_restart(h, f);

  legacy_restart(h);
  argon_restart(h);
  triangles_restart(h);
  counters_restart(h);
  meters_restart(h);
}

void hud_draw(hud *h, const aoku_play *p, const hud_frame *f) {
  if (!h->s) {
    return;
  }

  // time went back: the play was started over.
  if (h->fresh || f->time < h->began) {
    h->pp.judged = NAN;
    restart(h, p, f);
  }

  if (!h->laid) {
    layout(h, f);
  }

  h->rate = f->rate > 0 ? f->rate : 1;
  hud_health(h, p, f);
  hud_pp(h, p, f);
  hud_keys(h, p, f->time);

  for (uint32_t i = 0; i < h->nplaced; i++) {
    const placed *at = &h->placed[i];

    h->turn = at->turn * (float)M_PI / 180;
    h->pivot = origin_of(f, at);

    if (h->turn != 0) {
      hud_unturn(h);
    }

    switch (at->kind) {
      case PIECE_LEGACY_SCORE:
      case PIECE_LEGACY_ACCURACY:
      case PIECE_LEGACY_PROGRESS:
      case PIECE_LEGACY_HEALTH:
      case PIECE_LEGACY_COMBO:
      case PIECE_LEGACY_KEYS:
      case PIECE_LEGACY_ERRORS:
        legacy_draw(h, p, f, at);
        break;

      case PIECE_ARGON_WEDGE:
      case PIECE_ARGON_SCORE:
      case PIECE_ARGON_ACCURACY:
      case PIECE_ARGON_COMBO:
      case PIECE_ARGON_PP:
      case PIECE_ARGON_HEALTH:
      case PIECE_ARGON_PROGRESS:
      case PIECE_ARGON_KEYS:
        argon_draw(h, p, f, at);
        break;

      case PIECE_DEFAULT_SCORE:
      case PIECE_DEFAULT_ACCURACY:
      case PIECE_DEFAULT_COMBO:
      case PIECE_DEFAULT_HEALTH:
      case PIECE_DEFAULT_PROGRESS:
      case PIECE_DEFAULT_KEYS:
      case PIECE_TRIANGLES_PP:
        triangles_draw(h, p, f, at);
        break;

      case PIECE_BOX:
        box_draw(h, f, at);
        break;

      case PIECE_ERRORS:
        errors_draw(h, f, at);
        break;

      case PIECE_LEADERBOARD:
        board_draw(h, p, f, at);
        break;

      case PIECE_ARGON_UR:
      case PIECE_ARGON_JUDGEMENTS:
      case PIECE_TRIANGLES_UR:
      case PIECE_LEGACY_PP:
      case PIECE_LEGACY_RANK:
      case PIECE_DEFAULT_RANK:
      case PIECE_BPM:
      case PIECE_CPS:
      case PIECE_LONGEST_COMBO:
      case PIECE_JUDGEMENTS:
        counters_draw(h, p, f, at);
        break;

      case PIECE_COLOUR_ERRORS:
      case PIECE_AIM_ERRORS:
        meters_draw(h, f, at);
        break;

      case PIECE_TEXT:
      case PIECE_BEATMAP_TEXT:
      case PIECE_PLAYER_NAME:
      case PIECE_BIG_BLACK_BOX:
      case PIECE_SPRITE:
      case PIECE_MODS:
      case PIECE_AVATAR:
      case PIECE_FLAG:
      case PIECE_TEAM_FLAG:
        texts_draw(h, f, at);
        break;

      // lazer shows who watches, and nobody watches a play of aoku.
      case PIECE_SPECTATORS:
      case PIECE_NONE:
        break;
    }

    if (h->turn != 0) {
      civue_dl_set_turn(&h->c->list, 0, (civue_vec2){});
      h->turn = 0;
    }
  }
}

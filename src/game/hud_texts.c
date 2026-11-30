#include "hud_parts.h"

#include <math.h>
#include <stdcountof.h>
#include <stdio.h>
#include <string.h>

// lazer's DEFAULT_TEXT_SIZE of what writes in a chosen font.
static constexpr float TEXT_SIZE = 40;

// lazer's BeatmapAttribute, by the names a template writes them with, and
// the labels it gives them.
static const char *const ATTRIBUTES[] = {
  "CircleSize",   "HPDrain", "Accuracy",       "ApproachRate", "StarRating",
  "Title",        "Artist",  "DifficultyName", "Creator",      "Length",
  "RankedStatus", "BPM",     "Source",         "MaxPP",
};

static const char *const LABELS[] = {
  "Circle Size",    "HP Drain", "Accuracy",   "Approach Rate", "Star Rating",
  "Title",          "Artist",   "Difficulty", "Creator",       "Length",
  "Beatmap Status", "BPM",      "Source",     "Max PP",
};

static constexpr uint32_t NATTRIBUTES = countof(ATTRIBUTES);

void texts_free(hud *h) {
  canvas_image_free(h->c, &h->avatar);
  canvas_image_free(h->c, &h->flag);
}

static float measure(hud *h, const char *text, canvas_style style) {
  return canvas_text(h->c, text, (aoku_vec2){}, style, (civue_color){});
}

/* ========================================================================== */
/* the texts.                                                                 */
/* ========================================================================== */

// lazer's FontAdjustableSkinComponents: `text` at 40 in the font chosen.
static void written(hud *h, const hud_frame *f, const placed *at,
                    const char *text) {
  float k = hud_unit(f) * fabsf(at->sy);
  canvas_style style = hud_font(at, TEXT_SIZE * k);
  float w = measure(h, text, style) / k;
  spot s = hud_put(f, at, w, TEXT_SIZE, 0, 0, 0, 0);

  hud_text_in(h, s, 0, 0, text, style, at->set.text_colour);
}

// lazer's "0.##".
static void decimals(char *out, size_t size, double value) {
  snprintf(out, size, "%.2f", value);

  char *dot = strchr(out, '.');

  if (!dot) {
    return;
  }

  char *end = out + strlen(out);

  while (end > dot + 1 && end[-1] == '0') {
    *--end = 0;
  }

  if (end == dot + 1) {
    *dot = 0;
  }
}

// lazer's ToFormattedDuration, days and hours left out when none.
static void duration(char *out, size_t size, double ms) {
  uint64_t all = (uint64_t)fmax(ms / 1000, 0);
  uint64_t days = all / 86400, hours = all / 3600 % 24;
  uint64_t minutes = all / 60 % 60, seconds = all % 60;

  if (days) {
    snprintf(out, size, "%02llu:%02llu:%02llu:%02llu", (unsigned long long)days,
             (unsigned long long)hours, (unsigned long long)minutes,
             (unsigned long long)seconds);
  }
  else if (hours) {
    snprintf(out, size, "%02llu:%02llu:%02llu", (unsigned long long)hours,
             (unsigned long long)minutes, (unsigned long long)seconds);
  }
  else {
    snprintf(out, size, "%02llu:%02llu", (unsigned long long)minutes,
             (unsigned long long)seconds);
  }
}

// lazer's BeatmapOnlineStatus as it describes it.
static const char *status_name(int32_t status) {
  static const char *const NAMES[] = {"Local",    "Unknown",   "Graveyard",
                                      "WIP",      "Pending",   "Ranked",
                                      "Approved", "Qualified", "Loved"};

  return status >= -4 && status <= 4 ? NAMES[status + 4] : "Unknown";
}

static void str(char *out, size_t size, aoku_str s, aoku_str fallback) {
  aoku_str shown = s.len ? s : fallback;

  snprintf(out, size, "%.*s", (int)shown.len, shown.at);
}

// lazer's BeatmapAttributeText.getValueString, the difficulty with the mods
// and the length and the tempo at the rate they set.
static void attribute_value(const hud *h, uint32_t attribute, char *out,
                            size_t size) {
  const aoku_beatmap *b = h->map;
  const library_map *m = h->details;
  double rate = aoku_mods_rate(&h->mods);
  aoku_stats felt = aoku_mods_felt(&h->mods, b->original);

  out[0] = 0;

  switch (attribute) {
    case 0:
      decimals(out, size, felt.cs);
      break;

    case 1:
      decimals(out, size, felt.hp);
      break;

    case 2:
      decimals(out, size, felt.od);
      break;

    case 3:
      decimals(out, size, felt.ar);
      break;

    // never rounded up to the next star.
    case 4:
      snprintf(out, size, "%.2f",
               h->pp.valid ? floor(h->pp.stars * 100) / 100 : 0);
      break;

    case 5:
      str(out, size, b->title, b->title_unicode);
      break;

    case 6:
      str(out, size, b->artist, b->artist_unicode);
      break;

    case 7:
      str(out, size, b->difficulty_name, (aoku_str){});
      break;

    case 8:
      str(out, size, b->creator, (aoku_str){});
      break;

    case 9: {
      double length = m ? m->length : 0;

      if (!m && b->nobjects) {
        length = b->objects[b->nobjects - 1].end_time - b->objects[0].time;
      }

      duration(out, size, rint(length / rate));
      break;
    }

    case 10:
      snprintf(out, size, "%s", status_name(m ? m->status : -3));
      break;

    case 11: {
      double bpm = m                         ? m->bpm
                   : b->lead.beat_length > 0 ? 60000 / b->lead.beat_length
                                             : 0;

      snprintf(out, size, "%.0f", rint(bpm * rate));
      break;
    }

    case 12:
      str(out, size, b->source, (aoku_str){});
      break;

    case 13:
      snprintf(out, size, "%.0f", h->pp.valid ? round(h->pp.most) : 0);
      break;

    default:
      break;
  }
}

// lazer's template: {Label} and {Value} of the attribute chosen, and any
// attribute by its name, the rest as it is.
static void expand(const hud *h, const placed *at, char *out, size_t size) {
  const char *t = at->set.text;
  uint32_t chosen =
    at->set.attribute < NATTRIBUTES ? at->set.attribute : NATTRIBUTES;
  size_t n = 0;

  while (*t && n + 1 < size) {
    const char *close = *t == '{' ? strchr(t, '}') : nullptr;
    char value[256] = "";
    bool found = false;

    if (close) {
      size_t length = (size_t)(close - t - 1);

      if (length == 5 && !strncmp(t + 1, "Label", 5)) {
        snprintf(value, sizeof value, "%s",
                 chosen < NATTRIBUTES ? LABELS[chosen] : "");
        found = true;
      }
      else if (length == 5 && !strncmp(t + 1, "Value", 5)) {
        if (chosen < NATTRIBUTES) {
          attribute_value(h, chosen, value, sizeof value);
        }

        found = true;
      }

      for (uint32_t i = 0; i < NATTRIBUTES && !found; i++) {
        if (strlen(ATTRIBUTES[i]) == length &&
            !strncmp(t + 1, ATTRIBUTES[i], length)) {
          attribute_value(h, i, value, sizeof value);
          found = true;
        }
      }
    }

    if (!found) {
      out[n++] = *t++;
      continue;
    }

    for (const char *v = value; *v && n + 1 < size; v++) {
      out[n++] = *v;
    }

    t = close + 1;
  }

  out[n] = 0;
}

static void beatmap_text(hud *h, const hud_frame *f, const placed *at) {
  char text[512];

  if (!h->map) {
    return;
  }

  expand(h, at, text, sizeof text);
  written(h, f, at, text);
}

/* ========================================================================== */
/* the big black box and the sprite.                                          */
/* ========================================================================== */

// lazer's BigBlackBox, a test of its skins: its name, spinning if asked,
// and a notice fading out under it.
static void black_box(hud *h, const hud_frame *f, const placed *at) {
  static const char *const NOTICE =
    "This is intended to be a test component and may disappear in the "
    "future!";
  float w = at->width > 0 ? at->width : 250;
  float tall = at->height > 0 ? at->height : 250;
  spot s = hud_put(f, at, w, tall, 0, 0, 0, 0);
  float k = fabsf(s.ky);
  civue_rect r = hud_rect(s, 0, 0, w, tall);
  float radius = 20 * k;
  bool clipped = h->turn == 0;
  civue_draw_list *d = &h->c->list;

  hud_round(h, r, radius, (civue_color){0, 0, 0, at->set.opacity});

  if (clipped) {
    civue_dl_push_round(d, r, (float[4]){radius, radius, radius, radius});
    civue_dl_push_clip(d, r);
  }

  canvas_style big = {
    .size = TEXT_SIZE * k,
    .weight = 500,
    .font = FONT_TORUS,
    .anchor = 0.5f,
    .shadow = true,
  };
  aoku_vec2 middle = {(r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2};

  if (at->set.text_spin) {
    double since = fmax(f->time - h->began, 0);
    float turn = (float)(fmod(since / 1000, 1) * 2 * M_PI);
    aoku_vec2 shift = hud_turn(h, turn, middle);

    canvas_text(h->c, "Big Black Box",
                (aoku_vec2){middle.x + shift.x, middle.y + shift.y}, big,
                CANVAS_WHITE);
    hud_unturn(h);
  }
  else {
    hud_text(h, "Big Black Box", middle, 0.5f, 0.5f, big, CANVAS_WHITE);
  }

  float shown = 1 - eased(EASE_IN_QUINT,
                          clampf((float)((f->time - h->began) / 5000), 0, 1));

  if (shown > 0) {
    // lazer's OsuTextFlowContainer: its words wrapped within its margins,
    // each line in the middle.
    canvas_style small = {
      .size = 10 * k,
      .weight = 500,
      .font = FONT_TORUS,
      .shadow = true,
    };
    char lines[8][128];
    uint32_t nlines = 0;
    const char *word = NOTICE;

    lines[0][0] = 0;

    while (*word && nlines < countof(lines)) {
      const char *space = strchr(word, ' ');
      size_t length = space ? (size_t)(space - word) : strlen(word);
      char tried[128];

      snprintf(tried, sizeof tried, "%s%s%.*s", lines[nlines],
               lines[nlines][0] ? " " : "", (int)length, word);

      if (lines[nlines][0] && measure(h, tried, small) / k > w - 20) {
        nlines++;

        if (nlines < countof(lines)) {
          snprintf(lines[nlines], sizeof lines[nlines], "%.*s", (int)length,
                   word);
        }
      }
      else {
        snprintf(lines[nlines], sizeof lines[nlines], "%s", tried);
      }

      word += length + (space ? 1 : 0);
    }

    nlines += nlines < countof(lines);

    for (uint32_t i = 0; i < nlines; i++) {
      float y = tall - 10 - (float)(nlines - i) * 10;

      hud_text(h, lines[i], (aoku_vec2){s.x + w / 2 * s.kx, s.y + y * s.ky},
               0.5f, s.ky < 0 ? 1 : 0, small, fade(CANVAS_WHITE, shown));
    }
  }

  if (clipped) {
    civue_dl_pop_clip(d);
    civue_dl_pop_round(d);
  }
}

// lazer's SkinnableSprite: a picture of the skin by its name, or what it
// shows when the skin has none.
static void sprite(hud *h, const hud_frame *f, const placed *at) {
  const skin_texture *t =
    at->set.text[0] ? skin_image(h->s, at->set.text, SKIN_ANY) : nullptr;
  civue_color white = fade(CANVAS_WHITE, at->set.opacity);

  if (t) {
    spot s = hud_put(f, at, t->width, t->height, 0, 0, 0, 0);

    skin_put(h->c, t, (aoku_vec2){s.x, s.y}, 0, 0, s.kx, s.ky, CANVAS_WHITE,
             at->set.opacity, false);
    return;
  }

  // lazer's SpriteNotFound: a question 50 big, and what is missing under
  // it.
  char text[300];
  float k = hud_unit(f) * fabsf(at->sy);
  canvas_style style = {
    .size = 16 * k,
    .weight = 500,
    .font = FONT_TORUS,
    .shadow = true,
  };

  snprintf(text, sizeof text, "missing: %s", at->set.text);

  float tw = measure(h, text, style) / k;
  spot s = hud_put(f, at, fmaxf(50, 25 + tw / 2), 50 + 16, 0, 0, 0, 0);

  canvas_icon(h->c, ICON_QUESTION,
              (aoku_vec2){s.x + 25 * s.kx, s.y + 25 * s.ky}, 50 * k, white);
  hud_text(h, text, (aoku_vec2){s.x + 25 * s.kx, s.y + 50 * s.ky}, 0.5f,
           s.ky < 0 ? 1 : 0, style, white);
}

/* ========================================================================== */
/* the mods and who plays.                                                    */
/* ========================================================================== */

// lazer's SkinnableModDisplay: its ModDisplay, at least as big as an icon,
// expanding as it is set to, or while the pointer is over it.
static void mods(hud *h, const hud_frame *f, const placed *at) {
  if (!h->mod_icons) {
    return;
  }

  piece_live *live = hud_live(h, at);
  uint8_t mode = at->set.expansion_mode_setting;
  bool extended = at->set.show_extended_information;
  bool down = at->set.direction == 1;
  float u = hud_unit(f) * fabsf(at->sy);
  float now = live->rolled ? tween_at(&live->expanded, f->time) : mode == 1;
  aoku_vec2 size = mod_display_flow(h->mod_icons, &h->mods, (aoku_vec2){}, u,
                                    now, extended, down, 0);
  float w = fmaxf(48, size.x / u);
  float tall = fmaxf(48, size.y / u);
  spot s = hud_put(f, at, w, tall, 0, 0, 0, 0);
  civue_rect r = hud_rect(s, 0, 0, w, tall);
  bool hovered = f->pointer.x >= r.x0 && f->pointer.x < r.x1 &&
                 f->pointer.y >= r.y0 && f->pointer.y < r.y1;
  float to = mode == 1 ? 1 : mode == 2 ? 0 : hovered;

  if (!live->rolled) {
    tween_set(&live->expanded, to);
    live->rolled = true;
  }
  else if (to != live->expanded.to) {
    tween_to(&live->expanded, f->time, to, 0, 500, EASE_OUT_QUINT);
  }

  mod_display_flow(h->mod_icons, &h->mods, (aoku_vec2){r.x0, r.y0}, u,
                   tween_at(&live->expanded, f->time), extended, down, 1);
}

// lazer's PlayerAvatar: the picture of who plays filling it, its corners
// rounded by a part of 80. aoku asks the internet for none: the guest's.
static void avatar(hud *h, const hud_frame *f, const placed *at) {
  float w = at->width > 0 ? at->width : 80;
  float tall = at->height > 0 ? at->height : 80;
  spot s = hud_put(f, at, w, tall, 0, 0, 0, 0);
  float k = fabsf(s.ky);
  civue_rect r = hud_rect(s, 0, 0, w, tall);
  float side = fmaxf(r.x1 - r.x0, r.y1 - r.y0);
  float radius = at->set.corner_radius * 80 * k;
  float cx = (r.x0 + r.x1) / 2;
  float cy = (r.y0 + r.y1) / 2;
  bool clipped = h->turn == 0;
  civue_draw_list *d = &h->c->list;

  if (!h->avatar.texture && h->guest) {
    h->avatar = canvas_image_of(h->c, h->guest, h->guest_size, h->guest_size);
  }

  if (clipped) {
    civue_dl_push_round(d, r, (float[4]){radius, radius, radius, radius});
    civue_dl_push_clip(d, r);
  }

  hud_image(
    h, &h->avatar,
    (civue_rect){cx - side / 2, cy - side / 2, cx + side / 2, cy + side / 2},
    CANVAS_WHITE, false);

  if (clipped) {
    civue_dl_pop_clip(d);
    civue_dl_pop_round(d);
  }
}

// lazer's PlayerFlag, its unknown one when the country is, or flags are
// hidden.
static void flag(hud *h, const hud_frame *f, const placed *at) {
  const char *code = f->flagless || !h->country[0] ? "__" : h->country;
  float w = at->width > 0 ? at->width : 40;
  float tall = at->height > 0 ? at->height : 40 / 1.4f;

  if (strcmp(h->flag_of, code) != 0) {
    char name[64];

    canvas_image_free(h->c, &h->flag);
    snprintf(name, sizeof name, "Textures/Flags/%s.png", code);
    h->flag = canvas_image_built(h->c, name);

    if (!h->flag.texture) {
      h->flag = canvas_image_built(h->c, "Textures/Flags/__.png");
    }

    snprintf(h->flag_of, sizeof h->flag_of, "%s", code);
  }

  spot s = hud_put(f, at, w, tall, 0, 0, 0, 0);

  hud_image(h, &h->flag, hud_rect(s, 0, 0, w, tall), CANVAS_WHITE, false);
}

void texts_draw(hud *h, const hud_frame *f, const placed *at) {
  switch (at->kind) {
    case PIECE_TEXT:
      written(h, f, at, at->set.text);
      break;

    case PIECE_BEATMAP_TEXT:
      beatmap_text(h, f, at);
      break;

    case PIECE_PLAYER_NAME:
      written(h, f, at, h->player);
      break;

    case PIECE_BIG_BLACK_BOX:
      black_box(h, f, at);
      break;

    case PIECE_SPRITE:
      sprite(h, f, at);
      break;

    case PIECE_MODS:
      mods(h, f, at);
      break;

    case PIECE_AVATAR:
      avatar(h, f, at);
      break;

    case PIECE_FLAG:
      flag(h, f, at);
      break;

    // lazer's PlayerTeamFlag shows the team of who plays, which only the
    // internet knows.
    default:
      break;
  }
}

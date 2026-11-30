#include "player.h"

#include "scroll.h"
#include "tween.h"

#include <math.h>
#include <stdcountof.h>
#include <stdlib.h>
#include <string.h>

// sizes are in the units of lazer, as it lays its player out.
static constexpr float WIDTH = 400;
static constexpr float HEIGHT = 130;
static constexpr float MARGIN = 10;
// the dark part its buttons are on, at the bottom.
static constexpr float SHELF = 55;
// how high the bar of the song is under the pointer, half as much without.
static constexpr float BAR = 10;
static constexpr float CORNER = 5;
// the most the list of the songs is high, and how high one of them is.
static constexpr float LIST = 510;
static constexpr float ROW = 20;
// where the buttons are, from the top.
static constexpr float BUTTONS = HEIGHT - BAR - (SHELF - BAR) / 2;
// the side of a button, and of the picture on it.
static constexpr float BUTTON = 30;
static constexpr float ICON = 18;
// the room left on each side of what is written.
static constexpr float PADDING = 15;
// units a second a name too long goes by at, and what is left between its
// end and its start coming again.
static constexpr float PACE = 50;
static constexpr float GAP = 15;

static constexpr double POP = 500;
static constexpr double UNFOLD = 600;
// milliseconds between two moves of a song that is dragged along.
static constexpr double SEEK_EVERY = 40;

static constexpr uint32_t YELLOW = 0xffcc22;
static constexpr uint32_t YELLOW_DARK = 0xeeaa00;
static constexpr uint32_t YELLOW_DARKER = 0xcc6600;
static constexpr uint32_t GRAY3 = 0x333333;
static constexpr uint32_t GRAY9 = 0x999999;

enum {
  BTN_SHUFFLE,
  BTN_PREVIOUS,
  BTN_PLAY,
  BTN_NEXT,
  BTN_LIST,
  BTN_COUNT,
};

// what the pointer is on, a button or one of these.
enum {
  ON_NOTHING = -1,
  ON_BODY = BTN_COUNT,
  ON_BAR,
  ON_LIST,
};

// where each button is from the left, and how large against the others.
static const float PLACES[BTN_COUNT] = {SHELF / 2, 159, 200, 241,
                                        WIDTH - SHELF / 2};
static const float SIZES[BTN_COUNT] = {1, 1, 1.4f, 1, 1};

typedef struct {
  // the light under the pointer, how small a press makes it, the light a
  // click leaves, and how yellow its picture is.
  tween hover, press, flash, tint;
} control;

struct player {
  canvas *c;
  player_state now;
  canvas_spare *fallback;

  bool open;
  tween alpha, scale;
  aoku_vec2 pointer;
  int32_t over, pressed;
  control controls[BTN_COUNT];

  // how far it is pulled from where it sits, in pixels: by the pointer
  // while `pulling` from `grabbed`, on its way back after.
  bool pulling;
  aoku_vec2 grabbed, pull;
  tween back_x, back_y;

  // the bar of the song: how high it is, and where the pointer drags the
  // song to. `sought` is where it was last sent, at `sought_at`.
  tween bar;
  bool on_bar, seeking, sent;
  double seek, sought, sought_at;

  // when the song came, and from which side its picture does.
  double named;
  int32_t way;

  // the list of the songs: how much of it is unfolded and there, how far
  // down it is and is going, and the song under the pointer.
  bool listed;
  tween unfold, list_alpha;
  float scroll, scroll_to;
  scroll_motion motion;
  int32_t row, row_pressed;
  double row_since;
  // a press on it drags it along once it moved far enough.
  float row_grabbed, scroll_grabbed;
  bool row_dragged;

  double drawn;
  canvas_image light_hover, light_flash;
  player_request asked[8];
  uint32_t nasked;
  uint32_t sounds;
};

/* ========================================================================== */
/* where things are.                                                          */
/* ========================================================================== */

typedef struct {
  // pixels to a unit as it is laid out, how many times as large it is
  // shown, and both together.
  float base, scale, unit;
  // its top left.
  aoku_vec2 at;
  // how high the list is, and the most it may be.
  float list, room;
  float alpha;
} frame;

static aoku_vec2 pulled(const player *p, double time) {
  if (p->pulling) {
    return p->pull;
  }

  return (aoku_vec2){tween_at(&p->back_x, time), tween_at(&p->back_y, time)};
}

static frame lay(const player *p, const player_place *at, double time) {
  frame f = {.base = at->unit, .scale = tween_at(&p->scale, time)};
  aoku_vec2 pull = pulled(p, time);

  f.unit = f.base * f.scale;
  f.alpha = tween_at(&p->alpha, time);
  f.room =
    clampf((at->bottom - at->top) / at->unit - MARGIN * 3 - HEIGHT, 0, LIST);
  f.list = f.room * tween_at(&p->unfold, time);

  // it grows and shrinks about its middle.
  float high = HEIGHT + f.list + (p->listed ? MARGIN : 0);

  f.at.x = at->right - (MARGIN + WIDTH) * f.base + pull.x +
           WIDTH / 2 * f.base * (1 - f.scale);
  f.at.y =
    at->top + MARGIN * f.base + pull.y + high / 2 * f.base * (1 - f.scale);
  return f;
}

static aoku_vec2 spot(const frame *f, float x, float y) {
  return (aoku_vec2){f->at.x + x * f->unit, f->at.y + y * f->unit};
}

static civue_rect box(const frame *f, float x0, float y0, float x1, float y1) {
  return (civue_rect){f->at.x + x0 * f->unit, f->at.y + y0 * f->unit,
                      f->at.x + x1 * f->unit, f->at.y + y1 * f->unit};
}

static bool enabled(const player *p, int32_t button) {
  switch (button) {
    case BTN_PREVIOUS:
    case BTN_NEXT:
    case BTN_LIST:
      return p->now.nsongs > 0;

    default:
      return true;
  }
}

// how far the list can go down.
static float extent(const player *p, const frame *f) {
  return fmaxf((float)p->now.nsongs * ROW - (f->list - MARGIN * 2), 0);
}

// what of it `at` is on.
static int32_t where(const player *p, const frame *f, aoku_vec2 at,
                     double time) {
  float x = (at.x - f->at.x) / f->unit;
  float y = (at.y - f->at.y) / f->unit;

  if (!p->open || x < 0 || x >= WIDTH || y < 0) {
    return ON_NOTHING;
  }

  if (y >= HEIGHT) {
    float top = HEIGHT + MARGIN;

    return p->listed && y >= top && y < top + f->list ? ON_LIST : ON_NOTHING;
  }

  if (y >= HEIGHT - tween_at(&p->bar, time)) {
    return ON_BAR;
  }

  for (int32_t i = 0; i < BTN_COUNT; i++) {
    float half = BUTTON * SIZES[i] / 2;

    if (enabled(p, i) && fabsf(x - PLACES[i]) <= half &&
        fabsf(y - BUTTONS) <= half) {
      return i;
    }
  }

  return ON_BODY;
}

// the song of the list the pointer is on, under 0 for none.
static int32_t row_at(const player *p, const frame *f) {
  float x = (p->pointer.x - f->at.x) / f->unit;
  float y = (p->pointer.y - f->at.y) / f->unit - HEIGHT - MARGIN;

  if (x >= WIDTH - MARGIN || y < MARGIN || y >= f->list - MARGIN) {
    return -1;
  }

  int32_t row = (int32_t)floorf((y - MARGIN + p->scroll) / ROW);

  return row >= 0 && row < (int32_t)p->now.nsongs ? row : -1;
}

/* ========================================================================== */
/* what the player does.                                                      */
/* ========================================================================== */

static void ask(player *p, player_request request) {
  if (p->nasked < countof(p->asked)) {
    p->asked[p->nasked++] = request;
  }
}

static void tint(player *p, int32_t button, bool on, double time) {
  tween_to(&p->controls[button].tint, time, on ? 1 : 0, 0, 200, EASE_OUT_QUINT);
}

static void unfold(player *p, bool listed, double time) {
  p->listed = listed;
  tween_to(&p->unfold, time, listed ? 1 : 0, 0, UNFOLD, EASE_OUT_QUINT);
  tween_to(&p->list_alpha, time, listed ? 1 : 0, 0, UNFOLD,
           listed ? EASE_OUT_QUINT : EASE_NONE);
  tint(p, BTN_LIST, listed, time);
}

static void hover(player *p, const frame *f, double time) {
  int32_t over = where(p, f, p->pointer, time);
  // a button held or a song dragged keeps the pointer.
  bool free = p->pressed == ON_NOTHING;
  bool on_bar = p->seeking || (free && over == ON_BAR);
  int32_t row = free && over == ON_LIST ? row_at(p, f) : -1;

  if (!free) {
    over = p->pressed;
  }

  if (over != p->over) {
    if (p->over >= 0 && p->over < BTN_COUNT) {
      tween_to(&p->controls[p->over].hover, time, 0, 0, 500, EASE_OUT_QUINT);
    }

    if (over >= 0 && over < BTN_COUNT) {
      tween_to(&p->controls[over].hover, time, 1, 0, 500, EASE_OUT_QUINT);
      p->sounds |= PLAYER_SOUND_HOVER;
    }

    p->over = over;
  }

  if (on_bar != p->on_bar) {
    p->on_bar = on_bar;
    tween_to(&p->bar, time, on_bar ? BAR : BAR / 2, 0, 500, EASE_OUT_QUINT);
  }

  if (row != p->row) {
    p->row = row;
    p->row_since = time;
  }
}

// lazer's rubber band: it follows the pointer less the further it is
// pulled.
static void pull(player *p, const frame *f) {
  float dx = (p->pointer.x - p->grabbed.x) / f->base;
  float dy = (p->pointer.y - p->grabbed.y) / f->base;
  float far = hypotf(dx, dy);
  float kept = far > 0 ? powf(far, 0.7f) / far : 0;

  p->pulling = true;
  p->pull = (aoku_vec2){dx * kept * f->base, dy * kept * f->base};
}

static void release(player *p, double time) {
  if (!p->pulling) {
    return;
  }

  p->pulling = false;
  tween_set(&p->back_x, p->pull.x);
  tween_set(&p->back_y, p->pull.y);
  tween_to(&p->back_x, time, 0, 0, 800, EASE_OUT_ELASTIC);
  tween_to(&p->back_y, time, 0, 0, 800, EASE_OUT_ELASTIC);
}

// the song follows the pointer along its bar, not at every move of it
// while it plays. it is sent where the pointer let go of it.
static void seek(player *p, const frame *f, double time, bool last) {
  float along = clampf((p->pointer.x - f->at.x) / (WIDTH * f->unit), 0, 1);

  p->seek = along * p->now.length;

  if (last) {
    if (!p->sent || p->seek != p->sought) {
      ask(p, (player_request){.ask = PLAYER_SEEK, .at = p->seek});
    }

    p->seeking = false;
    p->sent = false;
    return;
  }

  if (!p->now.running || !p->sent || time - p->sought_at > SEEK_EVERY) {
    ask(p, (player_request){.ask = PLAYER_SEEK, .at = p->seek});
    p->sent = true;
    p->sought = p->seek;
    p->sought_at = time;
  }
}

static void click(player *p, int32_t button, double time) {
  control *k = &p->controls[button];

  tween_set(&k->flash, 1);
  tween_to(&k->flash, time, 0, 0, 800, EASE_OUT_QUINT);
  p->sounds |= PLAYER_SOUND_SELECT;

  switch (button) {
    case BTN_SHUFFLE:
      ask(p, (player_request){.ask = PLAYER_SHUFFLE});
      break;

    case BTN_PREVIOUS:
      ask(p, (player_request){.ask = PLAYER_PREVIOUS});
      break;

    case BTN_PLAY:
      ask(p, (player_request){.ask = PLAYER_TOGGLE});
      break;

    case BTN_NEXT:
      ask(p, (player_request){.ask = PLAYER_NEXT});
      break;

    case BTN_LIST:
      unfold(p, !p->listed, time);
      break;

    default:
      break;
  }
}

// what was held is let go of, without anything coming of it.
static void forget(player *p, double time) {
  if (p->pressed >= 0 && p->pressed < BTN_COUNT) {
    tween_to(&p->controls[p->pressed].press, time, 1, 0, 1000,
             EASE_OUT_ELASTIC);
  }

  if (p->over >= 0 && p->over < BTN_COUNT) {
    tween_to(&p->controls[p->over].hover, time, 0, 0, 500, EASE_OUT_QUINT);
  }

  if (p->on_bar) {
    tween_to(&p->bar, time, BAR / 2, 0, 500, EASE_OUT_QUINT);
  }

  release(p, time);
  p->pressed = ON_NOTHING;
  p->over = ON_NOTHING;
  p->on_bar = false;
  p->seeking = false;
  p->sent = false;
  p->row = -1;
  p->row_pressed = -1;
}

bool player_event(player *p, const cirface_event *e, const player_place *at,
                  double time) {
  frame f = lay(p, at, time);

  switch (e->kind) {
    case CIRFACE_EVENT_POINTER:
      p->pointer = (aoku_vec2){e->x, e->y};

      if (!p->open) {
        return false;
      }

      if (p->pressed == ON_BODY) {
        pull(p, &f);
      }

      if (p->seeking) {
        seek(p, &f, time, false);
      }

      if (p->pressed == ON_LIST) {
        float moved = (p->pointer.y - p->row_grabbed) / f.unit;

        p->row_dragged = p->row_dragged || fabsf(moved) > 5;

        scroll_follow(&p->motion, p->pointer.y / f.unit, time);

        if (p->row_dragged) {
          p->scroll = p->scroll_to = scroll_dragged(
            &p->motion, p->scroll_grabbed - moved, extent(p, &f));
        }
      }

      hover(p, &f, time);
      return true;

    case CIRFACE_EVENT_BUTTON_DOWN: {
      if (e->button != 0 || !p->open) {
        return false;
      }

      int32_t on = where(p, &f, p->pointer, time);

      if (on == ON_NOTHING) {
        return false;
      }

      p->pressed = on;

      if (on < BTN_COUNT) {
        tween_to(&p->controls[on].press, time, 0.75f, 0, 2000, EASE_OUT_QUINT);
      }
      else if (on == ON_BAR) {
        p->seeking = true;
        seek(p, &f, time, false);
      }
      else if (on == ON_BODY) {
        p->grabbed = p->pointer;
      }
      else {
        p->row_pressed = row_at(p, &f);
        p->row_grabbed = p->pointer.y;
        p->scroll_grabbed = p->scroll;
        p->row_dragged = false;
        scroll_grab(&p->motion, p->scroll, &p->scroll_to, p->pointer.y / f.unit,
                    time);
      }

      hover(p, &f, time);
      return true;
    }

    case CIRFACE_EVENT_BUTTON_UP: {
      int32_t pressed = p->pressed;

      if (e->button != 0 || pressed == ON_NOTHING) {
        return false;
      }

      p->pressed = ON_NOTHING;

      if (pressed == ON_LIST && p->row_dragged) {
        scroll_fling(&p->motion, p->scroll, &p->scroll_to, extent(p, &f), time);
      }

      if (pressed < BTN_COUNT) {
        tween_to(&p->controls[pressed].press, time, 1, 0, 1000,
                 EASE_OUT_ELASTIC);

        // a click is a press and a release over the same button.
        if (where(p, &f, p->pointer, time) == pressed) {
          click(p, pressed, time);
        }
      }
      else if (pressed == ON_BAR) {
        seek(p, &f, time, true);
      }
      else if (pressed == ON_BODY) {
        release(p, time);
      }
      else if (!p->row_dragged && p->row_pressed >= 0 &&
               row_at(p, &f) == p->row_pressed) {
        ask(p, (player_request){.ask = PLAYER_PICK,
                                .pick = (uint32_t)p->row_pressed});
      }

      p->row_pressed = -1;
      hover(p, &f, time);
      return true;
    }

    case CIRFACE_EVENT_SCROLL: {
      // only what is under the pointer takes the wheel.
      int32_t on = p->open ? where(p, &f, p->pointer, time) : ON_NOTHING;

      if (on == ON_LIST) {
        scroll_wheel(&p->motion, &p->scroll_to, extent(p, &f),
                     scroll_lines(p->c, e->dy), e->precise);
      }

      return on != ON_NOTHING;
    }

    default:
      return false;
  }
}

/* ========================================================================== */
/* drawing.                                                                   */
/* ========================================================================== */

static civue_color mix(uint32_t from, uint32_t to, float t, float alpha) {
  civue_color a = rgb(from, alpha);
  civue_color b = rgb(to, alpha);

  return (civue_color){lerp(a.r, b.r, t), lerp(a.g, b.g, t), lerp(a.b, b.b, t),
                       alpha};
}

// an image covering the picture of the song, `aside` units to the right of
// it.
static void picture(player *p, const frame *f, const canvas_image *image,
                    float aside) {
  civue_rect r = box(f, aside, 0, aside + WIDTH, HEIGHT);

  if (!image || !image->texture) {
    image = canvas_spare_image(p->c, p->fallback);
  }

  if (!image || !image->texture) {
    civue_dl_fill(&p->c->list, r, 0, rgb(0x222222, f->alpha));
    return;
  }

  float w = (float)image->width;
  float h = (float)image->height;
  float scale = fmaxf(WIDTH / w, HEIGHT / h);
  // the part of it seen, around its middle.
  float u = WIDTH / (w * scale) / 2;
  float v = HEIGHT / (h * scale) / 2;

  civue_dl_image(&p->c->list, image->texture, r,
                 (float[4]){0.5f - u, 0.5f - v, 0.5f + u, 0.5f + v}, f->alpha,
                 0, false);
}

// the picture of the song, darkened, and darker under its buttons. the one
// of another song pushes it out from the side that song is on.
static void draw_back(player *p, const frame *f, double time) {
  civue_draw_list *d = &p->c->list;
  canvas *c = p->c;
  float slide = p->way ? eased(EASE_OUT_CUBIC,
                               clampf((float)((time - p->named) / 500), 0, 1))
                       : 1;

  if (slide < 1) {
    picture(p, f, &c->previous, -(float)p->way * WIDTH * slide);
    picture(p, f, &c->backdrop, (float)p->way * WIDTH * (1 - slide));
  }
  else {
    picture(p, f, &c->backdrop, 0);
  }

  // lazer shows 150 of the 255 of its light.
  civue_dl_fill(d, box(f, 0, 0, WIDTH, HEIGHT), 0,
                rgb(0x000000, (1 - 150.0f / 255) * f->alpha));
  civue_dl_fill(d, box(f, 0, HEIGHT - SHELF, WIDTH, HEIGHT), 0,
                rgb(0x000000, 0.5f * f->alpha));
}

// how far left a name too long for its room has gone, `since` it started.
// it waits `wait`, goes by once, and starts over.
static float gone(float wide, double since, double wait) {
  double span = wide + GAP;
  double turn = wait + span * 1000 / PACE;
  double into = fmod(fmax(since, 0), turn);

  return into < wait ? 0 : (float)((into - wait) * PACE / 1000);
}

// a name in the middle of the player, going by when it is too long.
static void draw_name(player *p, const frame *f, const char *text, float y,
                      float size, float weight, double time) {
  canvas *c = p->c;
  float room = WIDTH - PADDING * 2;
  float wide = canvas_measure(c, text, size * f->base, weight) / f->base;
  civue_color color = fade(CANVAS_WHITE, f->alpha);

  if (wide <= room) {
    canvas_label_scaled(c, text, spot(f, WIDTH / 2, y), size * f->base,
                        f->scale, weight, color, 0.5f);
    return;
  }

  float x = PADDING - gone(wide, time - p->named, 1000);

  civue_dl_push_clip(&c->list, box(f, PADDING, 0, WIDTH - PADDING, HEIGHT));
  canvas_label_scaled(c, text, spot(f, x, y), size * f->base, f->scale, weight,
                      color, 0);
  canvas_label_scaled(c, text, spot(f, x + wide + GAP, y), size * f->base,
                      f->scale, weight, color, 0);
  civue_dl_pop_clip(&c->list);
}

static void draw_button(player *p, const frame *f, int32_t i, double time) {
  static const canvas_icon_kind ICONS[BTN_COUNT] = {
    ICON_SHUFFLE, ICON_PREVIOUS, ICON_PLAY_ROUND, ICON_NEXT, ICON_LINES};
  civue_draw_list *d = &p->c->list;
  const control *k = &p->controls[i];
  aoku_vec2 at = spot(f, PLACES[i], BUTTONS);
  float press = tween_at(&k->press, time);
  float hover = tween_at(&k->hover, time);
  float flash = tween_at(&k->flash, time);
  float half = BUTTON * SIZES[i] / 2 * press * f->unit;
  // one that does nothing is grayed, as lazer's.
  float lit = enabled(p, i) ? 1 : 0.6f;
  civue_rect r = {at.x - half, at.y - half, at.x + half, at.y + half};
  float corner = 10 * SIZES[i] * press * f->unit;
  canvas_icon_kind icon = ICONS[i];

  // the light under the pointer, which a click makes brighter a moment.
  if (hover > 0 && p->light_hover.texture) {
    civue_dl_image(d, p->light_hover.texture, r, CANVAS_LIGHT_FLAT,
                   0.6f * (1 - flash) * hover * f->alpha, corner, false);
  }

  if (hover > 0 && flash > 0 && p->light_flash.texture) {
    civue_dl_image(d, p->light_flash.texture, r, CANVAS_LIGHT_FLAT,
                   flash * hover * f->alpha, corner, false);
  }

  if (i == BTN_PLAY && p->now.running) {
    icon = ICON_PAUSE_ROUND;
  }

  canvas_icon_scaled(
    p->c, icon, at, ICON * SIZES[i] * SIZES[i] * f->base, f->scale * press,
    darken(mix(0xffffff, YELLOW, tween_at(&k->tint, time), f->alpha), lit));
}

// how far the song is, along the bottom.
static void draw_bar(player *p, const frame *f, double time) {
  civue_draw_list *d = &p->c->list;
  float high = tween_at(&p->bar, time);
  double at = p->seeking ? p->seek : p->now.position;
  float along =
    p->now.length > 0 ? clampf((float)(at / p->now.length), 0, 1) : 0;

  civue_dl_fill(d, box(f, 0, HEIGHT - high, WIDTH, HEIGHT), 0,
                rgb(YELLOW_DARKER, 0.5f * f->alpha));
  civue_dl_fill(d, box(f, 0, HEIGHT - high, WIDTH * along, HEIGHT), 0,
                rgb(YELLOW, f->alpha));
}

// a song of the list: its name, then who it is by, smaller and grayer.
// under the pointer, one too long goes by.
static void draw_row(player *p, const frame *f, uint32_t row, float y,
                     float alpha, double time) {
  canvas *c = p->c;
  const player_song *s = &p->now.songs[row];
  const char *title = s->title && s->title[0] ? s->title : "unnamed beatmap";
  const char *artist = s->artist ? s->artist : "";
  bool chosen = row == p->now.current;
  float room = WIDTH - MARGIN - PADDING * 2;
  float gap = canvas_measure(c, "  ", 16 * f->base, 400) / f->base;
  float named = canvas_measure(c, title, 16 * f->base, 400) / f->base;
  float wide =
    named + gap + canvas_measure(c, artist, 14 * f->base, 700) / f->base;
  civue_color white = rgb(chosen ? YELLOW : 0xffffff, alpha);
  civue_color gray = rgb(chosen ? 0x997a14 : GRAY9, alpha);
  bool goes = wide > room && (int32_t)row == p->row;
  float x = PADDING - (goes ? gone(wide, time - p->row_since, 0) : 0);

  for (uint32_t k = 0; k < (goes ? 2u : 1u); k++) {
    canvas_label_scaled(c, title, spot(f, x, y), 16 * f->base, f->scale, 400,
                        white, 0);
    canvas_label_scaled(c, artist, spot(f, x + named + gap, y), 14 * f->base,
                        f->scale, 700, gray, 0);
    x += wide + GAP;
  }
}

// lazer's PlaylistOverlay: every song there is, under the player.
static void draw_list(player *p, const frame *f, double time) {
  civue_draw_list *d = &p->c->list;
  float alpha = tween_at(&p->list_alpha, time) * f->alpha;
  float top = HEIGHT + MARGIN;
  float most = extent(p, f);

  float elapsed = clampf((float)(time - p->drawn), 0, 100);

  scroll_step(&p->motion, &p->scroll, &p->scroll_to, most,
              p->pressed == ON_LIST && p->row_dragged, elapsed);

  if (alpha <= 0 || f->list < 1) {
    return;
  }

  civue_rect r = box(f, 0, top, WIDTH, top + f->list);

  civue_dl_shadow(d, r, CORNER * f->unit, 2.5f * f->unit,
                  rgb(0x000000, 40.0f / 255 * alpha));
  civue_dl_fill(d, r, CORNER * f->unit, rgb(GRAY3, alpha));

  float seen = f->list - MARGIN * 2;

  if (seen <= 0) {
    return;
  }

  civue_dl_push_clip(d, box(f, PADDING, top + MARGIN, WIDTH - MARGIN - PADDING,
                            top + f->list - MARGIN));

  uint32_t first = (uint32_t)(fmaxf(p->scroll, 0) / ROW);

  for (uint32_t row = first; row < p->now.nsongs; row++) {
    float y = (float)row * ROW - p->scroll;

    if (y >= seen) {
      break;
    }

    draw_row(p, f, row, top + MARGIN + y + ROW / 2, alpha, time);
  }

  civue_dl_pop_clip(d);

  // how far down it is, on its right.
  if (most > 0) {
    float all = (float)p->now.nsongs * ROW;
    float thumb = fmaxf(seen * seen / all, fminf(30, seen));
    float y = top + MARGIN + (seen - thumb) * clampf(p->scroll / most, 0, 1);

    civue_dl_fill(d, box(f, WIDTH - 23, y, WIDTH - 13, y + thumb),
                  CORNER * f->unit, rgb(0xbbbbbb, alpha));
  }
}

void player_draw(player *p, const player_place *at, double time) {
  civue_draw_list *d = &p->c->list;
  frame f = lay(p, at, time);

  // what moved under a still pointer is hovered too.
  if (p->open) {
    hover(p, &f, time);
  }

  if (f.alpha <= 0) {
    p->drawn = time;
    return;
  }

  civue_rect r = box(&f, 0, 0, WIDTH, HEIGHT);
  float corner = CORNER * f.unit;
  float corners[4] = {corner, corner, corner, corner};
  const char *nothing = "Nothing to play";

  draw_list(p, &f, time);
  civue_dl_shadow(d, r, corner, 2.5f * f.unit,
                  rgb(0x000000, 40.0f / 255 * f.alpha));
  civue_dl_push_clip(d, r);
  civue_dl_push_round(d, r, corners);
  draw_back(p, &f, time);
  draw_bar(p, &f, time);
  civue_dl_pop_round(d);

  // a name is written in a line as high as its size: the first ends 40
  // under the top, the second starts 45 under it.
  draw_name(p, &f, p->now.title ? p->now.title : nothing, 40 - 12.5f, 25, 400,
            time);
  draw_name(p, &f, p->now.artist ? p->now.artist : nothing, 45 + 7.5f, 15, 700,
            time);

  for (int32_t i = 0; i < BTN_COUNT; i++) {
    draw_button(p, &f, i, time);
  }

  civue_dl_pop_clip(d);
  p->drawn = time;
}

/* ========================================================================== */
/* the player.                                                                */
/* ========================================================================== */

void player_set(player *p, const player_state *s) {
  p->now = *s;

  // told once a frame: the tint heads for what it is, from where it is.
  if (p->controls[BTN_SHUFFLE].tint.to != (s->shuffle ? 1 : 0)) {
    tint(p, BTN_SHUFFLE, s->shuffle, p->drawn);
  }
}

void player_fallback(player *p, canvas_spare *image) {
  p->fallback = image;
}

void player_changed(player *p, double time, int32_t way) {
  p->named = time;
  p->way = way;
}

bool player_settled(const player *p, double time) {
  return !p->way || time - p->named >= 500;
}

void player_show(player *p, bool open, double time) {
  if (open == p->open) {
    return;
  }

  p->open = open;
  tween_to(&p->alpha, time, open ? 1 : 0, 0, POP, EASE_OUT_QUINT);
  tween_to(&p->scale, time, open ? 1 : 0.9f, 0, POP,
           open ? EASE_OUT_ELASTIC_HALF : EASE_OUT_QUINT);

  if (!open) {
    forget(p, time);
  }
}

bool player_shown(const player *p) {
  return p->open;
}

float player_presence(const player *p, double time) {
  return tween_at(&p->alpha, time);
}

bool player_over(const player *p, const player_place *at, double time) {
  frame f = lay(p, at, time);

  return where(p, &f, p->pointer, time) != ON_NOTHING;
}

bool player_asked(player *p, player_request *out) {
  if (!p->nasked) {
    return false;
  }

  *out = p->asked[0];
  p->nasked--;
  memmove(p->asked, p->asked + 1, p->nasked * sizeof *p->asked);
  return true;
}

uint32_t player_sounds(player *p) {
  uint32_t sounds = p->sounds;

  p->sounds = 0;
  return sounds;
}

player *player_new(canvas *c) {
  player *p = calloc(1, sizeof *p);

  if (!p) {
    return nullptr;
  }

  p->c = c;
  p->pointer = (aoku_vec2){-1000, -1000};
  p->over = ON_NOTHING;
  p->pressed = ON_NOTHING;
  p->row = -1;
  p->row_pressed = -1;
  p->named = 0;
  p->drawn = 0;
  p->light_hover = canvas_light(c, YELLOW_DARK);
  p->light_flash = canvas_light(c, YELLOW);
  tween_set(&p->scale, 0.9f);
  tween_set(&p->bar, BAR / 2);

  for (uint32_t i = 0; i < BTN_COUNT; i++) {
    tween_set(&p->controls[i].press, 1);
  }

  return p;
}

void player_free(player *p) {
  if (!p) {
    return;
  }

  canvas_image_free(p->c, &p->light_hover);
  canvas_image_free(p->c, &p->light_flash);
  free(p);
}

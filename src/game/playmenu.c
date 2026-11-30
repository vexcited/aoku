#include "playmenu.h"

#include "dialogbutton.h"
#include "shapes.h"
#include "tween.h"

#include <math.h>
#include <stdcountof.h>
#include <stdio.h>
#include <stdlib.h>

// sizes are in the units of lazer, as its GameplayMenuOverlay lays itself
// out.
static constexpr double TRANSITION = 200;
static constexpr float BACKGROUND_ALPHA = 0.75f;
static constexpr float BUTTON_HEIGHT = 80;
static constexpr float BUTTON_SPACING = 2;
static constexpr float PADDING = 50;
static constexpr float BUTTON_SIZE = 28;
static constexpr float HEADER_SIZE = 48;
static constexpr float HEADER_SPACING = 5;
static constexpr float INFO_SIZE = 18;
static constexpr uint32_t BUTTONS = 3;
// lazer's SAMPLE_DEBOUNCE_TIME.
static constexpr double DEBOUNCE = 20;
// the footer of the FailOverlay, and its SaveFailedScoreButton.
static constexpr float FOOTER = 50;
static constexpr float SAVE_WIDTH = 300;
static constexpr float SAVE_HEIGHT = 30;
static constexpr float SAVE_CORNER = 10;
static constexpr float SAVE_ICON = 13;
static constexpr float SAVE_MOVE = 8;
// lazer's ResumeOverlay, its text, and the hitbox of its OsuCursor.
static constexpr double RESUME_FADE = 500;
static constexpr float RESUME_SIZE = 30;
static constexpr float RESUME_SPACING = 5;
static constexpr float CURSOR_BOX = 28;

static constexpr uint32_t YELLOW = 0xffcc22;
static constexpr uint32_t GREEN = 0x88b300;
static constexpr uint32_t YELLOW_DARK = 0xeeaa00;
static constexpr uint32_t RED = 0xaa1b27;
static constexpr uint32_t FOOTER_COLOUR = 0x333333;
static constexpr uint32_t GRAY4 = 0x444444;
static constexpr uint32_t GRAY9 = 0x999999;
static constexpr uint32_t ORANGE = 0xffa500;
static constexpr civue_color WHITE = CANVAS_WHITE;

const char *const PLAY_MENU_SAMPLES[PLAY_MENU_SOUND_COUNT] = {
  "UI/button-hover",
  "UI/button-select",
};

typedef struct {
  const char *text;
  uint32_t colour;
  play_menu_ask ask;
} button_kind;

static const button_kind PAUSE_BUTTONS[] = {
  {"Continue", GREEN, PLAY_MENU_CONTINUE},
  {"Retry", YELLOW_DARK, PLAY_MENU_RETRY},
  {"Quit", RED, PLAY_MENU_QUIT},
};

static const button_kind FAIL_BUTTONS[] = {
  {"Retry", YELLOW_DARK, PLAY_MENU_RETRY},
  {"Quit", RED, PLAY_MENU_QUIT},
};

struct play_menu {
  canvas *c;
  play_menu_kind kind;
  bool visible;
  tween alpha;
  play_menu_info info;
  const button_kind *kinds;
  uint32_t nbuttons;
  dialogbutton looks[BUTTONS];
  dialogbutton_glow glow;
  uint64_t seed;
  // the button selected, the one under the pointer, and the one the mouse
  // went down on, -1 for none.
  int32_t selected, hovered, pressed;
  // the buttons of the mouse held, a bit each.
  uint32_t held;
  aoku_vec2 pointer;
  bool pointed;
  double hovered_at;
  uint32_t sounds;
  play_menu_ask asked;

  // lazer's pause loop: how loud it heads for, when it stops, and how many
  // times it started.
  bool focused;
  tween loop;
  double loop_stop;
  uint32_t round;
  // lazer's MenuCursorContainer shown over the overlay.
  tween pointer_alpha, pointer_scale;

  // the SaveFailedScoreButton: its state, the colour of its background
  // going from one to the other, how dim it is while it cannot be pressed,
  // the light of the pointer over it and of a click, how far it is pressed,
  // and where its icons are.
  play_menu_save save;
  civue_color back_from, back_to;
  double back_at;
  tween dim, light, squeeze, icon_x, check;
  double flash_at;
  bool save_hovered, save_pressed;
  // lazer's exportWhenReady: the replay goes out once the play is kept.
  bool export_wanted;

  // the OsuResumeOverlay: how much of it shows, its orange cursor in units
  // of the playfield, how big it is made and how big it grows, and how
  // orange it is.
  bool resuming, appear;
  tween resume_alpha, resume_scale, orange;
  aoku_vec2 resume_at;
  float resume_size;
  bool resume_hovered;
  // its local cursor: when it came, what a press grew of it and how many
  // buttons it saw held.
  double local_came;
  tween local_grown;
  uint32_t local_down;
};

/* ========================================================================== */
/* colours.                                                                   */
/* ========================================================================== */

static float to_linear(float c) {
  return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

static float to_srgb(float c) {
  return c <= 0.0031308f ? c * 12.92f : 1.055f * powf(c, 1 / 2.4f) - 0.055f;
}

// lazer mixes and multiplies colours in linear light.
static civue_color mix(civue_color a, civue_color b, float t) {
  return (civue_color){
    to_srgb(lerp(to_linear(a.r), to_linear(b.r), t)),
    to_srgb(lerp(to_linear(a.g), to_linear(b.g), t)),
    to_srgb(lerp(to_linear(a.b), to_linear(b.b), t)),
    lerp(a.a, b.a, t),
  };
}

static civue_color times(civue_color a, civue_color b) {
  return (civue_color){
    to_srgb(to_linear(a.r) * to_linear(b.r)),
    to_srgb(to_linear(a.g) * to_linear(b.g)),
    to_srgb(to_linear(a.b) * to_linear(b.b)),
    a.a * b.a,
  };
}

/* ========================================================================== */
/* the buttons.                                                               */
/* ========================================================================== */

static float next_random(play_menu *m) {
  m->seed ^= m->seed << 13;
  m->seed ^= m->seed >> 7;
  m->seed ^= m->seed << 17;
  return (float)(m->seed >> 40) / (float)(1 << 24);
}

// lazer's SelectionCycleFillFlowContainer selecting one, or none.
static void select_button(play_menu *m, int32_t which, double time) {
  if (m->selected == which) {
    return;
  }

  if (m->selected >= 0) {
    dialogbutton_select(&m->looks[m->selected], false, time);
  }

  m->selected = which;

  if (which >= 0) {
    dialogbutton_select(&m->looks[which], true, time);
  }
}

// the pointer comes over a button or leaves it. one that leaves takes the
// selection away with it.
static void hover(play_menu *m, int32_t on, double time) {
  if (on == m->hovered) {
    return;
  }

  if (m->hovered >= 0 && m->selected == m->hovered) {
    select_button(m, -1, time);
  }

  m->hovered = on;

  if (on >= 0 && !m->held && time - m->hovered_at >= DEBOUNCE) {
    m->sounds |= PLAY_MENU_SOUND_HOVER;
    m->hovered_at = time;
  }
}

// lazer's TriggerClick: the button flashes, its action is done and the
// overlay hides.
static void trigger(play_menu *m, uint32_t which, double time) {
  if (which >= m->nbuttons) {
    return;
  }

  dialogbutton_click(&m->looks[which], time);
  m->asked = m->kinds[which].ask;
  play_menu_hide(m, time);
}

/* ========================================================================== */
/* the save button.                                                           */
/* ========================================================================== */

static civue_color back_at(const play_menu *m, double time) {
  float t = clampf((float)((time - m->back_at) / 500), 0, 1);

  return mix(m->back_from, m->back_to, eased(EASE_IN_OUT_EXPO, t));
}

// lazer's DownloadButton following its state.
static void save_state(play_menu *m, play_menu_save state, double time) {
  static const uint32_t BACKS[] = {GRAY4, YELLOW, GREEN};

  m->back_from = back_at(m, time);
  m->back_to = rgb(BACKS[state], 1);
  m->back_at = time;

  if (state != PLAY_MENU_SAVING) {
    bool saved = state == PLAY_MENU_SAVED;

    tween_to(&m->icon_x, time, saved ? -SAVE_MOVE : 0, 0, 500,
             EASE_IN_OUT_EXPO);
    tween_to(&m->check, time, saved ? 1 : 0, 0, 500, EASE_IN_OUT_EXPO);
  }

  // what cannot be pressed is dimmed, as lazer's OsuAnimatedButton is.
  if ((state == PLAY_MENU_SAVING) != (m->save == PLAY_MENU_SAVING)) {
    tween_to(&m->dim, time, state == PLAY_MENU_SAVING ? 1 : 0, 0, 200,
             EASE_OUT_QUINT);
  }

  m->save = state;
}

static void save_hover(play_menu *m, bool on, double time) {
  if (m->save_hovered == on) {
    return;
  }

  m->save_hovered = on;
  tween_to(&m->light, time, on ? 1 : 0, 0, 500, EASE_OUT_QUINT);

  if (on && m->save != PLAY_MENU_SAVING && !m->held &&
      time - m->hovered_at >= DEBOUNCE) {
    m->sounds |= PLAY_MENU_SOUND_HOVER;
    m->hovered_at = time;
  }
}

// lazer's OsuAnimatedButton OnClick, then the action of the button.
static void save_click(play_menu *m, double time) {
  if (!m->save_hovered) {
    tween_set(&m->light, 1);
    tween_to(&m->light, time, 0, 0, 1600, EASE_NONE);
  }

  m->flash_at = time;

  // aoku has no replay to show once it is kept.
  if (m->save == PLAY_MENU_UNSAVED) {
    save_state(m, PLAY_MENU_SAVING, time);
    m->asked = PLAY_MENU_SAVE;
  }
}

/* ========================================================================== */
/* the layout.                                                                */
/* ========================================================================== */

typedef struct {
  float w, h, u;
  // what the buttons and the footer leave above them and under them.
  float share, buttons, footer;
} layout;

static layout lay(const play_menu *m, const play_menu_place *at) {
  layout l = {.w = (float)m->c->width, .h = (float)m->c->height, .u = at->unit};
  float n = (float)m->nbuttons;

  l.buttons = (n * BUTTON_HEIGHT + (n - 1) * BUTTON_SPACING) * l.u;
  l.footer = m->kind == PLAY_MENU_FAIL ? FOOTER * l.u : 0;
  l.share = (l.h - l.buttons - l.footer) / 2;
  return l;
}

static civue_rect button_rect(const layout *l, uint32_t i) {
  float y = l->share + (BUTTON_HEIGHT + BUTTON_SPACING) * (float)i * l->u;

  return (civue_rect){PADDING * l->u, y, l->w - PADDING * l->u,
                      y + BUTTON_HEIGHT * l->u};
}

static civue_rect save_rect(const layout *l) {
  float cx = l->w / 2, cy = l->h - FOOTER * l->u / 2;

  return (civue_rect){cx - SAVE_WIDTH * l->u / 2, cy - SAVE_HEIGHT * l->u / 2,
                      cx + SAVE_WIDTH * l->u / 2, cy + SAVE_HEIGHT * l->u / 2};
}

static bool inside(civue_rect r, aoku_vec2 p) {
  return p.x >= r.x0 && p.x < r.x1 && p.y >= r.y0 && p.y < r.y1;
}

static int32_t button_at(const play_menu *m, const layout *l, aoku_vec2 p) {
  for (uint32_t i = 0; i < m->nbuttons; i++) {
    if (inside(button_rect(l, i), p)) {
      return (int32_t)i;
    }
  }

  return -1;
}

static bool over_save(const play_menu *m, const layout *l, aoku_vec2 p,
                      double time) {
  if (m->kind != PLAY_MENU_FAIL) {
    return false;
  }

  civue_rect r = save_rect(l);
  float k = tween_at(&m->squeeze, time);
  float cx = (float)(r.x0 + r.x1) / 2, cy = (float)(r.y0 + r.y1) / 2;
  float hw = (float)(r.x1 - r.x0) / 2 * k, hh = (float)(r.y1 - r.y0) / 2 * k;

  return fabsf(p.x - cx) <= hw && fabsf(p.y - cy) <= hh;
}

// the orange cursor is under the pointer, its hitbox a square of the
// playfield that does not grow.
static bool over_cursor(const play_menu *m, const play_menu_place *at) {
  float half = CURSOR_BOX * at->k / 2;
  float x = at->x + m->resume_at.x * at->k;
  float y = at->y + m->resume_at.y * at->k;

  return m->pointed && fabsf(m->pointer.x - x) <= half &&
         fabsf(m->pointer.y - y) <= half;
}

static void resume_hover(play_menu *m, const play_menu_place *at, double time) {
  if (!m->resuming) {
    return;
  }

  bool on = over_cursor(m, at);

  // lazer's Appear: it comes four times as big, in the colour the pointer
  // over it wants.
  if (m->appear) {
    m->appear = false;
    m->resume_hovered = on;
    tween_set(&m->resume_scale, 4);
    tween_to(&m->resume_scale, time, 1, 0, 1000, EASE_OUT_QUINT);
    tween_to(&m->orange, time, on ? 0 : 1, 0, 400, EASE_OUT_QUINT);
    return;
  }

  if (on != m->resume_hovered) {
    m->resume_hovered = on;
    tween_to(&m->orange, time, on ? 0 : 1, 0, 400, EASE_OUT_QUINT);
  }
}

/* ========================================================================== */
/* the menu.                                                                  */
/* ========================================================================== */

play_menu *play_menu_new(canvas *c) {
  play_menu *m = calloc(1, sizeof *m);

  if (!m) {
    return nullptr;
  }

  m->c = c;
  m->seed = 0x2545f4914f6cdd1d;
  m->focused = true;
  play_menu_reset(m);
  return m;
}

void play_menu_free(play_menu *m) {
  free(m);
}

void play_menu_reset(play_menu *m) {
  m->visible = false;
  m->resuming = false;
  m->appear = false;
  m->selected = m->hovered = m->pressed = -1;
  m->held = 0;
  m->hovered_at = -INFINITY;
  m->sounds = 0;
  m->asked = PLAY_MENU_NONE;
  m->loop_stop = -INFINITY;
  m->save = PLAY_MENU_UNSAVED;
  m->back_from = m->back_to = rgb(GRAY4, 1);
  m->back_at = -INFINITY;
  m->flash_at = -INFINITY;
  m->save_hovered = m->save_pressed = false;
  m->export_wanted = false;
  m->resume_hovered = false;
  tween_set(&m->alpha, 0);
  tween_set(&m->loop, 0);
  tween_set(&m->pointer_alpha, 0);
  tween_set(&m->pointer_scale, 1);
  tween_set(&m->dim, 0);
  tween_set(&m->light, 0);
  tween_set(&m->squeeze, 1);
  tween_set(&m->icon_x, 0);
  tween_set(&m->check, 0);
  tween_set(&m->resume_alpha, 0);
  tween_set(&m->resume_scale, 1);
  tween_set(&m->orange, 0);
  tween_set(&m->local_grown, 1);
  m->local_down = 0;
}

void play_menu_show(play_menu *m, play_menu_kind kind,
                    const play_menu_info *info, double time) {
  if (m->visible && m->kind == kind) {
    return;
  }

  float u = fminf((float)m->c->width / 1024, (float)m->c->height / 768);
  float wide = u > 0 ? (float)m->c->width / u - 2 * PADDING : 0;

  m->kind = kind;
  m->kinds = kind == PLAY_MENU_PAUSE ? PAUSE_BUTTONS : FAIL_BUTTONS;
  m->nbuttons =
    kind == PLAY_MENU_PAUSE ? countof(PAUSE_BUTTONS) : countof(FAIL_BUTTONS);

  for (uint32_t i = 0; i < m->nbuttons; i++) {
    dialogbutton_init(&m->looks[i], wide, BUTTON_HEIGHT, m->seed + i, time);
    next_random(m);
  }

  m->visible = true;
  m->info = *info;
  m->selected = m->hovered = m->pressed = -1;
  m->save_hovered = m->save_pressed = false;
  tween_set(&m->squeeze, 1);
  tween_to(&m->alpha, time, 1, 0, TRANSITION, EASE_IN);

  // lazer's startPauseLoop: it plays again from its start.
  m->round++;
  m->loop_stop = INFINITY;
  tween_to(&m->loop, time, m->focused ? 1 : 0, 0, TRANSITION, EASE_IN_QUINT);

  tween_to(&m->pointer_alpha, time, 1, 0, 250, EASE_OUT_QUINT);
  tween_to(&m->pointer_scale, time, 1, 0, 400, EASE_OUT_QUINT);
}

void play_menu_hide(play_menu *m, double time) {
  if (!m->visible) {
    return;
  }

  m->visible = false;
  m->pressed = -1;
  m->save_pressed = false;
  select_button(m, -1, time);
  m->hovered = -1;
  save_hover(m, false, time);
  tween_to(&m->alpha, time, 0, 0, TRANSITION, EASE_IN);

  // lazer's stopPauseLoop.
  m->loop_stop = time + TRANSITION;
  tween_to(&m->loop, time, 0, 0, TRANSITION, EASE_OUT);

  tween_to(&m->pointer_alpha, time, 0, 0, 250, EASE_OUT_QUINT);
  tween_to(&m->pointer_scale, time, 0.6f, 0, 250, EASE_IN);
}

bool play_menu_shown(const play_menu *m) {
  return m->visible;
}

bool play_menu_action(play_menu *m, keys_action action, double time) {
  if (!m->visible) {
    return false;
  }

  switch (action) {
    case KEYS_SELECT_PREVIOUS:
      select_button(
        m, m->selected <= 0 ? (int32_t)m->nbuttons - 1 : m->selected - 1, time);
      return true;

    case KEYS_SELECT_NEXT:
      select_button(m,
                    m->selected < 0 || m->selected == (int32_t)m->nbuttons - 1
                      ? 0
                      : m->selected + 1,
                    time);
      return true;

    // the PauseOverlay continues, the FailOverlay quits.
    case KEYS_BACK:
      trigger(m, m->kind == PLAY_MENU_PAUSE ? 0 : m->nbuttons - 1, time);
      return true;

    case KEYS_SELECT:
      if (m->selected >= 0) {
        trigger(m, (uint32_t)m->selected, time);
      }

      return true;

    case KEYS_PAUSE:
      if (m->kind != PLAY_MENU_PAUSE) {
        return false;
      }

      trigger(m, 0, time);
      return true;

    // lazer's TriggerClick, which no sound hears.
    case KEYS_SAVE_REPLAY:
      if (m->kind != PLAY_MENU_FAIL) {
        return false;
      }

      save_click(m, time);
      return true;

    // the play is kept first when it is not, then its replay goes out.
    case KEYS_EXPORT_REPLAY:
      if (m->kind != PLAY_MENU_FAIL) {
        return false;
      }

      m->export_wanted = true;

      if (m->save == PLAY_MENU_SAVED) {
        play_menu_saved(m, PLAY_MENU_SAVED, time);
      }
      else {
        save_click(m, time);
      }

      return true;

    default:
      return false;
  }
}

bool play_menu_event(play_menu *m, const cirface_event *e,
                     const play_menu_place *at, double time) {
  bool button =
    e->kind == CIRFACE_EVENT_BUTTON_DOWN || e->kind == CIRFACE_EVENT_BUTTON_UP;

  if (e->kind == CIRFACE_EVENT_POINTER || button) {
    m->pointer = (aoku_vec2){e->x, e->y};
    m->pointed = true;
    resume_hover(m, at, time);
  }

  if (!m->visible) {
    return false;
  }

  layout l = lay(m, at);
  int32_t on = button_at(m, &l, m->pointer);
  bool saving = over_save(m, &l, m->pointer, time);

  switch (e->kind) {
    case CIRFACE_EVENT_POINTER:
      hover(m, on, time);
      save_hover(m, saving, time);

      // lazer's buttons are selected as the pointer moves over them.
      if (on >= 0) {
        select_button(m, on, time);
      }

      return true;

    case CIRFACE_EVENT_BUTTON_DOWN:
      hover(m, on, time);
      save_hover(m, saving, time);
      m->held |= 1u << e->button;

      if (e->button != 0) {
        return true;
      }

      if (on >= 0) {
        dialogbutton_press(&m->looks[on], time);
        m->pressed = on;
      }
      else if (saving) {
        m->save_pressed = true;
        tween_to(&m->squeeze, time, 0.75f, 0, 2000, EASE_OUT_QUINT);
      }

      return true;

    case CIRFACE_EVENT_BUTTON_UP:
      m->held &= ~(1u << e->button);

      if (e->button != 0) {
        return true;
      }

      if (m->pressed >= 0) {
        int32_t which = m->pressed;

        m->pressed = -1;
        dialogbutton_release(&m->looks[which], time);

        if (on == which) {
          m->sounds |= PLAY_MENU_SOUND_CLICK;
          trigger(m, (uint32_t)which, time);
        }
      }

      if (m->save_pressed) {
        m->save_pressed = false;
        tween_to(&m->squeeze, time, 1, 0, 1000, EASE_OUT_ELASTIC);

        if (saving) {
          if (m->save != PLAY_MENU_SAVING) {
            m->sounds |= PLAY_MENU_SOUND_CLICK;
          }

          save_click(m, time);
        }
      }

      return true;

    default:
      return false;
  }
}

play_menu_ask play_menu_asked(play_menu *m) {
  play_menu_ask asked = m->asked;

  m->asked = PLAY_MENU_NONE;
  return asked;
}

void play_menu_saved(play_menu *m, play_menu_save state, double time) {
  if (state != m->save) {
    save_state(m, state, time);
  }

  if (state == PLAY_MENU_SAVED && m->export_wanted) {
    m->export_wanted = false;
    m->asked = PLAY_MENU_EXPORT;
  }
}

void play_menu_focus(play_menu *m, bool focused, double time) {
  if (m->focused == focused) {
    return;
  }

  m->focused = focused;

  // a loop that was stopping is cut short.
  if (isfinite(m->loop_stop) && m->loop_stop > time) {
    m->loop_stop = time;
  }

  tween_to(&m->loop, time, focused && m->visible ? 1 : 0, 0, 1000, EASE_OUT);
}

float play_menu_loop(const play_menu *m, double time, uint32_t *round) {
  *round = m->round;

  if (!m->round || time >= m->loop_stop) {
    return -1;
  }

  return tween_at(&m->loop, time);
}

float play_menu_pointer(const play_menu *m, double time, float *scale) {
  *scale = tween_at(&m->pointer_scale, time);
  return tween_at(&m->pointer_alpha, time);
}

void play_menu_resume(play_menu *m, aoku_vec2 at, float size, double time) {
  m->resuming = true;
  m->appear = true;
  m->resume_at = at;
  m->resume_size = fmaxf(size, 1);
  tween_to(&m->resume_alpha, time, 1, 0, RESUME_FADE, EASE_OUT_QUINT);
  // lazer adds a new OsuCursorContainer each time it shows.
  m->local_came = time;
  tween_set(&m->local_grown, 1);
  m->local_down = 0;
}

void play_menu_resume_end(play_menu *m, double time) {
  if (!m->resuming) {
    return;
  }

  m->resuming = false;
  m->appear = false;
  tween_to(&m->resume_alpha, time, 0, 0, RESUME_FADE, EASE_OUT_QUINT);
}

bool play_menu_resuming(const play_menu *m) {
  return m->resuming;
}

void play_menu_resume_button(play_menu *m, bool down, double time) {
  if (!m->resuming) {
    return;
  }

  if (down) {
    m->local_down++;
    canvas_cursor_expand(m->c, &m->local_grown, time);
  }
  // what was held before it came is let go of without counting.
  else if (m->local_down && !--m->local_down) {
    canvas_cursor_contract(m->c, &m->local_grown, time);
  }
}

bool play_menu_resume_press(play_menu *m, double time) {
  if (!m->resuming || m->appear || !m->resume_hovered) {
    return false;
  }

  tween_to(&m->resume_scale, time, 2, 0, RESUME_FADE, EASE_OUT_QUINT);
  m->asked = PLAY_MENU_RESUME;
  play_menu_resume_end(m, time);
  return true;
}

uint32_t play_menu_sounds(play_menu *m) {
  uint32_t sounds = m->sounds;

  m->sounds = 0;
  return sounds;
}

/* ========================================================================== */
/* drawing.                                                                   */
/* ========================================================================== */

void play_menu_draw_resume(play_menu *m, const play_menu_place *at,
                           double time) {
  canvas *c = m->c;

  resume_hover(m, at, time);

  float alpha = tween_at(&m->resume_alpha, time);

  if (alpha <= 0) {
    return;
  }

  uint32_t first = c->list.quads.len;
  canvas_style style = {
    .size = RESUME_SIZE * at->k,
    .weight = 500,
    .spacing = RESUME_SPACING * at->k,
    .anchor = 0.5f,
  };
  aoku_vec2 text = {at->x + AOKU_FIELD_WIDTH / 2 * at->k,
                    at->y +
                      (0.4f * AOKU_FIELD_HEIGHT + RESUME_SIZE / 2) * at->k};

  canvas_text(c, "Click the orange cursor to resume",
              (aoku_vec2){text.x, text.y + style.size * 0.06f}, style,
              rgb(0x000000, 0.25f));
  canvas_text(c, "Click the orange cursor to resume", text, style,
              rgb(YELLOW, 1));

  aoku_vec2 cursor = {at->x + m->resume_at.x * at->k,
                      at->y + m->resume_at.y * at->k};
  float grown = m->appear ? 4 : tween_at(&m->resume_scale, time);

  canvas_play_cursor(c, cursor, at->k, m->resume_size * grown, 1,
                     canvas_cursor_turn(c, time),
                     mix(WHITE, rgb(ORANGE, 1), tween_at(&m->orange, time)));

  canvas_fade_since(c, first, alpha);
}

bool play_menu_local_cursor(const play_menu *m, double time, aoku_vec2 *at,
                            float *alpha, float *grown, float *turn) {
  *at = m->pointer;
  *alpha = tween_at(&m->resume_alpha, time);
  *grown = tween_at(&m->local_grown, time);
  *turn = canvas_cursor_turn(m->c, time - m->local_came);
  return m->resuming && m->pointed && *alpha > 0;
}

static void draw_info(play_menu *m, const layout *l, float middle) {
  char values[3][32];
  const char *labels[3] = {"Retry count: ", "Song progress: ", "Accuracy: "};
  uint32_t lines = 0;
  const char *shown[3];
  const char *numbers[3];

  snprintf(values[0], sizeof values[0], "%u", m->info.retries);
  snprintf(values[1], sizeof values[1], "%d%%", m->info.progress);
  snprintf(values[2], sizeof values[2], "%.2f%%",
           floor(m->info.accuracy * 10000) / 100);

  for (uint32_t i = 0; i < 3; i++) {
    if (i == 1 && m->info.progress < 0) {
      continue;
    }

    shown[lines] = labels[i];
    numbers[lines++] = values[i];
  }

  canvas_style regular = {.size = INFO_SIZE * l->u, .weight = 500};
  canvas_style bold = {.size = INFO_SIZE * l->u, .weight = 700};
  float top = middle - (float)lines * INFO_SIZE * l->u / 2;

  for (uint32_t i = 0; i < lines; i++) {
    float label =
      canvas_text(m->c, shown[i], (aoku_vec2){}, regular, (civue_color){});
    float number =
      canvas_text(m->c, numbers[i], (aoku_vec2){}, bold, (civue_color){});
    float left = l->w / 2 - (label + number) / 2;
    float y = top + ((float)i + 0.5f) * INFO_SIZE * l->u;

    canvas_text(m->c, shown[i], (aoku_vec2){left, y}, regular, WHITE);
    canvas_text(m->c, numbers[i], (aoku_vec2){left + label, y}, bold, WHITE);
  }
}

static void draw_save(play_menu *m, const layout *l, double time) {
  canvas *c = m->c;
  float u = l->u;
  civue_rect r = save_rect(l);
  aoku_vec2 mid = {(float)(r.x0 + r.x1) / 2, (float)(r.y0 + r.y1) / 2};
  civue_color dim = mix(WHITE, rgb(GRAY9, 1), tween_at(&m->dim, time));
  float corner = SAVE_CORNER * u;
  float radii[4] = {corner, corner, corner, corner};
  uint32_t first = c->list.quads.len;

  shape_shadow(c, r, 0, corner, 5 * u, false, rgb(0x000000, 0.04f));
  civue_dl_push_round(&c->list, r, radii);
  civue_dl_push_clip(&c->list, r);
  civue_dl_fill(&c->list, r, 0, times(back_at(m, time), dim));

  // the light of the pointer over it, brighter for a while once clicked.
  float flashed = clampf((float)((time - m->flash_at) / 800), 0, 1);
  float light = tween_at(&m->light, time) *
                lerp(0.3f, 0.1f, eased(EASE_OUT_QUINT, flashed));
  uint32_t added = c->list.quads.len;

  civue_dl_fill(&c->list, r, 0, times(rgb(0xffffff, light), dim));
  canvas_added_since(c, added);

  canvas_icon(c, ICON_DOWNLOAD,
              (aoku_vec2){mid.x + tween_at(&m->icon_x, time) * u, mid.y},
              SAVE_ICON * u, dim);

  float check = tween_at(&m->check, time);

  if (check > 0) {
    canvas_icon(c, ICON_CHECK, (aoku_vec2){mid.x + SAVE_MOVE * u, mid.y},
                SAVE_ICON * u * check, dim);
  }

  civue_dl_pop_clip(&c->list);
  civue_dl_pop_round(&c->list);
  canvas_scale_since(c, first, mid, tween_at(&m->squeeze, time));
}

void play_menu_draw(play_menu *m, const play_menu_place *at, double time) {
  canvas *c = m->c;
  layout l = lay(m, at);
  float wide = l.u > 0 ? (l.w - 2 * PADDING * l.u) / l.u : 0;

  for (uint32_t i = 0; i < m->nbuttons; i++) {
    dialogbutton_step(&m->looks[i], wide, time);
  }

  float alpha = tween_at(&m->alpha, time);

  if (alpha <= 0) {
    return;
  }

  // what is under the pointer as the overlay comes, without a move.
  if (m->visible && m->pointed) {
    hover(m, button_at(m, &l, m->pointer), time);
    save_hover(m, over_save(m, &l, m->pointer, time), time);
  }

  uint32_t first = c->list.quads.len;

  civue_dl_fill(&c->list, (civue_rect){0, 0, l.w, l.h}, 0,
                rgb(0x000000, BACKGROUND_ALPHA));

  canvas_text(c, m->kind == PLAY_MENU_PAUSE ? "paused" : "failed",
              (aoku_vec2){l.w / 2, l.share / 2},
              (canvas_style){.size = HEADER_SIZE * l.u,
                             .weight = 600,
                             .spacing = HEADER_SPACING * l.u,
                             .anchor = 0.5f,
                             .font = FONT_ALTERNATE},
              rgb(YELLOW, 1));

  // the flow of the buttons cuts what goes past it.
  civue_dl_push_clip(&c->list,
                     (civue_rect){0, l.share, l.w, l.share + l.buttons});

  for (uint32_t i = 0; i < m->nbuttons; i++) {
    dialogbutton_draw(c, &m->glow, &m->looks[i], button_rect(&l, i), l.u,
                      rgb(m->kinds[i].colour, 1), m->kinds[i].text, BUTTON_SIZE,
                      0, time);
  }

  civue_dl_pop_clip(&c->list);
  draw_info(m, &l, l.share + l.buttons + l.share / 2);

  if (m->kind == PLAY_MENU_FAIL) {
    civue_dl_fill(&c->list, (civue_rect){0, l.h - l.footer, l.w, l.h}, 0,
                  rgb(FOOTER_COLOUR, 1));
    draw_save(m, &l, time);
  }

  canvas_fade_since(c, first, alpha);
}

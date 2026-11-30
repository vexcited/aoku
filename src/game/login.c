#include "login.h"

#include "countries.h"
#include "settings_parts.h"
#include "spinner.h"
#include "tip.h"

#include <stdcountof.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// sizes are in the units of lazer, as it lays its overlay out.
static constexpr float WIDTH = 360;
// SettingsPanel.CONTENT_MARGINS and SettingsSection.ITEM_SPACING.
static constexpr float MARGINS = 20;
static constexpr float GAP = 14;
static constexpr float INSIDE = WIDTH - 2 * MARGINS;
// an OsuTextBox, and the room a SettingsButton takes of the 40 it is high.
static constexpr float FIELD = 40;
static constexpr float SLOT = 30;
static constexpr float NUB_WIDTH = 50;
static constexpr float NUB_HEIGHT = 15;
static constexpr float SPINNER = 60;
// lazer's UserRankPanel, and the part of it its cover is behind.
static constexpr float RANKS = 142;
static constexpr float RANKS_TOP = 80;
// the header of lazer's UserDropdown, and one of what it lists.
static constexpr float HEAD = 40;
static constexpr float ROW = 26;

static constexpr double MOVE = 400;

static constexpr uint32_t PINK = 0xff66aa;
static constexpr uint32_t PINK_LIGHT = 0xff99cc;
static constexpr uint32_t YELLOW = 0xffcc22;
// lazer's ContextMenuGray, and an item of its context menu under the
// pointer.
static constexpr uint32_t MENU = 0x223034;
static constexpr uint32_t MENU_OVER = 0x172023;
// lazer's YellowLight.
static constexpr uint32_t YELLOW_LIGHT = 0xffdd55;
static constexpr uint32_t ORANGE = 0xffa500;

static const char *const RESET = "https://osu.ppy.sh/home/password-reset";
static const char *const SUPPORT = "https://osu.ppy.sh/home/support";

// what the pointer is on.
enum {
  // nothing is held.
  ON_UNHELD = -2,
  ON_NOTHING = -1,
  ON_BODY,
  ON_NAME,
  ON_PASSWORD,
  ON_CODE,
  // lazer's CapsWarning, and its context menu around what it lists.
  ON_CAPS,
  ON_MENU,
  ON_CHECK,
  ON_REVERT = ON_CHECK + 2,
  ON_SIGN_IN = ON_REVERT + 2,
  ON_REGISTER,
  ON_FORGOT,
  ON_SIGN_OUT,
  ON_RECOVER,
  ON_REISSUE,
  ON_FALL_BACK,
  // lazer's UserRankPanel, then what is on it: the flag of the player, the
  // one of their team and lazer's SupporterIcon.
  ON_PANEL,
  ON_FLAG,
  ON_TEAM,
  ON_SUPPORTER,
  // what its context menu lists.
  ON_VIEW,
  ON_HEADER,
  ON_ITEM,
  ON_COUNT = ON_ITEM + 4,
};

enum {
  FOCUS_NONE = -1,
  FOCUS_NAME,
  FOCUS_PASSWORD,
  FOCUS_CODE,
  FOCUS_COUNT,
};

typedef struct {
  int32_t id;
  civue_rect r;
} hit;

// lazer's OsuCheckbox with the RevertToDefaultButton of its SettingsItem.
typedef struct {
  bool set, on, glowing, pointed;
  tween wide, border, fill, glow;
  tween flash[2];
  tween dot, dot_turn, dot_size, dot_scale;
  paint dot_back, dot_icon;
} check;

typedef struct {
  tween scale;
  paint color;
  double flashed;
} button;

struct login {
  canvas *c;
  login_state now;
  // what the form shown was made for.
  bool formed;
  account_state state;
  account_method method;
  uint32_t tries;

  bool open;
  tween alpha, shadow, height;
  aoku_vec2 pointer;
  int32_t over, pressed;
  // a button went down beside it: it closes as the button comes up.
  bool closing;

  textbox boxes[FOCUS_COUNT];
  int32_t focus;
  // the code was sent, its box takes nothing more.
  bool sent;

  check checks[2];
  button buttons[2];
  double shaken;
  paint tints[ON_COUNT];

  // the ranks are waited for.
  tween waiting;
  spinner spin;
  // lazer's CapsWarning: it is shown, and how much.
  bool capped;
  tween caps;
  canvas_image flag;
  char flag_of[8];
  paint heart;
  char team_url[96];
  tip tip;

  // lazer's OsuContextMenu of the panel: it is out, where from in units,
  // how much of it there is and how bold what it lists is.
  bool menu;
  aoku_vec2 menu_at;
  tween menu_alpha, menu_height, menu_bold;

  // lazer's UserDropdown: its list is out, how high and how much there.
  bool dropped;
  tween list, list_alpha;
  tween lit[4], arrow[4];
  paint ring;

  // what there is to click, as last drawn.
  hit hits[48];
  uint32_t nhits;
  login_request asked[8];
  uint32_t nasked;
  uint32_t sounds;
};

/* ========================================================================== */
/* where things are.                                                          */
/* ========================================================================== */

typedef struct {
  float u;
  // its top left, in pixels.
  aoku_vec2 at;
  // how high it is, in units.
  float high;
} frame;

static frame lay(const login *l, const login_place *at, double time) {
  return (frame){.u = at->unit,
                 .at = {at->right - WIDTH * at->unit, at->top},
                 .high = tween_at(&l->height, time)};
}

static aoku_vec2 spot(const frame *f, float x, float y) {
  return (aoku_vec2){f->at.x + x * f->u, f->at.y + y * f->u};
}

static civue_rect box(const frame *f, float x0, float y0, float x1, float y1) {
  return (civue_rect){f->at.x + x0 * f->u, f->at.y + y0 * f->u,
                      f->at.x + x1 * f->u, f->at.y + y1 * f->u};
}

static void add_hit(login *l, int32_t id, civue_rect r) {
  if (l->nhits < countof(l->hits)) {
    l->hits[l->nhits++] = (hit){id, r};
  }
}

static int32_t where(const login *l, const frame *f) {
  if (!l->open || !in(box(f, 0, 0, WIDTH, f->high), l->pointer)) {
    return ON_NOTHING;
  }

  // what was drawn last is over the rest.
  for (uint32_t i = l->nhits; i-- > 0;) {
    if (in(l->hits[i].r, l->pointer)) {
      return l->hits[i].id;
    }
  }

  return ON_BODY;
}

/* ========================================================================== */
/* what the overlay does.                                                     */
/* ========================================================================== */

static void ask(login *l, login_request request) {
  if (l->nasked < countof(l->asked)) {
    l->asked[l->nasked++] = request;
  }
}

static void focus_on(login *l, int32_t which, double time) {
  for (int32_t i = 0; i < FOCUS_COUNT; i++) {
    bool wanted = i == which;

    if (l->boxes[i].focused != wanted) {
      textbox_focus(&l->boxes[i], wanted, time);
    }
  }

  l->focus = which;
}

// lazer's forms give their focus to the box there is something to type in.
static void refocus(login *l, double time) {
  int32_t which = FOCUS_NONE;

  if (l->open && l->state == ACCOUNT_OFFLINE) {
    which = l->boxes[FOCUS_NAME].count ? FOCUS_PASSWORD : FOCUS_NAME;
  }
  else if (l->open && l->state == ACCOUNT_VERIFYING && !l->sent) {
    which = FOCUS_CODE;
  }

  focus_on(l, which, time);
}

static bool on_panel(int32_t on) {
  return on >= ON_PANEL && on <= ON_SUPPORTER;
}

// lazer's context menu comes out where the pointer is in `f`, or goes.
static void context(login *l, bool out, const frame *f, double time) {
  if (out) {
    l->menu_at = (aoku_vec2){(l->pointer.x - f->at.x) / f->u,
                             (l->pointer.y - f->at.y) / f->u};
  }

  if (out == l->menu) {
    return;
  }

  l->menu = out;

  if (out) {
    l->sounds |= LOGIN_SOUND_MENU_SELECT | LOGIN_SOUND_MENU_OPEN;
    tween_set(&l->menu_height, 0);
    tween_set(&l->menu_bold, 0);
    tween_to(&l->menu_height, time, 1, 0, 300, EASE_OUT_QUINT);
    tween_to(&l->menu_alpha, time, 1, 0, 280, EASE_OUT_QUINT);
  }
  else {
    l->sounds |= LOGIN_SOUND_MENU_CLOSE;
    tween_to(&l->menu_alpha, time, 0, 50, 280, EASE_OUT_QUINT);
  }
}

static void drop(login *l, bool out, double time) {
  if (out == l->dropped) {
    return;
  }

  l->dropped = out;
  l->sounds |= out ? LOGIN_SOUND_OPEN : LOGIN_SOUND_CLOSE;
  tween_to(&l->list, time, out ? 5 + 4 * ROW + 5 : 0, 0, 300, EASE_OUT_QUINT);
  tween_to(&l->list_alpha, time, out ? 1 : 0, 0, 300, EASE_OUT_QUINT);
}

// lazer makes another form whenever the state of its API changes.
static void form(login *l, double time) {
  const account_view *v = l->now.account;

  l->formed = true;
  l->state = v->state;
  l->method = v->method;
  l->tries = v->tries;
  l->sent = false;
  l->dropped = false;
  l->menu = false;
  tween_set(&l->menu_alpha, 0);
  tip_drop(&l->tip);
  tween_set(&l->list, 0);
  tween_set(&l->list_alpha, 0);
  tween_set(&l->waiting, v->ranked ? 0 : 1);
  textbox_set(&l->boxes[FOCUS_PASSWORD], "", false, time);
  textbox_set(&l->boxes[FOCUS_CODE], "", false, time);
  l->boxes[FOCUS_CODE].flags =
    v->method == ACCOUNT_BY_TOTP ? TEXTBOX_NUMBER : 0;

  if (v->state == ACCOUNT_OFFLINE) {
    textbox_set(&l->boxes[FOCUS_NAME], v->provided, false, time);
  }

  refocus(l, time);
}

static void sign_in(login *l, double time) {
  const textbox *name = &l->boxes[FOCUS_NAME];
  const textbox *password = &l->boxes[FOCUS_PASSWORD];

  if (!name->count || !password->count) {
    l->shaken = time;
    return;
  }

  login_request r = {.ask = LOGIN_SIGN_IN};

  snprintf(r.name, sizeof r.name, "%s", name->text);
  snprintf(r.secret, sizeof r.secret, "%s", password->text);
  ask(l, r);
}

// lazer sends the code as soon as it is as long as one is.
static void code_typed(login *l, double time) {
  const char *text = l->boxes[FOCUS_CODE].text;
  size_t wanted = l->method == ACCOUNT_BY_TOTP ? 6 : 8;
  login_request r = {.ask = LOGIN_VERIFY};

  while (*text == ' ') {
    text++;
  }

  size_t n = strlen(text);

  while (n && text[n - 1] == ' ') {
    n--;
  }

  if (l->sent || n != wanted || n >= sizeof r.secret) {
    return;
  }

  memcpy(r.secret, text, n);
  ask(l, r);
  l->sent = true;
  focus_on(l, FOCUS_NONE, time);
}

static void click(login *l, int32_t on, double time) {
  if (on >= ON_CHECK && on < ON_REVERT) {
    bool now = on == ON_CHECK ? l->now.save_name : l->now.save_login;

    l->sounds |= now ? LOGIN_SOUND_CHECK_OFF : LOGIN_SOUND_CHECK_ON;
    ask(l, (login_request){.ask = on == ON_CHECK ? LOGIN_SAVE_NAME
                                                 : LOGIN_SAVE_LOGIN,
                           .on = !now});
    return;
  }

  // both are kept until told otherwise.
  if (on >= ON_REVERT && on < ON_SIGN_IN) {
    l->sounds |= LOGIN_SOUND_SELECT;
    ask(l, (login_request){.ask = on == ON_REVERT ? LOGIN_SAVE_NAME
                                                  : LOGIN_SAVE_LOGIN,
                           .on = true});
    return;
  }

  if (on >= ON_ITEM) {
    int32_t item = on - ON_ITEM;

    ask(l, item == 3 ? (login_request){.ask = LOGIN_SIGN_OUT}
                     : (login_request){.ask = LOGIN_STATUS,
                                       .status = (login_status)item});
    drop(l, false, time);
    return;
  }

  switch (on) {
    case ON_SIGN_IN:
      l->buttons[0].flashed = time;
      l->sounds |= LOGIN_SOUND_BUTTON_SELECT;
      sign_in(l, time);
      break;

    case ON_REGISTER:
      l->buttons[1].flashed = time;
      l->sounds |= LOGIN_SOUND_BUTTON_SELECT;
      login_show(l, false, time);
      ask(l, (login_request){.ask = LOGIN_REGISTER});
      break;

    case ON_FORGOT:
    case ON_RECOVER:
      l->sounds |= LOGIN_SOUND_SELECT;
      ask(l, (login_request){.ask = LOGIN_OPEN, .url = RESET});
      break;

    case ON_SIGN_OUT:
      l->sounds |= LOGIN_SOUND_SELECT;
      ask(l, (login_request){.ask = LOGIN_SIGN_OUT});
      break;

    case ON_REISSUE:
      l->sounds |= LOGIN_SOUND_SELECT;
      ask(l, (login_request){.ask = LOGIN_REISSUE});
      break;

    case ON_FALL_BACK:
      l->sounds |= LOGIN_SOUND_SELECT;
      ask(l, (login_request){.ask = LOGIN_FALL_BACK});
      break;

    case ON_PANEL:
      l->sounds |= LOGIN_SOUND_BUTTON_SELECT;
      login_show(l, false, time);
      ask(l, (login_request){.ask = LOGIN_PROFILE});
      break;

    // lazer's flag hides the overlay as its panel does, then shows the
    // rankings of the country.
    case ON_FLAG:
      l->sounds |= LOGIN_SOUND_SELECT;
      login_show(l, false, time);
      ask(l, (login_request){.ask = LOGIN_RANKINGS});
      break;

    case ON_TEAM:
      l->sounds |= LOGIN_SOUND_SELECT;
      snprintf(l->team_url, sizeof l->team_url, "https://osu.ppy.sh/teams/%lld",
               (long long)l->now.account->user.team_id);
      ask(l, (login_request){.ask = LOGIN_OPEN_ASKED, .url = l->team_url});
      break;

    case ON_SUPPORTER:
      l->sounds |= LOGIN_SOUND_SELECT;
      ask(l, (login_request){.ask = LOGIN_OPEN_ASKED, .url = SUPPORT});
      break;

    case ON_VIEW:
      l->sounds |= LOGIN_SOUND_SELECT;
      context(l, false, nullptr, time);
      login_show(l, false, time);
      ask(l, (login_request){.ask = LOGIN_PROFILE});
      break;

    case ON_HEADER:
      l->sounds |= LOGIN_SOUND_SELECT;
      drop(l, !l->dropped, time);
      break;

    default:
      break;
  }
}

static void hover(login *l, const frame *f, double time) {
  // what is held keeps the pointer.
  int32_t over = l->pressed != ON_UNHELD ? l->pressed : where(l, f);

  if (over == l->over) {
    return;
  }

  int32_t was = l->over;

  l->over = over;

  if (over == ON_SIGN_IN || over == ON_REGISTER) {
    l->sounds |= LOGIN_SOUND_BUTTON_HOVER;
  }
  else if (on_panel(over)) {
    // the panel is come on once, whatever of it the pointer goes over.
    l->sounds |= on_panel(was) ? 0 : LOGIN_SOUND_BUTTON_HOVER;
    l->sounds |= over == ON_PANEL ? 0 : LOGIN_SOUND_HOVER;
  }
  else if (over >= ON_CHECK) {
    l->sounds |= LOGIN_SOUND_HOVER;
  }

  if (over == ON_VIEW || was == ON_VIEW) {
    tween_to(&l->menu_bold, time, over == ON_VIEW ? 1 : 0, 0, 80,
             EASE_OUT_QUINT);
  }
}

static textbox *box_on(login *l, int32_t on) {
  // the warning is on the box of the password.
  if (on == ON_CAPS) {
    return &l->boxes[FOCUS_PASSWORD];
  }

  return on >= ON_NAME && on <= ON_CODE ? &l->boxes[on - ON_NAME] : nullptr;
}

// how far along the text of the box under `r` the pointer is, in units.
static float along(const login *l, const textbox *b, civue_rect r, float u,
                   double time) {
  return (l->pointer.x - (float)r.x0) / u - tween_at(&b->slide, time);
}

static civue_rect hit_of(const login *l, int32_t id) {
  for (uint32_t i = 0; i < l->nhits; i++) {
    if (l->hits[i].id == id) {
      return l->hits[i].r;
    }
  }

  return (civue_rect){};
}

static void press(login *l, int32_t on, const cirface_event *e, float u,
                  double time) {
  textbox *b = box_on(l, on);

  // its list goes with a press anywhere else.
  if (on != ON_HEADER && on < ON_ITEM) {
    drop(l, false, time);
  }

  if (b && !(on == ON_CODE && l->sent)) {
    int32_t which = (int32_t)(b - l->boxes);

    focus_on(l, which, time);
    textbox_press(b, along(l, b, hit_of(l, ON_NAME + which), u, time),
                  (e->mods & CIRFACE_MOD_SHIFT) != 0, time);
    return;
  }

  if (on != ON_NOTHING) {
    refocus(l, time);
  }

  if (on == ON_SIGN_IN || on == ON_REGISTER) {
    tween_to(&l->buttons[on - ON_SIGN_IN].scale, time, 0.9f, 0, 4000,
             EASE_OUT_QUINT);
  }
}

static void key(login *l, const cirface_event *e, double time) {
  textbox *b = l->focus >= 0 ? &l->boxes[l->focus] : nullptr;

  if (e->key == CIRFACE_KEY_ESCAPE) {
    if (e->repeat) {
      return;
    }

    if (l->menu) {
      context(l, false, nullptr, time);
    }
    else if (l->dropped) {
      drop(l, false, time);
    }
    else {
      login_show(l, false, time);
    }

    return;
  }

  if (e->key == CIRFACE_KEY_TAB) {
    if (l->state == ACCOUNT_OFFLINE) {
      focus_on(l, l->focus == FOCUS_NAME ? FOCUS_PASSWORD : FOCUS_NAME, time);
    }

    return;
  }

  if (e->key == CIRFACE_KEY_ENTER || e->key == CIRFACE_KEY_PAD_ENTER) {
    if (e->repeat || !b) {
      return;
    }

    textbox_feedback(b, TEXTBOX_SOUND_CONFIRM, time);

    if (l->focus == FOCUS_NAME) {
      focus_on(l, FOCUS_PASSWORD, time);
    }
    else if (l->focus == FOCUS_PASSWORD) {
      sign_in(l, time);
    }

    return;
  }

  if (!b) {
    return;
  }

  textbox_key(b, e, time);

  if (l->focus == FOCUS_CODE) {
    code_typed(l, time);
  }
}

bool login_event(login *l, const cirface_event *e, const login_place *at,
                 double time) {
  frame f = lay(l, at, time);

  switch (e->kind) {
    case CIRFACE_EVENT_POINTER: {
      textbox *b = box_on(l, l->pressed);

      l->pointer = (aoku_vec2){e->x, e->y};

      if (!l->open) {
        return false;
      }

      if (b) {
        int32_t which = (int32_t)(b - l->boxes);

        textbox_drag(b, along(l, b, hit_of(l, ON_NAME + which), f.u, time),
                     time);
      }

      hover(l, &f, time);
      return true;
    }

    case CIRFACE_EVENT_BUTTON_DOWN: {
      // the toolbar is over it.
      if (e->button > 1 || !l->open || l->pointer.y < at->top) {
        return false;
      }

      int32_t on = where(l, &f);

      // lazer's OsuContextMenuContainer: the other button brings the menu
      // of what has one, and any button elsewhere sends it away.
      if (e->button == 1) {
        if (on == ON_NOTHING) {
          return false;
        }

        context(l, on_panel(on), &f, time);
        hover(l, &f, time);
        return true;
      }

      if (on != ON_MENU && on != ON_VIEW) {
        context(l, false, &f, time);
      }

      l->pressed = on;
      l->closing = on == ON_NOTHING;
      press(l, on, e, f.u, time);
      hover(l, &f, time);
      return true;
    }

    case CIRFACE_EVENT_BUTTON_UP: {
      int32_t pressed = l->pressed;

      if (e->button != 0 || pressed == ON_UNHELD) {
        return false;
      }

      l->pressed = ON_UNHELD;

      if (pressed == ON_SIGN_IN || pressed == ON_REGISTER) {
        tween_to(&l->buttons[pressed - ON_SIGN_IN].scale, time, 1, 0, 1000,
                 EASE_OUT_ELASTIC);
      }

      int32_t on = where(l, &f);

      // a click is a press and a release over the same thing.
      if (pressed > ON_BODY && on == pressed) {
        click(l, pressed, time);
      }
      else if (l->closing && on == ON_NOTHING && l->pointer.y >= at->top) {
        login_show(l, false, time);
      }

      l->closing = false;
      hover(l, &f, time);
      return true;
    }

    case CIRFACE_EVENT_SCROLL:
      return l->open && l->pointer.y >= at->top;

    case CIRFACE_EVENT_KEY_DOWN:
      if (!l->open) {
        return false;
      }

      key(l, e, time);
      return true;

    default:
      return false;
  }
}

/* ========================================================================== */
/* drawing.                                                                   */
/* ========================================================================== */

// writes `text` from `x` and `y` units, the top of its line, with lazer's
// shadow under it when `shadow`. returns its width in units.
static float write(login *l, const frame *f, const char *text, float x, float y,
                   float size, float weight, civue_color color, float anchor,
                   bool shadow) {
  aoku_vec2 at = spot(f, x, y + size / 2);

  return canvas_text(l->c, text, at,
                     (canvas_style){.size = size * f->u,
                                    .weight = weight,
                                    .anchor = anchor,
                                    .shadow = shadow},
                     color) /
         f->u;
}

// lazer's TextFlowContainer: words put on a line while it has room, some of
// them links.
typedef struct {
  login *l;
  const frame *f;
  double time;
  // the top left of its first line, and the room there is.
  float x, y, width;
  float size, weight;
  civue_color color;
  // nothing is written, it is only measured.
  bool quiet;
  // where the next word goes, and how high the line it is on.
  float pen, down, line;
} flow;

static void flow_say(flow *w, const char *text, int32_t link) {
  login *l = w->l;
  civue_color color = w->color;

  if (link >= 0) {
    paint_to(&l->tints[link], w->time,
             l->over == link ? LIGHT1 : shade(0.4f, 0.75f), 500,
             EASE_OUT_QUINT);
    color = paint_at(&l->tints[link], w->time);
  }

  for (const char *at = text; *at;) {
    const char *end = at;
    char word[128];

    // a word keeps the space after it, as osu!framework cuts them.
    while (*end && *end != ' ') {
      end++;
    }

    while (*end == ' ') {
      end++;
    }

    size_t n =
      (size_t)(end - at) < sizeof word ? (size_t)(end - at) : sizeof word - 1;

    memcpy(word, at, n);
    word[n] = 0;
    at = end;

    float wide = measure(l->c, word, w->size, w->weight, w->f->u);

    if (w->pen > 0 && w->pen + wide > w->width) {
      w->pen = 0;
      w->down += w->size;
    }

    float x = w->x + w->pen;
    float y = w->y + w->down;

    if (!w->quiet) {
      write(l, w->f, word, x, y, w->size, w->weight, color, 0, true);

      if (link >= 0) {
        add_hit(l, link, box(w->f, x, y, x + wide, y + w->size));
      }
    }

    w->pen += wide;
    w->line = w->size;
  }
}

// a paragraph starts half a line under the one before it.
static void flow_paragraph(flow *w) {
  if (w->line > 0) {
    w->pen = 0;
    w->down += w->line * 1.5f;
  }
}

static float flow_bottom(const flow *w) {
  return w->y + w->down + w->line;
}

static flow flow_of(login *l, const frame *f, float y, float size,
                    civue_color color, double time) {
  return (flow){.l = l,
                .f = f,
                .time = time,
                .x = MARGINS,
                .y = y,
                .width = INSIDE,
                .size = size,
                .weight = 400,
                .color = color};
}

// lazer's ErrorTextFlowContainer from `y`. returns where it ends, `y` when
// there is nothing to say.
static float draw_error(login *l, const frame *f, float y, double time) {
  const char *error = l->now.account->error;

  if (!error[0]) {
    return y;
  }

  flow w = flow_of(l, f, y, 12, rgb(0xff0000, 1), time);

  flow_say(&w, error, -1);
  return flow_bottom(&w) + GAP;
}

// an image covering `r`, the middle of it seen.
static void picture(login *l, const canvas_image *image, civue_rect r,
                    float alpha, float corner) {
  float w = (float)image->width, h = (float)image->height;
  float rw = (float)(r.x1 - r.x0), rh = (float)(r.y1 - r.y0);
  float scale = fmaxf(rw / w, rh / h);
  float u = rw / (w * scale) / 2, v = rh / (h * scale) / 2;

  civue_dl_image(&l->c->list, image->texture, r,
                 (float[4]){0.5f - u, 0.5f - v, 0.5f + u, 0.5f + v}, alpha,
                 corner, false);
}

static void draw_field(login *l, const frame *f, int32_t which, float y,
                       const char *placeholder, double time) {
  civue_rect r = box(f, MARGINS, y, WIDTH - MARGINS, y + FIELD);

  textbox_draw(&l->boxes[which],
               &(textbox_look){.unfocused = BACKGROUND5,
                               .focused = BACKGROUND4,
                               .text = CANVAS_WHITE,
                               .placeholder_color = FOREGROUND1,
                               .selection = BACKGROUND1,
                               .border_color = HIGHLIGHT1,
                               .corner = CORNER,
                               .middle = FIELD / 2,
                               .border = true,
                               .shadow = true,
                               .placeholder = placeholder},
               r, f->u, time);
  add_hit(l, ON_NAME + which, r);
}

static void glow(check *k, bool on, double time) {
  if (k->glowing == on) {
    return;
  }

  k->glowing = on;

  if (on) {
    float lit = chain_at(k->flash, time);

    tween_to(&k->glow, time, 1, 0, 40, EASE_OUT_QUINT);
    k->flash[0] = (tween){lit, 1, time, 40, EASE_OUT_QUINT};
    k->flash[1] = (tween){1, 0, time + 40, 800, EASE_OUT_QUINT};
  }
  else {
    tween_to(&k->glow, time, 0, 0, 800, EASE_OUT_QUINT);
    chain_end(k->flash, time, 0, 800, EASE_OUT_QUINT);
  }
}

// lazer's SettingsCheckbox: its name, its Nub on the right, full when on,
// and in the margin what sets it back to what it is made as.
static void draw_check(login *l, const frame *f, int32_t which, float y,
                       const char *label, double time) {
  civue_draw_list *d = &l->c->list;
  check *k = &l->checks[which];
  bool on = which ? l->now.save_login : l->now.save_name;
  bool pointed = l->over == ON_REVERT + which;
  float u = f->u;
  float cy = y + 8;

  if (!k->set || on != k->on) {
    double length = k->set ? 200 : 0;
    ease kind = on ? EASE_OUT_ELASTIC_HALF : EASE_OUT_QUINT;

    tween_to(&k->wide, time, on ? 1 : 0.75f, 0, length, kind);
    tween_to(&k->border, time, on ? 8.5f : 3, 0, length, kind);
    tween_to(&k->fill, time, on ? 1 : 0, 0, length, EASE_OUT_QUINT);
    tween_to(&k->dot, time, on ? 0 : 1, 0, length, EASE_OUT_QUINT);

    if (!on) {
      k->dot_turn = (tween){150, 0, time, 400, EASE_OUT_QUINT};
      k->dot_size = (tween){0.7f, 1, time, 400, EASE_OUT_QUINT};
    }

    k->on = on;
    k->set = true;
  }

  glow(k, l->over == ON_CHECK + which, time);

  if (pointed != k->pointed) {
    k->pointed = pointed;
    tween_to(&k->dot_turn, time, pointed ? -40 : 0, 0, pointed ? 500 : 100,
             EASE_OUT_QUINT);
    tween_to(&k->dot_scale, time, pointed ? 1.2f : 1, 0, pointed ? 300 : 100,
             EASE_OUT_QUINT);
  }

  paint_to(&k->dot_back, time, pointed ? BACKGROUND2 : BACKGROUND3,
           pointed ? 300 : 100, EASE_OUT_QUINT);
  paint_to(&k->dot_icon, time, pointed ? LIGHT1 : shade(1, 0.8f),
           pointed ? 300 : 100, EASE_OUT_QUINT);

  write(l, f, label, MARGINS, y, 16, 400, CANVAS_WHITE, 0, true);
  add_hit(l, ON_CHECK + which, box(f, MARGINS, y, WIDTH - MARGINS, y + 16));

  float half = NUB_HEIGHT / 2;
  float wide = NUB_WIDTH * tween_at(&k->wide, time);
  float cx = WIDTH - MARGINS - NUB_WIDTH / 2;
  float lit = chain_at(k->flash, time);
  float glowing = tween_at(&k->glow, time);
  civue_color bright = lighter(HIGHLIGHT1, 0.2f);
  civue_color color =
    mix(mix(HIGHLIGHT1, bright, glowing), lighter(bright, 0.5f), lit);
  civue_rect r = box(f, cx - wide / 2, cy - half, cx + wide / 2, cy + half);

  if (glowing > 0) {
    civue_dl_shadow(d, r, half * u, 4 * u,
                    fade(mix(HIGHLIGHT1, CANVAS_WHITE, lit), 0.1f * glowing));
  }

  civue_dl_rect(d, r, (float[4]){half * u, half * u, half * u, half * u},
                fade(color, tween_at(&k->fill, time)), color,
                fminf(tween_at(&k->border, time), half) * u);

  float shown = tween_at(&k->dot, time);

  if (shown <= 0) {
    return;
  }

  aoku_vec2 at = spot(f, MARGINS / 2, cy);
  float scale = tween_at(&k->dot_scale, time);

  disc(d, at, 7 * scale * u, fade(paint_at(&k->dot_back, time), shown),
       (civue_color){}, 0);
  civue_dl_set_turn(d, tween_at(&k->dot_turn, time) * (float)M_PI / 180,
                    (civue_vec2){at.x, at.y});
  canvas_icon(l->c, ICON_UNDO, at, 8 * scale * tween_at(&k->dot_size, time) * u,
              fade(paint_at(&k->dot_icon, time), shown));
  civue_dl_set_turn(d, 0, (civue_vec2){});

  if (!on) {
    add_hit(l, ON_REVERT + which,
            box(f, MARGINS / 2 - 7, cy - 7, MARGINS / 2 + 7, cy + 7));
  }
}

// how far lazer's ShakeContainer is from where it sits, `since` it shook.
static float shake(double since) {
  static constexpr double SWING = 80;
  static constexpr float FAR = 8;

  if (since < 0 || since >= SWING * 4) {
    return 0;
  }

  if (since < SWING / 2) {
    return FAR * eased(EASE_OUT_SINE, (float)(since / (SWING / 2)));
  }

  if (since >= SWING * 3.5) {
    return -FAR * (1 - eased(EASE_IN_SINE,
                             (float)((since - SWING * 3.5) / (SWING / 2))));
  }

  double into = since - SWING / 2;
  int32_t swing = (int32_t)(into / SWING);
  float from = swing % 2 ? -FAR : FAR;

  return lerp(from, -from,
              eased(EASE_IN_OUT_SINE, (float)(into / SWING - swing)));
}

static void draw_button(login *l, const frame *f, int32_t which, float y,
                        const char *text, float aside, double time) {
  button *b = &l->buttons[which];
  // a SettingsButton is higher than the room it takes.
  float top = y - (FIELD - SLOT) / 2;
  civue_rect r =
    box(f, MARGINS + aside, top, WIDTH - MARGINS + aside, top + FIELD);

  draw_rounded(l->c, r, text, COLOUR3, l->over == ON_SIGN_IN + which, true,
               &b->scale, &b->color, b->flashed, f->u, time);
  add_hit(l, ON_SIGN_IN + which, r);
}

// lazer's LoginForm. returns how high it is.
static float draw_form(login *l, const frame *f, double time) {
  float y = GAP;

  write(l, f, "ACCOUNT", MARGINS, y, 16, 700, CANVAS_WHITE, 0, true);
  y += 16 + GAP;
  draw_field(l, f, FOCUS_NAME, y, "username", time);
  y += FIELD + GAP;
  draw_field(l, f, FOCUS_PASSWORD, y, "password", time);

  // lazer's CapsWarning, on the right of the box of the password while it
  // is typed in.
  bool capped = l->now.caps && l->focus == FOCUS_PASSWORD;

  if (capped != l->capped) {
    l->capped = capped;
    tween_to(&l->caps, time, capped ? 1 : 0, 0, 250, EASE_OUT_QUINT);
  }

  float warning = WIDTH - MARGINS - 10 - 10;

  canvas_icon(l->c, ICON_EXCLAMATION, spot(f, warning, y + FIELD / 2),
              20 * f->u, rgb(YELLOW_LIGHT, tween_at(&l->caps, time)));

  if (capped) {
    add_hit(l, ON_CAPS,
            box(f, warning - 10, y + 10, warning + 10, y + FIELD - 10));
  }

  y = draw_error(l, f, y + FIELD + GAP, time);
  draw_check(l, f, 0, y, "Remember username", time);
  y += 16 + GAP;
  draw_check(l, f, 1, y, "Stay signed in", time);
  y += 16 + GAP;

  flow w = flow_of(l, f, y, 16, CANVAS_WHITE, time);

  flow_say(&w, "I've forgotten my details", ON_FORGOT);
  y += 16 + GAP;
  draw_button(l, f, 0, y, "Sign in", shake(time - l->shaken), time);
  y += SLOT + GAP;
  draw_button(l, f, 1, y, "Register", 0, time);
  return y + SLOT + GAP;
}

// what lazer shows while it connects, or cannot.
static float draw_busy(login *l, const frame *f, double time) {
  bool failing = l->state == ACCOUNT_FAILING;
  const char *out = "Sign out";
  float y = GAP + SPINNER + GAP;

  spinner_draw(&l->spin, l->c, spot(f, WIDTH / 2, GAP + SPINNER / 2), SPINNER,
               f->u, false, 1, time);
  write(l, f,
        failing ? "Connection interrupted, will try to reconnect..."
                : "Connecting...",
        WIDTH / 2, y, 12, 700, failing ? rgb(ORANGE, 1) : CANVAS_WHITE, 0.5f,
        true);
  y += 18;

  float wide = measure(l->c, out, 12, 400, f->u);

  paint_to(&l->tints[ON_SIGN_OUT], time,
           l->over == ON_SIGN_OUT ? LIGHT1 : shade(0.4f, 0.75f), 500,
           EASE_OUT_QUINT);
  write(l, f, out, WIDTH / 2, y, 12, 400,
        paint_at(&l->tints[ON_SIGN_OUT], time), 0.5f, true);
  add_hit(l, ON_SIGN_OUT,
          box(f, (WIDTH - wide) / 2, y, (WIDTH + wide) / 2, y + 12));
  return y + 12 + GAP;
}

// lazer's SecondFactorAuthForm.
static float draw_verify(login *l, const frame *f, double time) {
  bool mail = l->method != ACCOUNT_BY_TOTP;
  flow told = flow_of(l, f, GAP, 16, CANVAS_WHITE, time);

  flow_say(&told,
           mail ? "An email has been sent to you with a verification code. "
                  "Enter the code."
                : "Please enter the code from your authenticator app.",
           -1);

  float y = flow_bottom(&told) + GAP;

  draw_field(l, f, FOCUS_CODE, y, "Enter code", time);

  flow more = flow_of(l, f, y + FIELD + GAP, 16, CANVAS_WHITE, time);

  if (mail) {
    flow_say(&more,
             "Make sure to check your spam folder if you can't find the "
             "email.",
             -1);
    flow_paragraph(&more);
    flow_say(&more,
             "If you can't access your email or have forgotten what you "
             "used, please follow the ",
             -1);
    flow_say(&more, "email recovery process here", ON_RECOVER);
    flow_say(&more, ". You can also ", -1);
    flow_say(&more, "request another code", ON_REISSUE);
    flow_say(&more, " or ", -1);
  }
  else {
    flow_say(&more, "If you can't access your app, ", -1);
    flow_say(&more, "you can verify using email instead", ON_FALL_BACK);
    flow_say(&more, ". You can also ", -1);
  }

  flow_say(&more, "sign out", ON_SIGN_OUT);
  flow_say(&more, ".", -1);
  return draw_error(l, f, flow_bottom(&more) + GAP, time);
}

// lazer's ranks as it writes them, a dash without one.
static void rank_text(char *out, size_t size, int64_t rank) {
  char digits[24];
  int32_t n = snprintf(digits, sizeof digits, "%lld", (long long)rank);
  size_t at = 0;

  if (rank <= 0) {
    snprintf(out, size, "-");
    return;
  }

  out[at++] = '#';

  for (int32_t i = 0; i < n && at + 2 < size; i++) {
    if (i && (n - i) % 3 == 0) {
      out[at++] = ',';
    }

    out[at++] = digits[i];
  }

  out[at] = 0;
}

// lazer's RankingTier of a player, and the colours it has from its top to
// its bottom. false for one in none.
static bool tier_of(const online_ranks *r, uint32_t colours[2], bool *bold) {
  static const struct {
    float under;
    uint32_t top, bottom;
  } TIERS[] = {
    {0.0005f, 0x97dcff, 0xed82ff}, {0.0015f, 0xd9f8d3, 0xa0cf96},
    {0.005f, 0xa8f0ef, 0x52e0df},  {0.015f, 0xf0e4a8, 0xe0c952},
    {0.05f, 0xe0e0eb, 0xa3a3c2},   {0.15f, 0xb88f7a, 0x855c47},
    {0.5f, 0xbab3ab, 0xbab3ab},
  };

  if (r->global_rank <= 0 || r->global_percent < 0) {
    return false;
  }

  *bold = true;

  if (r->global_rank <= 100) {
    colours[0] = 0xffe600;
    colours[1] = 0xed82ff;
    return true;
  }

  for (uint32_t i = 0; i < countof(TIERS); i++) {
    if (r->global_percent < TIERS[i].under) {
      colours[0] = TIERS[i].top;
      colours[1] = TIERS[i].bottom;
      *bold = i + 1 < countof(TIERS);
      return true;
    }
  }

  return false;
}

// text whose colour goes from `top` to `bottom` down its line, in bands.
static void write_graded(login *l, const frame *f, const char *text, float x,
                         float y, float size, float weight, civue_color top,
                         civue_color bottom) {
  static constexpr int32_t BANDS = 10;
  civue_draw_list *d = &l->c->list;
  aoku_vec2 at = spot(f, x, y + size / 2);
  canvas_style style = {.size = size * f->u, .weight = weight};

  canvas_text(l->c, text, (aoku_vec2){at.x, at.y + size * f->u * 0.06f}, style,
              rgb(0x000000, 0.2f));

  for (int32_t i = 0; i < BANDS; i++) {
    float from = i ? y + size * (float)i / BANDS : y - size;
    float to = i + 1 < BANDS ? y + size * (float)(i + 1) / BANDS : y + 2 * size;

    civue_dl_push_clip(d, box(f, 0, from, WIDTH, to));
    canvas_text(l->c, text, at, style,
                mix(top, bottom, ((float)i + 0.5f) / BANDS));
    civue_dl_pop_clip(d);
  }
}

static void draw_flag(login *l, const char *code, civue_rect r) {
  if (strcmp(l->flag_of, code) != 0) {
    char name[64];

    canvas_image_free(l->c, &l->flag);
    snprintf(name, sizeof name, "Textures/Flags/%s.png", code[0] ? code : "__");
    l->flag = canvas_image_built(l->c, name);

    if (!l->flag.texture) {
      l->flag = canvas_image_built(l->c, "Textures/Flags/__.png");
    }

    snprintf(l->flag_of, sizeof l->flag_of, "%s", code);
  }

  if (l->flag.texture) {
    civue_dl_image(&l->c->list, l->flag.texture, r, (float[4]){0, 0, 1, 1}, 1,
                   0, false);
  }
}

// lazer's UserRankPanel from `top`: who the player is over their cover, and
// their ranks under it.
static void draw_ranks(login *l, const frame *f, float top, double time) {
  civue_draw_list *d = &l->c->list;
  const account_view *v = l->now.account;
  const online_user *who = &v->user;
  float u = f->u;
  float x0 = MARGINS, x1 = WIDTH - MARGINS;
  civue_rect r = box(f, x0, top, x1, top + RANKS);
  civue_rect head = box(f, x0, top, x1, top + RANKS_TOP);
  float round[4] = {10 * u, 10 * u, 10 * u, 10 * u};

  civue_dl_fill(d, r, 10 * u, BACKGROUND5);
  civue_dl_push_clip(d, head);
  civue_dl_push_round(d, head, round);

  if (l->now.cover && l->now.cover->texture) {
    picture(l, l->now.cover, head, 0.3f, 0);
  }
  else {
    shape_fade(l->c, head, rgb(0x000000, 0.3f), 0.1f, 0.75f, true);
  }

  civue_dl_pop_round(d);
  civue_dl_pop_clip(d);

  civue_rect face = box(f, x0 + 10, top + 10, x0 + 70, top + 70);

  if (l->now.avatar && l->now.avatar->texture) {
    picture(l, l->now.avatar, face, 1, 6 * u);
  }
  else {
    civue_dl_fill(d, face, 6 * u, rgb(0x444444, 1));
  }

  float x = x0 + 80;
  // what of it is clicked apart from it, none without.
  civue_rect parts[3] = {box(f, x, top + 10, x + 36, top + 36)};

  draw_flag(l, who->country, parts[0]);
  x += 36 + 6;

  // lazer's UpdateableTeamFlag, for who has a team: its flag whole in a
  // box twice as wide as high, grey until it comes.
  if (who->teamed) {
    civue_rect flag = box(f, x, top + 10, x + 52, top + 36);
    float corner = 26 * u / 8;

    civue_dl_fill(d, flag, corner, rgb(0x333333, 1));

    if (l->now.team && l->now.team->texture) {
      float fw = (float)(flag.x1 - flag.x0), fh = (float)(flag.y1 - flag.y0);
      float scale =
        fminf(fw / (float)l->now.team->width, fh / (float)l->now.team->height);
      float hw = (float)l->now.team->width * scale / 2;
      float hh = (float)l->now.team->height * scale / 2;
      double cx = (flag.x0 + flag.x1) / 2, cy = (flag.y0 + flag.y1) / 2;

      civue_dl_push_clip(d, flag);
      civue_dl_push_round(d, flag, (float[4]){corner, corner, corner, corner});
      civue_dl_image(d, l->now.team->texture,
                     (civue_rect){cx - hw, cy - hh, cx + hw, cy + hh},
                     (float[4]){0, 0, 1, 1}, 1, 0, false);
      civue_dl_pop_round(d);
      civue_dl_pop_clip(d);
    }

    parts[1] = flag;
    x += 52 + 6;
  }

  // lazer's SupporterIcon: a heart for each level, up to three.
  if (who->supporter && who->support_level > 0) {
    uint32_t hearts = who->support_level < 3 ? who->support_level : 3;
    float wide = 26 + 12 * (float)hearts;

    parts[2] = box(f, x, top + 10, x + wide, top + 36);
    paint_to(&l->heart, time,
             rgb(l->over == ON_SUPPORTER ? PINK_LIGHT : PINK, 1), 500,
             EASE_OUT_QUINT);
    civue_dl_fill(d, parts[2], 13 * u, paint_at(&l->heart, time));

    for (uint32_t i = 0; i < hearts; i++) {
      canvas_icon(l->c, ICON_HEART,
                  spot(f, x + 13 + 6 + 12 * (float)i, top + 23), 12 * u,
                  CANVAS_WHITE);
    }
  }

  write(l, f, who->name, x0 + 80, top + 53 - 8, 16, 700, CANVAS_WHITE, 0,
        false);

  char global[32], country[32];
  uint32_t colours[2];
  bool bold = false;
  bool tiered = v->ranked && tier_of(&v->ranks, colours, &bold);
  float low = top + RANKS_TOP + 10;

  rank_text(global, sizeof global, v->ranked ? v->ranks.global_rank : 0);
  rank_text(country, sizeof country, v->ranked ? v->ranks.country_rank : 0);
  write(l, f, "Global Ranking", x0 + 10, low, 12, 400, CONTENT1, 0, true);
  write(l, f, "Country Ranking", x0 + 160, low, 12, 400, CONTENT1, 0, true);

  if (tiered) {
    write_graded(l, f, global, x0 + 10, low + 12, 30, bold ? 700 : 400,
                 rgb(colours[0], 1), rgb(colours[1], 1));
  }
  else {
    write(l, f, global, x0 + 10, low + 12, 30, 400, CONTENT2, 0, true);
  }

  write(l, f, country, x0 + 160, low + 12, 30, 400, CONTENT2, 0, true);

  if (on_panel(l->over)) {
    civue_dl_rect(d, r, round, (civue_color){}, LIGHT1, 2 * u);
  }

  tween_toward(&l->waiting, time, v->ranked ? 0 : 1, 250, EASE_OUT_QUINT);
  civue_dl_push_clip(d, r);
  civue_dl_push_round(d, r, round);
  spinner_layer(&l->spin, l->c, r, 0, u, tween_at(&l->waiting, time), time);
  civue_dl_pop_round(d);
  civue_dl_pop_clip(d);

  // lazer's LoadingLayer takes everything meant for what it is over.
  if (!v->ranked) {
    return;
  }

  add_hit(l, ON_PANEL, r);

  for (int32_t i = 0; i < 3; i++) {
    if (parts[i].x1 > parts[i].x0) {
      add_hit(l, ON_FLAG + i, parts[i]);
    }
  }
}

// lazer's OsuContextMenu of the panel, which only lists its profile for
// the player themselves.
static void draw_menu(login *l, const frame *f, double time) {
  static const char *const ITEM = "View profile";
  civue_draw_list *d = &l->c->list;
  float alpha = tween_at(&l->menu_alpha, time);
  float u = f->u;

  if (alpha <= 0) {
    return;
  }

  float w = measure(l->c, ITEM, 17, 700, u) + 40;
  float h = 4 + 25 + 4;
  float x = fminf(l->menu_at.x, WIDTH - w);
  float y = fminf(l->menu_at.y, f->high - h);
  float shown = tween_at(&l->menu_height, time) * h;
  float bold = tween_at(&l->menu_bold, time);
  civue_rect r = box(f, x, y, x + w, y + shown);
  civue_rect row = box(f, x, y + 4, x + w, y + 4 + 25);
  uint32_t first = d->quads.len;

  civue_dl_shadow(d, r, 5 * u, 4 * u, rgb(0x000000, 0.1f));
  civue_dl_push_clip(d, r);
  civue_dl_fill(d, box(f, x, y, x + w, y + h), 5 * u, rgb(MENU, 1));

  if (l->menu && l->over == ON_VIEW) {
    civue_dl_fill(d, row, 0, rgb(MENU_OVER, 1));
  }

  // lazer has both weights there, one over the other.
  write(l, f, ITEM, x + 30, y + 4 + 4, 17, 500, rgb(YELLOW, 1 - bold), 0,
        false);
  write(l, f, ITEM, x + 30, y + 4 + 4, 17, 700, rgb(YELLOW, bold), 0, false);
  civue_dl_pop_clip(d);
  canvas_fade_since(l->c, first, alpha);

  if (l->menu) {
    add_hit(l, ON_MENU, r);
    add_hit(l, ON_VIEW, row);
  }
}

// what lazer's tooltip says of what the pointer rests on.
static const char *tip_text(const login *l, int32_t on) {
  const online_user *who = &l->now.account->user;

  switch (on) {
    case ON_CAPS:
      return "Caps Lock is active";

    case ON_FLAG: {
      const char *name = country_name(who->country);

      return name ? name : "";
    }

    case ON_TEAM:
      return who->team_name;

    case ON_SUPPORTER:
      return "osu!supporter";

    default:
      return "";
  }
}

// lazer's UserDropdown from `top`: how the player is seen, and under it
// what they may be seen as. returns how high it is.
static float draw_drop(login *l, const frame *f, float top, double time) {
  static const char *const NAMES[4] = {"Online", "Do not disturb",
                                       "Appear offline", "Sign out"};
  static const uint32_t RINGS[3] = {0x88b300, 0xed1121, 0x777777};
  civue_draw_list *d = &l->c->list;
  float u = f->u;
  float x0 = MARGINS, x1 = WIDTH - MARGINS;
  bool pointed = l->over == ON_HEADER;
  civue_rect head = box(f, x0, top, x1, top + HEAD);
  aoku_vec2 ring_at = spot(f, x0 + 10 + 7, top + HEAD / 2);

  paint_to(&l->tints[ON_HEADER], time, pointed ? LIGHT4 : BACKGROUND5, 200,
           EASE_NONE);
  paint_to(&l->ring, time, rgb(RINGS[l->now.status], 1), 500, EASE_OUT_QUINT);
  civue_dl_fill(d, head, CORNER * u, paint_at(&l->tints[ON_HEADER], time));
  ring(d, ring_at, 7 * u, paint_at(&l->ring, time), 4 * u);
  write(l, f, NAMES[l->now.status], x0 + 30, top + HEAD / 2 - 8, 16, 400,
        CANVAS_WHITE, 0, true);
  canvas_icon(l->c, ICON_DOWN, spot(f, x1 - 12 - 5, top + HEAD / 2), 10 * u,
              pointed ? lighter(LIGHT4, 0.5f) : CANVAS_WHITE);
  add_hit(l, ON_HEADER, head);

  float high = tween_at(&l->list, time);
  float alpha = tween_at(&l->list_alpha, time);
  float under = top + HEAD + 4;

  if (high <= 0 || alpha <= 0) {
    return HEAD + 4;
  }

  civue_rect list = box(f, x0, under, x1, under + high);
  uint32_t first = d->quads.len;

  civue_dl_fill(d, list, CORNER * u, BACKGROUND5);
  civue_dl_push_clip(d, list);

  for (int32_t i = 0; i < 4; i++) {
    float y = under + 5 + ROW * (float)i;
    bool here = l->over == ON_ITEM + i;
    bool chosen = i < 3 && i == (int32_t)l->now.status;
    civue_rect row = box(f, x0 + 5, y, x1 - 5, y + ROW);

    // lazer lights the one under the pointer, and the one chosen less.
    tween_toward(&l->lit[i], time, here || chosen ? 1 : 0,
                 here || chosen ? 100 : 600, EASE_OUT_QUINT);
    tween_toward(&l->arrow[i], time, here ? 1 : 0, here ? 400 : 200,
                 here ? EASE_OUT_QUINT : EASE_NONE);
    paint_to(&l->tints[ON_ITEM + i], time, here ? LIGHT4 : BACKGROUND3, 100,
             EASE_OUT_QUINT);
    civue_dl_fill(
      d, row, CORNER * u,
      fade(paint_at(&l->tints[ON_ITEM + i], time), tween_at(&l->lit[i], time)));
    canvas_icon(l->c, ICON_RIGHT, spot(f, x0 + 5 + 10 + 3 + 4, y + ROW / 2),
                8 * u, fade(BACKGROUND5, tween_at(&l->arrow[i], time)));
    write(l, f, NAMES[i], x0 + 30, y + 5, 16, 400, CANVAS_WHITE, 0, true);

    if (l->dropped) {
      add_hit(l, ON_ITEM + i, row);
    }
  }

  civue_dl_pop_clip(d);
  canvas_fade_since(l->c, first, alpha);
  return HEAD + 4 + high;
}

// what lazer shows of who is signed in.
static float draw_online(login *l, const frame *f, double time) {
  float y = GAP;

  write(l, f, "Signed in", WIDTH / 2, y, 18, 700, CANVAS_WHITE, 0.5f, true);
  y += 18 + GAP;
  draw_ranks(l, f, y, time);
  y += RANKS + GAP;
  return y + draw_drop(l, f, y, time) + GAP;
}

void login_draw(login *l, const login_place *at, double time) {
  canvas *c = l->c;
  civue_draw_list *d = &c->list;
  frame f = lay(l, at, time);
  float alpha = tween_at(&l->alpha, time);

  l->nhits = 0;

  if (!l->formed || (!l->open && alpha <= 0)) {
    return;
  }

  uint32_t first = d->quads.len;
  civue_rect r = box(&f, 0, 0, WIDTH, f.high);
  float dark = tween_at(&l->shadow, time);
  float high;

  if (dark > 0 && f.high > 0) {
    shape_shadow(c, r, 0, 0, 10 * f.u, true, rgb(0x000000, dark));
  }

  civue_dl_fill(d, r, 0, BACKGROUND4);
  civue_dl_push_clip(d, r);

  switch (l->state) {
    case ACCOUNT_OFFLINE:
      high = draw_form(l, &f, time);
      break;

    case ACCOUNT_VERIFYING:
      high = draw_verify(l, &f, time);

      // nothing of it is clicked while another code is asked for.
      if (l->now.account->reissuing) {
        l->nhits = 0;
        spinner_layer(&l->spin, l->c, box(&f, 0, 0, WIDTH, high), 0, f.u, 1,
                      time);
      }

      break;

    case ACCOUNT_ONLINE:
      high = draw_online(l, &f, time);
      break;

    default:
      high = draw_busy(l, &f, time);
      break;
  }

  draw_menu(l, &f, time);
  civue_dl_pop_clip(d);
  canvas_fade_since(c, first, alpha);

  // lazer's AutoSizeDuration: it heads for how high what it shows is, and
  // for nothing once it is closed.
  tween_toward(&l->height, time, l->open ? high : 0, MOVE, EASE_OUT_QUINT);

  // what moved under a still pointer is hovered too.
  hover(l, &f, time);

  bool tipped = l->pressed == ON_UNHELD && tip_text(l, l->over)[0];

  tip_follow(&l->tip, tipped ? l->over : TIP_NONE, l->pointer, f.u, time);
  tip_draw(c, &l->tip, tip_text(l, l->tip.last), l->pointer, f.u, at->right,
           (float)c->height, time);
}

/* ========================================================================== */
/* the overlay.                                                               */
/* ========================================================================== */

void login_set(login *l, const login_state *s, double time) {
  const account_view *v = s->account;

  l->now = *s;

  // a code the site answered leaves its form to start over.
  if (!l->formed || v->state != l->state ||
      (v->state == ACCOUNT_VERIFYING &&
       (v->method != l->method || v->tries != l->tries))) {
    form(l, time);
  }
}

void login_show(login *l, bool open, double time) {
  if (open == l->open) {
    return;
  }

  l->open = open;
  l->sounds |= open ? LOGIN_SOUND_POP_IN : LOGIN_SOUND_POP_OUT;
  tween_to(&l->alpha, time, open ? 1 : 0, 0, MOVE,
           open ? EASE_OUT_QUINT : EASE_NONE);
  // lazer's WaveContainer.SHADOW_OPACITY, as long as it takes its waves.
  tween_to(&l->shadow, time, open ? 0.2f : 0, 0, open ? 800 : 500,
           open ? EASE_OUT : EASE_IN);

  if (!open) {
    for (uint32_t i = 0; i < countof(l->buttons); i++) {
      tween_to(&l->buttons[i].scale, time, 1, 0, 1000, EASE_OUT_ELASTIC);
    }

    drop(l, false, time);
    l->sounds &= ~(uint32_t)LOGIN_SOUND_CLOSE;

    // its menu goes with it, unheard unless it was closed first.
    if (l->menu) {
      l->menu = false;
      tween_to(&l->menu_alpha, time, 0, 0, 100, EASE_NONE);
    }

    tip_drop(&l->tip);
    l->pressed = ON_UNHELD;
    l->over = ON_NOTHING;
    l->closing = false;
  }

  refocus(l, time);
}

bool login_shown(const login *l) {
  return l->open;
}

float login_presence(const login *l, double time) {
  return tween_at(&l->alpha, time);
}

bool login_asked(login *l, login_request *out) {
  if (!l->nasked) {
    return false;
  }

  *out = l->asked[0];
  l->nasked--;
  memmove(l->asked, l->asked + 1, l->nasked * sizeof *l->asked);
  // no password is left behind.
  memset_s(&l->asked[l->nasked], sizeof *l->asked, 0, sizeof *l->asked);
  return true;
}

uint32_t login_sounds(login *l) {
  uint32_t sounds = l->sounds;

  for (uint32_t i = 0; i < FOCUS_COUNT; i++) {
    uint32_t typed = textbox_sounds(&l->boxes[i]);

    for (uint32_t bit = 0; bit < TEXTBOX_SOUND_COUNT; bit++) {
      sounds |= typed & 1u << bit ? (uint32_t)LOGIN_SOUND_TYPE << bit : 0;
    }
  }

  l->sounds = 0;
  return sounds;
}

login *login_new(canvas *c) {
  static const account_view NOBODY = {};
  login *l = calloc(1, sizeof *l);

  if (!l) {
    return nullptr;
  }

  l->c = c;
  l->now.account = &NOBODY;
  l->pointer = (aoku_vec2){-1000, -1000};
  l->over = ON_NOTHING;
  l->pressed = ON_UNHELD;
  l->focus = FOCUS_NONE;
  l->shaken = -INFINITY;
  tip_init(&l->tip);
  spinner_init(&l->spin, c);

  for (uint32_t i = 0; i < FOCUS_COUNT; i++) {
    textbox_init(&l->boxes[i], c, FIELD / 2, 10, 0);
  }

  l->boxes[FOCUS_PASSWORD].flags = TEXTBOX_PASSWORD;

  for (uint32_t i = 0; i < countof(l->checks); i++) {
    tween_set(&l->checks[i].dot_scale, 1);
    tween_set(&l->checks[i].dot_size, 1);
  }

  for (uint32_t i = 0; i < countof(l->buttons); i++) {
    tween_set(&l->buttons[i].scale, 1);
    l->buttons[i].flashed = -INFINITY;
  }

  return l;
}

void login_free(login *l) {
  if (!l) {
    return;
  }

  for (uint32_t i = 0; i < FOCUS_COUNT; i++) {
    textbox_free(&l->boxes[i]);
  }

  spinner_free(&l->spin, l->c);
  canvas_image_free(l->c, &l->flag);
  free(l);
}

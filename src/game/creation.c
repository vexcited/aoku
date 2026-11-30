#include "creation.h"

#include "login.h"
#include "settings_parts.h"
#include "spinner.h"
#include "textbox.h"
#include "tip.h"

#include <stdcountof.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// sizes are in the units of lazer, as it lays its overlay out.
static constexpr float WIDTH = 620;
static constexpr float HEIGHT = 450;
// what its screens are in, over the left of its picture.
static constexpr float COLUMN = WIDTH * 0.6f;
static constexpr float PAD = 20;
static constexpr float INSIDE = COLUMN - 2 * PAD;
static constexpr float FIELD = 40;
// SettingsSection.ITEM_SPACING.
static constexpr float GAP = 14;
// the ring of lazer's logo, at a tenth of its size.
static constexpr float LOGO = 24.25f;

static constexpr double MOVE = 400;
// a screen goes in that long, and the next comes in as long after.
static constexpr double TURN = 200;

static constexpr uint32_t BLUE3 = 0x3399cc;
static constexpr uint32_t BLUE = 0x66ccff;
static constexpr uint32_t BLUE_LIGHT = 0x99eeff;
static constexpr uint32_t YELLOW = 0xffcc22;
static constexpr uint32_t YELLOW_LIGHT = 0xffdd55;
static constexpr uint32_t RED = 0xff0000;

static const char *const SITE = "https://osu.ppy.sh";

enum {
  SCREEN_NONE = -1,
  SCREEN_WELCOME,
  SCREEN_WARNING,
  SCREEN_ENTRY,
  SCREEN_VERIFY,
};

// what the pointer is on.
enum {
  // nothing is held.
  ON_UNHELD = -2,
  ON_NOTHING = -1,
  ON_BODY,
  ON_NAME,
  ON_EMAIL,
  ON_PASSWORD,
  ON_CODE,
  ON_CAPS,
  ON_LOGO,
  ON_START,
  ON_HELP,
  ON_ACCEPT,
  ON_REGISTER,
  ON_SUPPORT,
  ON_RECOVER,
  ON_REISSUE,
  ON_SIGN_OUT,
  ON_COUNT,
};

enum {
  FOCUS_NONE = -1,
  FOCUS_NAME,
  FOCUS_EMAIL,
  FOCUS_PASSWORD,
  FOCUS_CODE,
  FOCUS_COUNT,
};

typedef struct {
  int32_t id;
  civue_rect r;
} hit;

typedef struct {
  tween scale;
  paint color;
  double flashed;
} button;

struct creation {
  canvas *c;
  creation_state now;
  // what was last seen of the account.
  bool told;
  account_state state;
  uint32_t refusals, tries;

  bool open;
  tween alpha;
  // its picture, and when it first came.
  canvas_image back, stripes;
  double born;

  // lazer's ScreenStack: the screen shown, the one it came from, since
  // when, and whether it came back to it.
  int32_t screen, from;
  double turned;
  bool resumed;

  aoku_vec2 pointer;
  int32_t over, pressed;
  // a button went down beside it: it closes as the button comes up.
  bool closing;

  textbox boxes[FOCUS_COUNT];
  int32_t focus;
  button buttons[4];
  paint tints[ON_COUNT];
  double shaken;
  // the logo: how far it is pressed in, and the light a click leaves.
  tween bounce, flash;
  // lazer's drag of it: `pull` units away while `pulling` from `grabbed`,
  // on its way back after.
  bool pulling;
  aoku_vec2 grabbed, pull;
  tween back_x, back_y;

  // an account was asked for and nothing came of it yet, then it is signed
  // in with.
  bool waiting, signing;
  tween loading;
  // why the last one was not made.
  online_faults faults;
  // the code was sent, its box takes nothing more.
  bool sent;
  bool capped;
  tween caps;
  tip tip;
  spinner spin;

  // what there is to click, as last drawn.
  hit hits[24];
  uint32_t nhits;
  creation_request asked[4];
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
} frame;

static frame lay(const creation_place *at) {
  return (frame){.u = at->unit,
                 .at = {(at->width - WIDTH * at->unit) / 2,
                        (at->height - HEIGHT * at->unit) / 2}};
}

static aoku_vec2 spot(const frame *f, float x, float y) {
  return (aoku_vec2){f->at.x + x * f->u, f->at.y + y * f->u};
}

static civue_rect box(const frame *f, float x0, float y0, float x1, float y1) {
  return (civue_rect){f->at.x + x0 * f->u, f->at.y + y0 * f->u,
                      f->at.x + x1 * f->u, f->at.y + y1 * f->u};
}

static void add_hit(creation *k, int32_t id, civue_rect r) {
  if (k->nhits < countof(k->hits)) {
    k->hits[k->nhits++] = (hit){id, r};
  }
}

static int32_t where(const creation *k, const frame *f) {
  if (!k->open || !in(box(f, 0, 0, WIDTH, HEIGHT), k->pointer)) {
    return ON_NOTHING;
  }

  // what was drawn last is over the rest.
  for (uint32_t i = k->nhits; i-- > 0;) {
    if (in(k->hits[i].r, k->pointer)) {
      return k->hits[i].id;
    }
  }

  return ON_BODY;
}

static civue_rect hit_of(const creation *k, int32_t id) {
  for (uint32_t i = 0; i < k->nhits; i++) {
    if (k->hits[i].id == id) {
      return k->hits[i].r;
    }
  }

  return (civue_rect){};
}

/* ========================================================================== */
/* what the overlay does.                                                     */
/* ========================================================================== */

static void ask(creation *k, const creation_request *request) {
  if (k->nasked < countof(k->asked)) {
    k->asked[k->nasked++] = *request;
  }
}

static void open_url(creation *k, const char *url) {
  creation_request r = {.ask = CREATION_OPEN};

  snprintf(r.url, sizeof r.url, "%s", url);
  ask(k, &r);
}

static void focus_on(creation *k, int32_t which, double time) {
  for (int32_t i = 0; i < FOCUS_COUNT; i++) {
    bool wanted = i == which;

    if (k->boxes[i].focused != wanted) {
      textbox_focus(&k->boxes[i], wanted, time);
    }
  }

  k->focus = which;
}

// lazer's nextUnfilledTextBox.
static int32_t unfilled(const creation *k) {
  for (int32_t i = FOCUS_NAME; i <= FOCUS_PASSWORD; i++) {
    if (!k->boxes[i].count) {
      return i;
    }
  }

  return FOCUS_NONE;
}

// lazer pushes a screen: the one shown goes, the next comes after it.
static void go(creation *k, int32_t screen, double time) {
  k->from = k->screen;
  k->screen = screen;
  k->turned = time;
  k->resumed = false;
  k->over = ON_NOTHING;
  k->pressed = ON_UNHELD;
  tip_drop(&k->tip);
  focus_on(k, FOCUS_NONE, time);

  // each is made anew: nothing is left of what was typed in the last.
  if (screen == SCREEN_ENTRY) {
    for (int32_t i = FOCUS_NAME; i <= FOCUS_PASSWORD; i++) {
      textbox_set(&k->boxes[i], "", false, time);
    }

    k->faults = (online_faults){};
    k->waiting = k->signing = false;
    tween_set(&k->loading, 0);
    focus_on(k, FOCUS_NAME, time);
  }
  else if (screen == SCREEN_VERIFY) {
    textbox_set(&k->boxes[FOCUS_CODE], "", false, time);
    k->sent = false;
    k->tries = k->now.account->tries;
    focus_on(k, FOCUS_CODE, time);
  }
}

// what the query of an address may not hold is written as its bytes.
static void encode(char *out, size_t size, const char *text) {
  size_t n = 0;

  for (const uint8_t *c = (const uint8_t *)text; *c && n + 4 < size; c++) {
    bool plain = (*c >= '0' && *c <= '9') || (*c >= 'a' && *c <= 'z') ||
                 (*c >= 'A' && *c <= 'Z') || strchr("-._~", *c);

    n += (size_t)snprintf(out + n, size - n, plain ? "%c" : "%%%02X", *c);
  }

  out[n] = 0;
}

// lazer's performRegistration.
static void enrol(creation *k, double time) {
  int32_t empty = unfilled(k);

  if (empty != FOCUS_NONE) {
    focus_on(k, empty, time);
    k->shaken = time;
    return;
  }

  creation_request r = {.ask = CREATION_REGISTER};

  snprintf(r.name, sizeof r.name, "%s", k->boxes[FOCUS_NAME].text);
  snprintf(r.email, sizeof r.email, "%s", k->boxes[FOCUS_EMAIL].text);
  snprintf(r.secret, sizeof r.secret, "%s", k->boxes[FOCUS_PASSWORD].text);
  ask(k, &r);
  memset_s(&r, sizeof r, 0, sizeof r);
  k->faults = (online_faults){};
  k->waiting = true;
  k->signing = false;
}

// the site made no account: why, and where it wants one made instead.
static void refused(creation *k, const online_faults *faults, double time) {
  k->waiting = false;
  k->faults = *faults;
  k->shaken = time;

  // lazer's message takes the place of what is wrong with the password.
  if (!faults->said) {
    k->faults = (online_faults){};
    snprintf(k->faults.message, sizeof k->faults.message,
             "Something happened... but we're not sure what.");
  }

  if (faults->redirect[0]) {
    char name[256], email[512], url[1024];

    encode(name, sizeof name, k->boxes[FOCUS_NAME].text);
    encode(email, sizeof email, k->boxes[FOCUS_EMAIL].text);
    snprintf(url, sizeof url, "%s?username=%s&email=%s", faults->redirect, name,
             email);
    open_url(k, url);
  }
}

// lazer sends the code as soon as it is as long as one is.
static void code_typed(creation *k, double time) {
  const char *text = k->boxes[FOCUS_CODE].text;
  size_t wanted = k->now.account->method == ACCOUNT_BY_TOTP ? 6 : 8;
  creation_request r = {.ask = CREATION_VERIFY};

  while (*text == ' ') {
    text++;
  }

  size_t n = strlen(text);

  while (n && text[n - 1] == ' ') {
    n--;
  }

  if (k->sent || n != wanted || n >= sizeof r.secret) {
    return;
  }

  memcpy(r.secret, text, n);
  ask(k, &r);
  k->sent = true;
  focus_on(k, FOCUS_NONE, time);
}

static void click(creation *k, int32_t on, double time) {
  char url[256];

  if (on >= ON_START && on <= ON_REGISTER) {
    k->buttons[on - ON_START].flashed = time;
    k->sounds |= LOGIN_SOUND_BUTTON_SELECT;
  }
  else if (on >= ON_SUPPORT) {
    k->sounds |= LOGIN_SOUND_SELECT;
  }

  switch (on) {
    case ON_LOGO:
      k->flash = (tween){0.4f, 0, time, 1500, EASE_OUT_EXPO};
      break;

    case ON_START:
      // lazer's warning is for who signed in here before.
      go(k, k->now.account->provided[0] ? SCREEN_WARNING : SCREEN_ENTRY, time);
      break;

    case ON_HELP:
    case ON_SUPPORT:
      snprintf(url, sizeof url, "%s/help/wiki/Help_Centre#login", SITE);
      open_url(k, url);
      break;

    case ON_ACCEPT:
      go(k, SCREEN_ENTRY, time);
      break;

    case ON_REGISTER:
      enrol(k, time);
      break;

    case ON_RECOVER:
      snprintf(url, sizeof url, "%s/home/password-reset", SITE);
      open_url(k, url);
      break;

    case ON_REISSUE:
      ask(k, &(creation_request){.ask = CREATION_REISSUE});
      break;

    case ON_SIGN_OUT:
      ask(k, &(creation_request){.ask = CREATION_SIGN_OUT});
      break;

    default:
      break;
  }
}

static void hover(creation *k, const frame *f) {
  // what is held keeps the pointer.
  int32_t over = k->pressed != ON_UNHELD ? k->pressed : where(k, f);

  if (over == k->over) {
    return;
  }

  k->over = over;

  if (over >= ON_START && over <= ON_REGISTER) {
    k->sounds |= LOGIN_SOUND_BUTTON_HOVER;
  }
  else if (over >= ON_SUPPORT) {
    k->sounds |= LOGIN_SOUND_HOVER;
  }
}

static textbox *box_on(creation *k, int32_t on) {
  if (on == ON_CAPS) {
    return &k->boxes[FOCUS_PASSWORD];
  }

  return on >= ON_NAME && on <= ON_CODE ? &k->boxes[on - ON_NAME] : nullptr;
}

// how far along the text of the box under `r` the pointer is, in units.
static float along(const creation *k, const textbox *b, civue_rect r, float u,
                   double time) {
  return (k->pointer.x - (float)r.x0) / u - tween_at(&b->slide, time);
}

static void press(creation *k, int32_t on, const cirface_event *e, float u,
                  double time) {
  textbox *b = box_on(k, on);

  if (b && !(on == ON_CODE && k->sent)) {
    int32_t which = (int32_t)(b - k->boxes);

    focus_on(k, which, time);
    textbox_press(b, along(k, b, hit_of(k, ON_NAME + which), u, time),
                  (e->mods & CIRFACE_MOD_SHIFT) != 0, time);
    return;
  }

  // lazer's overlay takes the focus of a box a press was not on.
  focus_on(k, FOCUS_NONE, time);

  if (on >= ON_START && on <= ON_REGISTER) {
    tween_to(&k->buttons[on - ON_START].scale, time, 0.9f, 0, 4000,
             EASE_OUT_QUINT);
  }
  else if (on == ON_LOGO) {
    tween_to(&k->bounce, time, 0.9f, 0, 1000, EASE_OUT);
  }
}

// lazer's OnDrag of its OsuLogo, which starts past the ClickDragDistance of
// its framework: the further, the less it follows.
static void pull(creation *k, const frame *f) {
  // the pixels to a unit of the logo itself, a tenth of the overlay's.
  float unit = LOGO * f->u / 242.5f;
  float dx = k->pointer.x - k->grabbed.x;
  float dy = k->pointer.y - k->grabbed.y;

  if (!k->pulling && hypotf(dx, dy) <= 10) {
    return;
  }

  float far = hypotf(dx, dy) / unit;
  float kept = far > 0 ? powf(far, 0.6f) / far : 0;

  k->pulling = true;
  k->pull = (aoku_vec2){dx * kept / f->u, dy * kept / f->u};
}

static void let_go(creation *k, double time) {
  if (!k->pulling) {
    return;
  }

  k->pulling = false;
  tween_set(&k->back_x, k->pull.x);
  tween_set(&k->back_y, k->pull.y);
  tween_to(&k->back_x, time, 0, 0, 800, EASE_OUT_ELASTIC);
  tween_to(&k->back_y, time, 0, 0, 800, EASE_OUT_ELASTIC);
}

static void key(creation *k, const cirface_event *e, double time) {
  textbox *b = k->focus >= 0 ? &k->boxes[k->focus] : nullptr;

  if (e->key == CIRFACE_KEY_ESCAPE) {
    if (!e->repeat) {
      creation_show(k, false, time);
    }

    return;
  }

  // the form takes nothing while the site is asked.
  if (k->screen == SCREEN_ENTRY && k->waiting) {
    return;
  }

  if (e->key == CIRFACE_KEY_TAB) {
    if (k->screen == SCREEN_ENTRY && b) {
      int32_t step = e->mods & CIRFACE_MOD_SHIFT ? 2 : 1;

      focus_on(k, (k->focus + step) % 3, time);
    }

    return;
  }

  if (e->key == CIRFACE_KEY_ENTER || e->key == CIRFACE_KEY_PAD_ENTER) {
    // lazer's boxes let go of the focus as they are committed.
    if (!e->repeat && b) {
      textbox_feedback(b, TEXTBOX_SOUND_CONFIRM, time);
      focus_on(k, FOCUS_NONE, time);
    }

    return;
  }

  if (!b) {
    return;
  }

  textbox_key(b, e, time);

  if (k->focus == FOCUS_CODE) {
    code_typed(k, time);
  }
}

bool creation_event(creation *k, const cirface_event *e,
                    const creation_place *at, double time) {
  frame f = lay(at);

  if (e->kind == CIRFACE_EVENT_POINTER) {
    k->pointer = (aoku_vec2){e->x, e->y};
  }

  if (!k->open) {
    return false;
  }

  switch (e->kind) {
    case CIRFACE_EVENT_POINTER: {
      textbox *b = box_on(k, k->pressed);

      if (b) {
        int32_t which = (int32_t)(b - k->boxes);

        textbox_drag(b, along(k, b, hit_of(k, ON_NAME + which), f.u, time),
                     time);
      }
      else if (k->pressed == ON_LOGO) {
        pull(k, &f);
      }

      hover(k, &f);
      return true;
    }

    case CIRFACE_EVENT_BUTTON_DOWN: {
      if (e->button != 0) {
        return true;
      }

      int32_t on = where(k, &f);

      k->pressed = on;
      k->grabbed = k->pointer;
      k->closing = on == ON_NOTHING;
      press(k, on, e, f.u, time);
      hover(k, &f);
      return true;
    }

    case CIRFACE_EVENT_BUTTON_UP: {
      int32_t pressed = k->pressed;

      if (e->button != 0 || pressed == ON_UNHELD) {
        return true;
      }

      k->pressed = ON_UNHELD;

      if (pressed >= ON_START && pressed <= ON_REGISTER) {
        tween_to(&k->buttons[pressed - ON_START].scale, time, 1, 0, 1000,
                 EASE_OUT_ELASTIC);
      }
      else if (pressed == ON_LOGO) {
        tween_to(&k->bounce, time, 1, 0, 500, EASE_OUT_ELASTIC);
        let_go(k, time);
      }

      int32_t on = where(k, &f);

      // a click is a press and a release over the same thing.
      if (pressed > ON_BODY && on == pressed) {
        click(k, pressed, time);
      }
      else if (k->closing && on == ON_NOTHING) {
        creation_show(k, false, time);
      }

      k->closing = false;
      hover(k, &f);
      return true;
    }

    // lazer's overlays take the wheel only where they are.
    case CIRFACE_EVENT_SCROLL:
      return in(box(&f, 0, 0, WIDTH, HEIGHT), k->pointer);

    case CIRFACE_EVENT_KEY_DOWN:
      key(k, e, time);
      return true;

    // a key let go is everyone's.
    default:
      return false;
  }
}

/* ========================================================================== */
/* drawing.                                                                   */
/* ========================================================================== */

// writes `text` from `x` and `y` units, the top of its line, with lazer's
// shadow under it. returns its width in units.
static float write(creation *k, const frame *f, const char *text, float x,
                   float y, float size, float weight, civue_color color,
                   float anchor) {
  aoku_vec2 at = spot(f, x, y + size / 2);

  return canvas_text(k->c, text, at,
                     (canvas_style){.size = size * f->u,
                                    .weight = weight,
                                    .anchor = anchor,
                                    .shadow = true},
                     color) /
         f->u;
}

// lazer's TextFlowContainer: words put on a line while it has room, some of
// them links.
typedef struct {
  creation *k;
  const frame *f;
  double time;
  // the top left of its first line, and the room there is.
  float x, y, width;
  float size;
  // nothing is written, it is only measured.
  bool quiet;
  // where the next word goes, and how high the line it is on.
  float pen, down, line;
} flow;

static void flow_say(flow *w, const char *text, civue_color color, float weight,
                     int32_t link) {
  creation *k = w->k;

  if (link >= 0 && !w->quiet) {
    paint_to(&k->tints[link], w->time,
             k->over == link ? rgb(YELLOW, 1) : rgb(BLUE, 1), 500,
             EASE_OUT_QUINT);
    color = paint_at(&k->tints[link], w->time);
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

    float wide = measure(k->c, word, w->size, weight, w->f->u);

    if (w->pen > 0 && w->pen + wide > w->width) {
      w->pen = 0;
      w->down += w->size;
    }

    float x = w->x + w->pen;
    float y = w->y + w->down;

    if (!w->quiet) {
      write(k, w->f, word, x, y, w->size, weight, color, 0);

      if (link >= 0) {
        add_hit(k, link, box(w->f, x, y, x + wide, y + w->size));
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

static flow flow_of(creation *k, const frame *f, float y, float size,
                    bool quiet, double time) {
  return (flow){.k = k,
                .f = f,
                .time = time,
                .x = PAD,
                .y = y,
                .width = INSIDE,
                .size = size,
                .quiet = quiet};
}

// lazer's AddErrors: each a paragraph of its own, in red.
static void flow_faults(flow *w, const char faults[ONLINE_FAULTS][256]) {
  for (uint32_t i = 0; i < ONLINE_FAULTS && faults[i][0]; i++) {
    flow_paragraph(w);
    flow_say(w, faults[i], rgb(RED, 1), 400, -1);
  }
}

// lazer's OsuTextBox outside an overlay that has colours of its own.
static void draw_field(creation *k, const frame *f, int32_t which, float y,
                       const char *placeholder, double time) {
  civue_rect r = box(f, PAD, y, COLUMN - PAD, y + FIELD);
  textbox_look look = TEXTBOX_LOOK;

  look.unfocused = rgb(0x000000, 0.5f);
  look.focused = rgb(0x4d4d4d, 0.8f);
  look.middle = FIELD / 2;
  look.border = true;
  look.placeholder = placeholder;
  textbox_draw(&k->boxes[which], &look, r, f->u, time);
  add_hit(k, ON_NAME + which, r);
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

// lazer's SettingsButton with its top at `y`: it keeps the margins of the
// settings inside those of the screen.
static void draw_button(creation *k, const frame *f, int32_t on, float y,
                        const char *text, uint32_t colour, float aside,
                        double time) {
  button *b = &k->buttons[on - ON_START];
  civue_rect r =
    box(f, 2 * PAD + aside, y, COLUMN - 2 * PAD + aside, y + FIELD);

  draw_rounded(k->c, r, text, rgb(colour, 1), k->over == on, true, &b->scale,
               &b->color, b->flashed, f->u, time);
  add_hit(k, on, r);
}

// the logo in the 150 units lazer leaves it, from `top`.
static void draw_logo(creation *k, const frame *f, float top, float alpha,
                      double time) {
  aoku_vec2 away = k->pulling ? k->pull
                              : (aoku_vec2){tween_at(&k->back_x, time),
                                            tween_at(&k->back_y, time)};
  aoku_vec2 at = spot(f, COLUMN / 2 + away.x, top + 75 + away.y);
  float radius = LOGO * f->u * tween_at(&k->bounce, time);

  if (k->now.logo) {
    k->now.logo(k->now.logo_ctx, at, radius, alpha, tween_at(&k->flash, time),
                time);
  }

  add_hit(
    k, ON_LOGO,
    (civue_rect){at.x - radius, at.y - radius, at.x + radius, at.y + radius});
}

// lazer's ScreenWelcome.
static void draw_welcome(creation *k, const frame *f, float alpha,
                         double time) {
  float y = PAD;

  draw_logo(k, f, y, alpha, time);
  y += 150 + 5;
  write(k, f, "New Player Registration", COLUMN / 2, y, 24, 300, CANVAS_WHITE,
        0.5f);
  y += 24 + 5;
  write(k, f, "let's get you started", COLUMN / 2, y, 12, 400, CANVAS_WHITE,
        0.5f);
  y += 12 + 5 + 120;
  draw_button(k, f, ON_START, y, "Let's create an account!", BLUE3, 0, time);
}

// lazer's ScreenWarning, for who signed in here before.
static void draw_warning(creation *k, const frame *f, float alpha,
                         double time) {
  civue_draw_list *d = &k->c->list;
  float y = PAD;

  // the stripes of a build of lazer's developers, along its top and its
  // bottom: half the size of their picture, as lazer draws what is not
  // named for two pixels a unit.
  if (k->stripes.texture) {
    float half = (float)k->stripes.width / 4;
    float high = (float)k->stripes.height / 2;

    civue_dl_image(d, k->stripes.texture,
                   box(f, COLUMN / 2 - half, 0, COLUMN / 2 + half, high),
                   (float[4]){0, 0, 1, 1}, 1, 0, false);
    civue_dl_image(
      d, k->stripes.texture,
      box(f, COLUMN / 2 - half, HEIGHT - high, COLUMN / 2 + half, HEIGHT),
      (float[4]){0, 0, 1, 1}, 1, 0, false);
  }

  draw_logo(k, f, y, alpha, time);
  y += 150 + 7;
  write(k, f, "Warning! \xe6\xb3\xa8\xe6\x84\x8f\xef\xbc\x81", COLUMN / 2, y,
        28, 300, rgb(RED, 1), 0.5f);
  y += 28 + 7;

  flow told = flow_of(k, f, y, 12, false, time);

  flow_say(&told, "Are you ", CANVAS_WHITE, 400, -1);
  flow_say(&told, k->now.account->provided, rgb(BLUE_LIGHT, 1), 400, -1);
  flow_say(&told, "? osu! has a policy of ", CANVAS_WHITE, 400, -1);
  flow_say(&told, "one account per person!", rgb(YELLOW, 1), 400, -1);
  flow_say(&told,
           " Please be aware that creating more than one account per person "
           "may result in ",
           CANVAS_WHITE, 400, -1);
  flow_say(&told, "permanent deactivation of accounts", rgb(YELLOW, 1), 400,
           -1);
  flow_say(&told, ".", CANVAS_WHITE, 400, -1);
  y = flow_bottom(&told) + 7 + 50;
  draw_button(k, f, ON_HELP, y, "Help, I can't access my account!", BLUE3, 0,
              time);
  // the next is 5 units into the room of this one, as a SettingsButton is.
  y += FIELD + 7 - 5;
  draw_button(k, f, ON_ACCEPT, y, "I understand. This account isn't for me.",
              PINK3, 0, time);
  y += FIELD - 5 + 7 + 20;

  // a line as wide as what it says, in the middle.
  static const char *const PARTS[] = {
    "Need further assistance? Contact us via our ", "support system", "."};
  float wide = 0;

  for (uint32_t i = 0; i < countof(PARTS); i++) {
    wide += measure(k->c, PARTS[i], 12, 400, f->u);
  }

  flow more = flow_of(k, f, y, 12, false, time);

  more.x = (COLUMN - wide) / 2;
  more.width = INFINITY;
  flow_say(&more, PARTS[0], CANVAS_WHITE, 400, -1);
  flow_say(&more, PARTS[1], CANVAS_WHITE, 400, ON_SUPPORT);
  flow_say(&more, PARTS[2], CANVAS_WHITE, 400, -1);
}

// lazer's CapsWarning on the right of the box at `y`, while it is typed in.
static void draw_caps(creation *k, const frame *f, float y, double time) {
  bool capped = k->now.caps && k->focus == FOCUS_PASSWORD;
  float x = COLUMN - PAD - 10 - 10;

  if (capped != k->capped) {
    k->capped = capped;
    tween_to(&k->caps, time, capped ? 1 : 0, 0, 250, EASE_OUT_QUINT);
  }

  canvas_icon(k->c, ICON_EXCLAMATION, spot(f, x, y + FIELD / 2), 20 * f->u,
              rgb(YELLOW_LIGHT, tween_at(&k->caps, time)));

  if (capped) {
    add_hit(k, ON_CAPS, box(f, x - 10, y + 10, x + 10, y + FIELD - 10));
  }
}

// lazer's ScreenEntry.
static void draw_entry(creation *k, const frame *f, double time) {
  const online_faults *faults = &k->faults;
  float y = PAD + 10;

  write(k, f, "Let's create an account!", COLUMN / 2, y, 20, 400, CANVAS_WHITE,
        0.5f);
  y += 20 + 10 + 10;
  draw_field(k, f, FOCUS_NAME, y, "username", time);
  y += FIELD + 10;

  flow name = flow_of(k, f, y, 12, false, time);

  flow_say(&name,
           "This will be your public presence. No profanity, no "
           "impersonation. Avoid exposing your own personal details, too!",
           CANVAS_WHITE, 400, -1);
  flow_faults(&name, faults->name);
  y = flow_bottom(&name) + 10;
  draw_field(k, f, FOCUS_EMAIL, y, "email address", time);
  y += FIELD + 10;

  flow email = flow_of(k, f, y, 12, false, time);

  flow_say(&email,
           "Will be used for notifications, account verification and in the "
           "case you forget your password. No spam, ever.",
           CANVAS_WHITE, 400, -1);
  flow_say(&email, " Make sure to get it right!", CANVAS_WHITE, 700, -1);
  flow_faults(&email, faults->email);
  y = flow_bottom(&email) + 10;
  draw_field(k, f, FOCUS_PASSWORD, y, "password", time);
  draw_caps(k, f, y, time);
  y += FIELD + 10;

  // from orange red to yellow green as it gets to 8 characters.
  uint32_t typed = k->boxes[FOCUS_PASSWORD].count;
  civue_color enough = typed ? mix(rgb(0xff4500, 1), rgb(0x9acd32, 1),
                                   eased(EASE_IN, fminf((float)typed / 8, 1)))
                             : CANVAS_WHITE;
  flow password = flow_of(k, f, y, 12, false, time);

  flow_say(&password, "At least ", CANVAS_WHITE, 400, -1);
  flow_say(&password, "8 characters long", enough, 400, -1);
  flow_say(&password,
           ". Choose something long but also something you will remember, "
           "like a line from your favourite song.",
           CANVAS_WHITE, 400, -1);

  // what is wrong with all of it is said in the place of what is wrong
  // with the password.
  if (faults->message[0]) {
    flow_paragraph(&password);
    flow_say(&password, faults->message, rgb(RED, 1), 400, -1);
  }
  else {
    flow_faults(&password, faults->password);
  }

  y = flow_bottom(&password) + 10 + 20;
  draw_button(k, f, ON_REGISTER, y, "Register", BLUE3, shake(time - k->shaken),
              time);

  // lazer's LoadingLayer over the screen: nothing of it is clicked.
  tween_toward(&k->loading, time, k->waiting ? 1 : 0, 250, EASE_OUT_QUINT);

  float loading = tween_at(&k->loading, time);

  if (k->waiting) {
    k->nhits = 0;
  }

  spinner_layer(&k->spin, k->c, box(f, 0, 0, COLUMN, HEIGHT), 0, f->u, loading,
                time);
}

// lazer's SecondFactorAuthForm from `top`, drawn unless `quiet`. returns
// where it ends.
static float verify_form(creation *k, const frame *f, float top, bool quiet,
                         double time) {
  bool mail = k->now.account->method != ACCOUNT_BY_TOTP;
  const char *error = k->now.account->error;
  flow told = flow_of(k, f, top, 16, quiet, time);

  flow_say(&told,
           mail ? "An email has been sent to you with a verification code. "
                  "Enter the code."
                : "Please enter the code from your authenticator app.",
           CANVAS_WHITE, 400, -1);

  float y = flow_bottom(&told) + GAP;

  if (!quiet) {
    draw_field(k, f, FOCUS_CODE, y, "Enter code", time);
  }

  flow more = flow_of(k, f, y + FIELD + GAP, 16, quiet, time);

  if (mail) {
    flow_say(&more,
             "Make sure to check your spam folder if you can't find the "
             "email.",
             CANVAS_WHITE, 400, -1);
    flow_paragraph(&more);
    flow_say(&more,
             "If you can't access your email or have forgotten what you "
             "used, please follow the ",
             CANVAS_WHITE, 400, -1);
    flow_say(&more, "email recovery process here", CANVAS_WHITE, 400,
             ON_RECOVER);
    flow_say(&more, ". You can also ", CANVAS_WHITE, 400, -1);
    flow_say(&more, "request another code", CANVAS_WHITE, 400, ON_REISSUE);
    flow_say(&more, " or ", CANVAS_WHITE, 400, -1);
  }
  else {
    flow_say(&more, "If you can't access your app, you can ", CANVAS_WHITE, 400,
             -1);
  }

  flow_say(&more, "sign out", CANVAS_WHITE, 400, ON_SIGN_OUT);
  flow_say(&more, ".", CANVAS_WHITE, 400, -1);
  y = flow_bottom(&more);

  if (error[0]) {
    flow wrong = flow_of(k, f, y + GAP, 12, quiet, time);

    flow_say(&wrong, error, rgb(RED, 1), 400, -1);
    y = flow_bottom(&wrong);
  }

  return y;
}

// lazer's ScreenEmailVerification: its form in the middle of the screen.
static void draw_verify(creation *k, const frame *f, double time) {
  float high = verify_form(k, f, 0, true, time);
  float top = (HEIGHT - high) / 2;

  verify_form(k, f, top, false, time);

  // nothing of it is clicked while another code is asked for.
  if (k->now.account->reissuing) {
    k->nhits = 0;
    spinner_layer(&k->spin, k->c,
                  box(f, PAD, top - GAP, COLUMN - PAD, top + high + GAP), 0,
                  f->u, 1, time);
  }
}

// how much of `screen` is there: the one left goes first, then the next
// comes.
static float screen_alpha(const creation *k, int32_t screen, double time) {
  float since = (float)((time - k->turned) / TURN);

  if (screen == k->screen) {
    return clampf(k->resumed ? since : since - 1, 0, 1);
  }

  return screen == k->from ? 1 - clampf(since, 0, 1) : 0;
}

static void draw_screen(creation *k, const frame *f, int32_t screen,
                        double time) {
  float alpha = screen_alpha(k, screen, time);
  uint32_t first = k->c->list.quads.len;
  uint32_t hits = k->nhits;

  if (alpha <= 0) {
    return;
  }

  switch (screen) {
    case SCREEN_WELCOME:
      draw_welcome(k, f, alpha, time);
      break;

    case SCREEN_WARNING:
      draw_warning(k, f, alpha, time);
      break;

    case SCREEN_ENTRY:
      draw_entry(k, f, time);
      break;

    case SCREEN_VERIFY:
      draw_verify(k, f, time);
      break;

    default:
      break;
  }

  canvas_fade_since(k->c, first, alpha);

  // only the one shown is clicked.
  if (screen != k->screen) {
    k->nhits = hits;
  }
}

// lazer's AccountCreationBackground: its picture filling the overlay from
// its right, coming from 40 units aside then going 80 units and back.
static void draw_back(creation *k, const frame *f, double time) {
  static constexpr double FIRST = 5000;
  static constexpr double LOOP = 10000;
  static constexpr float FAR = 80;
  double since = time - k->born;

  if (!k->back.texture || since < 0) {
    return;
  }

  float scale =
    fmaxf(WIDTH / (float)k->back.width, HEIGHT / (float)k->back.height);
  float w = (float)k->back.width * scale, h = (float)k->back.height * scale;
  float x;

  if (since < FIRST) {
    x = FAR / 2 * (1 - eased(EASE_OUT_QUINT, (float)(since / FIRST)));
  }
  else {
    double phase = fmod(since - FIRST, LOOP * 2);
    float there = eased(EASE_IN_OUT_SINE, (float)(fmod(phase, LOOP) / LOOP));

    x = FAR * (phase < LOOP ? there : 1 - there);
  }

  civue_dl_image(
    &k->c->list, k->back.texture,
    box(f, WIDTH - w + x, (HEIGHT - h) / 2, WIDTH + x, (HEIGHT + h) / 2),
    (float[4]){0, 0, 1, 1},
    eased(EASE_OUT_QUINT, clampf((float)(since / (FIRST / 4)), 0, 1)), 0,
    false);
}

// what the pointer rests on for a tooltip.
static const char *tip_text(int32_t on) {
  return on == ON_CAPS ? "Caps Lock is active" : "";
}

void creation_draw(creation *k, const creation_place *at, double time) {
  canvas *c = k->c;
  civue_draw_list *d = &c->list;
  frame f = lay(at);
  float alpha = tween_at(&k->alpha, time);

  k->nhits = 0;

  if (!k->told || (!k->open && alpha <= 0)) {
    return;
  }

  uint32_t first = d->quads.len;
  civue_rect r = box(&f, 0, 0, WIDTH, HEIGHT);
  float round = 10 * f.u;

  shape_shadow(c, r, 0, round, 5 * f.u, true, rgb(0x000000, 0.2f));
  civue_dl_push_clip(d, r);
  civue_dl_push_round(d, r, (float[4]){round, round, round, round});
  civue_dl_fill(d, r, 0, rgb(0x000000, 0.6f));
  draw_back(k, &f, time);
  civue_dl_fill(d, box(&f, 0, 0, COLUMN, HEIGHT), 0, rgb(0x000000, 0.9f));

  if (k->from != SCREEN_NONE) {
    draw_screen(k, &f, k->from, time);
  }

  draw_screen(k, &f, k->screen, time);
  civue_dl_pop_round(d);
  civue_dl_pop_clip(d);
  canvas_fade_since(c, first, alpha);

  // what moved under a still pointer is hovered too.
  hover(k, &f);
  tip_follow(&k->tip,
             k->pressed == ON_UNHELD && k->over == ON_CAPS ? ON_CAPS : TIP_NONE,
             k->pointer, f.u, time);
  tip_draw(c, &k->tip, tip_text(k->tip.last), k->pointer, f.u, at->width,
           at->height, time);
}

/* ========================================================================== */
/* the overlay.                                                               */
/* ========================================================================== */

void creation_set(creation *k, const creation_state *s, double time) {
  const account_view *v = s->account;

  k->now = *s;

  if (!k->told) {
    k->told = true;
    k->state = v->state;
    k->refusals = v->refusals;
    k->tries = v->tries;
  }

  if (v->refusals != k->refusals) {
    k->refusals = v->refusals;

    if (k->waiting) {
      refused(k, &v->faults, time);
    }
  }

  // a code the site answered leaves its box to start over.
  if (k->screen == SCREEN_VERIFY && v->state == ACCOUNT_VERIFYING &&
      v->tries != k->tries) {
    k->tries = v->tries;
    k->sent = false;
    textbox_set(&k->boxes[FOCUS_CODE], "", false, time);
    focus_on(k, k->open ? FOCUS_CODE : FOCUS_NONE, time);
  }

  if (v->state == k->state) {
    return;
  }

  k->state = v->state;

  switch (v->state) {
    case ACCOUNT_CONNECTING:
      k->signing = k->waiting;
      break;

    case ACCOUNT_VERIFYING:
      if (k->open && k->screen == SCREEN_ENTRY) {
        go(k, SCREEN_VERIFY, time);
      }

      break;

    case ACCOUNT_ONLINE:
      creation_show(k, false, time);
      break;

    case ACCOUNT_OFFLINE:
      // lazer leaves its spinner there when who was made cannot sign in,
      // and its code asked for when they sign out. the form comes back
      // instead, with what the site said.
      if (k->screen == SCREEN_VERIFY && k->open) {
        go(k, SCREEN_ENTRY, time);
      }
      else if (k->waiting && k->signing) {
        k->waiting = k->signing = false;
        snprintf(k->faults.message, sizeof k->faults.message, "%s", v->error);
      }

      break;

    default:
      break;
  }
}

void creation_show(creation *k, bool open, double time) {
  if (open == k->open) {
    return;
  }

  k->open = open;
  k->sounds |= open ? LOGIN_SOUND_POP_IN : LOGIN_SOUND_POP_OUT;
  tween_to(&k->alpha, time, open ? 1 : 0, 0, open ? MOVE : 100,
           open ? EASE_OUT_QUINT : EASE_NONE);
  k->pressed = ON_UNHELD;
  k->over = ON_NOTHING;
  k->closing = false;
  let_go(k, time);
  tip_drop(&k->tip);

  for (uint32_t i = 0; i < countof(k->buttons); i++) {
    tween_to(&k->buttons[i].scale, time, 1, 0, 1000, EASE_OUT_ELASTIC);
  }

  // no password is kept by what is not shown.
  if (!open) {
    focus_on(k, FOCUS_NONE, time);
    textbox_set(&k->boxes[FOCUS_PASSWORD], "", false, time);
    return;
  }

  // its picture comes with it the first time.
  if (!isfinite(k->born)) {
    k->born = time;
    k->back = canvas_image_built(k->c, "Textures/Backgrounds/registration.jpg");
    k->stripes = canvas_image_built(k->c, "Textures/Menu/dev-build-footer.png");
  }

  // lazer comes back to its welcome from whatever screen it was left on.
  if (k->screen != SCREEN_WELCOME) {
    k->from = SCREEN_NONE;
    k->screen = SCREEN_WELCOME;
    k->turned = time;
    k->resumed = true;
    k->waiting = k->signing = false;
  }
}

bool creation_shown(const creation *k) {
  return k->open;
}

bool creation_asked(creation *k, creation_request *out) {
  if (!k->nasked) {
    return false;
  }

  *out = k->asked[0];
  k->nasked--;
  memmove(k->asked, k->asked + 1, k->nasked * sizeof *k->asked);
  // no password is left behind.
  memset_s(&k->asked[k->nasked], sizeof *k->asked, 0, sizeof *k->asked);
  return true;
}

uint32_t creation_sounds(creation *k) {
  uint32_t sounds = k->sounds;

  for (uint32_t i = 0; i < FOCUS_COUNT; i++) {
    uint32_t typed = textbox_sounds(&k->boxes[i]);

    for (uint32_t bit = 0; bit < TEXTBOX_SOUND_COUNT; bit++) {
      sounds |= typed & 1u << bit ? (uint32_t)LOGIN_SOUND_TYPE << bit : 0;
    }
  }

  k->sounds = 0;
  return sounds;
}

void creation_pose(creation *k, uint32_t screen, double time) {
  // long enough ago for all of it to be still.
  double then = time - 10000;

  creation_show(k, true, then);
  k->born = then;

  if (screen != SCREEN_WELCOME) {
    go(k, screen > SCREEN_VERIFY ? SCREEN_ENTRY : (int32_t)screen, then);
  }

  // someone who typed what the site would not have.
  if (screen == 4) {
    textbox_set(&k->boxes[FOCUS_NAME], k->now.account->provided, false, then);
    textbox_set(&k->boxes[FOCUS_EMAIL], "peppy@example.com", false, then);
    textbox_set(&k->boxes[FOCUS_PASSWORD], "hunter2", false, then);
    k->faults = k->now.account->faults;
  }
  else if (screen == 5) {
    k->waiting = true;
    tween_set(&k->loading, 1);
  }
  else if (screen == 6) {
    focus_on(k, FOCUS_PASSWORD, then);
    k->capped = k->now.caps;
    tween_set(&k->caps, k->capped ? 1 : 0);
  }

  k->sounds = 0;
}

creation *creation_new(canvas *c) {
  static const account_view NOBODY = {};
  creation *k = calloc(1, sizeof *k);

  if (!k) {
    return nullptr;
  }

  k->c = c;
  k->now.account = &NOBODY;
  k->pointer = (aoku_vec2){-1000, -1000};
  k->over = ON_NOTHING;
  k->pressed = ON_UNHELD;
  k->focus = FOCUS_NONE;
  k->from = SCREEN_NONE;
  k->turned = -INFINITY;
  k->resumed = true;
  k->shaken = -INFINITY;
  k->born = INFINITY;
  tween_set(&k->bounce, 1);
  tip_init(&k->tip);
  spinner_init(&k->spin, c);

  for (uint32_t i = 0; i < FOCUS_COUNT; i++) {
    textbox_init(&k->boxes[i], c, FIELD / 2, 10, 0);
  }

  k->boxes[FOCUS_PASSWORD].flags = TEXTBOX_PASSWORD;

  for (uint32_t i = 0; i < countof(k->buttons); i++) {
    tween_set(&k->buttons[i].scale, 1);
    k->buttons[i].flashed = -INFINITY;
  }

  return k;
}

void creation_free(creation *k) {
  if (!k) {
    return;
  }

  for (uint32_t i = 0; i < FOCUS_COUNT; i++) {
    textbox_free(&k->boxes[i]);
  }

  spinner_free(&k->spin, k->c);
  canvas_image_free(k->c, &k->back);
  canvas_image_free(k->c, &k->stripes);
  free(k);
}

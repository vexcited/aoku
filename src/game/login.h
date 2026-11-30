#ifndef AOKU_LOGIN_H
#define AOKU_LOGIN_H

#include "account.h"
#include "canvas.h"

#include <cirface/cirface.h>

// lazer's LoginOverlay: the form that signs in, the code the site waits
// for, and the player once they are in. it asks nothing of the site, what
// it wants done is asked of whoever shows it. it reads no clock, every call
// is given the time it happens at, as the main screen.

typedef struct login login;

typedef enum : uint8_t {
  LOGIN_NONE,
  // signs in as `name` with `secret`.
  LOGIN_SIGN_IN,
  // `secret` is the code the site waits for.
  LOGIN_VERIFY,
  LOGIN_SIGN_OUT,
  // another code by email, and a code by email instead of an authenticator.
  LOGIN_REISSUE,
  LOGIN_FALL_BACK,
  // how the player is seen by the others, `status`.
  LOGIN_STATUS,
  // the name, then the login, is kept or not: `on`.
  LOGIN_SAVE_NAME,
  LOGIN_SAVE_LOGIN,
  // `url` is opened, at once, or once lazer's question about leaving for a
  // browser is answered.
  LOGIN_OPEN,
  LOGIN_OPEN_ASKED,
  // lazer's AccountCreationOverlay, its UserProfileOverlay, and its
  // RankingsOverlay on the country of the player.
  LOGIN_REGISTER,
  LOGIN_PROFILE,
  LOGIN_RANKINGS,
} login_ask;

// lazer's UserAction, less its last.
typedef enum : uint8_t {
  LOGIN_ONLINE,
  LOGIN_DO_NOT_DISTURB,
  LOGIN_APPEAR_OFFLINE,
} login_status;

typedef struct {
  login_ask ask;
  char name[ACCOUNT_FIELD], secret[ACCOUNT_FIELD];
  login_status status;
  bool on;
  const char *url;
} login_request;

// who there is, as of this frame.
typedef struct {
  // what must outlive the overlay.
  const account_view *account;
  // their pictures, any nullptr without one: the last is the flag of their
  // team.
  const canvas_image *avatar, *cover, *team;
  // lazer's SaveUsername, SavePassword and UserOnlineStatus.
  bool save_name, save_login;
  login_status status;
  // caps lock is on.
  bool caps;
} login_state;

// where it is drawn: `unit` pixels to a unit of lazer, against the `right`
// of the surface, under the `top` the toolbar leaves.
typedef struct {
  float unit, right, top;
} login_place;

// what it wants heard, a bit each. those of a text box come last, in their
// order.
enum {
  LOGIN_SOUND_POP_IN = 1 << 0,
  LOGIN_SOUND_POP_OUT = 1 << 1,
  LOGIN_SOUND_HOVER = 1 << 2,
  LOGIN_SOUND_SELECT = 1 << 3,
  LOGIN_SOUND_BUTTON_HOVER = 1 << 4,
  LOGIN_SOUND_BUTTON_SELECT = 1 << 5,
  LOGIN_SOUND_CHECK_ON = 1 << 6,
  LOGIN_SOUND_CHECK_OFF = 1 << 7,
  LOGIN_SOUND_OPEN = 1 << 8,
  LOGIN_SOUND_CLOSE = 1 << 9,
  // lazer's context menu: UI/menu-open, UI/menu-open-select and
  // UI/menu-close.
  LOGIN_SOUND_MENU_OPEN = 1 << 10,
  LOGIN_SOUND_MENU_SELECT = 1 << 11,
  LOGIN_SOUND_MENU_CLOSE = 1 << 12,
  LOGIN_SOUND_TYPE = 1 << 13,
  LOGIN_SOUND_COUNT = 23,
};

// an overlay drawing on `c`, which must outlive it. it starts closed.
login *login_new(canvas *c);
void login_free(login *l);
void login_set(login *l, const login_state *s, double time);
void login_show(login *l, bool open, double time);
[[gnu::pure]] bool login_shown(const login *l);
// how much of it is there, from 0 to 1.
[[gnu::pure]] float login_presence(const login *l, double time);
// a key, a move of the pointer, a button or the wheel. false when it is
// not for the overlay: it is closed, or the pointer is on the toolbar.
bool login_event(login *l, const cirface_event *e, const login_place *at,
                 double time);
// adds it at `time` to the list of the canvas.
void login_draw(login *l, const login_place *at, double time);
// what was asked since the last call, one at a time. false when nothing
// is left. a secret is the caller's to wipe.
bool login_asked(login *l, login_request *out);
// the LOGIN_SOUND bits asked since the last call.
uint32_t login_sounds(login *l);

#endif

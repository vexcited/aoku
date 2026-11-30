#ifndef AOKU_CREATION_H
#define AOKU_CREATION_H

#include "account.h"
#include "canvas.h"

#include <cirface/cirface.h>

// lazer's AccountCreationOverlay: its welcome, its warning to who already
// has an account, the form an account is made with, and the code of the
// email the site sends after. it asks nothing of the site, what it wants
// done is asked of whoever shows it. it reads no clock, every call is given
// the time it happens at, as the login overlay.

typedef struct creation creation;

typedef enum : uint8_t {
  CREATION_NONE,
  // an account of `name` is made, with `email` and `secret`.
  CREATION_REGISTER,
  // `secret` is the code the site waits for.
  CREATION_VERIFY,
  // another code by email.
  CREATION_REISSUE,
  CREATION_SIGN_OUT,
  // `url` is opened.
  CREATION_OPEN,
} creation_ask;

typedef struct {
  creation_ask ask;
  char name[ACCOUNT_FIELD], email[ACCOUNT_FIELD], secret[ACCOUNT_FIELD];
  char url[1024];
} creation_request;

// who there is, as of this frame.
typedef struct {
  // what must outlive the overlay.
  const account_view *account;
  // caps lock is on.
  bool caps;
  // draws the logo of the game about `at`, its ring `radius` pixels out,
  // with `light` of what a press leaves on it.
  void (*logo)(void *ctx, aoku_vec2 at, float radius, float alpha, float light,
               double time);
  void *logo_ctx;
} creation_state;

// where it is drawn: `unit` pixels to a unit of lazer, in the middle of a
// surface `width` by `height` pixels.
typedef struct {
  float unit, width, height;
} creation_place;

// an overlay drawing on `c`, which must outlive it. it starts closed.
creation *creation_new(canvas *c);
void creation_free(creation *k);
void creation_set(creation *k, const creation_state *s, double time);
// lazer's Show, which starts from its welcome, and its Hide.
void creation_show(creation *k, bool open, double time);
[[gnu::pure]] bool creation_shown(const creation *k);
// a key, a move of the pointer, a button or the wheel. false when it is
// closed: nothing is for what is under it while it is open.
bool creation_event(creation *k, const cirface_event *e,
                    const creation_place *at, double time);
// adds it at `time` to the list of the canvas.
void creation_draw(creation *k, const creation_place *at, double time);
// what was asked since the last call, one at a time. false when nothing
// is left. a secret is the caller's to wipe.
bool creation_asked(creation *k, creation_request *out);
// the LOGIN_SOUND bits asked since the last call.
uint32_t creation_sounds(creation *k);
// a picture of one of its screens is wanted: 0 its welcome, 1 its warning,
// 2 its form, 3 its code, 4 its form with what the site refused, 5 its
// form while the site is asked and 6 its form as its password is typed,
// each as it is once it settled.
void creation_pose(creation *k, uint32_t screen, double time);

#endif

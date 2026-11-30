#ifndef AOKU_ACCOUNT_H
#define AOKU_ACCOUNT_H

#include "online.h"

#include <stddef.h>

// lazer's APIAccess: the player signed in on the site of osu!, on a thread
// of its own that asks the site what it has to, and two more that listen to
// it as lazer's sockets do. nothing here reads or writes a file: what lazer
// keeps in its game.ini is given and taken back.

typedef struct account account;

// what a name, an email or a password is held in: lazer's OsuTextBox takes
// a thousand characters, of four bytes at most.
static constexpr size_t ACCOUNT_FIELD = 4 * 1000 + 1;

// lazer's APIState, in its order.
typedef enum : uint8_t {
  // nobody is signed in, and nothing is there to sign in with.
  ACCOUNT_OFFLINE,
  // the site cannot be reached, and is asked again in a while.
  ACCOUNT_FAILING,
  // signed in, but for a code the site waits for.
  ACCOUNT_VERIFYING,
  ACCOUNT_CONNECTING,
  ACCOUNT_ONLINE,
} account_state;

// lazer's SessionVerificationMethod.
typedef enum : uint8_t {
  ACCOUNT_BY_NOTHING,
  ACCOUNT_BY_TOTP,
  ACCOUNT_BY_MAIL,
} account_method;

// what is known of the player, as of a look.
typedef struct {
  account_state state;
  // where the code the site waits for comes from.
  account_method method;
  // who they are: nobody while offline, the name they gave while the site
  // has not said, then what it says once `known`.
  online_user user;
  bool known;
  // their ranks, once `ranked`.
  online_ranks ranks;
  bool ranked;
  // the name last signed in with, which lazer's form starts with.
  char provided[ACCOUNT_FIELD];
  // lazer's LastLoginError, empty without one.
  char error[256];
  // another code is being asked for.
  bool reissuing;
  // the codes the site answered so far: a form starts over after each.
  uint32_t tries;
  // goes up when who they follow changed.
  uint32_t befriended;
  // lazer's CreateAccount is asked: an account is being made.
  bool registering;
  // how many it was not made for, and why the last was not.
  uint32_t refusals;
  online_faults faults;
} account_view;

typedef enum : uint8_t {
  ACCOUNT_AVATAR,
  ACCOUNT_COVER,
  // the flag of their team, for who has one.
  ACCOUNT_TEAM,
  ACCOUNT_PICTURES,
} account_picture;

typedef struct {
  // lazer's Username and Token of its game.ini, either empty or nullptr
  // when it has none.
  const char *username, *token;
  // its WasSupporter, for who is shown until the site says.
  bool supporter;
  // the milliseconds a connection that failed waits before another, lazer's
  // five seconds when 0.
  uint32_t retry;
  // the same of a socket, which waits half as much more after each failure:
  // lazer's three seconds when 0.
  uint32_t redial;
} account_config;

// starts its thread, which signs in at once when there is a token to.
account *account_new(const account_config *config);
// waits for what its thread is asking to end.
void account_free(account *a);
// what is known now. false when nothing changed since the last look, `out`
// being left as it was.
bool account_look(account *a, account_view *out);
// lazer's Login, while offline.
void account_sign_in(account *a, const char *username, const char *password);
// lazer's CreateAccount, while offline: an account is made, then signed in
// with. the view says when it was not.
void account_register(account *a, const char *email, const char *username,
                      const char *password);
// lazer's AuthenticateSecondFactor, while verifying.
void account_verify(account *a, const char *code);
// lazer's Logout.
void account_sign_out(account *a);
// another code by email, and a code by email instead of an authenticator.
void account_reissue(account *a);
void account_fall_back(account *a);
// the token as lazer writes its Token, empty without one. false when it is
// the one of the last call.
bool account_token(account *a, char *out, size_t size);
// lazer's AccessToken: what a request is signed with now, empty when nobody
// is signed in. false while it is not known, another being asked for.
bool account_access(account *a, char *out, size_t size);
// lazer's Friends: at most `max` of the players they follow, by what each
// is on the site. returns how many.
uint32_t account_friends(account *a, int64_t *out, uint32_t max);
// lazer's UserOnlineStatus and its UserOnlineActivity: what the others see
// of the player, told to the site when it changes.
void account_show(account *a, online_status status,
                  const online_activity *activity);
// a picture of the player that came since the last call, premultiplied
// rgba8 the caller frees. false when none did.
bool account_take(account *a, account_picture which, uint8_t **rgba,
                  uint32_t *width, uint32_t *height);

#endif

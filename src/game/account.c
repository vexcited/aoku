#include "account.h"

#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

// lazer waits that long before it tries a failed connection again.
static constexpr uint32_t RETRY = 5000;
// its OAuthToken is no longer valid that many seconds before it expires.
static constexpr int64_t MARGIN = 30;
// no side of a picture is over that many pixels.
static constexpr uint32_t MOST[ACCOUNT_PICTURES] = {
  [ACCOUNT_AVATAR] = 512,
  [ACCOUNT_COVER] = 2048,
  [ACCOUNT_TEAM] = 256,
};
// lazer waits that long before it opens a socket again, half as much more
// after each failure, and never over two minutes.
static constexpr uint32_t REDIAL = 3000;
static constexpr uint32_t REDIAL_MOST = 120000;
// the milliseconds a socket is listened to before what changed is looked
// at.
static constexpr uint32_t HEARING = 250;

typedef struct {
  uint8_t *rgba;
  uint32_t width, height;
  // it is to be asked for, and it came.
  bool wanted, ready;
} picture;

// one of lazer's two sockets, on a thread of its own.
typedef struct {
  account *of;
  pthread_t thread;
  bool started, hub;
} follower;

struct account {
  pthread_t thread;
  pthread_mutex_t lock;
  // what wakes its thread, and what wakes those of its sockets.
  pthread_cond_t woken, stirred;
  bool started, stop;
  uint32_t retry, redial;
  follower ear, hub;
  // what the others are to see.
  online_status status;
  online_activity activity;

  account_view view;
  // goes up with every change of the view, and what the last look saw.
  atomic_uint changes;
  uint32_t seen;

  online_token token;
  bool token_changed;
  char username[ACCOUNT_FIELD], password[ACCOUNT_FIELD], code[16];
  // who an account is to be made for, an email with it.
  char email[ACCOUNT_FIELD], wanted[ACCOUNT_FIELD], chosen[ACCOUNT_FIELD];
  // goes up when the player signs out: what was asked before is for nobody.
  uint32_t generation;
  bool reissue, fall_back, ranks, befriend;
  // who the player follows, from malloc.
  int64_t *friends;
  uint32_t nfriends;
  picture pictures[ACCOUNT_PICTURES];
};

static void changed(account *a) {
  atomic_fetch_add(&a->changes, 1);
}

static void state_to(account *a, account_state state) {
  if (a->view.state != state) {
    a->view.state = state;
    changed(a);
    pthread_cond_broadcast(&a->stirred);
  }
}

static void say(account *a, const char *error) {
  snprintf(a->view.error, sizeof a->view.error, "%s", error);
  changed(a);
}

static bool valid(const online_token *t) {
  return t->access[0] && t->expiry - (int64_t)online_now() > MARGIN;
}

// lazer's HasLogin.
static bool has_login(const account *a) {
  return a->token.access[0] || (a->username[0] && a->password[0]);
}

// lazer's OAuthToken.Parse: an access token, when it expires and a refresh
// token, with bars between them.
static bool token_parse(const char *text, online_token *out) {
  const char *first = text ? strchr(text, '|') : nullptr;
  const char *second = first ? strchr(first + 1, '|') : nullptr;
  char *end = nullptr;

  *out = (online_token){};

  if (!second || first == text ||
      (size_t)(first - text) >= sizeof out->access ||
      strlen(second + 1) >= sizeof out->refresh) {
    return false;
  }

  long long expiry = strtoll(first + 1, &end, 10);

  if (end != second) {
    return false;
  }

  memcpy(out->access, text, (size_t)(first - text));
  snprintf(out->refresh, sizeof out->refresh, "%s", second + 1);
  out->expiry = expiry;
  return true;
}

static void forget_token(account *a) {
  if (a->token.access[0] || a->token.refresh[0]) {
    a->token = (online_token){};
    a->token_changed = true;
  }
}

static void keep_token(account *a, const online_token *fresh) {
  a->token = *fresh;
  a->token_changed = true;
}

static void drop_pictures(account *a) {
  for (uint32_t i = 0; i < ACCOUNT_PICTURES; i++) {
    free(a->pictures[i].rgba);
    a->pictures[i] = (picture){};
  }
}

// lazer's Logout: nothing is left to sign in with, and its LastLoginError
// stays for its form to show.
static void sign_out(account *a) {
  a->password[0] = 0;
  a->code[0] = 0;
  forget_token(a);
  a->view.user = (online_user){};
  a->view.known = false;
  a->view.ranked = false;
  a->view.ranks = (online_ranks){};
  a->view.method = ACCOUNT_BY_NOTHING;
  a->view.reissuing = false;
  a->view.registering = false;
  a->reissue = a->fall_back = a->ranks = a->befriend = false;
  free(a->friends);
  a->friends = nullptr;
  a->nfriends = 0;
  a->view.befriended++;
  memset(a->chosen, 0, sizeof a->chosen);
  a->generation++;
  drop_pictures(a);
  state_to(a, ACCOUNT_OFFLINE);
  changed(a);
  pthread_cond_broadcast(&a->stirred);
}

static account_method method_of(const char *named) {
  return !strcmp(named, "totp")   ? ACCOUNT_BY_TOTP
         : !strcmp(named, "mail") ? ACCOUNT_BY_MAIL
                                  : ACCOUNT_BY_NOTHING;
}

// what the site could not say now and may say later.
static bool passing(const online_reply *r) {
  return r->outcome == ONLINE_UNREACHED || r->status >= 500;
}

static struct timespec after(uint32_t ms) {
  struct timeval now;
  struct timespec until;

  gettimeofday(&now, nullptr);

  uint64_t micros = (uint64_t)now.tv_usec + (uint64_t)ms * 1000;

  until.tv_sec = now.tv_sec + (time_t)(micros / 1000000);
  until.tv_nsec = (long)(micros % 1000000) * 1000;
  return until;
}

// waits `ms` milliseconds, less when it is woken. the lock is held on both
// sides of it.
static void rest(account *a, uint32_t ms) {
  struct timespec until = after(ms);

  pthread_cond_timedwait(&a->woken, &a->lock, &until);
}

// another token for the one that expired. false when there is none after
// it, the state saying why.
static bool renew(account *a) {
  uint32_t generation = a->generation;
  online_token fresh;
  char refresh[sizeof a->token.refresh];

  memcpy(refresh, a->token.refresh, sizeof refresh);
  pthread_mutex_unlock(&a->lock);

  online_reply reply = online_refresh(refresh, &fresh);

  pthread_mutex_lock(&a->lock);

  if (generation != a->generation) {
    return false;
  }

  if (reply.outcome == ONLINE_DONE) {
    keep_token(a, &fresh);
    return true;
  }

  // lazer forgets the player when the site cannot be reached here. the
  // token is kept instead, for when it can.
  if (passing(&reply)) {
    state_to(a, ACCOUNT_FAILING);
    return false;
  }

  forget_token(a);
  return false;
}

// lazer's attemptConnect, from any state but online: a token, then who it
// signs in, or the code the site waits for.
static void connect(account *a) {
  uint32_t generation = a->generation;

  // lazer's placeholder: the name given, until the site says who.
  if (!a->view.known && !a->view.user.name[0]) {
    snprintf(a->view.user.name, sizeof a->view.user.name, "%s", a->username);
    changed(a);
  }

  if (!valid(&a->token)) {
    if (a->token.refresh[0] && !renew(a) &&
        (generation != a->generation || a->view.state == ACCOUNT_FAILING)) {
      return;
    }
  }

  if (!valid(&a->token)) {
    state_to(a, ACCOUNT_CONNECTING);
    say(a, "");

    if (!a->username[0] || !a->password[0]) {
      say(a, a->username[0] ? "Missing password." : "Missing username.");
      sign_out(a);
      return;
    }

    char username[sizeof a->username], password[sizeof a->password];
    online_token fresh;

    memcpy(username, a->username, sizeof username);
    memcpy(password, a->password, sizeof password);
    pthread_mutex_unlock(&a->lock);

    online_reply reply = online_sign_in(username, password, &fresh);

    memset(password, 0, sizeof password);
    pthread_mutex_lock(&a->lock);

    if (generation != a->generation) {
      return;
    }

    if (reply.outcome != ONLINE_DONE) {
      say(a, reply.error);
      sign_out(a);
      return;
    }

    keep_token(a, &fresh);
  }

  char access[sizeof a->token.access];

  memcpy(access, a->token.access, sizeof access);

  if (a->view.state == ACCOUNT_VERIFYING) {
    char code[sizeof a->code];
    char method[8];

    if (!a->code[0]) {
      return;
    }

    memcpy(code, a->code, sizeof code);
    state_to(a, ACCOUNT_CONNECTING);
    say(a, "");
    pthread_mutex_unlock(&a->lock);

    online_reply reply = online_verify(access, code, method);

    pthread_mutex_lock(&a->lock);

    if (generation != a->generation) {
      return;
    }

    a->code[0] = 0;
    a->view.tries++;

    if (reply.outcome == ONLINE_DONE) {
      a->view.method = ACCOUNT_BY_NOTHING;
      a->ranks = a->befriend = true;
      state_to(a, ACCOUNT_ONLINE);
    }
    else if (passing(&reply)) {
      state_to(a, ACCOUNT_FAILING);
    }
    else {
      account_method asked = method_of(method);

      if (asked != ACCOUNT_BY_NOTHING) {
        a->view.method = asked;
        say(a, asked == ACCOUNT_BY_TOTP
                 ? "Must use timed one-time password to complete verification."
                 : "Must use e-mail to complete verification.");
      }
      else {
        say(a, reply.error);
      }

      state_to(a, ACCOUNT_VERIFYING);
    }

    return;
  }

  online_user user;

  state_to(a, ACCOUNT_CONNECTING);
  pthread_mutex_unlock(&a->lock);

  online_reply reply = online_me(access, &user);

  pthread_mutex_lock(&a->lock);

  if (generation != a->generation) {
    return;
  }

  if (reply.outcome == ONLINE_DONE) {
    a->view.user = user;
    a->view.known = true;
    a->view.method = method_of(user.verification);
    a->pictures[ACCOUNT_AVATAR].wanted = user.avatar[0] != 0;
    a->pictures[ACCOUNT_COVER].wanted = user.cover[0] != 0;
    a->pictures[ACCOUNT_TEAM].wanted = user.team[0] != 0;
    a->ranks = a->befriend = a->view.method == ACCOUNT_BY_NOTHING;
    changed(a);
    state_to(a, a->view.method == ACCOUNT_BY_NOTHING ? ACCOUNT_ONLINE
                                                     : ACCOUNT_VERIFYING);
  }
  else if (passing(&reply)) {
    state_to(a, ACCOUNT_FAILING);
  }
  else {
    // a login that is no longer one says nothing, as in lazer.
    if (reply.status != 401) {
      say(a, reply.error);
    }

    sign_out(a);
  }
}

// lazer's CreateAccount, then its Login as who was made.
static void enrol(account *a) {
  uint32_t generation = a->generation;
  char email[sizeof a->email], username[sizeof a->wanted];
  char password[sizeof a->chosen];
  online_faults faults;

  memcpy(email, a->email, sizeof email);
  memcpy(username, a->wanted, sizeof username);
  memcpy(password, a->chosen, sizeof password);
  memset(a->chosen, 0, sizeof a->chosen);
  pthread_mutex_unlock(&a->lock);

  online_reply reply = online_register(email, username, password, &faults);

  pthread_mutex_lock(&a->lock);

  if (generation == a->generation) {
    a->view.registering = false;

    if (reply.outcome == ONLINE_DONE) {
      memcpy(a->username, username, sizeof a->username);
      memcpy(a->password, password, sizeof a->password);
      snprintf(a->view.provided, sizeof a->view.provided, "%s", username);
      state_to(a, ACCOUNT_CONNECTING);
    }
    else {
      a->view.faults = faults;
      a->view.refusals++;
    }

    changed(a);
  }

  memset(password, 0, sizeof password);
}

// what is asked beside signing in, one thing at a time. false when nothing
// was left to ask.
static bool errand(account *a) {
  uint32_t generation = a->generation;
  char access[sizeof a->token.access];

  memcpy(access, a->token.access, sizeof access);

  if (a->view.state == ACCOUNT_VERIFYING && (a->reissue || a->fall_back)) {
    bool fall_back = a->fall_back;

    a->reissue = a->fall_back = false;
    pthread_mutex_unlock(&a->lock);

    online_reply reply =
      fall_back ? online_mail_fallback(access) : online_reissue(access);

    pthread_mutex_lock(&a->lock);

    if (generation != a->generation) {
      return true;
    }

    a->view.reissuing = false;

    if (fall_back && reply.outcome == ONLINE_DONE) {
      a->view.method = ACCOUNT_BY_MAIL;
    }
    else if (fall_back) {
      say(a, reply.error);
    }

    changed(a);
    return true;
  }

  for (uint32_t i = 0; i < ACCOUNT_PICTURES && a->view.known; i++) {
    picture *p = &a->pictures[i];
    char url[sizeof a->view.user.avatar];
    uint8_t *rgba = nullptr;
    uint32_t width = 0, height = 0;

    if (!p->wanted) {
      continue;
    }

    p->wanted = false;
    memcpy(url,
           i == ACCOUNT_AVATAR  ? a->view.user.avatar
           : i == ACCOUNT_COVER ? a->view.user.cover
                                : a->view.user.team,
           sizeof url);
    pthread_mutex_unlock(&a->lock);

    bool got = online_picture(url, MOST[i], &rgba, &width, &height);

    pthread_mutex_lock(&a->lock);

    if (!got) {
      return true;
    }

    if (generation != a->generation) {
      free(rgba);
      return true;
    }

    free(p->rgba);
    *p = (picture){rgba, width, height, .ready = true};
    changed(a);
    return true;
  }

  if (a->view.state == ACCOUNT_ONLINE && a->ranks) {
    int64_t id = a->view.user.id;
    online_ranks ranks;

    a->ranks = false;
    pthread_mutex_unlock(&a->lock);

    online_reply reply = online_ranks_of(access, id, &ranks);

    pthread_mutex_lock(&a->lock);

    if (generation == a->generation && reply.outcome == ONLINE_DONE) {
      a->view.ranks = ranks;
      a->view.ranked = true;
      changed(a);
    }

    return true;
  }

  // lazer's UpdateFriends, asked with who signed in.
  if (a->view.state == ACCOUNT_ONLINE && a->befriend) {
    int64_t *friends = nullptr;
    uint32_t count = 0;

    a->befriend = false;
    pthread_mutex_unlock(&a->lock);

    online_reply reply = online_friends(access, &friends, &count);

    pthread_mutex_lock(&a->lock);

    if (generation == a->generation && reply.outcome == ONLINE_DONE) {
      free(a->friends);
      a->friends = friends;
      a->nfriends = count;
      a->view.befriended++;
      changed(a);
    }
    else {
      free(friends);
    }

    return true;
  }

  return false;
}

// lazer's run, its sleeps being waits here: what changes wakes it.
static void *run(void *ctx) {
  account *a = ctx;

  pthread_mutex_lock(&a->lock);

  while (!a->stop) {
    if (a->view.state == ACCOUNT_FAILING) {
      uint32_t generation = a->generation;

      rest(a, a->retry);

      if (a->stop || generation != a->generation) {
        continue;
      }
    }

    if (!has_login(a)) {
      state_to(a, ACCOUNT_OFFLINE);

      if (a->view.registering) {
        enrol(a);
      }
      else {
        pthread_cond_wait(&a->woken, &a->lock);
      }

      continue;
    }

    if (a->view.state != ACCOUNT_ONLINE) {
      // the code is waited for, and what is asked meanwhile is.
      if (a->view.state == ACCOUNT_VERIFYING && !a->code[0]) {
        if (!errand(a)) {
          pthread_cond_wait(&a->woken, &a->lock);
        }

        continue;
      }

      connect(a);
      continue;
    }

    if (!valid(&a->token)) {
      // lazer's hard bail: without a token nobody is signed in.
      if (!renew(a) && a->view.state == ACCOUNT_ONLINE) {
        sign_out(a);
      }

      continue;
    }

    if (errand(a)) {
      continue;
    }

    int64_t left = a->token.expiry - (int64_t)online_now() - MARGIN;

    rest(a, (uint32_t)(left < 1 ? 1 : left > 60 ? 60 : left) * 1000);
  }

  pthread_mutex_unlock(&a->lock);
  return nullptr;
}

/* ========================================================================== */
/* what the site says between requests.                                       */
/* ========================================================================== */

// lazer's connectIfPossible: a socket is opened for who is signed in,
// verified or not.
static bool reachable(const account *a) {
  return (a->view.state == ACCOUNT_ONLINE ||
          a->view.state == ACCOUNT_VERIFYING) &&
         a->token.access[0];
}

// waits `ms` milliseconds, a quarter more or less as lazer does, unless
// whoever was signed in no longer is.
static void redial(account *a, uint32_t generation, uint32_t ms) {
  struct timespec until = after(ms * 3 / 4 + arc4random_uniform(ms / 2 + 1));

  while (!a->stop && generation == a->generation) {
    if (pthread_cond_timedwait(&a->stirred, &a->lock, &until) == ETIMEDOUT) {
      break;
    }
  }
}

static bool alike(const online_activity *a, const online_activity *b) {
  return a->doing == b->doing && a->beatmap == b->beatmap &&
         !strcmp(a->title, b->title) && !strcmp(a->player, b->player);
}

static bool over(const account *a, uint32_t generation) {
  return a->stop || generation != a->generation;
}

// listens to `line` until it breaks, which is true, or until nobody is
// there to listen for.
static bool attend(follower *f, online_line *line, uint32_t generation) {
  account *a = f->of;
  online_activity activity = {};
  online_status status = ONLINE_SEEN_ONLINE;
  // lazer says both once its hub is joined, the activity first.
  bool acted = false, stated = false;

  while (!over(a, generation)) {
    bool said = true;

    // nothing is said of a guest.
    if (f->hub && a->view.known &&
        (!acted || !alike(&activity, &a->activity))) {
      activity = a->activity;
      acted = true;
      pthread_mutex_unlock(&a->lock);
      said = online_show_activity(line, &activity);
      pthread_mutex_lock(&a->lock);
    }
    else if (f->hub && a->view.known && (!stated || status != a->status)) {
      status = a->status;
      stated = true;
      pthread_mutex_unlock(&a->lock);
      said = online_show_status(line, status);
      pthread_mutex_lock(&a->lock);
    }

    if (!said) {
      return true;
    }

    pthread_mutex_unlock(&a->lock);

    online_heard heard = online_hear(line, HEARING);

    pthread_mutex_lock(&a->lock);

    if (over(a, generation)) {
      break;
    }

    switch (heard) {
      case ONLINE_HUNG_UP:
        return true;

      case ONLINE_VERIFIED:
        // the code was given elsewhere: on the site, or in another osu!.
        if (a->view.state == ACCOUNT_VERIFYING) {
          a->code[0] = 0;
          a->view.method = ACCOUNT_BY_NOTHING;
          a->view.reissuing = false;
          a->reissue = a->fall_back = false;
          a->ranks = a->befriend = true;
          say(a, "");
          state_to(a, ACCOUNT_ONLINE);
          pthread_cond_broadcast(&a->woken);
        }

        break;

      case ONLINE_DISMISSED:
        // lazer heeds its hub whenever, and the site once it is online.
        if (f->hub || a->view.state == ACCOUNT_ONLINE) {
          sign_out(a);
          pthread_cond_broadcast(&a->woken);
          return false;
        }

        break;

      case ONLINE_QUIET:
        break;
    }
  }

  return false;
}

// lazer's PersistentEndpointClientConnector.
static void *follow(void *ctx) {
  follower *f = ctx;
  account *a = f->of;
  uint32_t delay = a->redial;

  pthread_mutex_lock(&a->lock);

  while (!a->stop) {
    if (!reachable(a)) {
      pthread_cond_wait(&a->stirred, &a->lock);
      continue;
    }

    uint32_t generation = a->generation;
    char access[sizeof a->token.access];

    memcpy(access, a->token.access, sizeof access);
    pthread_mutex_unlock(&a->lock);

    online_line *line = f->hub ? online_join(access) : online_listen(access);

    pthread_mutex_lock(&a->lock);

    if (!line) {
      redial(a, generation, delay);
      delay = delay * 3 / 2 > REDIAL_MOST ? REDIAL_MOST : delay * 3 / 2;
      continue;
    }

    bool broke = attend(f, line, generation);

    pthread_mutex_unlock(&a->lock);
    online_hang_up(line);
    pthread_mutex_lock(&a->lock);
    delay = a->redial;

    if (broke) {
      redial(a, generation, delay);
    }
  }

  pthread_mutex_unlock(&a->lock);
  return nullptr;
}

account *account_new(const account_config *config) {
  account *a = calloc(1, sizeof *a);

  if (!a) {
    return nullptr;
  }

  pthread_mutex_init(&a->lock, nullptr);
  pthread_cond_init(&a->woken, nullptr);
  pthread_cond_init(&a->stirred, nullptr);
  a->retry = config->retry ? config->retry : RETRY;
  a->redial = config->redial ? config->redial : REDIAL;
  a->status = ONLINE_SEEN_ONLINE;
  a->ear = (follower){.of = a};
  a->hub = (follower){.of = a, .hub = true};
  snprintf(a->username, sizeof a->username, "%s",
           config->username ? config->username : "");
  snprintf(a->view.provided, sizeof a->view.provided, "%s", a->username);
  token_parse(config->token, &a->token);

  // lazer's early call: who is shown while the site has not said.
  if (has_login(a)) {
    snprintf(a->view.user.name, sizeof a->view.user.name, "%s", a->username);
    a->view.user.supporter = config->supporter;
    a->view.state = ACCOUNT_CONNECTING;
  }

  // the first look sees what there is.
  a->seen = UINT32_MAX;
  a->started = !pthread_create(&a->thread, nullptr, run, a);
  a->ear.started = !pthread_create(&a->ear.thread, nullptr, follow, &a->ear);
  a->hub.started = !pthread_create(&a->hub.thread, nullptr, follow, &a->hub);
  return a;
}

void account_free(account *a) {
  if (!a) {
    return;
  }

  pthread_mutex_lock(&a->lock);
  a->stop = true;
  pthread_cond_broadcast(&a->woken);
  pthread_cond_broadcast(&a->stirred);
  pthread_mutex_unlock(&a->lock);

  if (a->started) {
    pthread_join(a->thread, nullptr);
  }

  if (a->ear.started) {
    pthread_join(a->ear.thread, nullptr);
  }

  if (a->hub.started) {
    pthread_join(a->hub.thread, nullptr);
  }

  drop_pictures(a);
  free(a->friends);
  memset(a->password, 0, sizeof a->password);
  memset(a->chosen, 0, sizeof a->chosen);
  memset(&a->token, 0, sizeof a->token);
  pthread_cond_destroy(&a->woken);
  pthread_cond_destroy(&a->stirred);
  pthread_mutex_destroy(&a->lock);
  free(a);
}

bool account_look(account *a, account_view *out) {
  uint32_t changes = atomic_load(&a->changes);

  if (changes == a->seen) {
    return false;
  }

  pthread_mutex_lock(&a->lock);
  a->seen = atomic_load(&a->changes);
  *out = a->view;
  pthread_mutex_unlock(&a->lock);
  return true;
}

void account_sign_in(account *a, const char *username, const char *password) {
  pthread_mutex_lock(&a->lock);

  if (a->view.state == ACCOUNT_OFFLINE) {
    snprintf(a->username, sizeof a->username, "%s", username);
    snprintf(a->password, sizeof a->password, "%s", password);
    snprintf(a->view.provided, sizeof a->view.provided, "%s", a->username);

    // shown as connecting before its thread gets to it.
    if (has_login(a)) {
      state_to(a, ACCOUNT_CONNECTING);
    }

    changed(a);
    pthread_cond_broadcast(&a->woken);
  }

  pthread_mutex_unlock(&a->lock);
}

void account_register(account *a, const char *email, const char *username,
                      const char *password) {
  pthread_mutex_lock(&a->lock);

  if (a->view.state == ACCOUNT_OFFLINE && !a->view.registering) {
    snprintf(a->email, sizeof a->email, "%s", email);
    snprintf(a->wanted, sizeof a->wanted, "%s", username);
    snprintf(a->chosen, sizeof a->chosen, "%s", password);
    a->view.registering = true;
    a->view.faults = (online_faults){};
    changed(a);
    pthread_cond_broadcast(&a->woken);
  }

  pthread_mutex_unlock(&a->lock);
}

void account_verify(account *a, const char *code) {
  pthread_mutex_lock(&a->lock);

  if (a->view.state == ACCOUNT_VERIFYING) {
    snprintf(a->code, sizeof a->code, "%s", code);
    pthread_cond_broadcast(&a->woken);
  }

  pthread_mutex_unlock(&a->lock);
}

void account_sign_out(account *a) {
  pthread_mutex_lock(&a->lock);
  sign_out(a);
  pthread_cond_broadcast(&a->woken);
  pthread_mutex_unlock(&a->lock);
}

void account_reissue(account *a) {
  pthread_mutex_lock(&a->lock);

  if (a->view.state == ACCOUNT_VERIFYING) {
    a->reissue = true;
    a->view.reissuing = true;
    changed(a);
    pthread_cond_broadcast(&a->woken);
  }

  pthread_mutex_unlock(&a->lock);
}

void account_fall_back(account *a) {
  pthread_mutex_lock(&a->lock);

  if (a->view.state == ACCOUNT_VERIFYING) {
    a->fall_back = true;
    pthread_cond_broadcast(&a->woken);
  }

  pthread_mutex_unlock(&a->lock);
}

bool account_token(account *a, char *out, size_t size) {
  bool fresh = false;

  pthread_mutex_lock(&a->lock);

  if (a->token_changed) {
    a->token_changed = false;
    fresh = true;

    if (a->token.access[0]) {
      snprintf(out, size, "%s|%lld|%s", a->token.access,
               (long long)a->token.expiry, a->token.refresh);
    }
    else if (size) {
      out[0] = 0;
    }
  }

  pthread_mutex_unlock(&a->lock);
  return fresh;
}

bool account_access(account *a, char *out, size_t size) {
  bool known = true;

  pthread_mutex_lock(&a->lock);

  if (valid(&a->token)) {
    snprintf(out, size, "%s", a->token.access);
  }
  else {
    // lazer waits here for the token its refresh gives.
    known = a->view.state != ACCOUNT_CONNECTING;

    if (size) {
      out[0] = 0;
    }
  }

  pthread_mutex_unlock(&a->lock);
  return known;
}

uint32_t account_friends(account *a, int64_t *out, uint32_t max) {
  pthread_mutex_lock(&a->lock);

  uint32_t count = a->nfriends < max ? a->nfriends : max;

  if (count) {
    memcpy(out, a->friends, count * sizeof *out);
  }

  pthread_mutex_unlock(&a->lock);
  return count;
}

void account_show(account *a, online_status status,
                  const online_activity *activity) {
  pthread_mutex_lock(&a->lock);
  a->status = status;
  a->activity = (online_activity){.doing = activity->doing};

  if (activity->doing == ONLINE_PLAYING || activity->doing == ONLINE_WATCHING) {
    a->activity.beatmap = activity->beatmap;
    snprintf(a->activity.title, sizeof a->activity.title, "%s",
             activity->title);
  }

  if (activity->doing == ONLINE_WATCHING) {
    snprintf(a->activity.player, sizeof a->activity.player, "%s",
             activity->player);
  }

  pthread_mutex_unlock(&a->lock);
}

bool account_take(account *a, account_picture which, uint8_t **rgba,
                  uint32_t *width, uint32_t *height) {
  bool taken = false;

  pthread_mutex_lock(&a->lock);

  picture *p = &a->pictures[which];

  if (p->ready) {
    *rgba = p->rgba;
    *width = p->width;
    *height = p->height;
    *p = (picture){};
    taken = true;
  }

  pthread_mutex_unlock(&a->lock);
  return taken;
}

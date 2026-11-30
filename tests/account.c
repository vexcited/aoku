#include "account.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int failures;

#define CHECK(what)                                     \
  do {                                                  \
    if (!(what)) {                                      \
      printf("%s:%d: %s\n", __FILE__, __LINE__, #what); \
      failures++;                                       \
    }                                                   \
  } while (0)

// the site of osu!, as the tests have it answer.
static struct {
  pthread_mutex_t lock;
  double now;
  // nothing is answered.
  bool down;
  const char *password, *code;
  // how a session is to be verified, and what a wrong code is told to use.
  const char *method, *instead;
  // the refresh token it takes, nullptr for any.
  const char *refresh;
  bool verified;
  uint32_t tokens, asked_me, reissued, fell_back;
  // the accounts made, and the email of the last.
  uint32_t made;
  char email[64];
  // how long the name, the email and the password last asked with were.
  size_t lengths[3];
  // no socket opens.
  bool deaf;
  // what each socket says next, once.
  online_heard ear, hub;
  uint32_t listened, joined, hung;
  // what the hub was told, and how many times.
  online_status status;
  online_activity activity;
  uint32_t stated, acted;
} site = {.lock = PTHREAD_MUTEX_INITIALIZER, .now = 1000000};

// a socket hears what is said while it is the last one opened.
struct online_line {
  bool hub;
  uint32_t opened;
};

static online_reply answer(online_outcome outcome, long status,
                           const char *error) {
  online_reply reply = {.outcome = outcome, .status = status};

  snprintf(reply.error, sizeof reply.error, "%s", error);
  return reply;
}

static online_reply unreached(void) {
  return answer(ONLINE_UNREACHED, 0, "Couldn't connect to server");
}

static void give(online_token *out) {
  site.tokens++;
  *out = (online_token){.expiry = (int64_t)site.now + 86400};
  snprintf(out->access, sizeof out->access, "access-%u", site.tokens);
  snprintf(out->refresh, sizeof out->refresh, "refresh-%u", site.tokens);
}

double online_now(void) {
  pthread_mutex_lock(&site.lock);

  double now = site.now;

  pthread_mutex_unlock(&site.lock);
  return now;
}

online_reply online_sign_in(const char *username, const char *password,
                            online_token *out) {
  online_reply reply = {};

  pthread_mutex_lock(&site.lock);

  if (site.down) {
    reply = unreached();
  }
  else if (strcmp(username, "peppy") || strcmp(password, site.password)) {
    reply = answer(ONLINE_REFUSED, 400, "The user credentials were incorrect.");
  }
  else {
    site.verified = !site.method[0];
    give(out);
  }

  pthread_mutex_unlock(&site.lock);
  return reply;
}

online_reply online_register(const char *email, const char *username,
                             const char *password, online_faults *out) {
  online_reply reply = {};

  *out = (online_faults){};
  pthread_mutex_lock(&site.lock);
  site.lengths[0] = strlen(username);
  site.lengths[1] = strlen(email);
  site.lengths[2] = strlen(password);

  if (site.down) {
    reply = unreached();
  }
  else if (strcmp(username, "peppy")) {
    reply = answer(ONLINE_REFUSED, 422, "UnprocessableEntity");
    out->said = true;
    snprintf(out->name[0], sizeof out->name[0], "Username is already in use!");
    snprintf(out->password[0], sizeof out->password[0], "Too short.");
    snprintf(out->password[1], sizeof out->password[1], "Too plain.");
  }
  else {
    site.made++;
    site.password = "made-up";
    snprintf(site.email, sizeof site.email, "%s", email);
    (void)password;
  }

  pthread_mutex_unlock(&site.lock);
  return reply;
}

online_reply online_refresh(const char *refresh, online_token *out) {
  online_reply reply = {};

  pthread_mutex_lock(&site.lock);

  if (site.down) {
    reply = unreached();
  }
  else if (site.refresh && strcmp(refresh, site.refresh)) {
    reply = answer(ONLINE_REFUSED, 401, "invalid_request");
  }
  else {
    give(out);
  }

  pthread_mutex_unlock(&site.lock);
  return reply;
}

online_reply online_me(const char *access, online_user *out) {
  online_reply reply = {};

  pthread_mutex_lock(&site.lock);
  site.asked_me++;

  if (site.down) {
    reply = unreached();
  }
  else if (strncmp(access, "access-", 7)) {
    reply = answer(ONLINE_REFUSED, 401, "Unauthorized");
  }
  else {
    *out = (online_user){.id = 2, .supporter = true, .support_level = 3};
    snprintf(out->name, sizeof out->name, "peppy");
    snprintf(out->country, sizeof out->country, "AU");
    snprintf(out->avatar, sizeof out->avatar, "https://a.ppy.sh/2");
    out->teamed = true;
    snprintf(out->team, sizeof out->team, "https://assets.ppy.sh/teams/1");
    snprintf(out->verification, sizeof out->verification, "%s",
             site.verified ? "" : site.method);
  }

  pthread_mutex_unlock(&site.lock);
  return reply;
}

online_reply online_ranks_of(const char *access, int64_t id,
                             online_ranks *out) {
  (void)access;
  *out = (online_ranks){.global_rank = id == 2 ? 1234 : 0,
                        .country_rank = 56,
                        .global_percent = 0.1f};
  return (online_reply){};
}

online_reply online_friends(const char *access, int64_t **out,
                            uint32_t *count) {
  (void)access;
  *out = malloc(2 * sizeof **out);
  *count = *out ? 2 : 0;

  if (*out) {
    (*out)[0] = 3;
    (*out)[1] = 4;
  }

  return (online_reply){};
}

online_reply online_verify(const char *access, const char *code,
                           char method[8]) {
  online_reply reply = {};

  (void)access;
  pthread_mutex_lock(&site.lock);
  method[0] = 0;

  if (site.down) {
    reply = unreached();
  }
  else if (strcmp(code, site.code)) {
    reply = answer(ONLINE_REFUSED, 422, "Incorrect verification code");
    snprintf(method, 8, "%s", site.instead);
  }
  else {
    site.verified = true;
  }

  pthread_mutex_unlock(&site.lock);
  return reply;
}

online_reply online_reissue(const char *access) {
  (void)access;
  pthread_mutex_lock(&site.lock);
  site.reissued++;
  pthread_mutex_unlock(&site.lock);
  return (online_reply){};
}

online_reply online_mail_fallback(const char *access) {
  (void)access;
  pthread_mutex_lock(&site.lock);
  site.fell_back++;
  pthread_mutex_unlock(&site.lock);
  return (online_reply){};
}

bool online_picture(const char *url, uint32_t max, uint8_t **rgba,
                    uint32_t *width, uint32_t *height) {
  (void)max;

  if (!strcmp(url, "https://assets.ppy.sh/teams/1")) {
    *rgba = calloc(8, 4);
    *width = 4;
    *height = 2;
    return *rgba != nullptr;
  }

  if (strcmp(url, "https://a.ppy.sh/2")) {
    return false;
  }

  *rgba = calloc(4, 4);
  *width = *height = 2;
  return *rgba != nullptr;
}

static online_line *opened(bool hub) {
  online_line *line = nullptr;

  pthread_mutex_lock(&site.lock);

  uint32_t count = ++*(hub ? &site.joined : &site.listened);

  if (!site.deaf && (line = malloc(sizeof *line))) {
    *line = (online_line){hub, count};
  }

  pthread_mutex_unlock(&site.lock);
  return line;
}

online_line *online_listen(const char *access) {
  (void)access;
  return opened(false);
}

online_line *online_join(const char *access) {
  (void)access;
  return opened(true);
}

online_heard online_hear(online_line *l, uint32_t wait) {
  online_heard heard = ONLINE_QUIET;

  (void)wait;
  usleep(1000);
  pthread_mutex_lock(&site.lock);

  online_heard *said = l->hub ? &site.hub : &site.ear;

  if (l->opened == (l->hub ? site.joined : site.listened)) {
    heard = *said;
    *said = ONLINE_QUIET;
  }

  pthread_mutex_unlock(&site.lock);
  return heard;
}

bool online_show_status(online_line *l, online_status status) {
  pthread_mutex_lock(&site.lock);
  site.status = status;
  site.stated++;
  pthread_mutex_unlock(&site.lock);
  return l->hub;
}

bool online_show_activity(online_line *l, const online_activity *activity) {
  pthread_mutex_lock(&site.lock);
  site.activity = *activity;
  site.acted++;
  pthread_mutex_unlock(&site.lock);
  return l->hub;
}

void online_hang_up(online_line *l) {
  free(l);
  pthread_mutex_lock(&site.lock);
  site.hung++;
  pthread_mutex_unlock(&site.lock);
}

// has a socket say `heard` next.
static void says(bool hub, online_heard heard) {
  pthread_mutex_lock(&site.lock);
  *(hub ? &site.hub : &site.ear) = heard;
  pthread_mutex_unlock(&site.lock);
}

// waits until `*count` is `least` or over, for two seconds at most.
static bool counts(const uint32_t *count, uint32_t least) {
  for (uint32_t i = 0; i < 2000; i++) {
    pthread_mutex_lock(&site.lock);

    uint32_t now = *count;

    pthread_mutex_unlock(&site.lock);

    if (now >= least) {
      return true;
    }

    usleep(1000);
  }

  return false;
}

static void site_set(bool down, const char *method, const char *instead) {
  pthread_mutex_lock(&site.lock);
  site.down = down;
  site.method = method;
  site.instead = instead;
  site.password = "hunter2";
  site.code = "12345678";
  site.refresh = nullptr;
  site.deaf = false;
  site.ear = site.hub = ONLINE_QUIET;
  pthread_mutex_unlock(&site.lock);
}

// looks until the account is in `state`, for two seconds at most.
static bool reaches(account *a, account_view *v, account_state state) {
  for (uint32_t i = 0; i < 2000; i++) {
    account_look(a, v);

    if (v->state == state) {
      return true;
    }

    usleep(1000);
  }

  return false;
}

static bool comes(account *a, account_view *v,
                  bool (*there)(const account_view *)) {
  for (uint32_t i = 0; i < 2000; i++) {
    account_look(a, v);

    if (there(v)) {
      return true;
    }

    usleep(1000);
  }

  return false;
}

static bool ranked(const account_view *v) {
  return v->ranked;
}

static bool by_mail(const account_view *v) {
  return v->method == ACCOUNT_BY_MAIL;
}

static bool settled(const account_view *v) {
  return !v->reissuing;
}

static bool enrolled(const account_view *v) {
  return !v->registering;
}

int main(void) {
  account_view v = {};
  char token[9000];
  uint8_t *rgba = nullptr;
  uint32_t width = 0, height = 0;

  // nobody: offline, with the name lazer kept for its form.
  site_set(false, "", "");

  account *a = account_new(
    &(account_config){.username = "peppy", .retry = 20, .redial = 20});

  CHECK(a != nullptr);
  CHECK(reaches(a, &v, ACCOUNT_OFFLINE));
  CHECK(!strcmp(v.provided, "peppy"));
  CHECK(!v.user.name[0] && !v.known);
  CHECK(!account_token(a, token, sizeof token));

  // a wrong password is refused, with what the site says of it.
  account_sign_in(a, "peppy", "wrong");

  for (uint32_t i = 0; i < 2000 && !v.error[0]; i++) {
    account_look(a, &v);
    usleep(1000);
  }

  CHECK(reaches(a, &v, ACCOUNT_OFFLINE));
  CHECK(!strcmp(v.error, "The user credentials were incorrect."));
  CHECK(!account_token(a, token, sizeof token));

  // the right one signs in: who they are, their token, ranks and picture.
  account_sign_in(a, "peppy", "hunter2");
  CHECK(reaches(a, &v, ACCOUNT_ONLINE));
  CHECK(v.known && v.user.id == 2 && !strcmp(v.user.name, "peppy"));
  CHECK(!strcmp(v.user.country, "AU") && v.user.supporter);
  CHECK(!v.error[0]);
  CHECK(account_token(a, token, sizeof token));
  CHECK(!strcmp(token, "access-1|1086400|refresh-1"));
  CHECK(!account_token(a, token, sizeof token));
  CHECK(comes(a, &v, ranked));
  CHECK(v.ranks.global_rank == 1234 && v.ranks.country_rank == 56);

  // who they follow is asked for once they are signed in.
  int64_t followed[4] = {};
  uint32_t nfollowed = 0;

  for (uint32_t i = 0; i < 2000 && !nfollowed; i++) {
    nfollowed = account_friends(a, followed, 4);
    usleep(1000);
  }

  CHECK(nfollowed == 2 && followed[0] == 3 && followed[1] == 4);

  for (uint32_t i = 0; i < 2000 && !rgba; i++) {
    account_take(a, ACCOUNT_AVATAR, &rgba, &width, &height);
    usleep(1000);
  }

  CHECK(rgba && width == 2 && height == 2);
  CHECK(!account_take(a, ACCOUNT_COVER, &rgba, &width, &height));
  free(rgba);
  rgba = nullptr;

  for (uint32_t i = 0; i < 2000 && !rgba; i++) {
    account_take(a, ACCOUNT_TEAM, &rgba, &width, &height);
    usleep(1000);
  }

  CHECK(rgba && width == 4 && height == 2);
  free(rgba);
  CHECK(account_access(a, token, sizeof token) && !strcmp(token, "access-1"));

  // both sockets open, and the hub is told what the others see: nothing
  // being done first, then that they are online.
  CHECK(counts(&site.listened, 1) && counts(&site.joined, 1));
  CHECK(counts(&site.acted, 1) && counts(&site.stated, 1));
  CHECK(site.activity.doing == ONLINE_IDLE);
  CHECK(site.status == ONLINE_SEEN_ONLINE);

  // then what changes, and only that.
  online_activity playing = {.doing = ONLINE_PLAYING, .beatmap = 75};

  snprintf(playing.title, sizeof playing.title, "Kenji Ninuma - DISCO PRINCE");
  account_show(a, ONLINE_SEEN_ONLINE, &playing);
  CHECK(counts(&site.acted, 2));
  CHECK(site.activity.doing == ONLINE_PLAYING && site.activity.beatmap == 75);
  CHECK(!strcmp(site.activity.title, "Kenji Ninuma - DISCO PRINCE"));
  account_show(a, ONLINE_SEEN_BUSY, &playing);
  CHECK(counts(&site.stated, 2));
  CHECK(site.status == ONLINE_SEEN_BUSY && site.acted == 2);

  // a hub that hangs up is joined again, and told it all again.
  says(true, ONLINE_HUNG_UP);
  CHECK(counts(&site.joined, 2));
  CHECK(counts(&site.acted, 3) && counts(&site.stated, 3));
  CHECK(site.status == ONLINE_SEEN_BUSY && site.listened == 1);

  // signing out forgets it, and leaves both.
  uint32_t hung = site.hung;

  account_sign_out(a);
  CHECK(reaches(a, &v, ACCOUNT_OFFLINE));
  CHECK(!v.known && !v.user.name[0] && !v.ranked);
  CHECK(!account_friends(a, followed, 4));
  CHECK(account_token(a, token, sizeof token) && !token[0]);
  CHECK(account_access(a, token, sizeof token) && !token[0]);
  CHECK(counts(&site.hung, hung + 2));
  account_free(a);

  // the site ends the session: nobody is signed in.
  a = account_new(&(account_config){.username = "peppy",
                                    .token = "access-9|2000000|refresh-9",
                                    .retry = 20,
                                    .redial = 20});
  CHECK(reaches(a, &v, ACCOUNT_ONLINE));
  says(false, ONLINE_DISMISSED);
  CHECK(reaches(a, &v, ACCOUNT_OFFLINE));
  CHECK(account_token(a, token, sizeof token) && !token[0]);
  account_free(a);

  // sockets that do not open are tried again, and nobody is signed out.
  pthread_mutex_lock(&site.lock);
  site.deaf = true;
  site.listened = site.joined = 0;
  pthread_mutex_unlock(&site.lock);
  a = account_new(&(account_config){.username = "peppy",
                                    .token = "access-9|2000000|refresh-9",
                                    .retry = 20,
                                    .redial = 20});
  CHECK(reaches(a, &v, ACCOUNT_ONLINE));
  CHECK(counts(&site.listened, 3) && counts(&site.joined, 3));
  account_look(a, &v);
  CHECK(v.state == ACCOUNT_ONLINE);
  account_free(a);

  // lazer's token signs in at once, under the name kept with it.
  site_set(false, "", "");
  a = account_new(&(account_config){.username = "peppy",
                                    .token = "access-9|2000000|refresh-9",
                                    .retry = 20,
                                    .redial = 20});
  account_look(a, &v);
  CHECK(v.state == ACCOUNT_CONNECTING || v.state == ACCOUNT_ONLINE);
  CHECK(!strcmp(v.user.name, "peppy"));
  CHECK(reaches(a, &v, ACCOUNT_ONLINE));
  CHECK(!account_token(a, token, sizeof token));
  account_free(a);

  // one the site no longer takes signs nobody in, without a word.
  a = account_new(&(account_config){.username = "peppy",
                                    .token = "stale|2000000|refresh-9",
                                    .retry = 20,
                                    .redial = 20});
  CHECK(reaches(a, &v, ACCOUNT_OFFLINE));
  CHECK(!v.error[0]);
  CHECK(account_token(a, token, sizeof token) && !token[0]);
  account_free(a);

  // an expired one whose refresh is refused asks for the password, as
  // lazer does.
  pthread_mutex_lock(&site.lock);
  site.refresh = "refresh-0";
  pthread_mutex_unlock(&site.lock);
  a = account_new(&(account_config){.username = "peppy",
                                    .token = "access-9|5|refresh-9",
                                    .retry = 20,
                                    .redial = 20});
  CHECK(reaches(a, &v, ACCOUNT_OFFLINE));
  CHECK(!strcmp(v.error, "Missing password."));
  account_free(a);

  // a site that cannot be reached keeps the token, and is asked again.
  site_set(true, "", "");
  a = account_new(&(account_config){.username = "peppy",
                                    .token = "access-9|5|refresh-9",
                                    .retry = 20,
                                    .redial = 20});
  CHECK(reaches(a, &v, ACCOUNT_FAILING));
  CHECK(!account_token(a, token, sizeof token));
  site_set(false, "", "");
  CHECK(reaches(a, &v, ACCOUNT_ONLINE));
  CHECK(account_token(a, token, sizeof token) && !strncmp(token, "access-", 7));
  account_free(a);

  // a code by email: a wrong one is told so, another is asked for, and the
  // right one signs in.
  site_set(false, "mail", "");
  a = account_new(&(account_config){.retry = 20, .redial = 20});
  CHECK(reaches(a, &v, ACCOUNT_OFFLINE));
  account_sign_in(a, "peppy", "hunter2");
  CHECK(reaches(a, &v, ACCOUNT_VERIFYING));
  CHECK(v.method == ACCOUNT_BY_MAIL && v.known && !v.ranked);
  account_verify(a, "00000000");

  for (uint32_t i = 0; i < 2000 && !v.error[0]; i++) {
    account_look(a, &v);
    usleep(1000);
  }

  CHECK(!strcmp(v.error, "Incorrect verification code"));
  CHECK(v.state == ACCOUNT_VERIFYING);
  account_reissue(a);
  account_look(a, &v);
  CHECK(comes(a, &v, settled));
  CHECK(site.reissued == 1);
  account_verify(a, "12345678");
  CHECK(reaches(a, &v, ACCOUNT_ONLINE));
  CHECK(v.method == ACCOUNT_BY_NOTHING && !v.error[0]);
  CHECK(comes(a, &v, ranked));
  account_free(a);

  // the code is given elsewhere: the site says so, and they are in. it
  // signs nobody out before that, which the hub does.
  site_set(false, "mail", "");
  a = account_new(&(account_config){.retry = 20, .redial = 20});
  CHECK(reaches(a, &v, ACCOUNT_OFFLINE));
  account_sign_in(a, "peppy", "hunter2");
  CHECK(reaches(a, &v, ACCOUNT_VERIFYING));
  says(false, ONLINE_DISMISSED);
  usleep(50000);
  account_look(a, &v);
  CHECK(v.state == ACCOUNT_VERIFYING);
  says(false, ONLINE_VERIFIED);
  CHECK(reaches(a, &v, ACCOUNT_ONLINE));
  CHECK(v.method == ACCOUNT_BY_NOTHING && !v.error[0]);
  CHECK(comes(a, &v, ranked));
  account_sign_out(a);
  CHECK(reaches(a, &v, ACCOUNT_OFFLINE));

  uint32_t joined = site.joined;

  account_sign_in(a, "peppy", "hunter2");
  CHECK(reaches(a, &v, ACCOUNT_VERIFYING));
  CHECK(counts(&site.joined, joined + 1));
  says(true, ONLINE_DISMISSED);
  CHECK(reaches(a, &v, ACCOUNT_OFFLINE));
  account_free(a);

  // an authenticator: an email is asked for instead, and a wrong code may
  // be told which of the two it must be.
  site_set(false, "totp", "totp");
  a = account_new(&(account_config){.retry = 20, .redial = 20});
  CHECK(reaches(a, &v, ACCOUNT_OFFLINE));
  account_sign_in(a, "peppy", "hunter2");
  CHECK(reaches(a, &v, ACCOUNT_VERIFYING));
  CHECK(v.method == ACCOUNT_BY_TOTP);
  account_fall_back(a);
  CHECK(comes(a, &v, by_mail));
  CHECK(site.fell_back == 1);
  account_verify(a, "000000");

  for (uint32_t i = 0; i < 2000 && !v.error[0]; i++) {
    account_look(a, &v);
    usleep(1000);
  }

  CHECK(v.method == ACCOUNT_BY_TOTP);
  CHECK(!strcmp(v.error,
                "Must use timed one-time password to complete verification."));

  // signing out while a code is waited for.
  account_sign_out(a);
  CHECK(reaches(a, &v, ACCOUNT_OFFLINE));
  CHECK(v.method == ACCOUNT_BY_NOTHING);
  account_free(a);

  // an account the site does not make says why, and one it does not answer
  // for says nothing.
  site_set(false, "mail", "");
  a = account_new(&(account_config){.retry = 20, .redial = 20});
  CHECK(reaches(a, &v, ACCOUNT_OFFLINE));
  CHECK(!v.registering && !v.refusals);
  account_register(a, "cookie@example.com", "cookiezi", "made-up");
  account_look(a, &v);
  CHECK(v.registering);
  CHECK(comes(a, &v, enrolled));
  CHECK(v.state == ACCOUNT_OFFLINE && v.refusals == 1 && v.faults.said);
  CHECK(!strcmp(v.faults.name[0], "Username is already in use!"));
  CHECK(!strcmp(v.faults.password[1], "Too plain.") && !v.faults.email[0][0]);
  site_set(true, "mail", "");
  account_register(a, "peppy@example.com", "peppy", "made-up");
  CHECK(comes(a, &v, enrolled));
  CHECK(v.state == ACCOUNT_OFFLINE && v.refusals == 2 && !v.faults.said);
  CHECK(!v.faults.name[0][0] && !site.made);

  // all a box of lazer holds is asked with, however long.
  char *whole = malloc(ACCOUNT_FIELD);

  memset(whole, 'a', ACCOUNT_FIELD - 1);
  whole[ACCOUNT_FIELD - 1] = 0;
  site_set(false, "mail", "");
  account_register(a, whole, whole, whole);
  CHECK(comes(a, &v, enrolled));
  CHECK(v.refusals == 3 && site.lengths[0] == ACCOUNT_FIELD - 1);
  CHECK(site.lengths[1] == ACCOUNT_FIELD - 1);
  CHECK(site.lengths[2] == ACCOUNT_FIELD - 1);
  free(whole);

  // one it makes is signed in with at once, to the code of its email.
  site_set(false, "mail", "");
  account_register(a, "peppy@example.com", "peppy", "made-up");
  CHECK(reaches(a, &v, ACCOUNT_VERIFYING));
  CHECK(!v.registering && v.refusals == 3 && v.method == ACCOUNT_BY_MAIL);
  CHECK(site.made == 1 && !strcmp(site.email, "peppy@example.com"));
  CHECK(!strcmp(v.provided, "peppy"));
  account_verify(a, "12345678");
  CHECK(reaches(a, &v, ACCOUNT_ONLINE));

  // none is made for who is signed in.
  account_register(a, "other@example.com", "peppy", "made-up");
  account_look(a, &v);
  CHECK(!v.registering && site.made == 1);
  account_free(a);

  if (failures) {
    printf("%d checks failed\n", failures);
    return 1;
  }

  puts("account: ok");
  return 0;
}

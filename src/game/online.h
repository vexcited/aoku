#ifndef AOKU_ONLINE_H
#define AOKU_ONLINE_H

#include <stdint.h>

// what aoku asks of the site of osu! and tells it, in the bytes lazer does
// it with. of the player, it is sent what signs them in, and what lazer
// tells the others of them: their status and what they are doing.

// the language lazer speaks to the site: `locale` is the Locale of its
// framework.ini, which may be empty or null. before anything is asked.
void online_language(const char *locale);

constexpr uint32_t ONLINE_BANNERS = 8;

// a picture lazer shows at the bottom of its main screen.
typedef struct {
  // premultiplied rgba8, from malloc.
  uint8_t *pixels;
  uint32_t width, height;
  // pixels of the picture for a unit of the screen: 2 when it is named @2x.
  float density;
  // what a click on it opens.
  char url[512];
  // seconds since 1970 it is shown between, 0 where it has no bound.
  double begins, expires;
} online_banner;

// lazer's menu content: the list at assets.ppy.sh and its pictures, asked
// of the network every time and kept nowhere. waits for it, so not for the
// thread of the frames. returns how many there are, none without it.
uint32_t online_banners(online_banner out[ONLINE_BANNERS]);
// how many pictures lazer may have behind its main screen in a season.
constexpr uint32_t ONLINE_SEASONAL = 32;

// where the pictures of the season are, the way lazer asks the site for
// them, and the seconds since 1970 the season ends at. signed with `access`
// when someone is signed in, empty or nullptr otherwise. waits for it.
// returns how many there are, none when the site does not say.
uint32_t online_seasonal(const char *access, char urls[ONLINE_SEASONAL][512],
                         double *ends);
// the picture at `url` as premultiplied rgba8 from malloc, no side over
// `max` pixels. waits for it, false without it.
bool online_picture(const char *url, uint32_t max, uint8_t **rgba,
                    uint32_t *width, uint32_t *height);

// how a request to the site ended.
typedef enum : uint8_t {
  ONLINE_DONE,
  // answered with a refusal, `status` being the one of HTTP.
  ONLINE_REFUSED,
  // not answered: no network, or too late.
  ONLINE_UNREACHED,
} online_outcome;

typedef struct {
  online_outcome outcome;
  long status;
  // what lazer shows of a request that did not end well.
  char error[256];
} online_reply;

// lazer's OAuthToken: what a request of the player is signed with until
// `expiry`, seconds since 1970, and what another is asked with after.
typedef struct {
  char access[4096], refresh[4096];
  int64_t expiry;
} online_token;

// lazer's APIMe, what aoku shows of it.
typedef struct {
  int64_t id;
  char name[64], country[8];
  // where their pictures are, empty without one. the last is the flag of
  // their team, which they may have without it having one.
  char avatar[512], cover[512], team[512];
  bool teamed;
  // what their team is on the site, and how it is called.
  int64_t team_id;
  char team_name[128];
  bool supporter;
  uint8_t support_level;
  // they hide that they are online, on the site.
  bool hidden;
  // how the session is to be verified yet: "totp", "mail", or empty once it
  // is.
  char verification[8];
} online_user;

// lazer's UserStatistics of a ruleset, 0 for a rank there is none of.
typedef struct {
  int64_t global_rank, country_rank;
  // the part of the players ranked better, under 0 when the site says none.
  float global_percent;
} online_ranks;

// lazer's OAuth: a token for a name and a password, or for the `refresh` of
// an older one. each waits for its answer, so none is for the thread of the
// frames.
online_reply online_sign_in(const char *username, const char *password,
                            online_token *out);
online_reply online_refresh(const char *refresh, online_token *out);
// lazer's GetMeRequest: who `access` signs in.
online_reply online_me(const char *access, online_user *out);
// lazer's GetUserRequest of the osu! ruleset, for the ranks of `player`.
online_reply online_ranks_of(const char *access, int64_t player,
                             online_ranks *out);
// lazer's VerifySessionRequest: the code of an email or of an authenticator.
// a refusal may say how the session is to be verified instead, in `method`.
online_reply online_verify(const char *access, const char *code,
                           char method[8]);
// another email with another code, and an email instead of an authenticator.
online_reply online_reissue(const char *access);
online_reply online_mail_fallback(const char *access);

constexpr uint32_t ONLINE_FAULTS = 4;

// lazer's RegistrationRequestErrors: why the site made no account.
typedef struct {
  // it said so itself. lazer does not know what happened otherwise.
  bool said;
  // what is wrong with the name, the email and the password, the first
  // empty one ending each.
  char name[ONLINE_FAULTS][256], email[ONLINE_FAULTS][256];
  char password[ONLINE_FAULTS][256];
  // what is wrong with all of it, and where the site wants the account
  // made instead, each empty without it.
  char message[256], redirect[512];
} online_faults;

// lazer's RegistrationRequest: an account of that name is made. anything
// else than ONLINE_DONE leaves why in `out`. waits for its answer.
online_reply online_register(const char *email, const char *username,
                             const char *password, online_faults *out);

// lazer's BeatmapLeaderboardScope past its Local, in its order.
typedef enum : uint8_t {
  ONLINE_SCORES_GLOBAL,
  ONLINE_SCORES_COUNTRY,
  ONLINE_SCORES_FRIEND,
  ONLINE_SCORES_TEAM,
} online_scope;

// lazer's SoloScoreInfo, what aoku shows of it.
typedef struct {
  // what it is on the site, and what it was on the site before lazer, -1
  // for none.
  int64_t id, legacy_id;
  int64_t user_id;
  char user[32], country[4];
  // the team of who made it: where its flag is, empty without one, and
  // what it is called. `team_id` is 0 without a team.
  int64_t team_id;
  char team[512], team_name[128];
  uint64_t total, legacy_total;
  double accuracy;
  uint32_t max_combo;
  // lazer's ScoreRank: -1 is F, 0 is D, 4 is S, 5 SH, 6 X, 7 XH.
  int32_t rank;
  // seconds since 1970.
  int64_t date;
  // NAN when the site gives none.
  double pp;
  bool replay;
  // its mods, what was judged and the most there was to get, each the json
  // the site gave, from malloc, nullptr for none.
  char *mods, *statistics, *maximum;
} online_score;

// lazer's APIScoresCollection.
typedef struct {
  // from malloc.
  online_score *scores;
  uint32_t count;
  // how many scores the site has in all.
  uint32_t total;
  // the best of the player when `own`, and its place, 0 when the site
  // gives none.
  bool own;
  online_score mine;
  uint32_t position;
} online_board;

// lazer's GetScoresRequest of the osu! ruleset: the scores of `beatmap` in
// `scope`, with the `count` `mods` by their acronyms when there are some.
// waits for it. `out` is the caller's to free when it is done.
online_reply online_scores(const char *access, int64_t beatmap,
                           online_scope scope, const char *const *mods,
                           uint32_t count, online_board *out);
void online_board_free(online_board *b);
// lazer's GetFriendsRequest: who the player follows, from malloc. waits
// for it.
online_reply online_friends(const char *access, int64_t **out, uint32_t *count);

/* ========================================================================== */
/* what the site says between requests.                                       */
/* ========================================================================== */

// one of lazer's two sockets: its WebSocketNotificationsClient, where the
// site says what became of the session, or its OnlineMetadataClient, where
// the player says what the others see of them. each is for one thread.
typedef struct online_line online_line;

typedef enum : uint8_t {
  // nothing that matters came in the time given.
  ONLINE_QUIET,
  // the session was verified, here or elsewhere.
  ONLINE_VERIFIED,
  // the player is to be signed out: the site ended the session, or they
  // signed in from another osu!.
  ONLINE_DISMISSED,
  // the line is gone.
  ONLINE_HUNG_UP,
} online_heard;

// lazer's UserStatus, in its order.
typedef enum : uint8_t {
  ONLINE_SEEN_OFFLINE,
  ONLINE_SEEN_BUSY,
  ONLINE_SEEN_ONLINE,
} online_status;

// lazer's UserActivity, what aoku has of it: none, its ChoosingBeatmap, its
// InSoloGame and its WatchingReplay.
typedef enum : uint8_t {
  ONLINE_IDLE,
  ONLINE_CHOOSING,
  ONLINE_PLAYING,
  ONLINE_WATCHING,
} online_doing;

typedef struct {
  online_doing doing;
  // what is played or watched: its id on the site, -1 without one, and what
  // lazer's GetDisplayTitle writes of it.
  int32_t beatmap;
  char title[512];
  // who is watched. their score is one the site does not have.
  char player[64];
} online_activity;

// lazer's GetNotificationsRequest, then the socket it names. waits for it,
// nullptr without it.
online_line *online_listen(const char *access);
// lazer's HubClientConnector to its metadata hub. the same.
online_line *online_join(const char *access);
// what the line says, waited for up to `wait` milliseconds. it is kept
// alive from here, so this is called all along.
online_heard online_hear(online_line *l, uint32_t wait);
// lazer's UpdateStatus and UpdateActivity, on the line of the hub. false
// when it could not be said.
bool online_show_status(online_line *l, online_status status);
bool online_show_activity(online_line *l, const online_activity *activity);
// as lazer leaves each: the hub is told, the other is dropped.
void online_hang_up(online_line *l);

#ifdef AOKU_WIRE
// a test has a site of its own, plain http being allowed to it, and says
// which release lazer is.
void online_aim(const char *site, const char *hub, long release);
#endif

// opens `url` in the browser of the player.
void online_open(const char *url);
// seconds since 1970.
double online_now(void);

#endif

#include "online.h"

#include <CommonCrypto/CommonDigest.h>
#include <arpa/inet.h>
#include <math.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <unistd.h>

// what aoku sends, against what lazer was seen to send. the files beside
// this one are the bytes of lazer 2026.1117.0, its own code run on its own
// runtime against a listener as the one here. only what cannot be the same
// twice is named in them instead of written: the host, the key of a
// websocket, the hash of the game and the identifier of its session.

static int failures;

#define CHECK(what)                                     \
  do {                                                  \
    if (!(what)) {                                      \
      printf("%s:%d: %s\n", __FILE__, __LINE__, #what); \
      failures++;                                       \
    }                                                   \
  } while (0)

// the pictures are not asked for here.
bool gpu_decode_image_of(const void *, size_t, uint32_t, uint8_t **, uint32_t *,
                         uint32_t *) {
  return false;
}

typedef struct {
  uint8_t *bytes;
  size_t size;
} bytes;

static void add(bytes *b, const void *more, size_t length) {
  b->bytes = realloc(b->bytes, b->size + length + 1);
  memcpy(b->bytes + b->size, more, length);
  b->size += length;
  b->bytes[b->size] = 0;
}

// what was asked of the listener, in the order it came.
static struct {
  pthread_mutex_t lock;
  int fd;
  char host[32];
  bytes asked[32];
  uint32_t count;
  // the frames of the last websocket, a line each: its opcode and its bytes.
  bytes frames;
  bool unmasked;
} seen = {.lock = PTHREAD_MUTEX_INITIALIZER};

static bool take(int fd, bytes *in, size_t least) {
  while (in->size < least) {
    uint8_t room[4096];
    ssize_t got = recv(fd, room, sizeof room, 0);

    if (got <= 0) {
      return false;
    }

    add(in, room, (size_t)got);
  }

  return true;
}

static void drop(bytes *in, size_t length) {
  memmove(in->bytes, in->bytes + length, in->size - length + 1);
  in->size -= length;
}

static void base64(const uint8_t *from, size_t length, char *out) {
  static const char DIGITS[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  size_t n = 0;

  for (size_t i = 0; i < length; i += 3) {
    uint32_t three = (uint32_t)from[i] << 16;

    three |= i + 1 < length ? (uint32_t)from[i + 1] << 8 : 0;
    three |= i + 2 < length ? from[i + 2] : 0;
    out[n++] = DIGITS[three >> 18];
    out[n++] = DIGITS[(three >> 12) & 63];
    out[n++] = i + 1 < length ? DIGITS[(three >> 6) & 63] : '=';
    out[n++] = i + 2 < length ? DIGITS[three & 63] : '=';
  }

  out[n] = 0;
}

static void frame(int fd, uint8_t opcode, const void *body, size_t length) {
  uint8_t head[2] = {0x80 | opcode, (uint8_t)length};

  send(fd, head, sizeof head, 0);
  send(fd, body, length, 0);
}

static void text(int fd, const char *said) {
  frame(fd, 1, said, strlen(said));
}

// the frames of a client, each noted, until it closes or leaves.
static void frames(int fd, bytes *in, bool hub) {
  uint32_t invoked = 0;
  bool shaken = false;

  for (;;) {
    if (!take(fd, in, 2)) {
      return;
    }

    uint8_t opcode = in->bytes[0] & 0x0f;
    bool masked = in->bytes[1] & 0x80;
    size_t length = in->bytes[1] & 0x7f, at = 2;

    if (length == 126) {
      if (!take(fd, in, 4)) {
        return;
      }

      length = (size_t)in->bytes[2] << 8 | in->bytes[3];
      at = 4;
    }

    if (!take(fd, in, at + (masked ? 4 : 0) + length)) {
      return;
    }

    uint8_t *body = in->bytes + at + (masked ? 4 : 0);
    char line[8];

    pthread_mutex_lock(&seen.lock);
    seen.unmasked |= !masked || !(in->bytes[0] & 0x80);
    snprintf(line, sizeof line, "%x ", opcode);
    add(&seen.frames, line, strlen(line));

    for (size_t i = 0; i < length; i++) {
      body[i] ^= masked ? in->bytes[at + (i & 3)] : 0;
      snprintf(line, sizeof line, "%02x", body[i]);
      add(&seen.frames, line, 2);
    }

    add(&seen.frames, "\n", 1);
    pthread_mutex_unlock(&seen.lock);

    if (opcode == 8) {
      frame(fd, 8, body, 2);
      return;
    }

    if (hub && !shaken) {
      shaken = true;
      frame(fd, 2, "{}\x1e", 3);
    }
    else if (hub && opcode == 2 && length > 5) {
      size_t skip = 1;

      while (body[skip - 1] & 0x80) {
        skip++;
      }

      // an invocation is completed without a result, by its name.
      if (body[skip + 1] == 1) {
        uint8_t done[24] = {0, 0x94, 3, 0x80};
        size_t named = 1 + (body[skip + 3] & 0x1f), n = 4;

        memcpy(done + n, body + skip + 3, named);
        n += named;
        done[n++] = 2;
        done[0] = (uint8_t)(n - 1);
        frame(fd, 2, done, n);

        // after the last of them, the player signed in elsewhere.
        if (++invoked == 12) {
          static const uint8_t ELSEWHERE[] = "\x19\x95\x01\x80\xc0\xb3"
                                             "DisconnectRequested\x90";

          frame(fd, 2, ELSEWHERE, sizeof ELSEWHERE - 1);
        }
      }
    }

    drop(in, at + (masked ? 4 : 0) + length);
  }
}

static const char *header(const char *head, const char *name) {
  const char *line = strcasestr(head, name);

  return line ? line + strlen(name) : nullptr;
}

// what the site answers lazer's GetScoresRequest with, and its
// GetFriendsRequest.
static const char SCORES[] =
  "{\"scores\":[{\"id\":9001,\"user_id\":3,\"total_score\":987654,"
  "\"accuracy\":0.9876,\"max_combo\":321,\"rank\":\"SH\","
  "\"ended_at\":\"2024-05-06T07:08:09Z\",\"mods\":[{\"acronym\":\"HD\"},"
  "{\"acronym\":\"DT\",\"settings\":{\"speed_change\":1.2}}],"
  "\"statistics\":{\"great\":300,\"miss\":2},"
  "\"maximum_statistics\":{\"great\":302},\"legacy_total_score\":0,"
  "\"legacy_score_id\":null,\"pp\":123.5,\"has_replay\":true,"
  "\"user\":{\"id\":3,\"username\":\"cookiezi\",\"country_code\":\"KR\","
  "\"team\":{\"id\":7,\"name\":\"Sevens\",\"flag_url\":"
  "\"https://assets.ppy.sh/teams/flag/7/a.png\"}}}],\"score_count\":1234,"
  "\"user_score\":{\"position\":57,\"score\":{\"id\":77,\"user_id\":2,"
  "\"total_score\":500000,\"accuracy\":0.9,\"max_combo\":100,\"rank\":\"A\","
  "\"ended_at\":\"2024-05-06T07:08:09+00:00\",\"mods\":[],"
  "\"statistics\":{},\"maximum_statistics\":{},"
  "\"legacy_total_score\":400000,\"legacy_score_id\":55,\"pp\":null,"
  "\"has_replay\":false,\"user\":{\"id\":2,\"username\":\"probe\","
  "\"country_code\":\"FR\",\"team\":null}}}}";
static const char FRIENDS[] =
  "[{\"target_id\":3,\"relation_type\":\"friend\",\"mutual\":true},"
  "{\"target_id\":4,\"relation_type\":\"friend\",\"mutual\":false}]";

static void serve(int fd) {
  bytes in = {};

  for (;;) {
    const char *end = nullptr;

    while (!(end = in.size ? strstr((char *)in.bytes, "\r\n\r\n") : nullptr)) {
      if (!take(fd, &in, in.size + 1)) {
        free(in.bytes);
        return;
      }
    }

    size_t head = (size_t)(end - (char *)in.bytes) + 4;
    const char *length = header((char *)in.bytes, "\r\nContent-Length: ");
    const char *key = header((char *)in.bytes, "\r\nSec-WebSocket-Key: ");
    size_t body = length ? (size_t)atol(length) : 0;
    char path[128] = "";

    sscanf((char *)in.bytes, "%*s %127s", path);

    if (!take(fd, &in, head + body)) {
      free(in.bytes);
      return;
    }

    pthread_mutex_lock(&seen.lock);

    if (seen.count < 32) {
      add(&seen.asked[seen.count++], in.bytes, head + body);
    }

    pthread_mutex_unlock(&seen.lock);

    if (key) {
      static const char GUID[] = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
      char both[24 + sizeof GUID], accepted[32], answer[256];
      uint8_t digest[CC_SHA1_DIGEST_LENGTH];

      snprintf(both, sizeof both, "%.24s%s", key, GUID);
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
      CC_SHA1(both, (CC_LONG)strlen(both), digest);
#pragma clang diagnostic pop
      base64(digest, sizeof digest, accepted);
      snprintf(answer, sizeof answer,
               "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\n"
               "Connection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n\r\n",
               accepted);
      send(fd, answer, strlen(answer), 0);
      drop(&in, head + body);

      bool hub = !strncmp(path, "/metadata", 9);

      if (!hub) {
        text(fd, "{\"event\":\"chat.message.new\",\"data\":{}}");
        text(fd, "{\"event\":\"verified\"}");
        text(fd, "{\"event\":\"logout\",\"error\":\"not this one\"}");
        text(fd, "{\"event\":\"logout\"}");
      }

      frames(fd, &in, hub);
      free(in.bytes);
      return;
    }

    char said[512], answer[256];
    const char *status = "200 OK";
    const char *body_said = said;

    // an account is refused twice, each in a way of the site, then made.
    if (!strcmp(path, "/users")) {
      static int registered;

      switch (registered++) {
        case 0:
          status = "422 Unprocessable Entity";
          snprintf(said, sizeof said,
                   "{\"form_error\":{\"user\":{\"username\":"
                   "[\"Username is already in use!\"],\"user_email\":[],"
                   "\"password\":[\"Too short.\",\"Too plain.\"]}}}");
          break;

        case 1:
          status = "403 Forbidden";
          snprintf(said, sizeof said,
                   "{\"error\":\"Not from here.\","
                   "\"url\":\"https://osu.ppy.sh/home/download\"}");
          break;

        default:
          snprintf(said, sizeof said, "{}");
          break;
      }
    }
    else if (!strncmp(path, "/oauth/token", 12)) {
      snprintf(said, sizeof said,
               "{\"token_type\":\"Bearer\",\"expires_in\":86400,"
               "\"access_token\":\"ACCESS\",\"refresh_token\":\"REFRESH\"}");
    }
    else if (!strncmp(path, "/api/v2/beatmaps/", 17)) {
      // the last of them is of a beatmap without a score.
      body_said = strstr(path, "type=friend")
                    ? "{\"scores\":[],\"score_count\":0}"
                    : SCORES;
    }
    else if (!strncmp(path, "/api/v2/friends", 15)) {
      body_said = FRIENDS;
    }
    else if (!strncmp(path, "/api/v2/notifications", 21)) {
      snprintf(said, sizeof said,
               "{\"has_more\":false,\"notifications\":[],"
               "\"notification_endpoint\":\"ws://%s/notify\"}",
               seen.host);
    }
    else if (!strncmp(path, "/menu-content.json", 18)) {
      snprintf(said, sizeof said,
               "{\"images\":[{\"image\":\"http://%s/menu/banner@2x.png\","
               "\"url\":\"https://osu.ppy.sh\"}]}",
               seen.host);
    }
    else if (!strncmp(path, "/metadata/negotiate", 19)) {
      snprintf(said, sizeof said,
               "{\"negotiateVersion\":1,\"connectionId\":\"cid\","
               "\"connectionToken\":\"ctoken\",\"availableTransports\":["
               "{\"transport\":\"WebSockets\",\"transferFormats\":"
               "[\"Text\",\"Binary\"]}]}");
    }
    else {
      snprintf(said, sizeof said,
               "{\"id\":2,\"username\":\"probe\",\"country_code\":\"FR\","
               "\"team\":{\"id\":7,\"name\":\"Sevens\",\"flag_url\":"
               "\"https://assets.ppy.sh/teams/flag/7/a.png\"},"
               "\"statistics\":{\"global_rank\":12,\"country_rank\":3}}");
    }

    snprintf(answer, sizeof answer,
             "HTTP/1.1 %s\r\nContent-Type: application/json\r\n"
             "Content-Length: %zu\r\n\r\n",
             status, strlen(body_said));
    send(fd, answer, strlen(answer), 0);
    send(fd, body_said, strlen(body_said), 0);
    drop(&in, head + body);
  }
}

static void *listener(void *) {
  for (;;) {
    int fd = accept(seen.fd, nullptr, nullptr);

    if (fd < 0) {
      return nullptr;
    }

    serve(fd);
    close(fd);
  }
}

static bool among(char c, const char *set) {
  return c && strchr(set, c);
}

// whether `got` is what the file `name` says, its names standing for what
// they name.
static bool same(const char *name, const uint8_t *got, size_t size) {
  static const struct {
    const char *name, *set;
    size_t length;
  } NAMED[] = {
    {"{hex32}", "0123456789abcdef", 32},
    {"{uuid}", "0123456789abcdef-", 36},
    {"{key}",
     "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=", 24},
  };

  char path[1024];
  bytes wanted = {};
  uint8_t room[4096];
  size_t read = 0, at = 0, w = 0;

  snprintf(path, sizeof path, "%s/%s", AOKU_WIRE_DATA, name);

  FILE *file = fopen(path, "rb");

  if (!file) {
    printf("%s: no such file\n", path);
    return false;
  }

  while ((read = fread(room, 1, sizeof room, file)) > 0) {
    add(&wanted, room, read);
  }

  fclose(file);

  while (w < wanted.size) {
    const char *left = (const char *)wanted.bytes + w;
    size_t host = strlen(seen.host);
    bool named = false;

    if (!strncmp(left, "{host}", 6)) {
      if (size - at < host || memcmp(got + at, seen.host, host)) {
        break;
      }

      w += 6;
      at += host;
      continue;
    }

    for (size_t i = 0; i < sizeof NAMED / sizeof *NAMED && !named; i++) {
      size_t length = strlen(NAMED[i].name), n = 0;

      if (strncmp(left, NAMED[i].name, length)) {
        continue;
      }

      while (n < NAMED[i].length && at + n < size &&
             among((char)got[at + n], NAMED[i].set)) {
        n++;
      }

      if (n != NAMED[i].length) {
        break;
      }

      named = true;
      w += length;
      at += n;
    }

    if (named) {
      continue;
    }

    if (at >= size || got[at] != wanted.bytes[w]) {
      break;
    }

    at++;
    w++;
  }

  bool matched = w == wanted.size && at == size;

  if (!matched) {
    printf("%s differs at byte %zu. lazer:\n%s\naoku:\n%.*s\n", name, at,
           (char *)wanted.bytes, (int)size, (const char *)got);
  }

  free(wanted.bytes);
  return matched;
}

static bool asked(uint32_t index, const char *name) {
  pthread_mutex_lock(&seen.lock);

  bool matched = index < seen.count &&
                 same(name, seen.asked[index].bytes, seen.asked[index].size);

  pthread_mutex_unlock(&seen.lock);
  return matched;
}

// the listener is given the time to note what was last sent.
static online_heard heard_within(online_line *l, uint32_t ms) {
  for (uint32_t waited = 0; waited < ms; waited += 50) {
    online_heard heard = online_hear(l, 50);

    if (heard != ONLINE_QUIET) {
      return heard;
    }
  }

  return ONLINE_QUIET;
}

int main(void) {
  struct sockaddr_in address = {.sin_family = AF_INET,
                                .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  socklen_t length = sizeof address;
  pthread_t thread;
  char site[64], hub[80];

  seen.fd = socket(AF_INET, SOCK_STREAM, 0);

  if (bind(seen.fd, (struct sockaddr *)&address, sizeof address) ||
      listen(seen.fd, 8) ||
      getsockname(seen.fd, (struct sockaddr *)&address, &length)) {
    printf("no listener\n");
    return 1;
  }

  snprintf(seen.host, sizeof seen.host, "127.0.0.1:%u",
           ntohs(address.sin_port));
  snprintf(site, sizeof site, "http://%s", seen.host);
  snprintf(hub, sizeof hub, "http://%s/metadata", seen.host);
  pthread_create(&thread, nullptr, listener, nullptr);
  online_language("en");
  online_aim(site, hub, 20261117);

  online_token token = {};
  online_user user = {};
  online_ranks ranks = {};
  char method[8];

  CHECK(online_sign_in("probe name", "p@ss w\xc3\xb6rd=&\"", &token).outcome ==
        ONLINE_DONE);
  CHECK(!strcmp(token.access, "ACCESS") && !strcmp(token.refresh, "REFRESH"));
  CHECK(asked(0, "sign-in.http"));
  CHECK(online_refresh("REFRESH", &token).outcome == ONLINE_DONE);
  CHECK(asked(1, "refresh.http"));
  CHECK(online_me("ACCESS", &user).outcome == ONLINE_DONE);
  CHECK(user.id == 2 && !strcmp(user.name, "probe"));
  CHECK(user.teamed && user.team_id == 7 && !strcmp(user.team_name, "Sevens"));
  CHECK(!strcmp(user.team, "https://assets.ppy.sh/teams/flag/7/a.png"));
  CHECK(asked(2, "me.http"));
  CHECK(online_ranks_of("ACCESS", 2, &ranks).outcome == ONLINE_DONE);
  CHECK(ranks.global_rank == 12 && ranks.country_rank == 3);
  CHECK(asked(3, "ranks.http"));
  CHECK(online_verify("ACCESS", "abcd1234", method).outcome == ONLINE_DONE);
  CHECK(asked(4, "verify.http"));
  CHECK(online_reissue("ACCESS").outcome == ONLINE_DONE);
  CHECK(asked(5, "reissue.http"));
  CHECK(online_mail_fallback("ACCESS").outcome == ONLINE_DONE);
  CHECK(asked(6, "mail-fallback.http"));

  // what its main screen asks for: no picture is read here, each is asked
  // for all the same.
  online_banner banners[ONLINE_BANNERS];
  char urls[ONLINE_SEASONAL][512];
  double ends = 0;

  CHECK(online_banners(banners) == 0);
  CHECK(asked(7, "banners.http"));
  CHECK(asked(8, "picture.http"));
  online_seasonal("ACCESS", urls, &ends);
  CHECK(asked(9, "seasonal.http"));
  online_seasonal(nullptr, urls, &ends);
  CHECK(asked(10, "seasonal-guest.http"));

  // lazer's RegistrationRequest, and what the site answers it.
  online_faults faults;
  const char *secret = "p@ss w\xc3\xb6rd=&\"";

  CHECK(online_register("probe+mail@example.com", "probe name", secret, &faults)
          .outcome == ONLINE_REFUSED);
  CHECK(asked(11, "register.http"));
  CHECK(faults.said && !strcmp(faults.name[0], "Username is already in use!"));
  CHECK(!faults.name[1][0] && !faults.email[0][0]);
  CHECK(!strcmp(faults.password[0], "Too short."));
  CHECK(!strcmp(faults.password[1], "Too plain.") && !faults.message[0]);
  CHECK(online_register("probe+mail@example.com", "probe name", secret, &faults)
          .outcome == ONLINE_REFUSED);
  CHECK(faults.said && !faults.name[0][0] && !faults.password[0][0]);
  CHECK(!strcmp(faults.message, "Not from here."));
  CHECK(!strcmp(faults.redirect, "https://osu.ppy.sh/home/download"));
  CHECK(online_register("probe+mail@example.com", "probe name", secret, &faults)
          .outcome == ONLINE_DONE);
  CHECK(!faults.said);

  // lazer's GetScoresRequest in each of its scopes, with the mods it
  // filters by, and what the site answers it.
  online_board board;
  int64_t *friends = nullptr;
  uint32_t nfriends = 0;

  CHECK(online_scores("ACCESS", 75, ONLINE_SCORES_GLOBAL, nullptr, 0, &board)
          .outcome == ONLINE_DONE);
  CHECK(asked(14, "scores-global.http"));
  CHECK(board.count == 1 && board.total == 1234 && board.own);
  CHECK(board.position == 57);

  if (board.count == 1) {
    const online_score *score = &board.scores[0];

    CHECK(score->id == 9001 && score->legacy_id == -1 && score->user_id == 3);
    CHECK(score->total == 987654 && !score->legacy_total);
    CHECK(score->accuracy == 0.9876 && score->max_combo == 321);
    CHECK(score->rank == 5 && score->date == 1714979289 && score->replay);
    CHECK(score->pp == 123.5 && !strcmp(score->user, "cookiezi"));
    CHECK(!strcmp(score->country, "KR") && score->team_id == 7);
    CHECK(!strcmp(score->team, "https://assets.ppy.sh/teams/flag/7/a.png"));
    CHECK(!strcmp(score->team_name, "Sevens"));
    CHECK(score->mods && strstr(score->mods, "\"acronym\":\"HD\""));
    CHECK(score->mods && strstr(score->mods, "\"speed_change\":1.2"));
    CHECK(score->statistics && strstr(score->statistics, "\"miss\":2"));
    CHECK(score->maximum && strstr(score->maximum, "\"great\":302"));
  }

  CHECK(board.mine.id == 77 && board.mine.legacy_id == 55);
  CHECK(board.mine.legacy_total == 400000 && isnan(board.mine.pp));
  CHECK(board.mine.rank == 3 && board.mine.date == 1714979289);
  CHECK(!board.mine.mods && !board.mine.team[0] && !board.mine.team_id);
  online_board_free(&board);
  CHECK(online_scores("ACCESS", 75, ONLINE_SCORES_COUNTRY,
                      (const char *[]){"HD", "DT"}, 2, &board)
          .outcome == ONLINE_DONE);
  CHECK(asked(15, "scores-country.http"));
  online_board_free(&board);
  CHECK(online_scores("ACCESS", 75, ONLINE_SCORES_TEAM, (const char *[]){"NM"},
                      1, &board)
          .outcome == ONLINE_DONE);
  CHECK(asked(16, "scores-team.http"));
  online_board_free(&board);
  CHECK(online_scores("ACCESS", 75, ONLINE_SCORES_FRIEND, nullptr, 0, &board)
          .outcome == ONLINE_DONE);
  CHECK(asked(17, "scores-friend.http"));
  CHECK(!board.count && !board.own && !board.total);
  online_board_free(&board);
  CHECK(online_friends("ACCESS", &friends, &nfriends).outcome == ONLINE_DONE);
  CHECK(asked(18, "friends.http"));
  CHECK(nfriends == 2 && friends && friends[0] == 3 && friends[1] == 4);
  free(friends);

  // lazer's notifications: what is no news is passed over.
  online_line *line = online_listen("ACCESS");

  CHECK(line);

  if (line) {
    CHECK(asked(19, "notifications.http"));
    CHECK(asked(20, "notify.http"));
    CHECK(heard_within(line, 2000) == ONLINE_VERIFIED);
    CHECK(heard_within(line, 2000) == ONLINE_DISMISSED);
    CHECK(online_hear(line, 100) == ONLINE_QUIET);
    CHECK(!online_show_status(line, ONLINE_SEEN_ONLINE));
    online_hang_up(line);
  }

  // lazer's metadata hub, told what the probe told it.
  line = online_join("ACCESS");
  CHECK(line);

  if (line) {
    static const struct {
      int32_t beatmap;
      const char *title;
    } PLAYED[] = {
      {4567890, "Artist - Title (Mapper) [Hard]"},
      {-1, "\xc3\xa9 - xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"},
      {200, nullptr},
      {40000, ""},
      {-100, ""},
    };

    online_activity doing = {};

    CHECK(asked(21, "negotiate.http"));
    CHECK(asked(22, "metadata.http"));
    CHECK(online_show_activity(line, &doing));
    CHECK(online_show_status(line, ONLINE_SEEN_ONLINE));
    CHECK(online_show_status(line, ONLINE_SEEN_BUSY));
    CHECK(online_show_status(line, ONLINE_SEEN_OFFLINE));
    doing.doing = ONLINE_CHOOSING;
    CHECK(online_show_activity(line, &doing));
    doing.doing = ONLINE_PLAYING;

    for (size_t i = 0; i < sizeof PLAYED / sizeof *PLAYED; i++) {
      doing.beatmap = PLAYED[i].beatmap;

      if (PLAYED[i].title) {
        snprintf(doing.title, sizeof doing.title, "%s", PLAYED[i].title);
      }
      else {
        memset(doing.title, 'y', 300);
        doing.title[300] = 0;
      }

      CHECK(online_show_activity(line, &doing));
    }

    doing = (online_activity){
      .doing = ONLINE_WATCHING, .beatmap = 75, .player = "Autoplay"};
    snprintf(doing.title, sizeof doing.title,
             "Kenji Ninuma - DISCO PRINCE (peppy) [Normal]");
    CHECK(online_show_activity(line, &doing));
    CHECK(online_hear(line, 100) == ONLINE_QUIET);
    CHECK(online_show_status(line, ONLINE_SEEN_ONLINE));
    CHECK(heard_within(line, 2000) == ONLINE_DISMISSED);
    online_hang_up(line);

    pthread_mutex_lock(&seen.lock);
    CHECK(!seen.unmasked);
    CHECK(seen.frames.bytes &&
          same("metadata.frames", seen.frames.bytes, seen.frames.size));
    pthread_mutex_unlock(&seen.lock);
  }

  close(seen.fd);
  printf(failures ? "%d failed\n" : "wire: as lazer\n", failures);
  return failures ? 1 : 0;
}

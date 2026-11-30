#include "online.h"

#include "gpu.h"
#include "websocket.h"

#import <AppKit/AppKit.h>
#import <Foundation/Foundation.h>

#include <CommonCrypto/CommonDigest.h>
#include <compression.h>
#include <ctype.h>
#include <curl/curl.h>
#include <strings.h>
#include <zlib.h>

static NSString *content = @"https://assets.ppy.sh/menu-content.json";
// seconds a request may take.
static const long PATIENCE = 15;

// lazer asks through .NET, whose requests are HTTP/1.1 with the host first,
// then the headers in the order lazer adds them, then the encodings .NET
// reads. every line of them is written here, the system would add its own.
typedef enum {
  // lazer's OsuJsonWebRequest.
  ASK_JSON,
  // lazer's APIRequest that reads what is answered, and the one that does
  // not, which says nothing of what it accepts.
  ASK_API,
  ASK_API_BARE,
  // the framework's OnlineStore, which fetches the pictures.
  ASK_FILE,
} ask;

// lazer's Language, as its ToCultureCode writes them.
static const char *const LANGUAGES[] = {
  "en",    "be", "bg",    "ca", "cs", "da",    "de", "el",    "es",    "fi",
  "fil",   "fr", "hr-hr", "hu", "id", "it",    "ja", "ko",    "lt",    "lv-lv",
  "ms-my", "nl", "no",    "pl", "pt", "pt-br", "ro", "ru",    "sk",    "sl",
  "sr",    "sv", "th",    "tr", "uk", "vi",    "zh", "zh-tw", "debug",
};

static char language[16] = "en";
// 0 until asked for.
static long version;
// a test asks a site of its own, over plain http.
static bool plain;

static bool spoken(const char *code) {
  for (size_t i = 0; i < sizeof LANGUAGES / sizeof *LANGUAGES; i++) {
    if (!strcasecmp(code, LANGUAGES[i])) {
      snprintf(language, sizeof language, "%s", LANGUAGES[i]);
      return true;
    }
  }

  return false;
}

void online_language(const char *locale) {
  @autoreleasepool {
    if (locale && !strcasecmp(locale, "zh-hant")) {
      locale = "zh-tw";
    }

    if (locale && *locale && spoken(locale)) {
      return;
    }

    // no language was chosen: lazer speaks the one of the system when it
    // has it, with its region or without.
    NSString *system = NSLocale.preferredLanguages.firstObject.lowercaseString;
    NSString *alone = [system componentsSeparatedByString:@"-"].firstObject;

    if ([system hasPrefix:@"zh-hant"]) {
      system = @"zh-tw";
    }

    if ((system && spoken(system.UTF8String)) ||
        (alone && spoken(alone.UTF8String))) {
      return;
    }

    snprintf(language, sizeof language, "en");
  }
}

// what lazer says of itself: the year and the day of the release installed
// here, or today for a lazer that is no release.
static long version_spoken(void) {
  NSURL *lazer = [NSWorkspace.sharedWorkspace
    URLForApplicationWithBundleIdentifier:@"sh.ppy.osu.lazer"];
  NSString *list =
    lazer ? [NSString
              stringWithContentsOfURL:[lazer URLByAppendingPathComponent:
                                               @"Contents/MacOS/osu!.deps.json"]
                             encoding:NSUTF8StringEncoding
                                error:nil]
          : nil;
  int year = 0, day = 0;
  NSRange found =
    list ? [list rangeOfString:@"\"osu!/"] : NSMakeRange(NSNotFound, 0);

  if (found.location != NSNotFound &&
      sscanf([list substringFromIndex:NSMaxRange(found)].UTF8String, "%d.%d",
             &year, &day) == 2 &&
      year > 0) {
    return year * 10000L + day;
  }

  NSDateComponents *now = [NSCalendar.currentCalendar
    components:NSCalendarUnitYear | NSCalendarUnitMonth | NSCalendarUnitDay
      fromDate:NSDate.date];

  return now.year * 10000L + now.month * 100L + now.day;
}

typedef struct {
  NSMutableData *body;
  // how the last answer is packed: 'g' gzip, 'd' deflate, 'b' brotli.
  char packed;
} answer;

static size_t on_body(char *bytes, size_t size, size_t count, void *user) {
  answer *a = user;

  [a->body appendBytes:bytes length:size * count];
  return size * count;
}

static size_t on_header(char *bytes, size_t size, size_t count, void *user) {
  answer *a = user;
  size_t length = size * count;
  static const char NAME[] = "content-encoding:";

  // a redirection answers before the page does.
  if (length >= 5 && !strncasecmp(bytes, "HTTP/", 5)) {
    a->packed = 0;
    a->body.length = 0;
  }
  else if (length > sizeof NAME && !strncasecmp(bytes, NAME, sizeof NAME - 1)) {
    const char *value = bytes + sizeof NAME - 1;
    const char *end = bytes + length;

    while (value < end && (*value == ' ' || *value == '\t')) {
      value++;
    }

    size_t left = (size_t)(end - value);

    a->packed = left >= 2 && !strncasecmp(value, "br", 2)        ? 'b'
                : left >= 4 && !strncasecmp(value, "gzip", 4)    ? 'g'
                : left >= 7 && !strncasecmp(value, "deflate", 7) ? 'd'
                                                                 : '?';
  }

  return length;
}

static NSData *unpacked_with(NSData *packed, compression_algorithm how) {
  compression_stream stream;
  NSMutableData *out = [NSMutableData data];
  uint8_t room[1 << 16];

  if (compression_stream_init(&stream, COMPRESSION_STREAM_DECODE, how) !=
      COMPRESSION_STATUS_OK) {
    return nil;
  }

  stream.src_ptr = packed.bytes;
  stream.src_size = packed.length;

  for (;;) {
    stream.dst_ptr = room;
    stream.dst_size = sizeof room;

    compression_status status =
      compression_stream_process(&stream, COMPRESSION_STREAM_FINALIZE);

    if (status == COMPRESSION_STATUS_ERROR) {
      out = nil;
      break;
    }

    [out appendBytes:room length:sizeof room - stream.dst_size];

    if (status == COMPRESSION_STATUS_END) {
      break;
    }
  }

  compression_stream_destroy(&stream);
  return out;
}

// `window` is zlib's: 47 reads gzip and zlib, -15 what has no header.
static NSData *inflated(NSData *packed, int window) {
  z_stream stream = {.next_in = (Bytef *)packed.bytes,
                     .avail_in = (uInt)packed.length};
  NSMutableData *out = [NSMutableData data];
  uint8_t room[1 << 16];
  int status = Z_OK;

  if (inflateInit2(&stream, window) != Z_OK) {
    return nil;
  }

  while (status == Z_OK) {
    stream.next_out = room;
    stream.avail_out = sizeof room;
    status = inflate(&stream, Z_NO_FLUSH);
    [out appendBytes:room length:sizeof room - stream.avail_out];
  }

  inflateEnd(&stream);
  return status == Z_STREAM_END ? out : nil;
}

// a parameter of a form.
typedef struct {
  const char *name, *value;
} field;

typedef struct {
  NSData *body;
  long status;
  // why it was not answered, nullptr when it was.
  const char *failure;
} answered;

// the boundary osu!framework's WebRequest gives its forms.
static const char BOUNDARY[] = "-----------------------------28947758029299";

// whether .NET writes `name` bare: what HTTP calls a token.
static bool token(const char *name) {
  for (const char *c = name; *c; c++) {
    if (!isalnum((unsigned char)*c) && !strchr("!#$%&'*+-.^_`|~", *c)) {
      return false;
    }
  }

  return *name != 0;
}

// the parameters as .NET's MultipartFormDataContent writes them: each a
// StringContent, its type before its name, which has no quotes around it
// while it is a token.
static NSData *form_of(const field *fields, uint32_t count) {
  NSMutableData *body = [NSMutableData data];

  for (uint32_t i = 0; i < count; i++) {
    const char *quote = token(fields[i].name) ? "" : "\"";
    NSString *head = [NSString
      stringWithFormat:@"%s--%s\r\nContent-Type: text/plain; charset=utf-8\r\n"
                       @"Content-Disposition: form-data; name=%s%s%s\r\n\r\n",
                       i ? "\r\n" : "", BOUNDARY, quote, fields[i].name, quote];

    [body appendData:[head dataUsingEncoding:NSUTF8StringEncoding]];
    [body appendBytes:fields[i].value length:strlen(fields[i].value)];
  }

  NSString *foot = [NSString stringWithFormat:@"\r\n--%s--\r\n", BOUNDARY];

  [body appendData:[foot dataUsingEncoding:NSUTF8StringEncoding]];
  return body;
}

static NSData *unpacked(NSData *body, char packed) {
  switch (packed) {
    case 0:
      return body;
    case 'b':
      return unpacked_with(body, COMPRESSION_BROTLI);
    case 'g':
      return inflated(body, 47);
    case 'd': {
      // as .NET does: with zlib's header, or without it.
      NSData *with = inflated(body, 47);

      return with ? with : inflated(body, -15);
    }
    default:
      return nil;
  }
}

// asks for `address` with the lines `said`, which are freed, and a POST of
// `form` when `post`. the body is there whatever the status.
static answered perform(NSString *address, struct curl_slist *said, bool post,
                        NSData *form) {
  NSString *scheme = [NSURL URLWithString:address].scheme;
  CURL *curl = [scheme isEqualToString:@"https"] ||
                   (plain && [scheme isEqualToString:@"http"])
                 ? curl_easy_init()
                 : nullptr;

  if (!curl) {
    curl_slist_free_all(said);
    return (answered){.failure = "no such address"};
  }

  answer a = {.body = [NSMutableData data]};
  long status = 0;

  curl_easy_setopt(curl, CURLOPT_URL, address.UTF8String);
  curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);
  curl_easy_setopt(curl, CURLOPT_HTTPHEADER, said);
  curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, plain ? "http,https" : "https");
  curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR,
                   plain ? "http,https" : "https");
  curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
  curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 50L);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT, PATIENCE);
  curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, on_body);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &a);
  curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, on_header);
  curl_easy_setopt(curl, CURLOPT_HEADERDATA, &a);

  if (post) {
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, form ? form.bytes : "");
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE,
                     (curl_off_t)form.length);
  }

  CURLcode code = curl_easy_perform(curl);

  curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
  curl_slist_free_all(said);
  curl_easy_cleanup(curl);

  if (code != CURLE_OK) {
    return (answered){.failure = curl_easy_strerror(code)};
  }

  return (answered){.body = unpacked(a.body, a.packed), .status = status};
}

static void begin(void) {
  static dispatch_once_t once;

  dispatch_once(&once, ^{
    curl_global_init(CURL_GLOBAL_DEFAULT);

    if (!version) {
      version = version_spoken();
    }
  });
}

// asks for `address`, with a POST of `count` parameters when `post`, signed
// with `bearer` when there is one.
static answered ask_for(NSString *address, ask how, bool post,
                        const field *fields, uint32_t count,
                        const char *bearer) {
  begin();

  char line[64];
  struct curl_slist *said = nullptr;
  bool api = how == ASK_API || how == ASK_API_BARE;

  said = curl_slist_append(said, how == ASK_FILE ? "User-Agent: osu-framework"
                                                 : "User-Agent: osu!");
  // without a value, the line curl would write is left out.
  said = curl_slist_append(said, how == ASK_FILE || how == ASK_API_BARE
                                   ? "Accept:"
                                   : "Accept: application/json");

  if (api) {
    snprintf(line, sizeof line, "Accept-Language: %s", language);
    said = curl_slist_append(said, line);
    snprintf(line, sizeof line, "x-api-version: %ld", version);
    said = curl_slist_append(said, line);
  }

  if (bearer && *bearer) {
    NSString *signedWith =
      [NSString stringWithFormat:@"Authorization: Bearer %s", bearer];

    said = curl_slist_append(said, signedWith.UTF8String);
  }

  said = curl_slist_append(said, "Accept-Encoding: gzip, deflate, br");

  NSData *form = post && count ? form_of(fields, count) : nil;

  // .NET writes the headers of what is sent last, and its length alone when
  // nothing is.
  if (form) {
    NSString *type = [NSString
      stringWithFormat:@"Content-Type: multipart/form-data; boundary=%s",
                       BOUNDARY];

    said = curl_slist_append(said, type.UTF8String);
    said = curl_slist_append(said, "Expect:");
  }
  else if (post) {
    said = curl_slist_append(said, "Content-Type:");
  }

  return perform(address, said, post, form);
}

static NSData *fetch(NSString *address, ask how) {
  answered got = ask_for(address, how, false, nullptr, 0, nullptr);

  return got.failure || got.status != 200 ? nil : got.body;
}

// lazer takes pictures from its own site only.
static bool trusted(NSString *address) {
  NSString *host = [NSURL URLWithString:address].host.lowercaseString;

  return host && (plain || [host hasSuffix:@".ppy.sh"]);
}

static double seconds_of(id written) {
  static NSISO8601DateFormatter *reader;

  if (![written isKindOfClass:NSString.class]) {
    return 0;
  }

  if (!reader) {
    reader = [NSISO8601DateFormatter new];
  }

  NSDate *date = [reader dateFromString:written];

  return date ? date.timeIntervalSince1970 : 0;
}

uint32_t online_banners(online_banner out[ONLINE_BANNERS]) {
  @autoreleasepool {
    NSData *body = fetch(content, ASK_JSON);
    id content = body ? [NSJSONSerialization JSONObjectWithData:body
                                                        options:0
                                                          error:nil]
                      : nil;
    id images =
      [content isKindOfClass:NSDictionary.class] ? content[@"images"] : nil;
    uint32_t count = 0;

    if (![images isKindOfClass:NSArray.class]) {
      return 0;
    }

    for (id image in images) {
      if (count == ONLINE_BANNERS) {
        break;
      }

      if (![image isKindOfClass:NSDictionary.class] ||
          ![image[@"image"] isKindOfClass:NSString.class]) {
        continue;
      }

      NSString *address = image[@"image"];
      // asked of the network every time, nothing of it is kept on a disk.
      NSData *picture = trusted(address) ? fetch(address, ASK_FILE) : nil;
      online_banner *b = &out[count];

      if (!picture) {
        continue;
      }

      *b = (online_banner){
        .density = [address.lastPathComponent containsString:@"@2x"] ? 2 : 1,
        .begins = seconds_of(image[@"begins"]),
        .expires = seconds_of(image[@"expires"]),
      };

      if (!gpu_decode_image_of(picture.bytes, picture.length, 4096, &b->pixels,
                               &b->width, &b->height)) {
        continue;
      }

      if ([image[@"url"] isKindOfClass:NSString.class]) {
        snprintf(b->url, sizeof b->url, "%s", [image[@"url"] UTF8String]);
      }

      count++;
    }

    return count;
  }
}

bool online_picture(const char *url, uint32_t max, uint8_t **rgba,
                    uint32_t *width, uint32_t *height) {
  @autoreleasepool {
    NSData *picture = trusted(@(url)) ? fetch(@(url), ASK_FILE) : nil;

    return picture && gpu_decode_image_of(picture.bytes, picture.length, max,
                                          rgba, width, height);
  }
}

/* ========================================================================== */
/* signing in.                                                                */
/* ========================================================================== */

// lazer's ProductionEndpointConfiguration.
static NSString *site = @"https://osu.ppy.sh";
static NSString *hub = @"https://spectator.osu.ppy.sh/metadata";
static const char CLIENT_ID[] = "5";
static const char CLIENT_SECRET[] = "FGc9GAtyHzeQDshWP5Ah7dega8hJACAJpQtw6OXk";

// what .NET names a status, which lazer shows of a refusal that says
// nothing else.
static void status_name(long status, char *out, size_t size) {
  static const struct {
    long status;
    const char *name;
  } NAMES[] = {
    {400, "BadRequest"},
    {401, "Unauthorized"},
    {403, "Forbidden"},
    {404, "NotFound"},
    {405, "MethodNotAllowed"},
    {408, "RequestTimeout"},
    {409, "Conflict"},
    {410, "Gone"},
    {422, "UnprocessableEntity"},
    {429, "TooManyRequests"},
    {500, "InternalServerError"},
    {502, "BadGateway"},
    {503, "ServiceUnavailable"},
    {504, "GatewayTimeout"},
  };

  for (size_t i = 0; i < sizeof NAMES / sizeof *NAMES; i++) {
    if (NAMES[i].status == status) {
      snprintf(out, size, "%s", NAMES[i].name);
      return;
    }
  }

  snprintf(out, size, "%ld", status);
}

static NSDictionary *object_of(NSData *body) {
  id read = body.length ? [NSJSONSerialization JSONObjectWithData:body
                                                          options:0
                                                            error:nil]
                        : nil;

  return [read isKindOfClass:NSDictionary.class] ? read : nil;
}

static NSString *text_of(id value) {
  return [value isKindOfClass:NSString.class] ? value : nil;
}

static int64_t whole_of(id value) {
  return [value isKindOfClass:NSNumber.class] ? [value longLongValue] : 0;
}

static bool flag_of(id value) {
  return [value isKindOfClass:NSNumber.class] && [value boolValue];
}

static void put(char *out, size_t size, NSString *text) {
  snprintf(out, size, "%s", text ? text.UTF8String : "");
}

// how `got` ended. a refusal says what lazer shows of it: the `first` then
// the `second` of what was answered, or the name of its status.
static online_reply reply_of(const answered *got, NSString *first,
                             NSString *second) {
  online_reply reply = {.status = got->status};

  if (got->failure) {
    reply.outcome = ONLINE_UNREACHED;
    snprintf(reply.error, sizeof reply.error, "%s", got->failure);
    return reply;
  }

  if (got->status >= 200 && got->status < 300) {
    return reply;
  }

  NSDictionary *said = object_of(got->body);
  NSString *shown = text_of(said[first]);

  if (!shown.length && second) {
    shown = text_of(said[second]);
  }

  reply.outcome = ONLINE_REFUSED;

  if (shown.length) {
    put(reply.error, sizeof reply.error, shown);
  }
  else {
    status_name(got->status, reply.error, sizeof reply.error);
  }

  return reply;
}

// lazer's AccessTokenRequest: the parameters of a grant first, then what
// every grant is asked with.
static online_reply token_for(const field *given, uint32_t count,
                              const char *grant, online_token *out) {
  @autoreleasepool {
    field fields[6];
    uint32_t n = 0;

    for (uint32_t i = 0; i < count && i < 2; i++) {
      fields[n++] = given[i];
    }

    fields[n++] = (field){"grant_type", grant};
    fields[n++] = (field){"client_id", CLIENT_ID};
    fields[n++] = (field){"client_secret", CLIENT_SECRET};
    fields[n++] = (field){"scope", "*"};

    answered got = ask_for([site stringByAppendingString:@"/oauth/token"],
                           ASK_JSON, true, fields, n, nullptr);
    // lazer's OAuthError shows its hint, or else what the error is called.
    online_reply reply = reply_of(&got, @"hint", @"error");

    if (reply.outcome != ONLINE_DONE) {
      return reply;
    }

    NSDictionary *said = object_of(got.body);
    NSString *access = text_of(said[@"access_token"]);
    NSString *refresh = text_of(said[@"refresh_token"]);

    if (!access.length || access.length >= sizeof out->access ||
        refresh.length >= sizeof out->refresh) {
      reply.outcome = ONLINE_REFUSED;
      snprintf(reply.error, sizeof reply.error, "no token was given");
      return reply;
    }

    *out = (online_token){.expiry = (int64_t)online_now() +
                                    whole_of(said[@"expires_in"])};
    put(out->access, sizeof out->access, access);
    put(out->refresh, sizeof out->refresh, refresh);
    return reply;
  }
}

online_reply online_sign_in(const char *username, const char *password,
                            online_token *out) {
  return token_for((field[]){{"username", username}, {"password", password}}, 2,
                   "password", out);
}

online_reply online_refresh(const char *refresh, online_token *out) {
  return token_for((field[]){{"refresh_token", refresh}}, 1, "refresh_token",
                   out);
}

// lazer's APIRequest, to `target` of the second version of the API.
static answered api(NSString *target, ask how, bool post, const field *fields,
                    uint32_t count, const char *access) {
  return ask_for([NSString stringWithFormat:@"%@/api/v2/%@", site, target], how,
                 post, fields, count, access);
}

uint32_t online_seasonal(const char *access, char urls[ONLINE_SEASONAL][512],
                         double *ends) {
  @autoreleasepool {
    answered got =
      api(@"seasonal-backgrounds", ASK_API, false, nullptr, 0, access);
    NSData *body = got.failure || got.status != 200 ? nil : got.body;
    id season = body ? [NSJSONSerialization JSONObjectWithData:body
                                                       options:0
                                                         error:nil]
                     : nil;
    id pictures =
      [season isKindOfClass:NSDictionary.class] ? season[@"backgrounds"] : nil;
    uint32_t count = 0;

    if (![pictures isKindOfClass:NSArray.class]) {
      return 0;
    }

    *ends = seconds_of(season[@"ends_at"]);

    for (id picture in pictures) {
      if (count == ONLINE_SEASONAL) {
        break;
      }

      if ([picture isKindOfClass:NSDictionary.class] &&
          [picture[@"url"] isKindOfClass:NSString.class]) {
        snprintf(urls[count++], 512, "%s", [picture[@"url"] UTF8String]);
      }
    }

    return count;
  }
}

online_reply online_me(const char *access, online_user *out) {
  @autoreleasepool {
    // lazer asks for the ruleset the site has for the player: none is named.
    answered got = api(@"me/", ASK_API, false, nullptr, 0, access);
    online_reply reply = reply_of(&got, @"error", nil);

    if (reply.outcome != ONLINE_DONE) {
      return reply;
    }

    NSDictionary *me = object_of(got.body);

    if (!me || whole_of(me[@"id"]) <= 0) {
      reply.outcome = ONLINE_REFUSED;
      snprintf(reply.error, sizeof reply.error, "nobody was given");
      return reply;
    }

    NSDictionary *cover =
      [me[@"cover"] isKindOfClass:NSDictionary.class] ? me[@"cover"] : nil;
    NSString *covered = text_of(cover[@"url"]);

    int64_t level = whole_of(me[@"support_level"]);

    *out = (online_user){
      .id = whole_of(me[@"id"]),
      .supporter = flag_of(me[@"is_supporter"]),
      .support_level = (uint8_t)(level < 0   ? 0
                                 : level > 3 ? 3
                                             : level),
      .hidden = !text_of(me[@"last_visit"]),
    };
    put(out->name, sizeof out->name, text_of(me[@"username"]));
    put(out->country, sizeof out->country, text_of(me[@"country_code"]));
    put(out->avatar, sizeof out->avatar, text_of(me[@"avatar_url"]));
    put(out->cover, sizeof out->cover,
        covered ? covered : text_of(me[@"cover_url"]));
    put(out->verification, sizeof out->verification,
        text_of(me[@"session_verification_method"]));

    NSDictionary *team =
      [me[@"team"] isKindOfClass:NSDictionary.class] ? me[@"team"] : nil;

    out->teamed = team != nil;
    out->team_id = whole_of(team[@"id"]);
    put(out->team, sizeof out->team, text_of(team[@"flag_url"]));
    put(out->team_name, sizeof out->team_name, text_of(team[@"name"]));
    return reply;
  }
}

online_reply online_ranks_of(const char *access, int64_t player,
                             online_ranks *out) {
  @autoreleasepool {
    answered got = api(
      [NSString stringWithFormat:@"users/%lld/osu?key=id", (long long)player],
      ASK_API, false, nullptr, 0, access);
    online_reply reply = reply_of(&got, @"error", nil);

    if (reply.outcome != ONLINE_DONE) {
      return reply;
    }

    NSDictionary *user = object_of(got.body);
    NSDictionary *statistics =
      [user[@"statistics"] isKindOfClass:NSDictionary.class]
        ? user[@"statistics"]
        : nil;
    id percent = statistics[@"global_rank_percent"];

    *out = (online_ranks){
      .global_rank = whole_of(statistics[@"global_rank"]),
      .country_rank = whole_of(statistics[@"country_rank"]),
      .global_percent =
        [percent isKindOfClass:NSNumber.class] ? [percent floatValue] : -1,
    };
    return reply;
  }
}

// the json of `value`, from malloc, nullptr when it is no list and no
// object or has nothing.
static char *json_of(id value) {
  bool listed = [value isKindOfClass:NSArray.class];

  if ((!listed && ![value isKindOfClass:NSDictionary.class]) ||
      ![value count]) {
    return nullptr;
  }

  NSData *written = [NSJSONSerialization dataWithJSONObject:value
                                                    options:0
                                                      error:nil];

  if (!written) {
    return nullptr;
  }

  char *out = malloc(written.length + 1);

  if (out) {
    memcpy(out, written.bytes, written.length);
    out[written.length] = 0;
  }

  return out;
}

// lazer's ScoreRank of what the site names one.
static int32_t rank_of(NSString *name) {
  static NSString *const RANKS[] = {@"D", @"C",  @"B", @"A",
                                    @"S", @"SH", @"X", @"XH"};

  for (int32_t i = 0; name && i < 8; i++) {
    if ([name isEqualToString:RANKS[i]]) {
      return i;
    }
  }

  return -1;
}

static bool score_of(id from, online_score *out) {
  if (![from isKindOfClass:NSDictionary.class]) {
    return false;
  }

  NSDictionary *score = from;
  NSDictionary *user =
    [score[@"user"] isKindOfClass:NSDictionary.class] ? score[@"user"] : nil;
  NSDictionary *team =
    [user[@"team"] isKindOfClass:NSDictionary.class] ? user[@"team"] : nil;
  id points = score[@"pp"];
  id old = score[@"legacy_score_id"];
  id made = score[@"id"];
  id before = score[@"legacy_total_score"];

  *out = (online_score){
    .id = [made isKindOfClass:NSNumber.class] ? [made longLongValue] : -1,
    .legacy_id = [old isKindOfClass:NSNumber.class] ? [old longLongValue] : -1,
    .user_id = whole_of(score[@"user_id"]),
    .team_id = whole_of(team[@"id"]),
    .total = (uint64_t)whole_of(score[@"total_score"]),
    .legacy_total =
      [before isKindOfClass:NSNumber.class] && [before longLongValue] > 0
        ? (uint64_t)[before longLongValue]
        : 0,
    .accuracy = [score[@"accuracy"] isKindOfClass:NSNumber.class]
                  ? [score[@"accuracy"] doubleValue]
                  : 0,
    .max_combo = (uint32_t)whole_of(score[@"max_combo"]),
    .rank = rank_of(text_of(score[@"rank"])),
    .date = (int64_t)seconds_of(score[@"ended_at"]),
    .pp = [points isKindOfClass:NSNumber.class] ? [points doubleValue] : NAN,
    .replay = flag_of(score[@"has_replay"]),
    .mods = json_of(score[@"mods"]),
    .statistics = json_of(score[@"statistics"]),
    .maximum = json_of(score[@"maximum_statistics"]),
  };
  put(out->user, sizeof out->user, text_of(user[@"username"]));
  put(out->country, sizeof out->country, text_of(user[@"country_code"]));
  put(out->team, sizeof out->team, text_of(team[@"flag_url"]));
  put(out->team_name, sizeof out->team_name, text_of(team[@"name"]));
  return true;
}

static void free_score(online_score *score) {
  free(score->mods);
  free(score->statistics);
  free(score->maximum);
}

void online_board_free(online_board *b) {
  for (uint32_t i = 0; i < b->count; i++) {
    free_score(&b->scores[i]);
  }

  if (b->own) {
    free_score(&b->mine);
  }

  free(b->scores);
  *b = (online_board){};
}

online_reply online_scores(const char *access, int64_t beatmap,
                           online_scope scope, const char *const *mods,
                           uint32_t count, online_board *out) {
  @autoreleasepool {
    static NSString *const SCOPES[] = {@"global", @"country", @"friend",
                                       @"team"};
    // lazer's RequiresSupporter, which asks for twice as many.
    bool more =
      scope == ONLINE_SCORES_COUNTRY || scope == ONLINE_SCORES_FRIEND || count;
    NSMutableString *target = [NSMutableString
      stringWithFormat:@"beatmaps/%lld/scores?type=%@&mode=osu",
                       (long long)beatmap, SCOPES[scope]];

    for (uint32_t i = 0; i < count; i++) {
      [target appendFormat:@"&mods[]=%s", mods[i]];
    }

    [target appendFormat:@"&limit=%d", more ? 100 : 50];
    *out = (online_board){};

    answered got = api(target, ASK_API, false, nullptr, 0, access);
    online_reply reply = reply_of(&got, @"error", nil);

    if (reply.outcome != ONLINE_DONE) {
      return reply;
    }

    NSDictionary *said = object_of(got.body);
    NSArray *scores =
      [said[@"scores"] isKindOfClass:NSArray.class] ? said[@"scores"] : nil;
    NSDictionary *mine = [said[@"user_score"] isKindOfClass:NSDictionary.class]
                           ? said[@"user_score"]
                           : nil;

    if (!said) {
      reply.outcome = ONLINE_REFUSED;
      snprintf(reply.error, sizeof reply.error, "no scores were given");
      return reply;
    }

    out->scores =
      scores.count ? calloc(scores.count, sizeof *out->scores) : nullptr;

    for (id score in scores) {
      if (out->scores && score_of(score, &out->scores[out->count])) {
        out->count++;
      }
    }

    out->total = (uint32_t)whole_of(said[@"score_count"]);
    out->own = score_of(mine[@"score"], &out->mine);
    out->position = (uint32_t)whole_of(mine[@"position"]);
    return reply;
  }
}

online_reply online_friends(const char *access, int64_t **out,
                            uint32_t *count) {
  @autoreleasepool {
    answered got = api(@"friends", ASK_API, false, nullptr, 0, access);
    online_reply reply = reply_of(&got, @"error", nil);

    *out = nullptr;
    *count = 0;

    if (reply.outcome != ONLINE_DONE) {
      return reply;
    }

    id read = got.body.length ? [NSJSONSerialization JSONObjectWithData:got.body
                                                                options:0
                                                                  error:nil]
                              : nil;
    NSArray *listed = [read isKindOfClass:NSArray.class] ? read : nil;

    *out = listed.count ? calloc(listed.count, sizeof **out) : nullptr;

    for (id relation in listed) {
      int64_t who = [relation isKindOfClass:NSDictionary.class]
                      ? whole_of(relation[@"target_id"])
                      : 0;

      if (*out && who > 0) {
        (*out)[(*count)++] = who;
      }
    }

    return reply;
  }
}

online_reply online_verify(const char *access, const char *code,
                           char method[8]) {
  @autoreleasepool {
    const field fields[] = {{"verification_key", code}};
    answered got =
      api(@"session/verify", ASK_API_BARE, true, fields, 1, access);
    online_reply reply = reply_of(&got, @"error", nil);

    method[0] = 0;

    if (reply.outcome == ONLINE_REFUSED) {
      put(method, 8, text_of(object_of(got.body)[@"method"]));
    }

    return reply;
  }
}

online_reply online_reissue(const char *access) {
  @autoreleasepool {
    answered got =
      api(@"session/verify/reissue", ASK_API_BARE, true, nullptr, 0, access);

    return reply_of(&got, @"error", nil);
  }
}

online_reply online_mail_fallback(const char *access) {
  @autoreleasepool {
    answered got = api(@"session/verify/mail-fallback", ASK_API_BARE, true,
                       nullptr, 0, access);

    return reply_of(&got, @"error", nil);
  }
}

// what the site lists under `key` of `from`, the first of it.
static void faults_of(NSDictionary *from, NSString *key,
                      char out[ONLINE_FAULTS][256]) {
  id listed = [from isKindOfClass:NSDictionary.class] ? from[key] : nil;
  uint32_t count = 0;

  if (![listed isKindOfClass:NSArray.class]) {
    return;
  }

  for (id fault in listed) {
    if (count < ONLINE_FAULTS && text_of(fault).length) {
      put(out[count++], 256, fault);
    }
  }
}

online_reply online_register(const char *email, const char *username,
                             const char *password, online_faults *out) {
  @autoreleasepool {
    // not of its API: lazer's APIUrl is the site itself.
    answered got =
      ask_for([site stringByAppendingString:@"/users"], ASK_JSON, true,
              (field[]){{"user[username]", username},
                        {"user[user_email]", email},
                        {"user[password]", password}},
              3, nullptr);
    online_reply reply = reply_of(&got, @"error", nil);

    *out = (online_faults){};

    if (reply.outcome == ONLINE_DONE) {
      return reply;
    }

    // lazer's CreateAccount: the errors of the form, or else what the
    // site says and where it sends.
    NSDictionary *said = object_of(got.body);
    NSDictionary *form = [said[@"form_error"] isKindOfClass:NSDictionary.class]
                           ? said[@"form_error"]
                           : nil;

    if (form) {
      out->said = true;
      faults_of(form[@"user"], @"username", out->name);
      faults_of(form[@"user"], @"user_email", out->email);
      faults_of(form[@"user"], @"password", out->password);
      put(out->message, sizeof out->message, text_of(form[@"message"]));
      put(out->redirect, sizeof out->redirect, text_of(form[@"redirect"]));
      return reply;
    }

    NSString *message = text_of(said[@"error"]);
    NSString *redirect = text_of(said[@"url"]);

    if (message.length || redirect.length) {
      out->said = true;
      put(out->message, sizeof out->message, message);
      put(out->redirect, sizeof out->redirect, redirect);
    }

    return reply;
  }
}

/* ========================================================================== */
/* what the site says between requests.                                       */
/* ========================================================================== */

// what the SignalR of lazer's 2026.1117.0 says it is, to its hub.
static const char SIGNALR[] =
  "User-Agent: Microsoft SignalR/10.0 "
  "(10.0.13+4099f83977f4d29604a9aeb971fb0a7bc1d5f699; macOS; .NET; "
  ".NET 10.0.12-dev)";
// SignalR ends what it writes as text with it.
static constexpr uint8_t RECORD = 0x1e;
// its clock ticks every second. a ping is sent when nothing was for 15, and
// the hub is gone when it said nothing for 30.
static constexpr uint64_t TICK = 1000;
static constexpr uint64_t KEEP_ALIVE = 15000;
static constexpr uint64_t SILENCE = 30000;

enum {
  HUB_INVOCATION = 1,
  HUB_PING = 6,
  HUB_CLOSE = 7,
};

struct online_line {
  websocket *socket;
  // it is the hub, and its handshake is over.
  bool hub, joined;
  // what the hub wrote and is not read yet.
  uint8_t *in;
  size_t in_size, in_room;
  // how many invocations were written: each is named by its number.
  uint32_t invoked;
  // when its clock ticks next, and when something was last said and heard.
  uint64_t tick, said, heard;
};

static uint64_t now_ms(void) {
  return clock_gettime_nsec_np(CLOCK_MONOTONIC) / 1000000;
}

// lazer's VersionHash, the md5 of the game: of aoku itself, here.
static const char *version_hash(void) {
  static char hash[33];
  static dispatch_once_t once;

  dispatch_once(&once, ^{
    NSData *game =
      [NSData dataWithContentsOfFile:NSBundle.mainBundle.executablePath
                             options:NSDataReadingMappedIfSafe
                               error:nil];
    uint8_t digest[CC_MD5_DIGEST_LENGTH] = {};

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    // it names a build, it guards nothing.
    CC_MD5(game.bytes, (CC_LONG)game.length, digest);
#pragma clang diagnostic pop

    for (size_t i = 0; i < sizeof digest; i++) {
      snprintf(hash + i * 2, 3, "%02x", digest[i]);
    }
  });

  return hash;
}

// lazer's SessionIdentifier: one for as long as the game runs.
static const char *session(void) {
  static char identifier[37];
  static dispatch_once_t once;

  dispatch_once(&once, ^{
    put(identifier, sizeof identifier, NSUUID.UUID.UUIDString.lowercaseString);
  });

  return identifier;
}

static online_line *line_new(websocket *socket, bool is_hub) {
  online_line *l = socket ? calloc(1, sizeof *l) : nullptr;

  if (!l) {
    websocket_close(socket, false);
    return nullptr;
  }

  l->socket = socket;
  l->hub = is_hub;
  return l;
}

online_line *online_listen(const char *access) {
  @autoreleasepool {
    answered got = api(@"notifications", ASK_API, false, nullptr, 0, access);
    NSString *endpoint =
      got.failure || got.status != 200
        ? nil
        : text_of(object_of(got.body)[@"notification_endpoint"]);

    if (!endpoint.length) {
      return nullptr;
    }

    NSString *signedWith =
      [NSString stringWithFormat:@"Authorization: Bearer %s", access];
    const char *lines[] = {signedWith.UTF8String};

    return line_new(
      websocket_open(endpoint.UTF8String, lines, 1, PATIENCE, plain), false);
  }
}

static bool hub_write(online_line *l, const uint8_t *bytes, size_t length) {
  l->said = now_ms();
  return websocket_send(l->socket, true, bytes, length);
}

static bool hub_ping(online_line *l) {
  static const uint8_t PING[] = {0x02, 0x91, HUB_PING};

  return hub_write(l, PING, sizeof PING);
}

// what the hub wrote is kept until it is whole.
static bool hub_keep(online_line *l, const uint8_t *bytes, size_t length) {
  if (l->in_size + length > l->in_room) {
    size_t room = l->in_room ? l->in_room : 1024;

    while (room < l->in_size + length) {
      room *= 2;
    }

    uint8_t *grown = realloc(l->in, room);

    if (!grown) {
      return false;
    }

    l->in = grown;
    l->in_room = room;
  }

  memcpy(l->in + l->in_size, bytes, length);
  l->in_size += length;
  l->heard = now_ms();
  return true;
}

static void hub_drop(online_line *l, size_t length) {
  memmove(l->in, l->in + length, l->in_size - length);
  l->in_size -= length;
}

// SignalR's handshake: the protocol is named, and an empty object answers.
static bool hub_shake(online_line *l) {
  static const char ASKED[] =
    "{\"protocol\":\"messagepack\",\"version\":1}\x1e";
  uint64_t until = now_ms() + (uint64_t)PATIENCE * 1000;

  if (!hub_write(l, (const uint8_t *)ASKED, sizeof ASKED - 1)) {
    return false;
  }

  for (;;) {
    const uint8_t *end = l->in ? memchr(l->in, RECORD, l->in_size) : nullptr;

    if (end) {
      size_t length = (size_t)(end - l->in);
      NSDictionary *said = object_of([NSData dataWithBytes:l->in
                                                    length:length]);

      hub_drop(l, length + 1);
      return said && !said[@"error"];
    }

    uint64_t now = now_ms();
    const uint8_t *bytes;
    size_t length;

    if (now >= until) {
      return false;
    }

    websocket_kind kind =
      websocket_read(l->socket, (uint32_t)(until - now), &bytes, &length);

    if (kind == WEBSOCKET_CLOSED ||
        (kind != WEBSOCKET_NOTHING && !hub_keep(l, bytes, length))) {
      return false;
    }
  }
}

online_line *online_join(const char *access) {
  @autoreleasepool {
    begin();

    NSString *signedWith =
      [NSString stringWithFormat:@"Authorization: Bearer %s", access];
    NSString *hash =
      [NSString stringWithFormat:@"X-Osu-Version-Hash: %s", version_hash()];
    NSString *client =
      [NSString stringWithFormat:@"X-Client-Session-ID: %s", session()];
    static const char ASKING[] = "X-Requested-With: XMLHttpRequest";
    // .NET says it accepts anything first, as curl does of itself.
    struct curl_slist *said = nullptr;

    said = curl_slist_append(said, hash.UTF8String);
    said = curl_slist_append(said, client.UTF8String);
    said = curl_slist_append(said, SIGNALR);
    said = curl_slist_append(said, ASKING);
    said = curl_slist_append(said, signedWith.UTF8String);
    said = curl_slist_append(said, "Content-Type:");

    answered got =
      perform([hub stringByAppendingString:@"/negotiate?negotiateVersion=1"],
              said, true, nil);
    NSDictionary *agreed =
      got.failure || got.status != 200 ? nil : object_of(got.body);
    NSString *token = text_of(agreed[@"connectionToken"]);

    if (!token.length) {
      return nullptr;
    }

    NSMutableCharacterSet *plainly =
      [NSMutableCharacterSet alphanumericCharacterSet];

    [plainly addCharactersInString:@"-._~"];

    NSString *address = [NSString
      stringWithFormat:
        @"%@?id=%@", hub,
        [token stringByAddingPercentEncodingWithAllowedCharacters:plainly]];
    const char *lines[] = {SIGNALR, ASKING, hash.UTF8String, client.UTF8String,
                           signedWith.UTF8String};
    online_line *l = line_new(
      websocket_open(address.UTF8String, lines, 5, PATIENCE, plain), true);

    if (!l) {
      return nullptr;
    }

    if (!hub_shake(l)) {
      online_hang_up(l);
      return nullptr;
    }

    l->joined = true;
    l->heard = now_ms();
    l->tick = l->heard + TICK;

    // a ping follows the handshake at once.
    if (!hub_ping(l)) {
      online_hang_up(l);
      return nullptr;
    }

    return l;
  }
}

/* -------------------------------------------------------------------------- */
/* messagepack, what SignalR writes of it.                                    */
/* -------------------------------------------------------------------------- */

typedef struct {
  const uint8_t *at, *end;
} pack;

static bool pack_has(const pack *p, size_t length) {
  return (size_t)(p->end - p->at) >= length;
}

static uint64_t pack_big(pack *p, size_t length) {
  uint64_t value = 0;

  for (size_t i = 0; i < length; i++) {
    value = value << 8 | *p->at++;
  }

  return value;
}

// the length written in `width` bytes after a type.
static bool pack_length(pack *p, size_t width, uint64_t *out) {
  if (!pack_has(p, width)) {
    return false;
  }

  *out = pack_big(p, width);
  return true;
}

static bool pack_skip(pack *p, uint32_t depth);

static bool pack_skip_many(pack *p, uint64_t count, uint32_t depth) {
  for (uint64_t i = 0; i < count; i++) {
    if (!pack_skip(p, depth + 1)) {
      return false;
    }
  }

  return true;
}

static bool pack_pass(pack *p, uint64_t length) {
  if (!pack_has(p, (size_t)length)) {
    return false;
  }

  p->at += length;
  return true;
}

// goes over a value, whatever it is.
static bool pack_skip(pack *p, uint32_t depth) {
  uint64_t length = 0;

  if (depth > 32 || !pack_has(p, 1)) {
    return false;
  }

  uint8_t type = *p->at++;

  if (type <= 0x7f || type >= 0xe0 || type == 0xc0 || type == 0xc2 ||
      type == 0xc3) {
    return true;
  }

  if (type >= 0xa0 && type <= 0xbf) {
    return pack_pass(p, type & 0x1f);
  }

  if (type >= 0x90 && type <= 0x9f) {
    return pack_skip_many(p, type & 0x0f, depth);
  }

  if (type >= 0x80 && type <= 0x8f) {
    return pack_skip_many(p, (uint64_t)(type & 0x0f) * 2, depth);
  }

  switch (type) {
    case 0xc4:
    case 0xc5:
    case 0xc6:
      return pack_length(p, (size_t)1 << (type - 0xc4), &length) &&
             pack_pass(p, length);
    case 0xc7:
    case 0xc8:
    case 0xc9:
      return pack_length(p, (size_t)1 << (type - 0xc7), &length) &&
             pack_pass(p, length + 1);
    case 0xca:
      return pack_pass(p, 4);
    case 0xcb:
      return pack_pass(p, 8);
    case 0xcc:
    case 0xcd:
    case 0xce:
    case 0xcf:
      return pack_pass(p, (uint64_t)1 << (type - 0xcc));
    case 0xd0:
    case 0xd1:
    case 0xd2:
    case 0xd3:
      return pack_pass(p, (uint64_t)1 << (type - 0xd0));
    case 0xd4:
    case 0xd5:
    case 0xd6:
    case 0xd7:
    case 0xd8:
      return pack_pass(p, ((uint64_t)1 << (type - 0xd4)) + 1);
    case 0xd9:
    case 0xda:
    case 0xdb:
      return pack_length(p, (size_t)1 << (type - 0xd9), &length) &&
             pack_pass(p, length);
    case 0xdc:
    case 0xdd:
      return pack_length(p, (size_t)2 << (type - 0xdc), &length) &&
             pack_skip_many(p, length, depth);
    case 0xde:
    case 0xdf:
      return pack_length(p, (size_t)2 << (type - 0xde), &length) &&
             pack_skip_many(p, length * 2, depth);
    default:
      return false;
  }
}

// a text, where it is and how long. false when the value is none.
static bool pack_text(pack *p, const uint8_t **text, size_t *length) {
  uint64_t n = 0;

  if (!pack_has(p, 1)) {
    return false;
  }

  uint8_t type = *p->at++;

  if (type >= 0xa0 && type <= 0xbf) {
    n = type & 0x1f;
  }
  else if (type < 0xd9 || type > 0xdb ||
           !pack_length(p, (size_t)1 << (type - 0xd9), &n)) {
    return false;
  }

  *text = p->at;
  *length = (size_t)n;
  return pack_pass(p, n);
}

typedef struct {
  uint8_t bytes[1024];
  size_t size;
} packed;

static void packed_bytes(packed *p, const void *bytes, size_t length) {
  if (p->size + length <= sizeof p->bytes) {
    memcpy(p->bytes + p->size, bytes, length);
  }

  p->size += length;
}

static void packed_byte(packed *p, uint8_t byte) {
  packed_bytes(p, &byte, 1);
}

// as MessagePack for C# writes each: in the fewest bytes that hold it.
static void packed_text(packed *p, const char *text) {
  size_t length = strlen(text);

  if (length < 32) {
    packed_byte(p, 0xa0 | (uint8_t)length);
  }
  else if (length < 256) {
    packed_byte(p, 0xd9);
    packed_byte(p, (uint8_t)length);
  }
  else {
    packed_byte(p, 0xda);
    packed_byte(p, (uint8_t)(length >> 8));
    packed_byte(p, (uint8_t)length);
  }

  packed_bytes(p, text, length);
}

static void packed_whole(packed *p, int32_t value) {
  uint32_t bits = (uint32_t)value;
  int width = 0;

  if (value >= -32 && value <= 127) {
    packed_byte(p, (uint8_t)bits);
    return;
  }

  if (value >= 0) {
    width = value <= UINT8_MAX ? 1 : value <= UINT16_MAX ? 2 : 4;
    packed_byte(p, width == 1 ? 0xcc : width == 2 ? 0xcd : 0xce);
  }
  else {
    width = value >= INT8_MIN ? 1 : value >= INT16_MIN ? 2 : 4;
    packed_byte(p, width == 1 ? 0xd0 : width == 2 ? 0xd1 : 0xd2);
  }

  for (int shift = (width - 1) * 8; shift >= 0; shift -= 8) {
    packed_byte(p, (uint8_t)(bits >> shift));
  }
}

// SignalR's InvocationMessage of `target` with the one `argument`: nothing
// is streamed, and its length is written before it.
static bool hub_invoke(online_line *l, const char *target,
                       const packed *argument) {
  packed body = {};
  char name[16];
  uint8_t head[5];
  size_t n = 0;

  if (!l->joined) {
    return false;
  }

  snprintf(name, sizeof name, "%u", ++l->invoked);
  packed_byte(&body, 0x96);
  packed_byte(&body, HUB_INVOCATION);
  packed_byte(&body, 0x80);
  packed_text(&body, name);
  packed_text(&body, target);
  packed_byte(&body, 0x91);
  packed_bytes(&body, argument->bytes, argument->size);
  packed_byte(&body, 0x90);

  if (argument->size > sizeof argument->bytes ||
      body.size > sizeof body.bytes) {
    return false;
  }

  for (size_t left = body.size; n == 0 || left; left >>= 7) {
    head[n++] = (uint8_t)((left & 0x7f) | (left >> 7 ? 0x80 : 0));
  }

  uint8_t whole[sizeof head + sizeof body.bytes];

  memcpy(whole, head, n);
  memcpy(whole + n, body.bytes, body.size);
  return hub_write(l, whole, n + body.size);
}

bool online_show_status(online_line *l, online_status status) {
  packed argument = {};

  packed_whole(&argument, status);
  return hub_invoke(l, "UpdateStatus", &argument);
}

bool online_show_activity(online_line *l, const online_activity *activity) {
  // the keys of its Union, for a ChoosingBeatmap, an InSoloGame and a
  // WatchingReplay.
  static constexpr uint8_t CHOOSING = 11, PLAYING = 12, WATCHING = 13;
  packed argument = {};

  switch (activity->doing) {
    case ONLINE_CHOOSING:
      packed_byte(&argument, 0x92);
      packed_byte(&argument, CHOOSING);
      packed_byte(&argument, 0x90);
      break;
    case ONLINE_PLAYING:
      packed_byte(&argument, 0x92);
      packed_byte(&argument, PLAYING);
      packed_byte(&argument, 0x94);
      packed_whole(&argument, activity->beatmap);
      packed_text(&argument, activity->title);
      // the ruleset of osu! and its PlayingVerb.
      packed_whole(&argument, 0);
      packed_text(&argument, "Clicking circles");
      break;
    case ONLINE_WATCHING:
      packed_byte(&argument, 0x92);
      packed_byte(&argument, WATCHING);
      packed_byte(&argument, 0x94);
      // lazer's OnlineID of a score that has none.
      packed_whole(&argument, -1);
      packed_text(&argument, activity->player);
      packed_whole(&argument, activity->beatmap);
      packed_text(&argument, activity->title);
      break;
    default:
      packed_byte(&argument, 0xc0);
      break;
  }

  return hub_invoke(l, "UpdateActivity", &argument);
}

// what a message of the hub says.
static online_heard hub_read(const uint8_t *bytes, size_t length) {
  pack p = {bytes, bytes + length};
  const uint8_t *target = nullptr;
  size_t named = 0;
  static const char DISMISSED[] = "DisconnectRequested";

  if (!pack_has(&p, 2) || (*p.at & 0xf0) != 0x90) {
    return ONLINE_QUIET;
  }

  p.at++;

  switch (*p.at++) {
    case HUB_CLOSE:
      return ONLINE_HUNG_UP;
    case HUB_INVOCATION:
      // its headers, what it is named by, then what it calls.
      if (pack_skip(&p, 0) && pack_skip(&p, 0) &&
          pack_text(&p, &target, &named) && named == sizeof DISMISSED - 1 &&
          !memcmp(target, DISMISSED, named)) {
        return ONLINE_DISMISSED;
      }

      return ONLINE_QUIET;
    default:
      return ONLINE_QUIET;
  }
}

// the next whole message the hub wrote, taken out. false when none is.
static bool hub_next(online_line *l, online_heard *out) {
  size_t length = 0, n = 0;

  for (;; n++) {
    if (n == l->in_size || n == 5) {
      return false;
    }

    length |= (size_t)(l->in[n] & 0x7f) << (n * 7);

    if (!(l->in[n] & 0x80)) {
      n++;
      break;
    }
  }

  if (l->in_size - n < length) {
    return false;
  }

  *out = hub_read(l->in + n, length);
  hub_drop(l, n + length);
  return true;
}

// SignalR's clock. false when the hub is gone. a tick comes a hair before
// the ping it would send is due, so that one follows what was last said by
// 16 seconds, as it does in lazer.
static bool hub_tick(online_line *l, uint64_t now) {
  uint64_t ticked = 0;

  while (now >= l->tick) {
    ticked = l->tick;
    l->tick += TICK;
  }

  if (!ticked) {
    return true;
  }

  if (ticked >= l->heard + SILENCE) {
    return false;
  }

  return ticked <= l->said + KEEP_ALIVE || hub_ping(l);
}

// lazer's SocketMessage: what happened, unless it is an error.
static online_heard told(const uint8_t *bytes, size_t length) {
  @autoreleasepool {
    NSDictionary *message = object_of([NSData dataWithBytes:bytes
                                                     length:length]);
    NSString *event = text_of(message[@"event"]);

    if (text_of(message[@"error"])) {
      return ONLINE_QUIET;
    }

    return [event isEqualToString:@"verified"] ? ONLINE_VERIFIED
           : [event isEqualToString:@"logout"] ? ONLINE_DISMISSED
                                               : ONLINE_QUIET;
  }
}

online_heard online_hear(online_line *l, uint32_t wait) {
  uint64_t until = now_ms() + wait;

  for (;;) {
    uint64_t now = now_ms();
    online_heard heard = ONLINE_QUIET;

    if (l->hub && !hub_tick(l, now)) {
      return ONLINE_HUNG_UP;
    }

    while (l->hub && hub_next(l, &heard)) {
      if (heard != ONLINE_QUIET) {
        return heard;
      }
    }

    if (now >= until) {
      return ONLINE_QUIET;
    }

    uint64_t left = until - now;
    const uint8_t *bytes;
    size_t length;

    if (l->hub && l->tick - now < left) {
      left = l->tick - now;
    }

    switch (websocket_read(l->socket, (uint32_t)left, &bytes, &length)) {
      case WEBSOCKET_CLOSED:
        return ONLINE_HUNG_UP;
      case WEBSOCKET_NOTHING:
        break;
      case WEBSOCKET_TEXT:
        if (l->hub) {
          return ONLINE_HUNG_UP;
        }

        heard = told(bytes, length);

        if (heard != ONLINE_QUIET) {
          return heard;
        }

        break;
      case WEBSOCKET_BINARY:
        // lazer's notifications are text, and nothing else is read.
        if (!l->hub || !hub_keep(l, bytes, length)) {
          return ONLINE_HUNG_UP;
        }

        break;
    }
  }
}

void online_hang_up(online_line *l) {
  // SignalR's CloseMessage: no error, and no leave to come back.
  static const uint8_t LEAVING[] = {0x04, 0x93, HUB_CLOSE, 0xc0, 0xc2};

  if (!l) {
    return;
  }

  if (l->joined) {
    hub_write(l, LEAVING, sizeof LEAVING);
  }

  // lazer's own client cancels what it reads, which drops its socket.
  websocket_close(l->socket, l->joined);
  free(l->in);
  free(l);
}

#ifdef AOKU_WIRE
void online_aim(const char *to, const char *to_hub, long release) {
  site = @(to);
  content = [site stringByAppendingString:@"/menu-content.json"];
  hub = @(to_hub);
  version = release;
  plain = true;
}
#endif

void online_open(const char *url) {
  @autoreleasepool {
    NSURL *link = url ? [NSURL URLWithString:@(url)] : nil;

    if (link && [link.scheme isEqualToString:@"https"]) {
      [NSWorkspace.sharedWorkspace openURL:link];
    }
  }
}

double online_now(void) {
  return NSDate.date.timeIntervalSince1970;
}

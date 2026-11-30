#include "replay.h"

#include <CommonCrypto/CommonDigest.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ========================================================================== */
/* bytes that grow.                                                           */
/* ========================================================================== */

typedef struct {
  uint8_t *at;
  size_t len, room;
  bool failed;
} bytes;

static void put(bytes *b, const void *from, size_t len) {
  if (b->len + len > b->room) {
    size_t room = (b->len + len) * 2 + 64;
    uint8_t *grown = b->failed ? nullptr : realloc(b->at, room);

    if (!grown) {
      b->failed = true;
      return;
    }

    b->at = grown;
    b->room = room;
  }

  memcpy(b->at + b->len, from, len);
  b->len += len;
}

static void put_byte(bytes *b, uint8_t byte) {
  put(b, &byte, 1);
}

// little endian, as everything of an .osr is.
static void put_int(bytes *b, uint64_t n, int size) {
  for (int i = 0; i < size; i++) {
    put_byte(b, (uint8_t)(n >> (8 * i)));
  }
}

// a string as .net writes one: 11, its length seven bits at a time, its
// bytes.
static void put_string(bytes *b, const char *text) {
  size_t len = strlen(text);

  put_byte(b, 11);

  for (size_t left = len;;) {
    uint8_t low = left & 0x7f;

    left >>= 7;
    put_byte(b, (uint8_t)(left ? low | 0x80 : low));

    if (!left) {
      break;
    }
  }

  put(b, text, len);
}

static void put_text(bytes *b, const char *text) {
  put(b, text, strlen(text));
}

/* ========================================================================== */
/* lzma. the format is the one of the lzma sdk, read from its specification.  */
/* the encoder is a plain one: the longest match a short search finds, or a   */
/* literal.                                                                   */
/* ========================================================================== */

static constexpr int LC = 3;
static constexpr int PB = 2;
static constexpr uint32_t DICTIONARY = 1 << 21;
static constexpr uint32_t MATCH_MIN = 2;
static constexpr uint32_t MATCH_MAX = 273;
static constexpr uint32_t HASH_BITS = 16;
// how many earlier places a search looks at.
static constexpr int SEARCH = 24;

typedef uint16_t prob;

typedef struct {
  prob choice, choice2;
  prob low[1 << PB][8], mid[1 << PB][8], high[256];
} length_coder;

typedef struct {
  bytes out;
  uint64_t low;
  uint32_t range;
  uint8_t cache;
  uint64_t pending;

  prob is_match[12][1 << PB];
  prob is_rep[12];
  prob slot[4][64];
  prob special[115];
  prob align[16];
  length_coder length;
  prob literal[0x300 << LC];
} lzma;

static void shift_low(lzma *z) {
  if ((uint32_t)z->low < 0xff000000u || z->low >> 32) {
    uint8_t carry = (uint8_t)(z->low >> 32);
    uint8_t byte = z->cache;

    do {
      put_byte(&z->out, (uint8_t)(byte + carry));
      byte = 0xff;
    } while (--z->pending);

    z->cache = (uint8_t)(z->low >> 24);
  }

  z->pending++;
  z->low = (z->low & 0x00ffffff) << 8;
}

static void bit(lzma *z, prob *p, uint32_t b) {
  uint32_t bound = (z->range >> 11) * *p;

  if (b) {
    z->low += bound;
    z->range -= bound;
    *p = (prob)(*p - (*p >> 5));
  }
  else {
    z->range = bound;
    *p = (prob)(*p + ((2048 - *p) >> 5));
  }

  while (z->range < 1u << 24) {
    z->range <<= 8;
    shift_low(z);
  }
}

static void direct(lzma *z, uint32_t value, int nbits) {
  for (int i = nbits; i-- > 0;) {
    z->range >>= 1;

    if (value >> i & 1) {
      z->low += z->range;
    }

    while (z->range < 1u << 24) {
      z->range <<= 8;
      shift_low(z);
    }
  }
}

static void tree(lzma *z, prob *probs, int nbits, uint32_t symbol) {
  uint32_t m = 1;

  for (int i = nbits; i-- > 0;) {
    uint32_t b = symbol >> i & 1;

    bit(z, &probs[m], b);
    m = m << 1 | b;
  }
}

static void tree_reverse(lzma *z, prob *probs, int nbits, uint32_t symbol) {
  uint32_t m = 1;

  for (int i = 0; i < nbits; i++) {
    uint32_t b = symbol & 1;

    bit(z, &probs[m], b);
    m = m << 1 | b;
    symbol >>= 1;
  }
}

static void encode_length(lzma *z, length_coder *c, uint32_t len,
                          uint32_t pos_state) {
  len -= MATCH_MIN;

  if (len < 8) {
    bit(z, &c->choice, 0);
    tree(z, c->low[pos_state], 3, len);
  }
  else if (len < 16) {
    bit(z, &c->choice, 1);
    bit(z, &c->choice2, 0);
    tree(z, c->mid[pos_state], 3, len - 8);
  }
  else {
    bit(z, &c->choice, 1);
    bit(z, &c->choice2, 1);
    tree(z, c->high, 8, len - 16);
  }
}

// `distance` counts from 0: the byte just before is 0.
static void encode_distance(lzma *z, uint32_t distance, uint32_t len) {
  uint32_t len_state = len - MATCH_MIN < 3 ? len - MATCH_MIN : 3;
  uint32_t slot = distance;

  if (distance >= 4) {
    uint32_t top = 31 - (uint32_t)__builtin_clz(distance);

    slot = top * 2 + (distance >> (top - 1) & 1);
  }

  tree(z, z->slot[len_state], 6, slot);

  if (slot < 4) {
    return;
  }

  int footer = (int)(slot >> 1) - 1;
  uint32_t base = (2 | (slot & 1)) << footer;
  uint32_t rest = distance - base;

  if (slot < 14) {
    tree_reverse(z, z->special + base - slot, footer, rest);
  }
  else {
    direct(z, rest >> 4, footer - 4);
    tree_reverse(z, z->align, 4, rest & 15);
  }
}

static void encode_literal(lzma *z, const uint8_t *data, size_t at,
                           uint32_t state, uint32_t rep0) {
  prob *probs =
    z->literal + 0x300 * (size_t)(at ? data[at - 1] >> (8 - LC) : 0);
  uint32_t symbol = data[at] | 0x100;

  if (state < 7) {
    do {
      bit(z, &probs[symbol >> 8], symbol >> 7 & 1);
      symbol <<= 1;
    } while (symbol < 0x10000);

    return;
  }

  // after a match the byte that would have gone on is told apart from.
  uint32_t match = data[at - rep0 - 1];
  uint32_t offset = 0x100;

  do {
    match <<= 1;
    bit(z, &probs[offset + (match & offset) + (symbol >> 8)], symbol >> 7 & 1);
    symbol <<= 1;
    offset &= ~(match ^ symbol);
  } while (symbol < 0x10000);
}

static void set_probs(prob *probs, size_t count) {
  for (size_t i = 0; i < count; i++) {
    probs[i] = 1024;
  }
}

static uint32_t hash3(const uint8_t *at) {
  uint32_t v = (uint32_t)at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16;

  return (v * 2654435761u) >> (32 - HASH_BITS);
}

uint8_t *replay_lzma(const uint8_t *data, size_t len, size_t *out_len) {
  lzma *z = calloc(1, sizeof *z);
  // the last place each hash was seen, and the one before each place.
  int32_t *head = malloc(sizeof *head << HASH_BITS);
  int32_t *before = malloc(sizeof *before * (len ? len : 1));

  *out_len = 0;

  if (!z || !head || !before) {
    free(z);
    free(head);
    free(before);
    return nullptr;
  }

  // the probabilities are all the lzma has past its range coder.
  set_probs((prob *)z->is_match,
            (sizeof *z - offsetof(lzma, is_match)) / sizeof(prob));
  memset(head, -1, sizeof *head << HASH_BITS);
  z->range = 0xffffffff;
  z->pending = 1;

  put_byte(&z->out, (uint8_t)((PB * 5) * 9 + LC));
  put_int(&z->out, DICTIONARY, 4);
  put_int(&z->out, len, 8);

  uint32_t state = 0;
  uint32_t rep0 = 0;

  for (size_t at = 0; at < len;) {
    uint32_t pos_state = at & ((1 << PB) - 1);
    uint32_t best = 0;
    uint32_t best_distance = 0;

    if (at + 3 <= len) {
      uint32_t h = hash3(data + at);
      size_t most = len - at < MATCH_MAX ? len - at : MATCH_MAX;
      int32_t from = head[h];

      for (int tries = 0; from >= 0 && tries < SEARCH; tries++) {
        size_t distance = at - (size_t)from - 1;

        if (distance >= DICTIONARY) {
          break;
        }

        uint32_t n = 0;

        while (n < most && data[(size_t)from + n] == data[at + n]) {
          n++;
        }

        if (n > best) {
          best = n;
          best_distance = (uint32_t)distance;
        }

        from = before[from];
      }
    }

    // a short match far away costs more than its bytes do.
    if (best < 3 || (best == 3 && best_distance > 1 << 12)) {
      best = 0;
    }

    if (!best) {
      bit(z, &z->is_match[state][pos_state], 0);
      encode_literal(z, data, at, state, rep0);
      state = state < 4 ? 0 : state < 10 ? state - 3 : state - 6;
      best = 1;
    }
    else {
      bit(z, &z->is_match[state][pos_state], 1);
      bit(z, &z->is_rep[state], 0);
      encode_length(z, &z->length, best, pos_state);
      encode_distance(z, best_distance, best);
      rep0 = best_distance;
      state = state < 7 ? 7 : 10;
    }

    for (uint32_t i = 0; i < best; i++, at++) {
      if (at + 3 <= len) {
        uint32_t h = hash3(data + at);

        before[at] = head[h];
        head[h] = (int32_t)at;
      }
    }
  }

  for (int i = 0; i < 5; i++) {
    shift_low(z);
  }

  uint8_t *out = z->out.failed ? nullptr : z->out.at;

  if (out) {
    *out_len = z->out.len;
  }
  else {
    free(z->out.at);
  }

  free(before);
  free(head);
  free(z);
  return out;
}

/* ========================================================================== */
/* frames.                                                                    */
/* ========================================================================== */

void replay_clear(replay *r) {
  r->nframes = 0;
}

void replay_free(replay *r) {
  free(r->frames);
  *r = (replay){};
}

void replay_add(replay *r, double time, float x, float y, uint8_t held,
                bool important) {
  if (!important && r->nframes &&
      time - r->frames[r->nframes - 1].time < 1000.0 / 60) {
    return;
  }

  if (r->nframes == r->room) {
    uint32_t room = r->room ? r->room * 2 : 4096;
    replay_frame *grown = realloc(r->frames, room * sizeof *grown);

    if (!grown) {
      return;
    }

    r->frames = grown;
    r->room = room;
  }

  r->frames[r->nframes++] = (replay_frame){time, x, y, held};
}

/* ========================================================================== */
/* the file.                                                                  */
/* ========================================================================== */

// the shortest way to write a float that reads back the same.
static void put_float(bytes *b, float f) {
  char text[32];

  for (int digits = 1; digits <= 9; digits++) {
    snprintf(text, sizeof text, "%.*g", digits, (double)f);

    if (strtof(text, nullptr) == f) {
      break;
    }
  }

  put_text(b, text);
}

// frames as text: how long since the one before, where, and what was held.
static void put_frames(bytes *b, const replay *r) {
  char text[48];
  int last = 0;

  for (uint32_t i = 0; i < r->nframes; i++) {
    const replay_frame *f = &r->frames[i];
    int time = (int)lround(f->time);

    snprintf(text, sizeof text, "%d|", time - last);
    put_text(b, text);
    put_float(b, f->x);
    put_text(b, "|");
    put_float(b, f->y);
    snprintf(text, sizeof text, "|%d,", f->held);
    put_text(b, text);
    last = time;
  }

  // what ends them, since the first client there was.
  put_text(b, "-12345|0|0|0");
}

static void put_packed(bytes *b, const bytes *plain) {
  size_t len = 0;
  uint8_t *packed =
    plain->failed ? nullptr : replay_lzma(plain->at, plain->len, &len);

  if (!packed) {
    b->failed = true;
    return;
  }

  put_int(b, len, 4);
  put(b, packed, len);
  free(packed);
}

uint8_t *replay_encode(const replay *r, const library *l,
                       const library_score *sc, size_t *len) {
  static const char *const RANKS[] = {"D", "C", "B", "A", "S", "SH", "X", "XH"};
  // .net counts time in tenths of microseconds since the year 1.
  static constexpr int64_t EPOCH = 621355968000000000;
  bytes b = {};
  bytes frames = {};
  bytes info = {};
  char text[4096];
  char statistics[512];
  char most[512];
  uint8_t digest[CC_MD5_DIGEST_LENGTH];
  time_t when = (time_t)sc->date;
  struct tm utc;

  *len = 0;
  gmtime_r(&when, &utc);

  // what tells one play from another, lazer makes it of who and when.
  int n =
    snprintf(text, sizeof text, "lazer-%s-%02d/%02d/%04d %02d:%02d:%02d +00:00",
             l->user, utc.tm_mon + 1, utc.tm_mday, utc.tm_year + 1900,
             utc.tm_hour, utc.tm_min, utc.tm_sec);

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
  // md5 is what the format asks for.
  CC_MD5(text, (CC_LONG)n, digest);
#pragma clang diagnostic pop

  for (size_t i = 0; i < sizeof digest; i++) {
    sprintf(text + i * 2, "%02x", digest[i]);
  }

  // the ruleset, the version of the scoring, then who played what.
  put_byte(&b, 0);
  put_int(&b, 30000019, 4);
  put_string(&b, sc->map->md5);
  put_string(&b, l->user);
  put_string(&b, text);
  put_int(&b, sc->great, 2);
  put_int(&b, sc->ok, 2);
  put_int(&b, sc->meh, 2);
  put_int(&b, 0, 2);
  put_int(&b, 0, 2);
  put_int(&b, sc->miss, 2);
  put_int(&b, sc->total, 4);
  put_int(&b, sc->max_combo, 2);
  // nothing missed and no combo lost.
  put_byte(&b, !sc->miss && !sc->tick_miss && sc->great == sc->max_great);
  // the mods, and no graph of the health: lazer keeps none of its own plays.
  put_int(&b, sc->legacy_mods, 4);
  put_string(&b, "");
  put_int(&b, (uint64_t)(sc->date * 10000000 + EPOCH), 8);

  put_frames(&frames, r);
  put_packed(&b, &frames);
  free(frames.at);

  put_int(&b, (uint64_t)-1, 8);

  library_statistics(sc, false, statistics, sizeof statistics);
  library_statistics(sc, true, most, sizeof most);
  snprintf(text, sizeof text,
           "{\"online_id\":-1,\"mods\":%s,\"statistics\":%s,"
           "\"maximum_statistics\":%s,\"client_version\":\"aoku-0.0.0\","
           "\"rank\":\"%s\",\"user_id\":%lld,"
           "\"total_score_without_mods\":%llu,\"pauses\":[]}",
           sc->mods && sc->mods[0] ? sc->mods : "[]", statistics, most,
           RANKS[sc->rank >= 0 && sc->rank < 8 ? sc->rank : 0],
           (long long)l->user_id, (unsigned long long)sc->total_without_mods);
  put_text(&info, text);
  put_packed(&b, &info);
  free(info.at);

  if (b.failed) {
    free(b.at);
    return nullptr;
  }

  *len = b.len;
  return b.at;
}

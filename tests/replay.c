#include "library/replay.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(what)                                     \
  do {                                                  \
    if (!(what)) {                                      \
      printf("%s:%d: %s\n", __FILE__, __LINE__, #what); \
      failures++;                                       \
    }                                                   \
  } while (0)

/* ========================================================================== */
/* an lzma decoder, written from the specification of the lzma sdk. it knows  */
/* what the encoder of aoku writes: literals and plain matches.               */
/* ========================================================================== */

typedef struct {
  const uint8_t *in;
  size_t at, len;
  uint32_t range, code;
} reader;

static uint8_t next(reader *r) {
  return r->at < r->len ? r->in[r->at++] : 0;
}

static void normalize(reader *r) {
  if (r->range < 1u << 24) {
    r->range <<= 8;
    r->code = r->code << 8 | next(r);
  }
}

static uint32_t bit(reader *r, uint16_t *p) {
  uint32_t bound = (r->range >> 11) * *p;
  uint32_t b = r->code >= bound;

  if (b) {
    r->code -= bound;
    r->range -= bound;
    *p = (uint16_t)(*p - (*p >> 5));
  }
  else {
    r->range = bound;
    *p = (uint16_t)(*p + ((2048 - *p) >> 5));
  }

  normalize(r);
  return b;
}

static uint32_t direct(reader *r, int nbits) {
  uint32_t value = 0;

  while (nbits--) {
    r->range >>= 1;

    uint32_t b = r->code >= r->range;

    if (b) {
      r->code -= r->range;
    }

    normalize(r);
    value = value << 1 | b;
  }

  return value;
}

static uint32_t tree(reader *r, uint16_t *probs, int nbits) {
  uint32_t m = 1;

  for (int i = 0; i < nbits; i++) {
    m = m << 1 | bit(r, &probs[m]);
  }

  return m - (1u << nbits);
}

static uint32_t tree_reverse(reader *r, uint16_t *probs, int nbits) {
  uint32_t m = 1;
  uint32_t value = 0;

  for (int i = 0; i < nbits; i++) {
    uint32_t b = bit(r, &probs[m]);

    m = m << 1 | b;
    value |= b << i;
  }

  return value;
}

typedef struct {
  uint16_t is_match[12][4], is_rep[12], slot[4][64], special[115], align[16];
  uint16_t choice, choice2, low[4][8], mid[4][8], high[256];
  uint16_t literal[0x300 << 3];
} model;

// what `packed` holds, from malloc. nullptr when it is no such stream.
static uint8_t *unpack(const uint8_t *packed, size_t packed_len, size_t *len) {
  model *m = malloc(sizeof *m);
  reader r = {.in = packed, .len = packed_len, .at = 13, .range = 0xffffffff};
  uint64_t size = 0;

  // lc 3, lp 0, pb 2, as lazer packs.
  if (!m || packed_len < 18 || packed[0] != 93) {
    free(m);
    return nullptr;
  }

  for (int i = 0; i < 8; i++) {
    size |= (uint64_t)packed[5 + i] << (8 * i);
  }

  for (size_t i = 0; i < sizeof *m / sizeof(uint16_t); i++) {
    ((uint16_t *)m)[i] = 1024;
  }

  uint8_t *out = malloc(size ? size : 1);
  uint32_t state = 0;
  uint32_t rep0 = 0;
  bool bad = next(&r) != 0;

  for (int i = 0; i < 4; i++) {
    r.code = r.code << 8 | next(&r);
  }

  for (size_t at = 0; at < size && !bad;) {
    uint32_t pos_state = at & 3;

    if (!bit(&r, &m->is_match[state][pos_state])) {
      uint16_t *probs =
        m->literal + 0x300 * (size_t)(at ? out[at - 1] >> 5 : 0);
      uint32_t symbol = 1;

      if (state >= 7) {
        uint32_t match = out[at - rep0 - 1];

        do {
          uint32_t match_bit = match >> 7 & 1;

          match <<= 1;

          uint32_t b = bit(&r, &probs[((1 + match_bit) << 8) + symbol]);

          symbol = symbol << 1 | b;

          if (match_bit != b) {
            break;
          }
        } while (symbol < 0x100);
      }

      while (symbol < 0x100) {
        symbol = symbol << 1 | bit(&r, &probs[symbol]);
      }

      out[at++] = (uint8_t)symbol;
      state = state < 4 ? 0 : state < 10 ? state - 3 : state - 6;
      continue;
    }

    if (bit(&r, &m->is_rep[state])) {
      bad = true;
      break;
    }

    uint32_t len = 2;

    if (!bit(&r, &m->choice)) {
      len += tree(&r, m->low[pos_state], 3);
    }
    else if (!bit(&r, &m->choice2)) {
      len += 8 + tree(&r, m->mid[pos_state], 3);
    }
    else {
      len += 16 + tree(&r, m->high, 8);
    }

    uint32_t slot = tree(&r, m->slot[len - 2 < 3 ? len - 2 : 3], 6);
    uint32_t distance = slot;

    if (slot >= 4) {
      int footer = (int)(slot >> 1) - 1;

      distance = (2 | (slot & 1)) << footer;

      if (slot < 14) {
        distance += tree_reverse(&r, m->special + distance - slot, footer);
      }
      else {
        distance += direct(&r, footer - 4) << 4;
        distance += tree_reverse(&r, m->align, 4);
      }
    }

    if (distance >= at || at + len > size) {
      bad = true;
      break;
    }

    rep0 = distance;
    state = state < 7 ? 7 : 10;

    for (uint32_t i = 0; i < len; i++, at++) {
      out[at] = out[at - rep0 - 1];
    }
  }

  free(m);

  if (bad) {
    free(out);
    return nullptr;
  }

  *len = (size_t)size;
  return out;
}

static void round_trip(const uint8_t *data, size_t len, const char *what) {
  size_t packed_len = 0;
  size_t back_len = 0;
  uint8_t *packed = replay_lzma(data, len, &packed_len);
  uint8_t *back = packed ? unpack(packed, packed_len, &back_len) : nullptr;

  if (!back || back_len != len || memcmp(back, data, len)) {
    printf("lzma does not give %s back\n", what);
    failures++;
  }

  free(back);
  free(packed);
}

static uint32_t little(const uint8_t *at, int size) {
  uint32_t n = 0;

  for (int i = 0; i < size; i++) {
    n |= (uint32_t)at[i] << (8 * i);
  }

  return n;
}

int main(void) {
  static uint8_t noise[70000];
  static uint8_t zeros[300000];
  static char text[60000];
  uint32_t seed = 4;
  size_t at = 0;

  for (size_t i = 0; i < sizeof noise; i++) {
    seed = seed * 1664525 + 1013904223;
    noise[i] = (uint8_t)(seed >> 24);
  }

  // frames as a replay holds them, never quite the same.
  while (at + 40 < sizeof text) {
    seed = seed * 1664525 + 1013904223;
    at += (size_t)sprintf(text + at, "%u|%.4f|%.4f|%u,", seed >> 28,
                          (double)(seed >> 8 & 0xffff) / 128,
                          (double)(seed >> 12 & 0xffff) / 171, seed >> 5 & 3);
  }

  round_trip((const uint8_t *)"", 0, "nothing");
  round_trip((const uint8_t *)"a", 1, "one byte");
  round_trip((const uint8_t *)text, at, "frames");
  round_trip(noise, sizeof noise, "noise");
  round_trip(zeros, sizeof zeros, "zeros");

  // frames come at most sixty a second, but for the ones a key moved in.
  replay r = {};

  replay_add(&r, 0, 1, 2, 0, false);
  replay_add(&r, 5, 3, 4, 0, false);
  replay_add(&r, 6, 3, 4, REPLAY_LEFT, true);
  replay_add(&r, 30, 256.5f, 192.25f, 0, false);
  CHECK(r.nframes == 3);
  CHECK(r.frames[1].held == REPLAY_LEFT);

  // the file: what it starts with, and its two packed parts.
  library l = {.user = "someone", .country = "FR", .user_id = 7};
  library_map map = {.md5 = "0123456789abcdef0123456789abcdef"};
  library_score sc = {.map = &map,
                      .total = 123456,
                      .max_combo = 42,
                      .rank = 3,
                      .date = 1700000000,
                      .great = 10,
                      .max_great = 12,
                      .miss = 2};
  size_t len = 0;
  uint8_t *file = replay_encode(&r, &l, &sc, &len);

  CHECK(file && len > 100);

  if (file && len > 100) {
    // the ruleset, the version, then the beatmap as a string of 32 digits.
    CHECK(file[0] == 0 && little(file + 1, 4) == 30000019);
    CHECK(file[5] == 11 && file[6] == 32 && !memcmp(file + 7, map.md5, 32));
    CHECK(file[39] == 11 && file[40] == 7 && !memcmp(file + 41, "someone", 7));
    // the hash of the replay, a string of 32 digits, then what was judged.
    CHECK(file[48] == 11 && file[49] == 32);
    CHECK(little(file + 82, 2) == 10 && little(file + 92, 2) == 2);
    CHECK(little(file + 94, 4) == 123456 && little(file + 98, 2) == 42);

    // no mods, no health, the date, then the frames.
    size_t frames_at = 100 + 1 + 4 + 2 + 8;
    uint32_t frames_len = little(file + frames_at, 4);
    size_t back_len = 0;
    uint8_t *frames = frames_at + 4 + frames_len <= len
                        ? unpack(file + frames_at + 4, frames_len, &back_len)
                        : nullptr;
    const char *wanted = "0|1|2|0,6|3|4|1,24|256.5|192.25|0,-12345|0|0|0";

    CHECK(frames && back_len == strlen(wanted) &&
          !memcmp(frames, wanted, back_len));
    free(frames);

    size_t info_at = frames_at + 4 + frames_len + 8;
    uint32_t info_len = info_at + 4 <= len ? little(file + info_at, 4) : 0;
    uint8_t *info = info_len && info_at + 4 + info_len == len
                      ? unpack(file + info_at + 4, info_len, &back_len)
                      : nullptr;

    CHECK(info && back_len > 20 && !memcmp(info, "{\"online_id\":-1,", 16));
    CHECK(info && memmem(info, back_len, "\"rank\":\"A\"", 10));
    CHECK(info && memmem(info, back_len, "\"great\":10", 10));
    free(info);
  }

  free(file);
  replay_free(&r);

  if (failures) {
    printf("%d checks failed\n", failures);
    return 1;
  }

  puts("replay: ok");
  return 0;
}

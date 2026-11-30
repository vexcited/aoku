#ifndef AOKU_SCAN_H
#define AOKU_SCAN_H

#include <math.h>
#include <stdcountof.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#if defined(__ARM_NEON)
#include <arm_neon.h>
#elif defined(__SSE2__)
#include <emmintrin.h>
#endif

/* ========================================================================== */
/* scanning text sixteen bytes at a time. every buffer scanned ends with      */
/* AOKU_PAD newlines, so a vector may read past the last byte and a search    */
/* for a newline always finds one.                                            */
/* ========================================================================== */

constexpr size_t AOKU_PAD = 64;

// one bit set for each of the 16 bytes at `p` equal to `c`, `AOKU__STRIDE`
// bits apart, the first byte lowest.
#if defined(__ARM_NEON)

constexpr uint32_t AOKU__STRIDE = 4;

// neon has no movemask. narrowing each 16 bit lane by 4 leaves a nibble for
// each byte, and one bit of it is kept.
[[gnu::always_inline]] static inline uint64_t aoku__eq16(const char *p,
                                                         char c) {
  uint8x16_t eq =
    vceqq_u8(vld1q_u8((const uint8_t *)p), vdupq_n_u8((uint8_t)c));
  uint8x8_t nibbles = vshrn_n_u16(vreinterpretq_u16_u8(eq), 4);

  return vget_lane_u64(vreinterpret_u64_u8(nibbles), 0) & 0x8888888888888888u;
}

#elif defined(__SSE2__)

constexpr uint32_t AOKU__STRIDE = 1;

[[gnu::always_inline]] static inline uint64_t aoku__eq16(const char *p,
                                                         char c) {
  __m128i eq =
    _mm_cmpeq_epi8(_mm_loadu_si128((const __m128i *)p), _mm_set1_epi8(c));

  return (uint64_t)(uint32_t)_mm_movemask_epi8(eq);
}

#else

constexpr uint32_t AOKU__STRIDE = 4;

// eight bytes in a register: a byte is zero exactly where the high bit of
// this comes out set, with no carry between bytes.
[[gnu::always_inline]] static inline uint64_t aoku__eq8(const char *p,
                                                        char c) {
  uint64_t x;

  memcpy(&x, p, sizeof x);
  x ^= 0x0101010101010101u * (uint8_t)c;

  uint64_t high = ~(((x & 0x7f7f7f7f7f7f7f7fu) + 0x7f7f7f7f7f7f7f7fu) | x
                    | 0x7f7f7f7f7f7f7f7fu);

  // from bit 8i + 7 to bit 4i, then both halves side by side.
  high >>= 7;
  high = (high | high >> 4) & 0x000f000f000f000fu;
  high = (high | high >> 8) & 0x000000ff000000ffu;
  return (high | high >> 16) & 0xffffu;
}

[[gnu::always_inline]] static inline uint64_t aoku__spread16(uint64_t x) {
  x = (x | x << 24) & 0x000000ff000000ffu;
  x = (x | x << 12) & 0x000f000f000f000fu;
  x = (x | x << 6) & 0x0303030303030303u;
  return (x | x << 3) & 0x1111111111111111u;
}

[[gnu::always_inline]] static inline uint64_t aoku__eq16(const char *p,
                                                         char c) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
  uint64_t bits = 0;

  for (uint32_t i = 0; i < 16; i++) {
    bits |= (uint64_t)(p[i] == c) << i;
  }

  return aoku__spread16(bits);
#else
  return aoku__spread16(aoku__eq8(p, c) | aoku__eq8(p + 8, c) << 8);
#endif
}

#endif

[[gnu::always_inline]] static inline uint32_t aoku__first(uint64_t bits) {
  return (uint32_t)__builtin_ctzll(bits) / AOKU__STRIDE;
}

// the first `c` at or after `p`. there must be one.
[[gnu::always_inline]] static inline const char *aoku__find(const char *p,
                                                            char c) {
  for (;; p += 16) {
    uint64_t bits = aoku__eq16(p, c);

    if (bits) {
      return p + aoku__first(bits);
    }
  }
}

// the first `c` in `p` to `e`, `e` when there is none.
[[gnu::always_inline]] static inline const char *aoku__find_in(const char *p,
                                                               const char *e,
                                                               char c) {
  for (; p < e; p += 16) {
    uint64_t bits = aoku__eq16(p, c);

    if (bits) {
      const char *at = p + aoku__first(bits);

      return at < e ? at : e;
    }
  }

  return e;
}

// how many `c` there are in `p` to `e`.
static inline size_t aoku__count(const char *p, const char *e, char c) {
  size_t n = 0;

  for (; p + 16 <= e; p += 16) {
    n += (size_t)__builtin_popcountll(aoku__eq16(p, c));
  }

  for (; p < e; p++) {
    n += *p == c;
  }

  return n;
}

// where each `c` of `p` to `e` is, as offsets from `p`. writes at most `max`
// and returns how many there were to write.
static inline uint32_t aoku__split(const char *p, const char *e, char c,
                                   uint32_t *out, uint32_t max) {
  uint32_t len = (uint32_t)(e - p);
  uint32_t n = 0;

  for (uint32_t i = 0; i < len; i += 16) {
    uint64_t bits = aoku__eq16(p + i, c);

    while (bits) {
      uint32_t at = i + aoku__first(bits);

      if (at >= len) {
        return n;
      }

      if (n < max) {
        out[n] = at;
      }

      n++;
      bits &= bits - 1;
    }
  }

  return n;
}

/* ========================================================================== */
/* numbers. the fields of a beatmap are short decimals, read without going    */
/* through the locale or strtod unless they are odd.                          */
/* ========================================================================== */

static inline bool aoku__space(char c) {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v'
         || c == '\f';
}

static inline void aoku__trim(const char **p, const char **e) {
  while (*p < *e && aoku__space(**p)) {
    (*p)++;
  }

  while (*e > *p && aoku__space((*e)[-1])) {
    (*e)--;
  }
}

// the slow way, for what the fast one gives up on: exponents, long digits,
// infinities. false unless the whole field is a finite number.
[[gnu::cold, gnu::noinline]] static bool aoku__double_slow(const char *p,
                                                           const char *e,
                                                           double *out) {
  char copy[64];
  size_t len = (size_t)(e - p);

  if (!len || len >= sizeof copy) {
    return false;
  }

  memcpy(copy, p, len);
  copy[len] = 0;

  char *end;
  double value = strtod(copy, &end);

  if (end != copy + len || !isfinite(value)) {
    return false;
  }

  *out = value;
  return true;
}

// a decimal, trimmed. false unless the whole field is one.
static inline bool aoku__double(const char *p, const char *e, double *out) {
  // the powers of ten a double holds exactly.
  static const double TENS[] = {1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7,
                                1e8, 1e9, 1e10, 1e11, 1e12, 1e13, 1e14, 1e15};

  aoku__trim(&p, &e);

  const char *start = p;
  bool negative = p < e && *p == '-';

  p += negative || (p < e && *p == '+');

  uint64_t mantissa = 0;
  uint32_t digits = 0;
  uint32_t decimals = 0;

  for (; p < e && (uint8_t)(*p - '0') < 10; p++, digits++) {
    mantissa = mantissa * 10 + (uint8_t)(*p - '0');
  }

  if (p < e && *p == '.') {
    p++;

    for (; p < e && (uint8_t)(*p - '0') < 10; p++, digits++, decimals++) {
      mantissa = mantissa * 10 + (uint8_t)(*p - '0');
    }
  }

  // exact when the digits fit the 53 bits of a double and the power of ten
  // is one it holds: one division, correctly rounded.
  if (p != e || !digits || digits > 15) {
    return aoku__double_slow(start, e, out);
  }

  double value = (double)mantissa / TENS[decimals];

  *out = negative ? -value : value;
  return true;
}

// a whole number, trimmed. false unless the whole field is one that fits.
static inline bool aoku__int(const char *p, const char *e, int64_t *out) {
  aoku__trim(&p, &e);

  bool negative = p < e && *p == '-';

  p += negative || (p < e && *p == '+');

  uint64_t value = 0;
  uint32_t digits = 0;

  for (; p < e && (uint8_t)(*p - '0') < 10; p++, digits++) {
    value = value * 10 + (uint8_t)(*p - '0');
  }

  if (p != e || !digits || digits > 18) {
    return false;
  }

  *out = negative ? -(int64_t)value : (int64_t)value;
  return true;
}

#endif

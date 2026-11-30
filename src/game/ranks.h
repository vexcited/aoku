#ifndef AOKU_RANKS_H
#define AOKU_RANKS_H

#include <stdcountof.h>
#include <stdint.h>

// lazer's OsuColour.ForRank, from F at -1 to XH at 7.
static inline uint32_t rank_color(int32_t rank) {
  switch (rank) {
    case 6:
    case 7:
      return 0xde31ae;

    case 4:
    case 5:
      return 0x02b5c3;

    case 3:
      return 0x88da20;

    case 2:
      return 0xe3b130;

    case 1:
      return 0xff8e5d;

    case 0:
      return 0xff5a5a;

    default:
      return 0x3f3f3f;
  }
}

// lazer's DrawableRank.GetRankLetter.
static inline const char *rank_letters(int32_t rank) {
  static const char *const LETTERS[] = {"D", "C", "B",  "A",
                                        "S", "S", "SS", "SS"};

  return rank >= 0 && rank < (int32_t)countof(LETTERS) ? LETTERS[rank] : "F";
}

// lazer's GetRankLetterColour, the bottom of the gradients of the best.
static inline uint32_t rank_letter_color(int32_t rank) {
  static const uint32_t COLORS[] = {0x512525, 0x473625, 0x553a2b, 0x275227,
                                    0xffb800, 0xafdff0, 0xffb800, 0xafdff0};

  return rank >= 0 && rank < (int32_t)countof(COLORS) ? COLORS[rank] : 0xcc3333;
}

#endif

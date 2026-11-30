#ifndef AOKU_MODS_H
#define AOKU_MODS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ========================================================================== */
/* the mods of the osu! ruleset, as lazer has them: what each is, what it     */
/* cannot be with, its settings, what it does to a score, and how lazer       */
/* keeps them.                                                                */
/* ========================================================================== */

// in the order lazer lists them, column by column.
typedef enum : uint8_t {
  AOKU_MOD_EZ,
  AOKU_MOD_NF,
  AOKU_MOD_HT,
  AOKU_MOD_DC,

  AOKU_MOD_HR,
  AOKU_MOD_SD,
  AOKU_MOD_PF,
  AOKU_MOD_DT,
  AOKU_MOD_NC,
  AOKU_MOD_HD,
  AOKU_MOD_TC,
  AOKU_MOD_FL,
  AOKU_MOD_BL,
  AOKU_MOD_ST,
  AOKU_MOD_AC,

  AOKU_MOD_TP,
  AOKU_MOD_DA,
  AOKU_MOD_CL,
  AOKU_MOD_RD,
  AOKU_MOD_MR,
  AOKU_MOD_AL,
  AOKU_MOD_SG,

  AOKU_MOD_AT,
  AOKU_MOD_CN,
  AOKU_MOD_RX,
  AOKU_MOD_AP,
  AOKU_MOD_SO,

  AOKU_MOD_TR,
  AOKU_MOD_WG,
  AOKU_MOD_SI,
  AOKU_MOD_GR,
  AOKU_MOD_DF,
  AOKU_MOD_WU,
  AOKU_MOD_WD,
  AOKU_MOD_BR,
  AOKU_MOD_AD,
  AOKU_MOD_MU,
  AOKU_MOD_NS,
  AOKU_MOD_MG,
  AOKU_MOD_RP,
  AOKU_MOD_AS,
  AOKU_MOD_FR,
  AOKU_MOD_BU,
  AOKU_MOD_SY,
  AOKU_MOD_DP,
  AOKU_MOD_BM,

  AOKU_MOD_TD,
  AOKU_MOD_SV2,

  AOKU_MOD_COUNT,
} aoku_mod;

static_assert(AOKU_MOD_COUNT <= 64);

// the bit of a mod in a set of them.
#define AOKU_MOD_BIT(mod) (UINT64_C(1) << (mod))

// lazer's ModType, in the order of its enum.
typedef enum : uint8_t {
  AOKU_MOD_REDUCTION,
  AOKU_MOD_INCREASE,
  AOKU_MOD_CONVERSION,
  AOKU_MOD_AUTOMATION,
  AOKU_MOD_FUN,
  AOKU_MOD_SYSTEM,
  AOKU_MOD_TYPE_COUNT,
} aoku_mod_type;

// the most settings a mod has.
#define AOKU_MOD_SETTINGS 6

// where each setting of a mod is in its values, in the order lazer shows
// them. a setting that is a toggle is 0 or 1, one that is a choice is the
// index of what is chosen, and one that can be left empty is NAN when it is.
enum {
  AOKU_EZ_RETRIES = 0,

  AOKU_HT_SPEED = 0,
  AOKU_HT_PITCH = 1,

  AOKU_DC_SPEED = 0,

  AOKU_SD_TAIL = 0,
  AOKU_SD_RESTART = 1,

  AOKU_PF_RESTART = 0,

  AOKU_DT_SPEED = 0,
  AOKU_DT_PITCH = 1,

  AOKU_NC_SPEED = 0,

  AOKU_HD_ONLY_APPROACH = 0,

  AOKU_FL_FOLLOW_DELAY = 0,
  AOKU_FL_SIZE = 1,
  AOKU_FL_COMBO_SIZE = 2,

  AOKU_AC_MINIMUM = 0,
  AOKU_AC_MODE = 1,
  AOKU_AC_RESTART = 2,

  AOKU_TP_SEED = 0,
  AOKU_TP_METRONOME = 1,

  AOKU_DA_CS = 0,
  AOKU_DA_HP = 1,
  AOKU_DA_OD = 2,
  AOKU_DA_AR = 3,
  AOKU_DA_EXTENDED = 4,

  AOKU_CL_NO_HEAD_ACCURACY = 0,
  AOKU_CL_NOTE_LOCK = 1,
  AOKU_CL_TAIL_SAMPLE = 2,
  AOKU_CL_FADE_EARLY = 3,
  AOKU_CL_HEALTH = 4,

  AOKU_RD_SHARPNESS = 0,
  AOKU_RD_SEED = 1,

  AOKU_MR_AXES = 0,

  AOKU_WG_STRENGTH = 0,

  AOKU_GR_SCALE = 0,
  AOKU_DF_SCALE = 0,

  AOKU_WU_INITIAL = 0,
  AOKU_WU_FINAL = 1,
  AOKU_WU_PITCH = 2,

  AOKU_WD_INITIAL = 0,
  AOKU_WD_FINAL = 1,
  AOKU_WD_PITCH = 2,

  AOKU_BR_SPEED = 0,
  AOKU_BR_DIRECTION = 1,

  AOKU_AD_SCALE = 0,
  AOKU_AD_STYLE = 1,

  AOKU_MU_INVERSE = 0,
  AOKU_MU_METRONOME = 1,
  AOKU_MU_COMBO = 2,
  AOKU_MU_HIT_SOUNDS = 3,

  AOKU_NS_COMBO = 0,

  AOKU_MG_STRENGTH = 0,
  AOKU_RP_STRENGTH = 0,

  AOKU_AS_INITIAL = 0,
  AOKU_AS_PITCH = 1,

  AOKU_DP_DEPTH = 0,
  AOKU_DP_APPROACH = 1,

  AOKU_BM_COMBO = 0,
  AOKU_BM_SIZE = 1,
};

typedef enum : uint8_t {
  AOKU_SETTING_TOGGLE,
  // a number from `min` to `max` by `step`, on a slider.
  AOKU_SETTING_SLIDER,
  // the same, shown as a rate, as 1.50x.
  AOKU_SETTING_MULTIPLIER,
  // the same, shown as a percentage, as 90.0%.
  AOKU_SETTING_PERCENTAGE,
  // a value of the beatmap, followed while NAN. `max` and `min` grow to
  // `extended_min` and `extended_max` with extended limits.
  AOKU_SETTING_DIFFICULTY,
  // a whole number typed in a box, NAN while the box is empty.
  AOKU_SETTING_NUMBER,
  // one of `choices`.
  AOKU_SETTING_CHOICE,
} aoku_setting_kind;

// what lazer holds a setting in, which rounds it and says how it is written.
typedef enum : uint8_t {
  AOKU_VALUE_BOOL,
  AOKU_VALUE_INT,
  AOKU_VALUE_FLOAT,
  AOKU_VALUE_DOUBLE,
} aoku_value_type;

typedef struct {
  const char *label, *description;
  // its name in the json lazer keeps mods in.
  const char *key;
  aoku_setting_kind kind;
  aoku_value_type type;
  double fallback, min, max, step;
  double extended_min, extended_max;
  const char *const *choices;
  uint8_t nchoices;
} aoku_setting;

typedef struct {
  const char *acronym, *name, *description;
  aoku_mod_type type;
  // the mods it cannot be on with.
  uint64_t incompatible;
  // lazer's Ranked with every setting at its default: scores with it can
  // give pp. aoku_mods_ranked tells it with the settings set.
  bool ranked;
  // lazer's UserPlayable.
  bool playable;
  // lazer's RequiresConfiguration: it does nothing until a setting is set.
  bool needs_settings;
  // its bits in a legacy replay, 0 for none.
  uint32_t legacy;
  uint8_t nsettings;
  aoku_setting settings[AOKU_MOD_SETTINGS];
} aoku_mod_info;

extern const aoku_mod_info aoku_mod_infos[AOKU_MOD_COUNT];

typedef struct {
  // AOKU_MOD_BIT of each mod on.
  uint64_t on;
  // the settings of every mod, kept while it is off.
  double values[AOKU_MOD_COUNT][AOKU_MOD_SETTINGS];
} aoku_mods;

// what a beatmap is set to, or what a play has.
typedef struct {
  float cs, ar, od, hp;
} aoku_stats;

// no mods, every setting at its default.
void aoku_mods_init(aoku_mods *m);
// puts every setting of `mod` back to its default.
void aoku_mod_reset(aoku_mods *m, aoku_mod mod);
// turns `mod` on or off. turning one on turns off those it cannot be with.
void aoku_mod_toggle(aoku_mods *m, aoku_mod mod, bool on);
// sets a setting, held within what it can be.
void aoku_mod_set(aoku_mods *m, aoku_mod mod, uint8_t setting, double value);
// whether a setting of `mod` is not its default.
[[gnu::pure]] bool aoku_mod_customised(const aoku_mods *m, aoku_mod mod);
// whether the mods in `on` can all be on together.
[[gnu::const]] bool aoku_mods_compatible(uint64_t on);
// the mod of an acronym, AOKU_MOD_COUNT for none.
[[gnu::pure]] aoku_mod aoku_mod_of(const char *acronym, size_t len);

// gives random and target practice a seed of lazer's making when theirs is
// left empty, as a play does before it starts: the score keeps it.
void aoku_mods_seed(aoku_mods *m);

// what a play has with `m` on a beatmap set to `base`: easy, hard rock,
// target practice and difficulty adjust, in that order. the rate of the
// song changes none of them.
[[gnu::pure]] aoku_stats aoku_mods_stats(const aoku_mods *m, aoku_stats base);
// how fast the song goes with `m`, 1 without a mod that changes it. the
// ones that ramp give where they start.
[[gnu::pure]] double aoku_mods_rate(const aoku_mods *m);
// lazer's GetAdjustedDisplayDifficulty of osu!: aoku_mods_stats, with the
// approach and the accuracy the rate of the song makes them feel like.
[[gnu::pure]] aoku_stats aoku_mods_felt(const aoku_mods *m, aoku_stats base);
// what a score is multiplied by, as lazer's second calculator does it.
// `base` is what the beatmap is set to, for difficulty adjust.
[[gnu::pure]] double aoku_mods_multiplier(const aoku_mods *m, aoku_stats base);
// whether a score with `m` is ranked, as lazer's mod select tells.
[[gnu::pure]] bool aoku_mods_ranked(const aoku_mods *m);
// the bits of a legacy replay.
[[gnu::pure]] uint32_t aoku_mods_legacy(const aoku_mods *m);

// writes `m` as lazer keeps it in a score or a preset, a json list of
// acronyms with the settings that are not their default, `[]` for none
// where a score keeps an empty string. returns the length it needs, as
// snprintf does.
size_t aoku_mods_json(const aoku_mods *m, char *out, size_t size);
// reads that json. mods that are not of the osu! ruleset are skipped.
bool aoku_mods_parse(aoku_mods *m, const char *json, size_t len);

#ifdef __cplusplus
}
#endif

#endif

#include <aoku/beatmap.h>
#include <aoku/mods.h>

#include <math.h>
#include <stdcountof.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// .NET rounds every step of lazer's arithmetic, it never fuses a multiply
// and an add as clang would.
#pragma STDC FP_CONTRACT OFF

#define BIT(mod) AOKU_MOD_BIT(AOKU_MOD_##mod)

// the types lazer's IncompatibleMods name that more than one mod is of.
#define RATE_ADJUST (BIT(HT) | BIT(DC) | BIT(DT) | BIT(NC))
#define TIME_RAMP (BIT(WU) | BIT(WD))
#define AUTOPLAY (BIT(AT) | BIT(CN))
#define CREATES_REPLAY (BIT(AT) | BIT(CN))
#define FAIL_CONDITION (BIT(SD) | BIT(PF) | BIT(AC))
#define VISIBILITY_ADJUSTMENT                                            \
  (BIT(HD) | BIT(TC) | BIT(TP) | BIT(TR) | BIT(WG) | BIT(SI) | BIT(GR) | \
   BIT(DF) | BIT(DP))
#define HIDES_APPROACH (BIT(HD) | BIT(SI) | BIT(GR) | BIT(DF) | BIT(TP))
#define REQUIRES_APPROACH (BIT(TC) | BIT(AD))
#define SCALE_TWEEN (BIT(GR) | BIT(DF))

// lazer's LegacyMods.
enum : uint32_t {
  LEGACY_NF = 1 << 0,
  LEGACY_EZ = 1 << 1,
  LEGACY_TD = 1 << 2,
  LEGACY_HD = 1 << 3,
  LEGACY_HR = 1 << 4,
  LEGACY_SD = 1 << 5,
  LEGACY_DT = 1 << 6,
  LEGACY_RX = 1 << 7,
  LEGACY_HT = 1 << 8,
  LEGACY_NC = 1 << 9,
  LEGACY_FL = 1 << 10,
  LEGACY_AT = 1 << 11,
  LEGACY_SO = 1 << 12,
  LEGACY_AP = 1 << 13,
  LEGACY_PF = 1 << 14,
  LEGACY_CN = 1 << 22,
  LEGACY_TP = 1 << 23,
  LEGACY_SV2 = 1 << 29,
};

static const char *const ACCURACY_MODES[] = {"Maximum achievable", "Standard"};
static const char *const AXES[] = {"Horizontal", "Vertical", "Both"};
static const char *const DIRECTIONS[] = {"Clockwise", "Counterclockwise"};
static const char *const STYLES[] = {
  "Linear",      "Gravity",     "InOut1",      "InOut2",      "Accelerate1",
  "Accelerate2", "Accelerate3", "Decelerate1", "Decelerate2", "Decelerate3",
};

#define TOGGLE(label_, description_, key_, on) \
  {.label = label_,                            \
   .description = description_,                \
   .key = key_,                                \
   .kind = AOKU_SETTING_TOGGLE,                \
   .type = AOKU_VALUE_BOOL,                    \
   .fallback = on,                             \
   .max = 1,                                   \
   .step = 1}

#define PITCH(on)                                               \
  TOGGLE("Adjust pitch", "Should pitch be adjusted with speed", \
         "adjust_pitch", on)

#define RESTART(on)                                                           \
  TOGGLE("Restart on fail", "Automatically restarts when failed.", "restart", \
         on)

#define RATE(label_, description_, key_, fallback_, min_, max_) \
  {.label = label_,                                             \
   .description = description_,                                 \
   .key = key_,                                                 \
   .kind = AOKU_SETTING_MULTIPLIER,                             \
   .type = AOKU_VALUE_DOUBLE,                                   \
   .fallback = fallback_,                                       \
   .min = min_,                                                 \
   .max = max_,                                                 \
   .step = 0.01}

#define SEED                                                   \
  {.label = "Seed",                                            \
   .description = "Use a custom seed instead of a random one", \
   .key = "seed",                                              \
   .kind = AOKU_SETTING_NUMBER,                                \
   .type = AOKU_VALUE_INT,                                     \
   .fallback = NAN,                                            \
   .max = INT32_MAX,                                           \
   .step = 1}

#define DIFFICULTY(label_, description_, key_, extended_min_) \
  {.label = label_,                                           \
   .description = description_,                               \
   .key = key_,                                               \
   .kind = AOKU_SETTING_DIFFICULTY,                           \
   .type = AOKU_VALUE_FLOAT,                                  \
   .fallback = NAN,                                           \
   .min = 0,                                                  \
   .max = 10,                                                 \
   .step = 0.1f,                                              \
   .extended_min = extended_min_,                             \
   .extended_max = 11}

#define CHOICE(label_, description_, key_, list, fallback_) \
  {.label = label_,                                         \
   .description = description_,                             \
   .key = key_,                                             \
   .kind = AOKU_SETTING_CHOICE,                             \
   .type = AOKU_VALUE_INT,                                  \
   .fallback = fallback_,                                   \
   .max = countof(list) - 1,                                \
   .step = 1,                                               \
   .choices = list,                                         \
   .nchoices = countof(list)}

#define SLIDER(label_, description_, key_, type_, fallback_, min_, max_, \
               step_)                                                    \
  {.label = label_,                                                      \
   .description = description_,                                          \
   .key = key_,                                                          \
   .kind = AOKU_SETTING_SLIDER,                                          \
   .type = type_,                                                        \
   .fallback = fallback_,                                                \
   .min = min_,                                                          \
   .max = max_,                                                          \
   .step = step_}

const aoku_mod_info aoku_mod_infos[AOKU_MOD_COUNT] =
  {
    [AOKU_MOD_EZ] =
      {
        .acronym = "EZ",
        .name = "Easy",
        .description = "Larger circles, more forgiving HP drain, less accuracy "
                       "required, and extra lives!",
        .type = AOKU_MOD_REDUCTION,
        .incompatible = BIT(HR) | BIT(DA) | BIT(AC),
        .ranked = true,
        .playable = true,
        .legacy = LEGACY_EZ,
        .nsettings = 1,
        .settings =
          {
            SLIDER("Extra Lives", "Number of extra lives", "retries",
                   AOKU_VALUE_INT, 2, 0, 10, 1),
          },
      },
    [AOKU_MOD_NF] =
      {
        .acronym = "NF",
        .name = "No Fail",
        .description = "You can't fail, no matter what.",
        .type = AOKU_MOD_REDUCTION,
        .incompatible = FAIL_CONDITION | BIT(CN),
        .ranked = true,
        .playable = true,
        .legacy = LEGACY_NF,
      },
    [AOKU_MOD_HT] =
      {
        .acronym = "HT",
        .name = "Half Time",
        .description = "Less zoom...",
        .type = AOKU_MOD_REDUCTION,
        .incompatible = (TIME_RAMP | BIT(AS) | RATE_ADJUST) & ~BIT(HT),
        .ranked = true,
        .playable = true,
        .legacy = LEGACY_HT,
        .nsettings = 2,
        .settings =
          {
            RATE("Speed decrease", "The actual decrease to apply",
                 "speed_change", 0.75, 0.5, 0.99),
            PITCH(false),
          },
      },
    [AOKU_MOD_DC] =
      {
        .acronym = "DC",
        .name = "Daycore",
        .description = "Whoaaaaa...",
        .type = AOKU_MOD_REDUCTION,
        .incompatible = (TIME_RAMP | BIT(AS) | RATE_ADJUST) & ~BIT(DC),
        .ranked = true,
        .playable = true,
        .nsettings = 1,
        .settings =
          {
            RATE("Speed decrease", "The actual decrease to apply",
                 "speed_change", 0.75, 0.5, 0.99),
          },
      },

    [AOKU_MOD_HR] =
      {
        .acronym = "HR",
        .name = "Hard Rock",
        .description = "Everything just got a bit harder...",
        .type = AOKU_MOD_INCREASE,
        .incompatible = BIT(EZ) | BIT(DA) | BIT(MR),
        .ranked = true,
        .playable = true,
        .legacy = LEGACY_HR,
      },
    [AOKU_MOD_SD] =
      {
        .acronym = "SD",
        .name = "Sudden Death",
        .description = "Miss and fail.",
        .type = AOKU_MOD_INCREASE,
        .incompatible = BIT(NF) | BIT(CN) | BIT(PF) | BIT(TP),
        .ranked = true,
        .playable = true,
        .legacy = LEGACY_SD,
        .nsettings = 2,
        .settings =
          {
            TOGGLE("Also fail when missing a slider tail", "",
                   "fail_on_slider_tail", false),
            RESTART(false),
          },
      },
    [AOKU_MOD_PF] =
      {
        .acronym = "PF",
        .name = "Perfect",
        .description = "SS or quit.",
        .type = AOKU_MOD_INCREASE,
        .incompatible = BIT(NF) | BIT(CN) | BIT(SD) | BIT(AC),
        .ranked = true,
        .playable = true,
        .legacy = LEGACY_PF | LEGACY_SD,
        .nsettings = 1,
        .settings = {RESTART(true)},
      },
    [AOKU_MOD_DT] =
      {
        .acronym = "DT",
        .name = "Double Time",
        .description = "Zoooooooooom...",
        .type = AOKU_MOD_INCREASE,
        .incompatible = (TIME_RAMP | BIT(AS) | RATE_ADJUST) & ~BIT(DT),
        .ranked = true,
        .playable = true,
        .legacy = LEGACY_DT,
        .nsettings = 2,
        .settings =
          {
            RATE("Speed increase", "The actual increase to apply",
                 "speed_change", 1.5, 1.01, 2),
            PITCH(false),
          },
      },
    [AOKU_MOD_NC] =
      {
        .acronym = "NC",
        .name = "Nightcore",
        .description = "Uguuuuuuuu...",
        .type = AOKU_MOD_INCREASE,
        .incompatible = (TIME_RAMP | BIT(AS) | RATE_ADJUST) & ~BIT(NC),
        .ranked = true,
        .playable = true,
        .legacy = LEGACY_NC | LEGACY_DT,
        .nsettings = 1,
        .settings =
          {
            RATE("Speed increase", "The actual increase to apply",
                 "speed_change", 1.5, 1.01, 2),
          },
      },
    [AOKU_MOD_HD] =
      {
        .acronym = "HD",
        .name = "Hidden",
        .description =
          "Play with no approach circles and fading circles/sliders.",
        .type = AOKU_MOD_INCREASE,
        .incompatible = REQUIRES_APPROACH | BIT(SI) | BIT(DP) | BIT(FR),
        .ranked = true,
        .playable = true,
        .legacy = LEGACY_HD,
        .nsettings = 1,
        .settings =
          {
            TOGGLE("Only fade approach circles",
                   "The main object body will not fade when enabled.",
                   "only_fade_approach_circles", false),
          },
      },
    [AOKU_MOD_TC] =
      {
        .acronym = "TC",
        .name = "Traceable",
        .description = "Put your faith in the approach circles...",
        .type = AOKU_MOD_INCREASE,
        .incompatible = HIDES_APPROACH | BIT(DP),
        .ranked = true,
        .playable = true,
      },
    [AOKU_MOD_FL] =
      {
        .acronym = "FL",
        .name = "Flashlight",
        .description = "Restricted view area.",
        .type = AOKU_MOD_INCREASE,
        .incompatible = BIT(BM) | BIT(BL),
        .ranked = true,
        .playable = true,
        .legacy = LEGACY_FL,
        .nsettings = 3,
        .settings =
          {
            SLIDER("Follow delay",
                   "Milliseconds until the flashlight reaches the "
                   "cursor",
                   "follow_delay", AOKU_VALUE_DOUBLE, 120, 120, 1200, 120),
            SLIDER("Flashlight size",
                   "Multiplier applied to the default flashlight "
                   "size.",
                   "size_multiplier", AOKU_VALUE_FLOAT, 1, 0.5f, 2, 0.1f),
            TOGGLE("Change size based on combo",
                   "Decrease the flashlight size as "
                   "combo increases.",
                   "combo_based_size", true),
          },
      },
    [AOKU_MOD_BL] =
      {
        .acronym = "BL",
        .name = "Blinds",
        .description = "Play with blinds on your screen.",
        .type = AOKU_MOD_INCREASE,
        .incompatible = BIT(FL),
        .ranked = true,
        .playable = true,
      },
    [AOKU_MOD_ST] =
      {
        .acronym = "ST",
        .name = "Strict Tracking",
        .description =
          "Once you start a slider, follow precisely or get a miss.",
        .type = AOKU_MOD_INCREASE,
        .incompatible = BIT(CL) | BIT(TP),
        .playable = true,
      },
    [AOKU_MOD_AC] =
      {
        .acronym = "AC",
        .name = "Accuracy Challenge",
        .description = "Fail if your accuracy drops too low!",
        .type = AOKU_MOD_INCREASE,
        .incompatible = BIT(NF) | BIT(CN) | BIT(EZ) | BIT(PF),
        .ranked = true,
        .playable = true,
        .nsettings = 3,
        .settings =
          {
            {
              .label = "Minimum accuracy",
              .description =
                "Trigger a failure if your accuracy goes below this "
                "value.",
              .key = "minimum_accuracy",
              .kind = AOKU_SETTING_PERCENTAGE,
              .type = AOKU_VALUE_DOUBLE,
              .fallback = 0.9,
              .min = 0.60,
              .max = 0.999,
              .step = 0.001,
            },
            CHOICE("Accuracy mode",
                   "The mode of accuracy that will trigger "
                   "failure.",
                   "accuracy_judge_mode", ACCURACY_MODES, 0),
            RESTART(false),
          },
      },

    [AOKU_MOD_TP] =
      {
        .acronym = "TP",
        .name = "Target Practice",
        .description = "Practice keeping up with the beat of the song.",
        .type = AOKU_MOD_CONVERSION,
        .incompatible = REQUIRES_APPROACH | BIT(RD) | BIT(SO) | BIT(ST) |
                        BIT(SD) | BIT(DP) | BIT(DA),
        .playable = true,
        .legacy = LEGACY_TP,
        .nsettings = 2,
        .settings =
          {
            SEED,
            TOGGLE("Metronome ticks",
                   "Whether a metronome beat should play in the "
                   "background",
                   "metronome", true),
          },
      },
    [AOKU_MOD_DA] =
      {
        .acronym = "DA",
        .name = "Difficulty Adjust",
        .description = "Override a beatmap's difficulty settings.",
        .type = AOKU_MOD_CONVERSION,
        .incompatible = BIT(EZ) | BIT(HR) | BIT(TP),
        .playable = true,
        .needs_settings = true,
        .nsettings = 5,
        .settings =
          {
            DIFFICULTY("Circle Size", "Override a beatmap's set CS.",
                       "circle_size", 0),
            DIFFICULTY("HP Drain", "Override a beatmap's set HP.", "drain_rate",
                       0),
            DIFFICULTY("Accuracy", "Override a beatmap's set OD.",
                       "overall_difficulty", 0),
            DIFFICULTY("Approach Rate", "Override a beatmap's set AR.",
                       "approach_rate", -10),
            TOGGLE("Extended Limits", "Adjust difficulty beyond sane limits.",
                   "extended_limits", false),
          },
      },
    [AOKU_MOD_CL] =
      {
        .acronym = "CL",
        .name = "Classic",
        .description = "Feeling nostalgic?",
        .type = AOKU_MOD_CONVERSION,
        .incompatible = BIT(ST),
        .playable = true,
        .nsettings = 5,
        .settings =
          {
            TOGGLE("No slider head accuracy requirement",
                   "Scores sliders "
                   "proportionally to the number of ticks hit.",
                   "no_slider_head_accuracy", true),
            TOGGLE("Apply classic note lock",
                   "Applies note lock to the full hit "
                   "window.",
                   "classic_note_lock", true),
            TOGGLE("Always play a slider's tail sample",
                   "Always plays a slider's "
                   "tail sample regardless of whether it was hit or not.",
                   "always_play_tail_sample", true),
            TOGGLE("Fade out hit circles earlier",
                   "Make hit circles fade out into "
                   "a miss, rather than after it.",
                   "fade_hit_circle_early", true),
            TOGGLE("Classic health",
                   "More closely resembles the original HP drain "
                   "mechanics.",
                   "classic_health", true),
          },
      },
    [AOKU_MOD_RD] =
      {
        .acronym = "RD",
        .name = "Random",
        .description = "It never gets boring!",
        .type = AOKU_MOD_CONVERSION,
        .incompatible = BIT(TP),
        .playable = true,
        .nsettings = 2,
        .settings =
          {
            SLIDER("Angle sharpness", "How sharp angles should be",
                   "angle_sharpness", AOKU_VALUE_FLOAT, 7, 1, 10, 0.1f),
            SEED,
          },
      },
    [AOKU_MOD_MR] =
      {
        .acronym = "MR",
        .name = "Mirror",
        .description = "Flip objects on the chosen axes.",
        .type = AOKU_MOD_CONVERSION,
        .incompatible = BIT(HR),
        .playable = true,
        .nsettings = 1,
        .settings = {CHOICE("Flipped axes", "", "reflection", AXES, 0)},
      },
    [AOKU_MOD_AL] =
      {
        .acronym = "AL",
        .name = "Alternate",
        .description = "Don't use the same key twice in a row!",
        .type = AOKU_MOD_CONVERSION,
        .incompatible = AUTOPLAY | BIT(RX) | BIT(CN) | BIT(SG),
        .ranked = true,
        .playable = true,
      },
    [AOKU_MOD_SG] =
      {
        .acronym = "SG",
        .name = "Single Tap",
        .description = "You must only use one key!",
        .type = AOKU_MOD_CONVERSION,
        .incompatible = AUTOPLAY | BIT(RX) | BIT(CN) | BIT(AL),
        .ranked = true,
        .playable = true,
      },

    [AOKU_MOD_AT] =
      {
        .acronym = "AT",
        .name = "Autoplay",
        .description = "Watch a perfect automated play through the song.",
        .type = AOKU_MOD_AUTOMATION,
        .incompatible = BIT(CN) | BIT(RX) | BIT(AS) | BIT(TD) | BIT(MG) |
                        BIT(RP) | BIT(AP) | BIT(SO) | BIT(AL) | BIT(SG) |
                        BIT(WG) | BIT(DP),
        .legacy = LEGACY_AT,
      },
    [AOKU_MOD_CN] =
      {
        .acronym = "CN",
        .name = "Cinema",
        .description = "Watch the video without visual distractions.",
        .type = AOKU_MOD_AUTOMATION,
        .incompatible = (BIT(CN) | BIT(RX) | BIT(AS) | BIT(TD) | AUTOPLAY |
                         BIT(NF) | FAIL_CONDITION | BIT(MG) | BIT(AP) |
                         BIT(SO) | BIT(AL) | BIT(SG) | BIT(RP)) &
                        ~BIT(CN),
        .legacy = LEGACY_CN | LEGACY_AT,
      },
    [AOKU_MOD_RX] =
      {
        .acronym = "RX",
        .name = "Relax",
        .description = "You don't need to click. Give your clicking/tapping "
                       "fingers a break from the heat of things.",
        .type = AOKU_MOD_AUTOMATION,
        .incompatible = AUTOPLAY | BIT(AP) | BIT(MG) | BIT(AL) | BIT(SG),
        .playable = true,
        .legacy = LEGACY_RX,
      },
    [AOKU_MOD_AP] =
      {
        .acronym = "AP",
        .name = "Autopilot",
        .description = "Automatic cursor movement - just follow the rhythm.",
        .type = AOKU_MOD_AUTOMATION,
        .incompatible =
          BIT(SO) | BIT(RX) | AUTOPLAY | BIT(MG) | BIT(RP) | BIT(TD),
        .playable = true,
        .legacy = LEGACY_AP,
      },
    [AOKU_MOD_SO] =
      {
        .acronym = "SO",
        .name = "Spun Out",
        .description = "Spinners will be automatically completed.",
        .type = AOKU_MOD_AUTOMATION,
        .incompatible = AUTOPLAY | BIT(AP) | BIT(TP),
        .ranked = true,
        .playable = true,
        .legacy = LEGACY_SO,
      },

    [AOKU_MOD_TR] =
      {
        .acronym = "TR",
        .name = "Transform",
        .description = "Everything rotates. EVERYTHING.",
        .type = AOKU_MOD_FUN,
        .incompatible = BIT(WG) | BIT(MG) | BIT(RP) | BIT(FR) | BIT(DP),
        .playable = true,
      },
    [AOKU_MOD_WG] =
      {
        .acronym = "WG",
        .name = "Wiggle",
        .description = "They just won't stay still...",
        .type = AOKU_MOD_FUN,
        .incompatible = BIT(AT) | BIT(TR) | BIT(MG) | BIT(RP) | BIT(DP),
        .playable = true,
        .nsettings = 1,
        .settings =
          {
            SLIDER("Strength", "Multiplier applied to the wiggling strength.",
                   "strength", AOKU_VALUE_DOUBLE, 1, 0.1f, 2, 0.1f),
          },
      },
    [AOKU_MOD_SI] =
      {
        .acronym = "SI",
        .name = "Spin In",
        .description = "Circles spin in. No approach circles.",
        .type = AOKU_MOD_FUN,
        .incompatible = REQUIRES_APPROACH | SCALE_TWEEN | BIT(HD) | BIT(DP),
        .playable = true,
      },
    [AOKU_MOD_GR] =
      {
        .acronym = "GR",
        .name = "Grow",
        .description = "Hit them at the right size!",
        .type = AOKU_MOD_FUN,
        .incompatible =
          (REQUIRES_APPROACH | BIT(SI) | SCALE_TWEEN | BIT(DP)) & ~BIT(GR),
        .playable = true,
        .nsettings = 1,
        .settings =
          {
            SLIDER("Starting Size",
                   "The initial size multiplier applied to all "
                   "objects.",
                   "start_scale", AOKU_VALUE_FLOAT, 0.5f, 0, 0.99f, 0.01f),
          },
      },
    [AOKU_MOD_DF] =
      {
        .acronym = "DF",
        .name = "Deflate",
        .description = "Hit them at the right size!",
        .type = AOKU_MOD_FUN,
        .incompatible =
          (REQUIRES_APPROACH | BIT(SI) | SCALE_TWEEN | BIT(DP)) & ~BIT(DF),
        .playable = true,
        .nsettings = 1,
        .settings =
          {
            SLIDER("Starting Size",
                   "The initial size multiplier applied to all "
                   "objects.",
                   "start_scale", AOKU_VALUE_FLOAT, 2, 1, 25, 0.1f),
          },
      },
    [AOKU_MOD_WU] =
      {
        .acronym = "WU",
        .name = "Wind Up",
        .description = "Can you keep up?",
        .type = AOKU_MOD_FUN,
        .incompatible = RATE_ADJUST | BIT(AS) | BIT(WD),
        .playable = true,
        .nsettings = 3,
        .settings =
          {
            RATE("Initial rate", "The starting speed of the track",
                 "initial_rate", 1, 0.5, 1.99),
            RATE("Final rate", "The final speed to ramp to", "final_rate",
                 1.5, 0.51, 2),
            PITCH(true),
          },
      },
    [AOKU_MOD_WD] =
      {
        .acronym = "WD",
        .name = "Wind Down",
        .description = "Sloooow doooown...",
        .type = AOKU_MOD_FUN,
        .incompatible = RATE_ADJUST | BIT(AS) | BIT(WU),
        .playable = true,
        .nsettings = 3,
        .settings =
          {
            RATE("Initial rate", "The starting speed of the track",
                 "initial_rate", 1, 0.51, 2),
            RATE("Final rate", "The final speed to ramp to", "final_rate", 0.75,
                 0.5, 1.99),
            PITCH(true),
          },
      },
    [AOKU_MOD_BR] =
      {
        .acronym = "BR",
        .name = "Barrel Roll",
        .description = "The whole playfield is on a wheel!",
        .type = AOKU_MOD_FUN,
        .incompatible = BIT(BU),
        .playable = true,
        .nsettings = 2,
        .settings =
          {
            SLIDER("Roll speed", "Rotations per minute", "spin_speed",
                   AOKU_VALUE_DOUBLE, 0.5, 0.02, 12, 0.01),
            CHOICE("Direction", "The direction of rotation", "direction",
                   DIRECTIONS, 0),
          },
      },
    [AOKU_MOD_AD] =
      {
        .acronym = "AD",
        .name = "Approach Different",
        .description = "Never trust the approach circles...",
        .type = AOKU_MOD_FUN,
        .incompatible = HIDES_APPROACH | BIT(FR),
        .playable = true,
        .nsettings = 2,
        .settings =
          {
            SLIDER("Initial size",
                   "Change the initial size of the approach circle, "
                   "relative to hit circles.",
                   "scale", AOKU_VALUE_FLOAT, 4, 1.5f, 10, 0.1f),
            CHOICE(
              "Style", "Change the animation style of the approach circles.",
              "style", STYLES, 1),
          },
      },
    [AOKU_MOD_MU] =
      {
        .acronym = "MU",
        .name = "Muted",
        .description = "Can you still feel the rhythm without music?",
        .type = AOKU_MOD_FUN,
        .ranked = true,
        .playable = true,
        .nsettings = 4,
        .settings =
          {
            TOGGLE("Start muted", "Increase volume as combo builds.",
                   "inverse_muting", false),
            TOGGLE("Enable metronome",
                   "Add a metronome beat to help you keep track "
                   "of the rhythm.",
                   "enable_metronome", true),
            SLIDER("Final volume at combo",
                   "The combo count at which point the "
                   "track reaches its final volume.",
                   "mute_combo_count", AOKU_VALUE_INT, 100, 0, 500, 1),
            TOGGLE("Mute hit sounds",
                   "Hit sounds are also muted alongside the "
                   "track.",
                   "affects_hit_sounds", true),
          },
      },
    [AOKU_MOD_NS] =
      {
        .acronym = "NS",
        .name = "No Scope",
        .description = "Where's the cursor?",
        .type = AOKU_MOD_FUN,
        .incompatible = BIT(BM),
        .ranked = true,
        .playable = true,
        .nsettings = 1,
        .settings =
          {
            SLIDER("Hidden at combo",
                   "The combo count at which the cursor becomes "
                   "completely hidden",
                   "hidden_combo_count", AOKU_VALUE_INT, 10, 0, 50, 1),
          },
      },
    [AOKU_MOD_MG] =
      {
        .acronym = "MG",
        .name = "Magnetised",
        .description = "No need to chase the circles \u2013 your cursor is a "
                       "magnet!",
        .type = AOKU_MOD_FUN,
        .incompatible = BIT(AP) | BIT(WG) | BIT(TR) | AUTOPLAY | BIT(RX) |
                        BIT(RP) | BIT(BU) | BIT(DP),
        .playable = true,
        .nsettings = 1,
        .settings =
          {
            SLIDER("Attraction strength", "How strong the pull is.",
                   "attraction_strength", AOKU_VALUE_FLOAT, 0.5f, 0.05f, 1,
                   0.05f),
          },
      },
    [AOKU_MOD_RP] =
      {
        .acronym = "RP",
        .name = "Repel",
        .description = "Hit objects run away!",
        .type = AOKU_MOD_FUN,
        .incompatible =
          BIT(AP) | BIT(WG) | BIT(TR) | AUTOPLAY | BIT(MG) | BIT(BU) | BIT(DP),
        .playable = true,
        .nsettings = 1,
        .settings =
          {
            SLIDER("Repulsion strength", "How strong the repulsion is.",
                   "repulsion_strength", AOKU_VALUE_FLOAT, 0.5f, 0.05f, 1,
                   0.05f),
          },
      },
    [AOKU_MOD_AS] =
      {
        .acronym = "AS",
        .name = "Adaptive Speed",
        .description = "Let track speed adapt to you.",
        .type = AOKU_MOD_FUN,
        .incompatible = RATE_ADJUST | TIME_RAMP | AUTOPLAY,
        .playable = true,
        .nsettings = 2,
        .settings =
          {
            RATE("Initial rate", "The starting speed of the track",
                 "initial_rate", 1, 0.5, 2),
            PITCH(true),
          },
      },
    [AOKU_MOD_FR] =
      {
        .acronym = "FR",
        .name = "Freeze Frame",
        .description = "Burn the notes into your memory.",
        .type = AOKU_MOD_FUN,
        .incompatible = BIT(AD) | BIT(TR) | BIT(DP) | BIT(HD),
        .playable = true,
      },
    [AOKU_MOD_BU] =
      {
        .acronym = "BU",
        .name = "Bubbles",
        .description = "Don't let their popping distract you!",
        .type = AOKU_MOD_FUN,
        .incompatible = BIT(BR) | BIT(MG) | BIT(RP),
        .playable = true,
      },
    [AOKU_MOD_SY] =
      {
        .acronym = "SY",
        .name = "Synesthesia",
        .description = "Colours hit objects based on the rhythm.",
        .type = AOKU_MOD_FUN,
        .playable = true,
      },
    [AOKU_MOD_DP] =
      {
        .acronym = "DP",
        .name = "Depth",
        .description = "3D. Almost.",
        .type = AOKU_MOD_FUN,
        .incompatible =
          (BIT(AT) | BIT(MG) | BIT(RP) | BIT(FR) | VISIBILITY_ADJUSTMENT) &
          ~BIT(DP),
        .playable = true,
        .nsettings = 2,
        .settings =
          {
            SLIDER("Maximum depth", "How far away objects appear.", "max_depth",
                   AOKU_VALUE_FLOAT, 100, 50, 200, 10),
            TOGGLE("Show Approach Circles",
                   "Whether approach circles should be "
                   "visible.",
                   "show_approach_circles", true),
          },
      },
    [AOKU_MOD_BM] =
      {
        .acronym = "BM",
        .name = "Bloom",
        .description = "The cursor blooms into.. a larger cursor!",
        .type = AOKU_MOD_FUN,
        .incompatible = BIT(FL) | BIT(NS) | BIT(TD),
        .playable = true,
        .nsettings = 2,
        .settings =
          {
            SLIDER("Max size at combo",
                   "The combo count at which the cursor "
                   "reaches its maximum size",
                   "max_size_combo_count", AOKU_VALUE_INT, 50, 5, 100, 1),
            SLIDER("Final size multiplier",
                   "The multiplier applied to cursor size "
                   "when combo reaches maximum",
                   "max_cursor_size", AOKU_VALUE_FLOAT, 10, 5, 15, 0.5f),
          },
      },

    [AOKU_MOD_TD] =
      {
        .acronym = "TD",
        .name = "Touch Device",
        .description = "Automatically applied to plays on devices with a "
                       "touchscreen.",
        .type = AOKU_MOD_SYSTEM,
        .incompatible = CREATES_REPLAY | BIT(AP) | BIT(BM),
        .ranked = true,
        .playable = true,
        .legacy = LEGACY_TD,
      },
    [AOKU_MOD_SV2] =
      {
        .acronym = "SV2",
        .name = "Score V2",
        .description = "Score set on earlier osu! versions with the V2 scoring "
                       "algorithm active.",
        .type = AOKU_MOD_SYSTEM,
        .legacy = LEGACY_SV2,
      },
};

static inline bool is_on(const aoku_mods *m, aoku_mod mod) {
  return m->on & AOKU_MOD_BIT(mod);
}

/* ========================================================================== */
/* settings, held as lazer's bindables hold them.                             */
/* ========================================================================== */

static constexpr double POW10[] = {
  1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
  1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22,
};

// a decimal of .NET: `digits` times ten to the `exponent`.
typedef struct {
  int64_t digits;
  int exponent;
} decimal;

// what .NET's decimal keeps of a number: `significant` digits of it, 7 for
// a float and 15 for a double.
static decimal to_decimal(double v, int significant) {
  char text[32];
  decimal d = {};

  snprintf(text, sizeof text, "%.*e", significant - 1, fabs(v));

  const char *c = text;

  for (; *c != 'e'; c++) {
    if (*c != '.') {
      d.digits = d.digits * 10 + (*c - '0');
    }
  }

  d.exponent = atoi(c + 1) - (significant - 1);

  while (d.digits && d.digits % 10 == 0) {
    d.digits /= 10;
    d.exponent++;
  }

  d.digits = v < 0 ? -d.digits : d.digits;
  return d;
}

// the multiple of `step` nearest `v`, the even one on a tie, as a bindable
// rounds to its precision: on decimals, then back to a double.
static double snap(double v, double step, int significant) {
  decimal value = to_decimal(v, significant);
  decimal unit = to_decimal(step, significant);
  int shift = value.exponent - unit.exponent;

  if (!unit.digits || shift > 20 || shift < -20 || unit.exponent < -22 ||
      unit.exponent > 22) {
    return v;
  }

  _BitInt(128) num = value.digits;
  _BitInt(128) den = unit.digits;

  for (; shift > 0; shift--) {
    num *= 10;
  }

  for (; shift < 0; shift++) {
    den *= 10;
  }

  _BitInt(128) steps = num / den;
  _BitInt(128) rest = num % den;
  _BitInt(128) twice = rest < 0 ? -2 * rest : 2 * rest;

  if (twice > den || (twice == den && steps % 2)) {
    steps += num < 0 ? -1 : 1;
  }

  _BitInt(128) total = steps * unit.digits;

  return unit.exponent >= 0 ? (double)total * POW10[unit.exponent]
                            : (double)total / POW10[-unit.exponent];
}

static double clamp(double v, double min, double max) {
  return v < min ? min : v > max ? max : v;
}

static bool nullable(const aoku_setting *s) {
  return s->kind == AOKU_SETTING_NUMBER || s->kind == AOKU_SETTING_DIFFICULTY;
}

// what a setting holds once set to `v`. `parsed` is lazer's Parse rather
// than its controls: a difficulty takes its extended limits unrounded, and a
// seed any whole number.
static double hold(const aoku_mods *m, aoku_mod mod, uint8_t i, double v,
                   bool parsed) {
  const aoku_setting *s = &aoku_mod_infos[mod].settings[i];
  double min = s->min;
  double max = s->max;

  if (s->kind == AOKU_SETTING_TOGGLE) {
    return v != 0 && !isnan(v);
  }

  if (nullable(s) && isnan(v)) {
    return NAN;
  }

  if (s->kind == AOKU_SETTING_DIFFICULTY) {
    if (parsed || m->values[mod][AOKU_DA_EXTENDED]) {
      min = s->extended_min;
      max = s->extended_max;
    }

    float f = (float)clamp((float)v, min, max);

    if (!parsed) {
      f = (float)clamp((float)snap(f, (float)s->step, 7), min, max);
    }

    return f;
  }

  if (s->kind == AOKU_SETTING_NUMBER && parsed) {
    min = INT32_MIN;
  }

  // the combo it ends at can only be 0 while it starts loud.
  if (mod == AOKU_MOD_MU && i == AOKU_MU_COMBO &&
      m->values[mod][AOKU_MU_INVERSE]) {
    min = 1;
  }

  switch (s->type) {
    case AOKU_VALUE_FLOAT: {
      float f = (float)clamp((float)v, (float)min, (float)max);

      f = (float)snap(f, (float)s->step, 7);
      return (float)clamp(f, (float)min, (float)max);
    }

    case AOKU_VALUE_DOUBLE:
      return clamp(snap(clamp(v, min, max), s->step, 15), min, max);

    default:
      return clamp(nearbyint(v), min, max);
  }
}

static bool is_default(const aoku_setting *s, double v) {
  switch (s->type) {
    case AOKU_VALUE_FLOAT:
      if (s->kind == AOKU_SETTING_DIFFICULTY) {
        return isnan(v);
      }

      return fabsf((float)v - (float)s->fallback) <= (float)s->step / 2;

    case AOKU_VALUE_DOUBLE:
      return fabs(v - s->fallback) <= s->step / 2;

    default:
      return v == s->fallback || (isnan(v) && isnan(s->fallback));
  }
}

// sets a setting, then does what the mod does when that setting changes.
static void assign(aoku_mods *m, aoku_mod mod, uint8_t i, double v,
                   bool parsed) {
  double *values = m->values[mod];
  double before = values[i];

  values[i] = hold(m, mod, i, v, parsed);

  if (values[i] == before || (isnan(values[i]) && isnan(before))) {
    return;
  }

  const aoku_setting *s = aoku_mod_infos[mod].settings;

  switch (mod) {
    // the ramp never stays still.
    case AOKU_MOD_WU:
      if (i == AOKU_WU_INITIAL && values[i] >= values[AOKU_WU_FINAL]) {
        assign(m, mod, AOKU_WU_FINAL, values[i] + s[AOKU_WU_FINAL].step,
               parsed);
      }
      else if (i == AOKU_WU_FINAL && values[i] <= values[AOKU_WU_INITIAL]) {
        assign(m, mod, AOKU_WU_INITIAL, values[i] - s[AOKU_WU_INITIAL].step,
               parsed);
      }

      break;

    case AOKU_MOD_WD:
      if (i == AOKU_WD_INITIAL && values[i] <= values[AOKU_WD_FINAL]) {
        assign(m, mod, AOKU_WD_FINAL, values[i] - s[AOKU_WD_FINAL].step,
               parsed);
      }
      else if (i == AOKU_WD_FINAL && values[i] >= values[AOKU_WD_INITIAL]) {
        assign(m, mod, AOKU_WD_INITIAL, values[i] + s[AOKU_WD_INITIAL].step,
               parsed);
      }

      break;

    case AOKU_MOD_MU:
      if (i == AOKU_MU_INVERSE) {
        assign(m, mod, AOKU_MU_COMBO, values[AOKU_MU_COMBO], parsed);
      }

      break;

    // the sliders shrink back, taking what they show with them.
    case AOKU_MOD_DA:
      if (i == AOKU_DA_EXTENDED && !values[i] && !parsed) {
        for (uint8_t k = AOKU_DA_CS; k <= AOKU_DA_AR; k++) {
          assign(m, mod, k, values[k], false);
        }
      }

      break;

    default:
      break;
  }
}

void aoku_mod_reset(aoku_mods *m, aoku_mod mod) {
  const aoku_mod_info *info = &aoku_mod_infos[mod];

  for (uint8_t i = 0; i < AOKU_MOD_SETTINGS; i++) {
    m->values[mod][i] = i < info->nsettings
                          ? hold(m, mod, i, info->settings[i].fallback, false)
                          : 0;
  }
}

void aoku_mods_init(aoku_mods *m) {
  m->on = 0;

  for (uint8_t mod = 0; mod < AOKU_MOD_COUNT; mod++) {
    aoku_mod_reset(m, mod);
  }
}

void aoku_mod_set(aoku_mods *m, aoku_mod mod, uint8_t setting, double value) {
  const aoku_mod_info *info = &aoku_mod_infos[mod];

  if (setting >= info->nsettings ||
      (isnan(value) && !nullable(&info->settings[setting]))) {
    return;
  }

  assign(m, mod, setting, value, false);
}

bool aoku_mod_customised(const aoku_mods *m, aoku_mod mod) {
  const aoku_mod_info *info = &aoku_mod_infos[mod];

  for (uint8_t i = 0; i < info->nsettings; i++) {
    if (!is_default(&info->settings[i], m->values[mod][i])) {
      return true;
    }
  }

  return false;
}

/* ========================================================================== */
/* which mods are on together.                                                */
/* ========================================================================== */

bool aoku_mods_compatible(uint64_t on) {
  for (uint8_t mod = 0; mod < AOKU_MOD_COUNT; mod++) {
    if (on & AOKU_MOD_BIT(mod) && on & aoku_mod_infos[mod].incompatible) {
      return false;
    }
  }

  return true;
}

// as lazer's mod select does: what any mod named incompatible by another
// one on goes, then the new one comes.
void aoku_mod_toggle(aoku_mods *m, aoku_mod mod, bool on) {
  if (!on) {
    m->on &= ~AOKU_MOD_BIT(mod);
    return;
  }

  if (is_on(m, mod)) {
    return;
  }

  uint64_t all = m->on | AOKU_MOD_BIT(mod);
  uint64_t invalid = 0;

  for (uint8_t other = 0; other < AOKU_MOD_COUNT; other++) {
    if (all & AOKU_MOD_BIT(other)) {
      invalid |= aoku_mod_infos[other].incompatible & all;
    }
  }

  m->on = (m->on & ~invalid) | AOKU_MOD_BIT(mod);
}

aoku_mod aoku_mod_of(const char *acronym, size_t len) {
  for (uint8_t mod = 0; mod < AOKU_MOD_COUNT; mod++) {
    const char *name = aoku_mod_infos[mod].acronym;

    if (strlen(name) == len && !strncasecmp(name, acronym, len)) {
      return mod;
    }
  }

  return AOKU_MOD_COUNT;
}

/* ========================================================================== */
/* what the mods do to a play and to its score.                               */
/* ========================================================================== */

void aoku_mods_seed(aoku_mods *m) {
  static const uint8_t SEEDED[][2] = {
    {AOKU_MOD_RD, AOKU_RD_SEED},
    {AOKU_MOD_TP, AOKU_TP_SEED},
  };

  for (size_t i = 0; i < countof(SEEDED); i++) {
    double *seed = &m->values[SEEDED[i][0]][SEEDED[i][1]];

    // osu!framework's RNG.Next, an int from 0 under its largest.
    if (is_on(m, SEEDED[i][0]) && isnan(*seed)) {
      *seed = arc4random_uniform(INT32_MAX);
    }
  }
}

aoku_stats aoku_mods_stats(const aoku_mods *m, aoku_stats s) {
  if (is_on(m, AOKU_MOD_EZ)) {
    s.cs *= 0.5f;
    s.ar *= 0.5f;
    s.hp *= 0.5f;
    s.od *= 0.5f;
  }

  if (is_on(m, AOKU_MOD_HR)) {
    s.hp = fminf(s.hp * 1.4f, 10);
    s.od = fminf(s.od * 1.4f, 10);
    s.cs = fminf(s.cs * 1.3f, 10);
    s.ar = fminf(s.ar * 1.4f, 10);
  }

  if (is_on(m, AOKU_MOD_TP)) {
    s.ar *= 0.5f;
  }

  if (is_on(m, AOKU_MOD_DA)) {
    const double *v = m->values[AOKU_MOD_DA];

    s.hp = isnan(v[AOKU_DA_HP]) ? s.hp : (float)v[AOKU_DA_HP];
    s.od = isnan(v[AOKU_DA_OD]) ? s.od : (float)v[AOKU_DA_OD];
    s.cs = isnan(v[AOKU_DA_CS]) ? s.cs : (float)v[AOKU_DA_CS];
    s.ar = isnan(v[AOKU_DA_AR]) ? s.ar : (float)v[AOKU_DA_AR];
  }

  return s;
}

// lazer's InverseDifficultyRange: the setting that gives `value`.
static double inverse_range(double value, double at0, double at5, double at10) {
  double sign = (value > at5) - (value < at5);
  double towards = (at10 > at5) - (at10 < at5);

  return sign == towards ? (value - at5) / (at10 - at5) * 5 + 5
                         : (value - at5) / (at5 - at0) * 5 + 5;
}

aoku_stats aoku_mods_felt(const aoku_mods *m, aoku_stats base) {
  aoku_stats a = aoku_mods_stats(m, base);
  double rate = aoku_mods_rate(m);
  double preempt = aoku_difficulty_range(a.ar, 1800, 1200, 450) / rate;
  double great = aoku_difficulty_range(a.od, 80, 50, 20) / rate;

  a.ar = (float)inverse_range(preempt, 1800, 1200, 450);
  a.od = (float)inverse_range(great, 80, 50, 20);
  return a;
}

double aoku_mods_rate(const aoku_mods *m) {
  double rate = 1;

  for (uint8_t mod = 0; mod < AOKU_MOD_COUNT; mod++) {
    if (!is_on(m, mod)) {
      continue;
    }

    const double *v = m->values[mod];

    switch (mod) {
      case AOKU_MOD_HT:
      case AOKU_MOD_DC:
      case AOKU_MOD_DT:
      case AOKU_MOD_NC:
      case AOKU_MOD_AS:
        rate *= v[0];
        break;

      // before the first object the ramp is where it starts, rounded as its
      // speed is.
      case AOKU_MOD_WU:
      case AOKU_MOD_WD:
        rate *= nearbyint(v[0] * 100) / 100;
        break;

      default:
        break;
    }
  }

  return rate;
}

static double half_time(double speed) {
  return (int)(speed * 20) / 20.0 * 1.4 - 0.5;
}

static double double_time(double speed) {
  double value = (int)(speed * 10) / 10.0;
  double penalty = value != 1.5 && value != 1.0 ? 0.01 : 0.0;

  return (value - 1) * 0.46 + 1 - penalty;
}

static double hidden(const aoku_mods *m, bool timing) {
  double value = 1.04;

  if (m->values[AOKU_MOD_HD][AOKU_HD_ONLY_APPROACH]) {
    value -= 0.02;
  }

  if (timing) {
    value -= 0.02;
  }

  return value;
}

static double flashlight(const aoku_mods *m) {
  const double *v = m->values[AOKU_MOD_FL];
  float size = (float)v[AOKU_FL_SIZE];
  double value = fmax(1.02, fmin(1.2, 1.2 - 0.2 * (size - 1)));

  if (!v[AOKU_FL_COMBO_SIZE]) {
    value = 1 + (value - 1) / 5;
  }

  return value;
}

static double deflate(const aoku_mods *m) {
  const aoku_setting *s = &aoku_mod_infos[AOKU_MOD_DF].settings[AOKU_DF_SCALE];
  float scale = (float)m->values[AOKU_MOD_DF][AOKU_DF_SCALE];

  return 1.0 - fmax(0, 0.02 * (scale - (float)s->fallback));
}

static double easy(const aoku_mods *m) {
  const aoku_setting *s =
    &aoku_mod_infos[AOKU_MOD_EZ].settings[AOKU_EZ_RETRIES];
  int retries = (int)m->values[AOKU_MOD_EZ][AOKU_EZ_RETRIES];
  double value = 0.8 - fmax(0, 0.1 * (retries - (int)s->fallback));

  return fmax(0.4, value);
}

static double adjusted(double setting, float base) {
  double selected = isnan(setting) ? base : (float)setting;

  return fmax(0.1, 1.0 - fabs(selected - base) * 0.5);
}

static double difficulty_adjust(const aoku_mods *m, aoku_stats base) {
  const double *v = m->values[AOKU_MOD_DA];
  double cs = adjusted(v[AOKU_DA_CS], base.cs);
  double hp = adjusted(v[AOKU_DA_HP], base.hp);
  double od = adjusted(v[AOKU_DA_OD], base.od);
  double ar = adjusted(v[AOKU_DA_AR], base.ar);

  return fmax(0.1, cs * hp * od * ar);
}

static double time_ramp(const aoku_mods *m, aoku_mod mod) {
  const double *v = m->values[mod];
  double low = fmin(v[0], v[1]);
  double high = fmax(v[0], v[1]);
  double slow = low < 1 ? half_time(low) : double_time(low);
  double fast = high < 1 ? half_time(high) : double_time(high);

  return 0.8 * slow + 0.2 * fast;
}

static double alone(const aoku_mods *m, aoku_mod mod, aoku_stats base) {
  const double *v = m->values[mod];

  switch (mod) {
    case AOKU_MOD_EZ:
      return easy(m);

    case AOKU_MOD_NF:
      return 0.5;

    case AOKU_MOD_HT:
    case AOKU_MOD_DC:
      return half_time(v[0]);

    case AOKU_MOD_HR:
      return 1.09;

    case AOKU_MOD_DT:
    case AOKU_MOD_NC:
      return double_time(v[0]);

    case AOKU_MOD_HD:
      return hidden(m, false);

    case AOKU_MOD_TC:
      return 1.02;

    case AOKU_MOD_FL:
      return flashlight(m);

    case AOKU_MOD_BL:
      return 1.24;

    case AOKU_MOD_TP:
      return 0.01;

    case AOKU_MOD_DA:
      return difficulty_adjust(m, base);

    case AOKU_MOD_CL:
      return v[AOKU_CL_NOTE_LOCK] ? 0.985 : 0.96;

    case AOKU_MOD_RD:
      return 0.7;

    case AOKU_MOD_RX:
    case AOKU_MOD_AP:
      return 0.1;

    case AOKU_MOD_SO:
      return 0.95;

    case AOKU_MOD_DF:
      return deflate(m);

    case AOKU_MOD_WU:
    case AOKU_MOD_WD:
      return time_ramp(m, mod);

    case AOKU_MOD_AD:
      return 0.7;

    case AOKU_MOD_MG:
      return 0.7 - (float)v[AOKU_MG_STRENGTH] * 0.6;

    case AOKU_MOD_AS:
      return 0.1;

    case AOKU_MOD_SY:
      return 0.99;

    default:
      return 1;
  }
}

// lazer's combinations, in the order it tries them. one that is all on
// takes its mods away from those multiplied alone.
static const aoku_mod COMBINATIONS[][2] = {
  {AOKU_MOD_HD, AOKU_MOD_BL}, {AOKU_MOD_HD, AOKU_MOD_WG},
  {AOKU_MOD_HD, AOKU_MOD_GR}, {AOKU_MOD_HD, AOKU_MOD_DF},
  {AOKU_MOD_HD, AOKU_MOD_RP}, {AOKU_MOD_HD, AOKU_MOD_DP},
  {AOKU_MOD_TC, AOKU_MOD_BL}, {AOKU_MOD_FL, AOKU_MOD_FR},
};

static double together(const aoku_mods *m, const aoku_mod pair[2]) {
  if (pair[1] == AOKU_MOD_BL) {
    return 1.24;
  }

  if (pair[0] == AOKU_MOD_FL) {
    return 1 + (flashlight(m) - 1) / 2;
  }

  return hidden(m, true) * (pair[1] == AOKU_MOD_DF ? deflate(m) : 1);
}

double aoku_mods_multiplier(const aoku_mods *m, aoku_stats base) {
  uint64_t left = m->on;
  double result = 1;

  for (size_t i = 0; i < countof(COMBINATIONS); i++) {
    uint64_t both =
      AOKU_MOD_BIT(COMBINATIONS[i][0]) | AOKU_MOD_BIT(COMBINATIONS[i][1]);

    if ((left & both) == both) {
      result *= together(m, COMBINATIONS[i]);
      left &= ~both;
    }
  }

  for (uint8_t mod = 0; mod < AOKU_MOD_COUNT; mod++) {
    if (left & AOKU_MOD_BIT(mod)) {
      result *= alone(m, mod, base);
    }
  }

  return result;
}

// the settings that unrank a mod once they are not their default: all of
// them where lazer's Ranked is UsesDefaultConfiguration.
static uint8_t unranking(aoku_mod mod) {
  switch (mod) {
    case AOKU_MOD_HT:
      return 1 << AOKU_HT_SPEED;

    case AOKU_MOD_DT:
      return 1 << AOKU_DT_SPEED;

    case AOKU_MOD_EZ:
    case AOKU_MOD_NF:
    case AOKU_MOD_DC:
    case AOKU_MOD_HR:
    case AOKU_MOD_NC:
    case AOKU_MOD_HD:
    case AOKU_MOD_FL:
    case AOKU_MOD_SO:
    case AOKU_MOD_TD:
      return 0xff;

    default:
      return 0;
  }
}

bool aoku_mods_ranked(const aoku_mods *m) {
  for (uint8_t mod = 0; mod < AOKU_MOD_COUNT; mod++) {
    const aoku_mod_info *info = &aoku_mod_infos[mod];

    if (!is_on(m, mod)) {
      continue;
    }

    if (!info->ranked) {
      return false;
    }

    for (uint8_t i = 0; i < info->nsettings; i++) {
      if (unranking(mod) & (1 << i) &&
          !is_default(&info->settings[i], m->values[mod][i])) {
        return false;
      }
    }
  }

  return true;
}

uint32_t aoku_mods_legacy(const aoku_mods *m) {
  uint32_t bits = 0;

  for (uint8_t mod = 0; mod < AOKU_MOD_COUNT; mod++) {
    if (is_on(m, mod)) {
      bits |= aoku_mod_infos[mod].legacy;
    }
  }

  return bits;
}

/* ========================================================================== */
/* the json lazer keeps mods in: its APIMod, as Json.NET writes it.           */
/* ========================================================================== */

// the order lazer writes and reads the settings of a mod in, which is the
// order their properties are declared in, a subclass first. it shows them
// in that order too but for difficulty adjust, whose settings say where.
static uint8_t declared(aoku_mod mod, uint8_t i) {
  static const uint8_t DA[] = {AOKU_DA_CS, AOKU_DA_AR, AOKU_DA_HP, AOKU_DA_OD,
                               AOKU_DA_EXTENDED};

  return mod == AOKU_MOD_DA ? DA[i] : i;
}

typedef struct {
  char *out;
  size_t size, len;
} writer;

static void put_char(writer *w, char ch) {
  if (w->len + 1 < w->size) {
    w->out[w->len] = ch;
  }

  w->len++;
}

static void put(writer *w, const char *text) {
  for (; *text; text++) {
    put_char(w, *text);
  }
}

// a number as .NET's "R" writes it, then as Json.NET does: the fewest digits
// that read back the same, plain unless the point is far, and a ".0" when
// it would read as a whole number.
static void put_number(writer *w, double v, bool single) {
  char text[40];
  char digits[20] = {};
  int n = 0;

  for (int precision = 1; precision <= 17; precision++) {
    snprintf(text, sizeof text, "%.*e", precision - 1, fabs(v));

    if (single ? strtof(text, nullptr) == fabsf((float)v)
               : strtod(text, nullptr) == fabs(v)) {
      break;
    }
  }

  const char *c = text;

  for (; *c != 'e'; c++) {
    if (*c != '.') {
      digits[n++] = *c;
    }
  }

  // how many digits come before the point.
  int point = atoi(c + 1) + 1;
  int most = single ? 7 : 15;

  if (signbit(v)) {
    put_char(w, '-');
  }

  if (point > (n > most ? n : most) || point < -3) {
    put_char(w, digits[0]);

    if (n > 1) {
      put_char(w, '.');
      put(w, digits + 1);
    }

    snprintf(text, sizeof text, "E%c%02d", point > 0 ? '+' : '-',
             abs(point - 1));
    put(w, text);
    return;
  }

  if (point <= 0) {
    put(w, "0.");

    for (; point < 0; point++) {
      put_char(w, '0');
    }

    put(w, digits);
    return;
  }

  for (int i = 0; i < point; i++) {
    put_char(w, i < n ? digits[i] : '0');
  }

  put_char(w, '.');
  put(w, n > point ? digits + point : "0");
}

static void put_value(writer *w, const aoku_setting *s, double v) {
  char text[16];

  switch (s->type) {
    case AOKU_VALUE_BOOL:
      put(w, v ? "true" : "false");
      break;

    case AOKU_VALUE_INT:
      snprintf(text, sizeof text, "%d", (int)v);
      put(w, text);
      break;

    case AOKU_VALUE_FLOAT:
    case AOKU_VALUE_DOUBLE:
      put_number(w, v, s->type == AOKU_VALUE_FLOAT);
      break;
  }
}

size_t aoku_mods_json(const aoku_mods *m, char *out, size_t size) {
  writer w = {.out = out, .size = size};
  bool first = true;

  put(&w, "[");

  for (uint8_t mod = 0; mod < AOKU_MOD_COUNT; mod++) {
    const aoku_mod_info *info = &aoku_mod_infos[mod];
    bool settings = false;

    if (!is_on(m, mod)) {
      continue;
    }

    put(&w, first ? "{\"acronym\":\"" : ",{\"acronym\":\"");
    put(&w, info->acronym);
    put(&w, "\"");
    first = false;

    for (uint8_t k = 0; k < info->nsettings; k++) {
      uint8_t i = declared(mod, k);
      const aoku_setting *s = &info->settings[i];

      if (is_default(s, m->values[mod][i])) {
        continue;
      }

      put(&w, settings ? ",\"" : ",\"settings\":{\"");
      put(&w, s->key);
      put(&w, "\":");
      put_value(&w, s, m->values[mod][i]);
      settings = true;
    }

    put(&w, settings ? "}}" : "}");
  }

  put(&w, "]");

  if (size) {
    out[w.len < size ? w.len : size - 1] = 0;
  }

  return w.len;
}

typedef struct {
  const char *at, *end;
} cursor;

static void space(cursor *c) {
  while (c->at < c->end && (*c->at == ' ' || *c->at == '\t' || *c->at == '\n' ||
                            *c->at == '\r')) {
    c->at++;
  }
}

static bool eat(cursor *c, char ch) {
  space(c);

  if (c->at < c->end && *c->at == ch) {
    c->at++;
    return true;
  }

  return false;
}

static bool word(cursor *c, const char *w) {
  size_t n = strlen(w);

  space(c);

  if ((size_t)(c->end - c->at) < n || memcmp(c->at, w, n)) {
    return false;
  }

  c->at += n;
  return true;
}

static int hex(char ch) {
  return ch >= '0' && ch <= '9'   ? ch - '0'
         : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10
         : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10
                                  : -1;
}

// reads a string into `text`, as much of it as fits. `len` is the length it
// has, so a longer one is told apart.
static bool string(cursor *c, char *text, size_t size, size_t *len) {
  *len = 0;

  if (!eat(c, '"')) {
    return false;
  }

  while (c->at < c->end && *c->at != '"') {
    char ch = *c->at++;

    if ((unsigned char)ch < 0x20) {
      return false;
    }

    if (ch == '\\') {
      if (c->at >= c->end) {
        return false;
      }

      ch = *c->at++;

      switch (ch) {
        case 'b':
          ch = '\b';
          break;

        case 'f':
          ch = '\f';
          break;

        case 'n':
          ch = '\n';
          break;

        case 'r':
          ch = '\r';
          break;

        case 't':
          ch = '\t';
          break;

        case '"':
        case '\\':
        case '/':
          break;

        case 'u': {
          int code = 0;

          for (int k = 0; k < 4; k++) {
            int digit = c->at < c->end ? hex(*c->at++) : -1;

            if (digit < 0) {
              return false;
            }

            code = code << 4 | digit;
          }

          // no acronym nor key is past ascii, anything else only has to
          // differ from them.
          ch = code < 0x80 ? (char)code : (char)0xff;
          break;
        }

        default:
          return false;
      }
    }

    if (*len < size) {
      text[*len] = ch;
    }

    ++*len;
  }

  return eat(c, '"');
}

// reads a number into a double, as Json.NET gives one to a setting.
static bool number(cursor *c, double *v) {
  char text[64];
  const char *start;

  space(c);
  start = c->at;

  if (c->at < c->end && *c->at == '-') {
    c->at++;
  }

  if (c->at >= c->end || *c->at < '0' || *c->at > '9') {
    return false;
  }

  while (c->at < c->end && *c->at >= '0' && *c->at <= '9') {
    c->at++;
  }

  if (c->at < c->end && *c->at == '.') {
    c->at++;

    if (c->at >= c->end || *c->at < '0' || *c->at > '9') {
      return false;
    }

    while (c->at < c->end && *c->at >= '0' && *c->at <= '9') {
      c->at++;
    }
  }

  if (c->at < c->end && (*c->at == 'e' || *c->at == 'E')) {
    c->at++;

    if (c->at < c->end && (*c->at == '+' || *c->at == '-')) {
      c->at++;
    }

    if (c->at >= c->end || *c->at < '0' || *c->at > '9') {
      return false;
    }

    while (c->at < c->end && *c->at >= '0' && *c->at <= '9') {
      c->at++;
    }
  }

  size_t n = (size_t)(c->at - start);

  // a number this long reads as none of the settings would take it.
  if (n >= sizeof text) {
    *v = NAN;
    return true;
  }

  memcpy(text, start, n);
  text[n] = 0;
  *v = strtod(text, nullptr);
  return true;
}

static bool skip(cursor *c, int depth);

static bool skip_members(cursor *c, int depth, bool object) {
  if (eat(c, object ? '}' : ']')) {
    return true;
  }

  do {
    size_t len;

    if (object && (!string(c, nullptr, 0, &len) || !eat(c, ':'))) {
      return false;
    }

    if (!skip(c, depth + 1)) {
      return false;
    }
  } while (eat(c, ','));

  return eat(c, object ? '}' : ']');
}

static bool skip(cursor *c, int depth) {
  double v;
  size_t len;

  if (depth > 64) {
    return false;
  }

  space(c);

  if (c->at >= c->end) {
    return false;
  }

  switch (*c->at) {
    case '"':
      return string(c, nullptr, 0, &len);

    case '{':
      c->at++;
      return skip_members(c, depth, true);

    case '[':
      c->at++;
      return skip_members(c, depth, false);

    case 't':
      return word(c, "true");

    case 'f':
      return word(c, "false");

    case 'n':
      return word(c, "null");

    default:
      return number(c, &v);
  }
}

// reads the value of a setting as lazer's Bindable.Parse takes what Json.NET
// gives it. `taken` is false for one it fails to take, which it skips.
static bool setting(cursor *c, const aoku_setting *s, double *v, bool *taken) {
  *taken = false;
  space(c);

  if (c->at == c->end) {
    return false;
  }

  switch (*c->at) {
    case 'n':
      *v = NAN;
      *taken = nullable(s);
      return word(c, "null");

    case 't':
    case 'f':
      *v = *c->at == 't';
      *taken = s->type == AOKU_VALUE_BOOL;
      return word(c, *v ? "true" : "false");

    case '"':
    case '{':
    case '[':
      return skip(c, 1);

    default:
      break;
  }

  if (!number(c, v)) {
    return false;
  }

  if (isnan(*v)) {
    return true;
  }

  if (s->type == AOKU_VALUE_BOOL) {
    *v = *v != 0;
    *taken = true;
  }
  // an enum is parsed from the text of the number, a whole one it defines.
  else if (s->kind == AOKU_SETTING_CHOICE) {
    *taken = *v == nearbyint(*v) && *v >= 0 && *v < s->nchoices;
  }
  else if (s->type == AOKU_VALUE_INT) {
    *v = nearbyint(*v);
    *taken = *v >= INT32_MIN && *v <= INT32_MAX;
  }
  else {
    *taken = isfinite(*v);
  }

  return true;
}

// reads the settings of a mod, then sets them in the order lazer does.
static bool settings(cursor *c, aoku_mods *m, aoku_mod mod) {
  const aoku_mod_info *info = &aoku_mod_infos[mod];
  double given[AOKU_MOD_SETTINGS];
  bool has[AOKU_MOD_SETTINGS] = {};

  if (word(c, "null")) {
    return true;
  }

  if (!eat(c, '{')) {
    return false;
  }

  if (!eat(c, '}')) {
    do {
      char key[32];
      size_t len;
      uint8_t i = 0;

      if (!string(c, key, sizeof key, &len) || !eat(c, ':')) {
        return false;
      }

      while (i < info->nsettings && (len != strlen(info->settings[i].key) ||
                                     memcmp(key, info->settings[i].key, len))) {
        i++;
      }

      if (i == info->nsettings) {
        if (!skip(c, 1)) {
          return false;
        }

        continue;
      }

      if (!setting(c, &info->settings[i], &given[i], &has[i])) {
        return false;
      }
    } while (eat(c, ','));

    if (!eat(c, '}')) {
      return false;
    }
  }

  for (uint8_t k = 0; k < info->nsettings; k++) {
    uint8_t i = declared(mod, k);

    if (has[i]) {
      assign(m, mod, i, given[i], true);
    }
  }

  return true;
}

// reads one APIMod. its settings may come before its acronym, so they are
// read once the object is.
static bool entry(cursor *c, aoku_mods *m) {
  aoku_mod mod = AOKU_MOD_COUNT;
  cursor found = {};

  if (!eat(c, '{')) {
    return false;
  }

  if (!eat(c, '}')) {
    do {
      char key[16];
      size_t n;

      if (!string(c, key, sizeof key, &n) || !eat(c, ':')) {
        return false;
      }

      space(c);

      if (n == 7 && !memcmp(key, "acronym", 7)) {
        char acronym[8];
        size_t len = 0;
        bool named = c->at < c->end && *c->at == '"';

        if (named ? !string(c, acronym, sizeof acronym, &len) : !skip(c, 1)) {
          return false;
        }

        mod = named && len <= sizeof acronym ? aoku_mod_of(acronym, len)
                                             : AOKU_MOD_COUNT;
        continue;
      }

      if (n == 8 && !memcmp(key, "settings", 8)) {
        found = *c;
      }

      if (!skip(c, 1)) {
        return false;
      }
    } while (eat(c, ','));

    if (!eat(c, '}')) {
      return false;
    }
  }

  if (mod == AOKU_MOD_COUNT) {
    return true;
  }

  m->on |= AOKU_MOD_BIT(mod);
  return !found.at || settings(&found, m, mod);
}

bool aoku_mods_parse(aoku_mods *m, const char *json, size_t len) {
  cursor c = {json, json + len};
  aoku_mods read;

  aoku_mods_init(&read);

  // a score without mods keeps an empty string.
  space(&c);

  if (c.at == c.end || word(&c, "null")) {
    space(&c);

    if (c.at != c.end) {
      return false;
    }

    *m = read;
    return true;
  }

  if (!eat(&c, '[')) {
    return false;
  }

  if (!eat(&c, ']')) {
    do {
      if (!entry(&c, &read)) {
        return false;
      }
    } while (eat(&c, ','));

    if (!eat(&c, ']')) {
      return false;
    }
  }

  space(&c);

  if (c.at != c.end) {
    return false;
  }

  *m = read;
  return true;
}

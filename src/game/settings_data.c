#include "settings_data.h"

#include <string.h>

#define KEYS(...) ((const char *const[]){__VA_ARGS__, nullptr})
#define CHOICES(list) .choices = list, .nchoices = countof(list)
#define ITEMS(list) .items = list, .nitems = countof(list)
#define SUBS(list) .subs = list, .nsubs = countof(list)

#ifndef countof
#define countof(a) (sizeof(a) / sizeof *(a))
#endif

static constexpr uint32_t YELLOW_DARKER = 0xcc6600;
// YellowDarker darkened by 0.5.
static constexpr uint32_t YELLOW_DARKEST = 0x884400;

/* ========================================================================== */
/* what lazer chooses among, by the names it writes and those it shows.       */
/* ========================================================================== */

static const item_choice LANGUAGES[] = {
  {"en", "English"},
  {"be", "беларуская мова"},
  {"bg", "български"},
  {"ca", "català"},
  {"cs", "česky"},
  {"da", "dansk"},
  {"de", "Deutsch"},
  {"el", "ελληνικά"},
  {"es", "español"},
  {"es-419", "español (Latinoamérica)"},
  {"fi", "suomi"},
  {"fil", "wikang Filipino"},
  {"fr", "français"},
  {"hr-hr", "Hrvatski"},
  {"hu", "magyar"},
  {"id", "bahasa Indonesia"},
  {"it", "italiano"},
  {"ja", "日本語"},
  {"ko", "한국어"},
  {"lt", "lietuvių kalba"},
  {"lv-lv", "latviešu valoda"},
  {"ms-my", "bahasa Melayu"},
  {"nl", "Nederlands"},
  {"no", "norsk"},
  {"pl", "polski"},
  {"pt", "português"},
  {"pt-br", "português brasileiro"},
  {"ro", "română"},
  {"ru", "русский"},
  {"sk", "slovenčina"},
  {"sl", "slovenščina"},
  {"sr", "српски"},
  {"sv", "svenska"},
  {"th", "ไทย"},
  {"tr", "Türkçe"},
  {"uk", "українська мова"},
  {"vi", "tiếng Việt"},
  {"zh", "简体中文"},
  {"zh-hant", "繁體中文（台灣）"},
};

static const item_choice CONFINES[] = {
  {"Never", "Never"},
  {"DuringGameplay", "During Gameplay"},
  {"Always", "Always"},
};

static const item_choice INTROS[] = {
  {"Circles", "Circles"},
  {"Welcome", "Welcome"},
  {"Triangles", "Triangles"},
  {"Random", "Random"},
};

static const item_choice BACKGROUNDS[] = {
  {"Skin", "Skin"},
  {"Beatmap", "Beatmap"},
  {"BeatmapWithStoryboard", "Beatmap (with storyboard / video)"},
};

static const item_choice SEASONALS[] = {
  {"Always", "Always"},
  {"Sometimes", "Sometimes"},
  {"Never", "Never"},
};

static const item_choice RANDOMS[] = {
  {"RandomPermutation", "Never repeat"},
  {"Random", "True random"},
};

static const item_choice HOTKEYS[] = {
  {"Sequential", "Sequential"},
  {"Classic", "Classic"},
};

static const item_choice SCORINGS[] = {
  {"Standardised", "Standardised"},
  {"Classic", "Classic"},
};

static const item_choice HUDS[] = {
  {"Never", "Never"},
  {"HideDuringGameplay", "Hide during gameplay"},
  {"Always", "Always"},
};

static const item_choice BORDERS[] = {
  {"None", "None"},
  {"Corners", "Corners"},
  {"Full", "Full"},
};

static const item_choice SCHEMES[] = {
  {"KDDK", "KDDK"},
  {"DDKK", "DDKK"},
  {"KKDD", "KKDD"},
};

static const item_choice DIRECTIONS[] = {
  {"Up", "Up"},
  {"Down", "Down"},
};

static const item_choice WINDOWS[] = {
  {"Windowed", "Windowed"},
  {"Borderless", "Borderless"},
  {"Fullscreen", "Fullscreen"},
};

static const item_choice SCALINGS[] = {
  {"Off", "Off"},
  {"Everything", "Everything"},
  {"ExcludeOverlays", "Excluding overlays"},
  {"Gameplay", "Gameplay"},
};

static const item_choice SYNCS[] = {
  {"VSync", "VSync"},
  {"VSyncVRR", "VSync (VRR low latency)"},
  {"Limit2x", "2x refresh rate"},
  {"Limit4x", "4x refresh rate"},
  {"Limit8x", "8x refresh rate"},
  {"Unlimited", "Basically unlimited"},
};

static const item_choice SHOTS[] = {
  {"Jpg", "JPG (web-friendly)"},
  {"Png", "PNG (lossless)"},
};

static const item_choice PRESENCES[] = {
  {"Off", "Off"},
  {"Limited", "Hide identifiable information"},
  {"Full", "Full"},
};

/* ========================================================================== */
/* what changes with other settings.                                          */
/* ========================================================================== */

static bool is(const settings *s, const char *key, const char *name) {
  return !strcmp(settings_text(s, key), name);
}

static bool confined(const settings *s, const char **hint) {
  bool overridden = is(s, "WindowMode", "Fullscreen") &&
                    settings_number(s, "MinimiseOnFocusLossInFullscreen") != 0;

  *hint = overridden ? "Not applicable in full screen mode" : nullptr;
  return overridden;
}

static const char *source_note(const settings *s, note_kind *kind) {
  *kind = NOTE_INFO;
  return settings_supporter(s) ? nullptr
                               : "Changes to this setting will only apply "
                                 "with an active osu!supporter tag.";
}

static bool no_hit_animations(const settings *s, const char **hint) {
  *hint = nullptr;
  return settings_number(s, "taiko:HitAnimations") == 0;
}

static const char *window_note(const settings *s, note_kind *kind) {
  *kind = NOTE_WARNING;
  return is(s, "WindowMode", "Fullscreen")
           ? nullptr
           : "Running without fullscreen mode will increase your input "
             "latency!";
}

static bool windowed(const settings *s) {
  return is(s, "WindowMode", "Windowed");
}

static bool fullscreen(const settings *s) {
  return is(s, "WindowMode", "Fullscreen");
}

static bool scaled(const settings *s) {
  return !is(s, "Scaling", "Off");
}

static bool dimmed(const settings *s) {
  return is(s, "Scaling", "Everything") || is(s, "Scaling", "ExcludeOverlays");
}

/* ========================================================================== */
/* general.                                                                   */
/* ========================================================================== */

static const item_def LANGUAGE[] = {
  {.kind = ITEM_DROPDOWN,
   .caption = "Language",
   .store = SETTINGS_FRAMEWORK,
   .key = "Locale",
   CHOICES(LANGUAGES),
   .search = true},
  {.kind = ITEM_CHECK,
   .caption = "Prefer metadata in original language",
   .store = SETTINGS_FRAMEWORK,
   .key = "ShowUnicode"},
  {.kind = ITEM_CHECK,
   .caption = "Prefer 24-hour time display",
   .store = SETTINGS_GAME,
   .key = "Prefer24HourTime"},
};

static const item_def QUICK[] = {
  {.kind = ITEM_BUTTON,
   .caption = "Run setup wizard...",
   .hint = "Set up osu! to suit you",
   .keywords = KEYS("first run", "initial", "getting started", "import",
                    "tutorial", "recommended beatmaps"),
   .action = SETTINGS_ACTION_WIZARD},
  {.kind = ITEM_BUTTON,
   .caption = "Report an issue",
   .hint = "Report a problem with the game to the developers.",
   .action = SETTINGS_ACTION_REPORT,
   .color = YELLOW_DARKER},
  {.kind = ITEM_BUTTON,
   .caption = "Export logs",
   .keywords = KEYS("bug", "report", "logs", "files"),
   .action = SETTINGS_ACTION_EXPORT_LOGS,
   .color = YELLOW_DARKEST},
};

static const subsection_def GENERAL[] = {
  {.header = "Language", ITEMS(LANGUAGE)},
  {.header = "Quick Actions", ITEMS(QUICK)},
};

/* ========================================================================== */
/* skin.                                                                      */
/* ========================================================================== */

static const item_def SKIN[] = {
  {.kind = ITEM_DROPDOWN,
   .caption = "Current skin",
   .store = SETTINGS_GAME,
   .key = "Skin",
   .from = CHOICES_SKINS,
   .search = true},
  {.kind = ITEM_SKIN_BUTTONS},
  {.kind = ITEM_BUTTON,
   .caption = "Skin layout editor...",
   .action = SETTINGS_ACTION_SKIN_EDITOR},
};

static const subsection_def SKINS[] = {
  {ITEMS(SKIN)},
};

/* ========================================================================== */
/* input.                                                                     */
/* ========================================================================== */

static const item_def BINDINGS[] = {
  {.kind = ITEM_BUTTON,
   .caption = "Configure...",
   .hint = "change global shortcut keys and gameplay bindings",
   .action = SETTINGS_ACTION_BINDINGS},
};

static const item_def TABLET[] = {
  {.kind = ITEM_NO_TABLET},
};

// lazer's high precision mouse is left out: the mouse is always read itself,
// a count of its sensor a point at a sensitivity of 1.
static const item_def MOUSE[] = {
  {.kind = ITEM_SLIDER,
   .caption = "Cursor sensitivity",
   .keywords = KEYS("raw", "input", "relative", "speed", "velocity"),
   .store = SETTINGS_INPUT,
   .owner = "Mouse",
   .key = "Sensitivity",
   .def = 1,
   .min = 0.1,
   .max = 10,
   .precision = 0.01,
   .step = 0.01,
   .label = LABEL_TIMES,
   .commit = true,
   .text = "Looking to change your pen tablet's sensitivity? Search for pen "
           "sensitivity instead.",
   .text_kind = NOTE_INFO},
  {.kind = ITEM_DROPDOWN,
   .caption = "Confine mouse cursor to window",
   .store = SETTINGS_GAME,
   .key = "ConfineMouseMode",
   CHOICES(CONFINES),
   .def = 1,
   .disabled = confined},
  {.kind = ITEM_CHECK,
   .caption = "Disable mouse wheel adjusting volume during gameplay",
   .hint = "Volume can still be adjusted using the mouse wheel by holding "
           "\"Alt\"",
   .store = SETTINGS_GAME,
   .key = "MouseDisableWheel"},
  {.kind = ITEM_CHECK,
   .caption = "Disable clicks during gameplay",
   .store = SETTINGS_GAME,
   .key = "MouseDisableButtons"},
};

static const item_def TOUCH[] = {
  {.kind = ITEM_CHECK,
   .caption = "Disable taps during gameplay",
   .store = SETTINGS_GAME,
   .key = "TouchDisableGameplayTaps"},
};

static const item_def JOYSTICK[] = {
  {.kind = ITEM_SLIDER,
   .caption = "Deadzone",
   .store = SETTINGS_INPUT,
   .owner = "Joystick / Gamepad",
   .key = "DeadzoneThreshold",
   .def = 0.1,
   .max = 0.95,
   .precision = 0.005,
   .step = 0.01,
   .percent = true},
};

static const subsection_def INPUT[] = {
  {.header = "Shortcuts and gameplay bindings",
   .keywords = KEYS("keybindings", "controls", "keyboard", "keys", "buttons"),
   ITEMS(BINDINGS)},
  {.header = "Tablet",
   .keywords = KEYS("area"),
   ITEMS(TABLET),
   .handler = "Tablet",
   .toggleable = true},
  {.header = "Mouse", ITEMS(MOUSE), .handler = "Mouse", .toggleable = true},
  {.header = "Touch", ITEMS(TOUCH), .handler = "Touch", .toggleable = true},
  {.header = "Joystick / Gamepad",
   ITEMS(JOYSTICK),
   .handler = "Joystick / Gamepad",
   .toggleable = true},
  {.header = "MIDI", .handler = "MIDI", .toggleable = true},
};

/* ========================================================================== */
/* user interface.                                                            */
/* ========================================================================== */

static const item_def INTERFACE[] = {
  {.kind = ITEM_CHECK,
   .caption = "Rotate cursor when dragging",
   .keywords = KEYS("spin"),
   .store = SETTINGS_GAME,
   .key = "CursorRotation",
   .def = 1},
  {.kind = ITEM_SLIDER,
   .caption = "Menu cursor size",
   .store = SETTINGS_GAME,
   .key = "MenuCursorSize",
   .def = 1,
   .min = 0.5,
   .max = 2,
   .precision = 0.01,
   .step = 0.01,
   .label = LABEL_TIMES},
  {.kind = ITEM_SLIDER,
   .caption = "Parallax",
   .store = SETTINGS_GAME,
   .key = "MenuParallaxScale",
   .def = 1,
   .max = 2,
   .precision = 0.1,
   .percent = true,
   .label = LABEL_DISABLED},
  {.kind = ITEM_SLIDER,
   .caption = "Hold-to-confirm activation time",
   .keywords = KEYS("delay"),
   .store = SETTINGS_GAME,
   .key = "UIHoldActivationDelay",
   .def = 200,
   .max = 500,
   .precision = 50,
   .step = 50,
   .label = LABEL_MS},
};

static const item_def MAIN_MENU[] = {
  {.kind = ITEM_CHECK,
   .caption = "Menu tips",
   .store = SETTINGS_GAME,
   .key = "MenuTips",
   .def = 1},
  {.kind = ITEM_CHECK,
   .caption = "Interface voices",
   .keywords = KEYS("intro", "welcome"),
   .store = SETTINGS_GAME,
   .key = "MenuVoice",
   .def = 1},
  {.kind = ITEM_CHECK,
   .caption = "osu! music theme",
   .keywords = KEYS("intro", "welcome"),
   .store = SETTINGS_GAME,
   .key = "MenuMusic",
   .def = 1},
  {.kind = ITEM_DROPDOWN,
   .caption = "Intro sequence",
   .store = SETTINGS_GAME,
   .key = "IntroSequence",
   CHOICES(INTROS),
   .def = 2},
  {.kind = ITEM_DROPDOWN,
   .caption = "Background source",
   .store = SETTINGS_GAME,
   .key = "MenuBackgroundSource",
   CHOICES(BACKGROUNDS),
   .note = source_note},
  {.kind = ITEM_DROPDOWN,
   .caption = "Seasonal backgrounds",
   .store = SETTINGS_GAME,
   .key = "SeasonalBackgroundMode",
   CHOICES(SEASONALS),
   .def = 1},
};

static const item_def SONG_SELECT[] = {
  {.kind = ITEM_CHECK,
   .caption = "Show converted beatmaps",
   .keywords = KEYS("converts", "converted"),
   .store = SETTINGS_GAME,
   .key = "ShowConvertedBeatmaps",
   .def = 1},
  {.kind = ITEM_DROPDOWN,
   .caption = "Random selection algorithm",
   .store = SETTINGS_GAME,
   .key = "RandomSelectAlgorithm",
   CHOICES(RANDOMS)},
  {.kind = ITEM_DROPDOWN,
   .caption = "Mod select hotkey style",
   .store = SETTINGS_GAME,
   .key = "ModSelectHotkeyStyle",
   CHOICES(HOTKEYS)},
  {.kind = ITEM_CHECK,
   .caption = "Automatically focus search text box in mod select",
   .store = SETTINGS_GAME,
   .key = "ModSelectTextSearchStartsActive",
   .def = 1},
  {.kind = ITEM_CHECK,
   .caption = "Background blur",
   .store = SETTINGS_GAME,
   .key = "SongSelectBackgroundBlur"},
};

static const subsection_def USER_INTERFACE[] = {
  {.header = "General", ITEMS(INTERFACE)},
  {.header = "Main Menu", ITEMS(MAIN_MENU)},
  {.header = "Song Select", ITEMS(SONG_SELECT)},
};

/* ========================================================================== */
/* gameplay.                                                                  */
/* ========================================================================== */

static const item_def PLAY[] = {
  {.kind = ITEM_DROPDOWN,
   .caption = "Score display mode",
   .keywords = KEYS("scoring"),
   .store = SETTINGS_GAME,
   .key = "ScoreDisplayMode",
   CHOICES(SCORINGS)},
  {.kind = ITEM_CHECK,
   .caption = "Hit lighting",
   .store = SETTINGS_GAME,
   .key = "HitLighting",
   .def = 1},
  {.kind = ITEM_CHECK,
   .caption = "Star fountains",
   .store = SETTINGS_GAME,
   .key = "StarFountains",
   .def = 1},
};

static const item_def PLAY_AUDIO[] = {
  {.kind = ITEM_SLIDER,
   .caption = "Hitsound stereo separation",
   .keywords = KEYS("positional", "balance"),
   .store = SETTINGS_GAME,
   .key = "PositionalHitsoundsLevel",
   .def = 0.2,
   .max = 1,
   .precision = 0.01,
   .step = 0.01,
   .percent = true,
   .label = LABEL_DISABLED},
  {.kind = ITEM_CHECK,
   .caption = "Always play first combo break sound",
   .store = SETTINGS_GAME,
   .key = "AlwaysPlayFirstComboBreak",
   .def = 1},
};

static const item_def BACKGROUND[] = {
  {.kind = ITEM_SLIDER,
   .caption = "Background dim",
   .store = SETTINGS_GAME,
   .key = "DimLevel",
   .def = 0.7,
   .max = 1,
   .precision = 0.01,
   .step = 0.01,
   .percent = true},
  {.kind = ITEM_SLIDER,
   .caption = "Background blur",
   .store = SETTINGS_GAME,
   .key = "BlurLevel",
   .max = 1,
   .precision = 0.01,
   .step = 0.01,
   .percent = true},
  {.kind = ITEM_CHECK,
   .caption = "Lighten playfield during breaks",
   .keywords = KEYS("dim", "level"),
   .store = SETTINGS_GAME,
   .key = "LightenDuringBreaks",
   .def = 1},
  {.kind = ITEM_CHECK,
   .caption = "Fade playfield to red when health is low",
   .store = SETTINGS_GAME,
   .key = "FadePlayfieldWhenHealthLow",
   .def = 1},
};

static const item_def BEATMAP[] = {
  {.kind = ITEM_CHECK,
   .caption = "Beatmap skins",
   .store = SETTINGS_GAME,
   .key = "BeatmapSkins",
   .def = 1},
  {.kind = ITEM_CHECK,
   .caption = "Beatmap colours",
   .keywords = KEYS("combo", "override", "color"),
   .store = SETTINGS_GAME,
   .key = "BeatmapColours",
   .def = 1},
  {.kind = ITEM_CHECK,
   .caption = "Beatmap hitsounds",
   .keywords = KEYS("samples", "override"),
   .store = SETTINGS_GAME,
   .key = "BeatmapHitsounds",
   .def = 1},
  {.kind = ITEM_CHECK,
   .caption = "Storyboard / video",
   .store = SETTINGS_GAME,
   .key = "ShowStoryboard",
   .def = 1},
  {.kind = ITEM_SLIDER,
   .caption = "Combo colour normalisation",
   .keywords = KEYS("color"),
   .store = SETTINGS_GAME,
   .key = "ComboColourNormalisationAmount",
   .def = 0.2,
   .max = 1,
   .precision = 0.01,
   .percent = true},
};

static const item_def HUD[] = {
  {.kind = ITEM_DROPDOWN,
   .caption = "HUD overlay visibility mode",
   .store = SETTINGS_GAME,
   .key = "HUDVisibilityMode",
   CHOICES(HUDS),
   .def = 2},
  {.kind = ITEM_CHECK,
   .caption = "Show replay settings overlay",
   .keywords = KEYS("hide"),
   .store = SETTINGS_GAME,
   .key = "ReplaySettingsOverlay",
   .def = 1},
  {.kind = ITEM_CHECK,
   .caption = "Always show key overlay",
   .keywords = KEYS("counter"),
   .store = SETTINGS_GAME,
   .key = "KeyOverlay"},
  {.kind = ITEM_CHECK,
   .caption = "Always show gameplay leaderboard",
   .store = SETTINGS_GAME,
   .key = "GameplayLeaderboard",
   .def = 1},
  {.kind = ITEM_CHECK,
   .caption = "Require holding key to pause gameplay",
   .store = SETTINGS_GAME,
   .key = "AlwaysRequireHoldingForPause"},
  {.kind = ITEM_CHECK,
   .caption = "Always show hold for menu button",
   .store = SETTINGS_GAME,
   .key = "AlwaysShowHoldForMenuButton"},
  {.kind = ITEM_CHECK,
   .caption = "Show health display even when you can't fail",
   .keywords = KEYS("hp", "bar"),
   .store = SETTINGS_GAME,
   .key = "ShowHealthDisplayWhenCantFail",
   .def = 1},
};

static const item_def PLAY_INPUT[] = {
  {.kind = ITEM_SLIDER,
   .caption = "Gameplay cursor size",
   .store = SETTINGS_GAME,
   .key = "GameplayCursorSize",
   .def = 1,
   .min = 0.1,
   .max = 2,
   .precision = 0.01,
   .step = 0.01,
   .label = LABEL_TIMES},
  {.kind = ITEM_CHECK,
   .caption = "Adjust gameplay cursor size based on current beatmap",
   .store = SETTINGS_GAME,
   .key = "AutoCursorSize"},
  {.kind = ITEM_CHECK,
   .caption = "Show gameplay cursor during touch input",
   .keywords = KEYS("touchscreen"),
   .store = SETTINGS_GAME,
   .key = "GameplayCursorDuringTouch"},
};

static const item_def MODS[] = {
  {.kind = ITEM_CHECK,
   .caption = "Increase first object visibility on visual impairment mods",
   .keywords = KEYS("approach", "circle", "hidden"),
   .store = SETTINGS_GAME,
   .key = "IncreaseFirstObjectVisibility",
   .def = 1},
};

static const subsection_def GAMEPLAY[] = {
  {.header = "General", ITEMS(PLAY)},
  {.header = "Audio", ITEMS(PLAY_AUDIO)},
  {.header = "Background", ITEMS(BACKGROUND)},
  {.header = "Beatmap", ITEMS(BEATMAP)},
  {.header = "HUD", ITEMS(HUD)},
  {.header = "Input", ITEMS(PLAY_INPUT)},
  {.header = "Mods", ITEMS(MODS)},
};

/* ========================================================================== */
/* the rulesets, their settings in the database.                              */
/* ========================================================================== */

static const item_def OSU[] = {
  {.kind = ITEM_CHECK,
   .caption = "Snaking in sliders",
   .store = SETTINGS_RULESET,
   .owner = "osu",
   .key = "SnakingInSliders",
   .def = 1},
  {.kind = ITEM_CHECK,
   .caption = "Snaking out sliders",
   .store = SETTINGS_RULESET,
   .owner = "osu",
   .key = "SnakingOutSliders",
   .def = 1},
  {.kind = ITEM_CHECK,
   .caption = "Hit animations",
   .hint = "When enabled, hit circles will play an animation when hit. When "
           "disabled, they will disappear almost immediately.",
   .store = SETTINGS_RULESET,
   .owner = "osu",
   .key = "HitAnimations",
   .def = 1},
  {.kind = ITEM_CHECK,
   .caption = "Cursor trail",
   .store = SETTINGS_RULESET,
   .owner = "osu",
   .key = "ShowCursorTrail",
   .def = 1},
  {.kind = ITEM_CHECK,
   .caption = "Cursor ripples",
   .store = SETTINGS_RULESET,
   .owner = "osu",
   .key = "ShowCursorRipples"},
  {.kind = ITEM_DROPDOWN,
   .caption = "Playfield border style",
   .store = SETTINGS_RULESET,
   .owner = "osu",
   .key = "PlayfieldBorderStyle",
   CHOICES(BORDERS)},
};

static const item_def TAIKO[] = {
  {.kind = ITEM_DROPDOWN,
   .caption = "Touch control scheme",
   .store = SETTINGS_RULESET,
   .owner = "taiko",
   .key = "TouchControlScheme",
   CHOICES(SCHEMES)},
  {.kind = ITEM_SLIDER,
   .caption = "Touch drum size",
   .store = SETTINGS_RULESET,
   .owner = "taiko",
   .key = "TouchDrumSize",
   .def = 1,
   .min = 0.5,
   .max = 2,
   .precision = 0.01,
   .step = 0.01,
   .label = LABEL_TIMES},
  {.kind = ITEM_CHECK,
   .caption = "Hit animations",
   .hint = "When enabled, hits will fly off the screen. When disabled, hits "
           "will disappear immediately.",
   .store = SETTINGS_RULESET,
   .owner = "taiko",
   .key = "HitAnimations",
   .def = 1},
  {.kind = ITEM_CHECK,
   .caption = "Rate-adjusted hit animations",
   .hint = "Hits will fly faster or slower when beatmap rate is adjusted via "
           "mods.",
   .store = SETTINGS_RULESET,
   .owner = "taiko",
   .key = "RateAdjustedHitAnimation",
   .def = 1,
   .disabled = no_hit_animations},
};

static const item_def MANIA[] = {
  {.kind = ITEM_DROPDOWN,
   .caption = "Scrolling direction",
   .store = SETTINGS_RULESET,
   .owner = "mania",
   .key = "ScrollDirection",
   CHOICES(DIRECTIONS),
   .def = 1},
  {.kind = ITEM_SLIDER,
   .caption = "Scroll speed",
   .store = SETTINGS_RULESET,
   .owner = "mania",
   .key = "ScrollSpeed",
   .def = 8,
   .min = 1,
   .max = 40,
   .precision = 0.1,
   .step = 1,
   .label = LABEL_SCROLL},
  {.kind = ITEM_CHECK,
   .caption = "Timing-based note colouring",
   .keywords = KEYS("color"),
   .store = SETTINGS_RULESET,
   .owner = "mania",
   .key = "TimingBasedNoteColouring"},
  {.kind = ITEM_CHECK,
   .caption = "Touch overlay",
   .store = SETTINGS_RULESET,
   .owner = "mania",
   .key = "TouchOverlay"},
};

static const subsection_def RULESET_OSU[] = {
  {.header = "osu!", ITEMS(OSU)},
};

static const subsection_def RULESET_TAIKO[] = {
  {.header = "osu!taiko", ITEMS(TAIKO)},
};

static const subsection_def RULESET_MANIA[] = {
  {.header = "osu!mania", ITEMS(MANIA)},
};

/* ========================================================================== */
/* audio.                                                                     */
/* ========================================================================== */

static const item_def DEVICES[] = {
  {.kind = ITEM_DROPDOWN,
   .caption = "Output device",
   .keywords = KEYS("speaker", "headphone", "output"),
   .store = SETTINGS_FRAMEWORK,
   .key = "AudioDevice",
   .from = CHOICES_DEVICES},
};

static const item_def VOLUME[] = {
  {.kind = ITEM_SLIDER,
   .caption = "Master",
   .store = SETTINGS_FRAMEWORK,
   .key = "VolumeUniversal",
   .def = 1,
   .max = 1,
   .precision = 0.01,
   .step = 0.01,
   .percent = true},
  {.kind = ITEM_SLIDER,
   .caption = "Master (window inactive)",
   .store = SETTINGS_GAME,
   .key = "VolumeInactive",
   .def = 0.25,
   .max = 1,
   .precision = 0.01,
   .step = 0.01,
   .percent = true},
  {.kind = ITEM_SLIDER,
   .caption = "Music",
   .store = SETTINGS_FRAMEWORK,
   .key = "VolumeMusic",
   .def = 1,
   .max = 1,
   .precision = 0.01,
   .step = 0.01,
   .percent = true},
  {.kind = ITEM_SLIDER,
   .caption = "Effect",
   .store = SETTINGS_FRAMEWORK,
   .key = "VolumeEffect",
   .def = 1,
   .max = 1,
   .precision = 0.01,
   .step = 0.01,
   .percent = true},
  {.kind = ITEM_SLIDER,
   .caption = "Hitsound",
   .store = SETTINGS_GAME,
   .key = "HitsoundVolume",
   .def = 0.6,
   .max = 1,
   .precision = 0.01,
   .step = 0.01,
   .percent = true},
};

static const item_def OFFSET[] = {
  {.kind = ITEM_SLIDER,
   .caption = "Audio offset",
   .store = SETTINGS_GAME,
   .key = "AudioOffset",
   .min = -500,
   .max = 500,
   .precision = 1,
   .step = 1,
   .label = LABEL_MS},
  {.kind = ITEM_OFFSET_HINT,
   .caption = "Apply suggested offset",
   .action = SETTINGS_ACTION_APPLY_OFFSET},
  {.kind = ITEM_CHECK,
   .caption = "Adjust beatmap offset automatically",
   .hint = "If enabled, the offset suggested from last play on a beatmap is "
           "automatically applied.",
   .store = SETTINGS_GAME,
   .key = "AutomaticallyAdjustBeatmapOffset"},
};

static const subsection_def AUDIO[] = {
  {.header = "Devices", ITEMS(DEVICES)},
  {.header = "Volume", ITEMS(VOLUME)},
  {.header = "Offset Adjustment", ITEMS(OFFSET)},
};

/* ========================================================================== */
/* graphics.                                                                  */
/* ========================================================================== */

static const item_def LAYOUT[] = {
  {.kind = ITEM_DROPDOWN,
   .caption = "Screen mode",
   .store = SETTINGS_FRAMEWORK,
   .key = "WindowMode",
   CHOICES(WINDOWS),
   .note = window_note},
  {.kind = ITEM_DROPDOWN,
   .caption = "Resolution",
   .store = SETTINGS_FRAMEWORK,
   .key = "SizeFullscreen",
   .from = CHOICES_RESOLUTIONS,
   .no_revert = true,
   .shown = fullscreen},
  {.kind = ITEM_DROPDOWN,
   .caption = "Resolution",
   .store = SETTINGS_FRAMEWORK,
   .key = "WindowedSize",
   .from = CHOICES_RESOLUTIONS,
   .no_revert = true,
   .shown = windowed},
  {.kind = ITEM_CHECK,
   .caption = "Minimise osu! when switching to another app",
   .keywords = KEYS("alt-tab", "minimize", "focus", "hide"),
   .store = SETTINGS_FRAMEWORK,
   .key = "MinimiseOnFocusLossInFullscreen",
   .def = 1,
   .shown = fullscreen},
  {.kind = ITEM_SLIDER,
   .caption = "UI scaling",
   .keywords = KEYS("scale", "letterbox"),
   .store = SETTINGS_GAME,
   .key = "UIScale",
   .def = 1,
   .min = 0.8,
   .max = 1.6,
   .precision = 0.01,
   .step = 0.01,
   .label = LABEL_TIMES,
   .commit = true},
  {.kind = ITEM_DROPDOWN,
   .caption = "Screen scaling",
   .keywords = KEYS("scale", "letterbox"),
   .store = SETTINGS_GAME,
   .key = "Scaling",
   CHOICES(SCALINGS)},
  {.kind = ITEM_SLIDER,
   .caption = "Horizontal position",
   .keywords = KEYS("screen", "scaling"),
   .store = SETTINGS_GAME,
   .key = "ScalingPositionX",
   .def = 0.5,
   .max = 1,
   .precision = 0.01,
   .step = 0.01,
   .percent = true,
   .shown = scaled},
  {.kind = ITEM_SLIDER,
   .caption = "Vertical position",
   .keywords = KEYS("screen", "scaling"),
   .store = SETTINGS_GAME,
   .key = "ScalingPositionY",
   .def = 0.5,
   .max = 1,
   .precision = 0.01,
   .step = 0.01,
   .percent = true,
   .shown = scaled},
  {.kind = ITEM_SLIDER,
   .caption = "Horizontal scale",
   .keywords = KEYS("screen", "scaling"),
   .store = SETTINGS_GAME,
   .key = "ScalingSizeX",
   .def = 0.8,
   .min = 0.2,
   .max = 1,
   .precision = 0.01,
   .step = 0.01,
   .percent = true,
   .shown = scaled},
  {.kind = ITEM_SLIDER,
   .caption = "Vertical scale",
   .keywords = KEYS("screen", "scaling"),
   .store = SETTINGS_GAME,
   .key = "ScalingSizeY",
   .def = 0.8,
   .min = 0.2,
   .max = 1,
   .precision = 0.01,
   .step = 0.01,
   .percent = true,
   .shown = scaled},
  {.kind = ITEM_SLIDER,
   .caption = "Background dim",
   .keywords = KEYS("screen", "scaling"),
   .store = SETTINGS_GAME,
   .key = "ScalingBackgroundDim",
   .def = 0.9,
   .min = 0.5,
   .max = 1,
   .precision = 0.01,
   .step = 0.01,
   .percent = true,
   .shown = dimmed},
};

static const item_def RENDERER[] = {
  {.kind = ITEM_DROPDOWN,
   .caption = "Frame limiter",
   .keywords = KEYS("fps", "framerate"),
   .store = SETTINGS_FRAMEWORK,
   .key = "FrameSync",
   CHOICES(SYNCS),
   .def = 2},
  {.kind = ITEM_CHECK,
   .caption = "Show FPS",
   .keywords = KEYS("framerate", "counter"),
   .store = SETTINGS_GAME,
   .key = "ShowFpsDisplay"},
};

static const item_def SCREENSHOTS[] = {
  {.kind = ITEM_DROPDOWN,
   .caption = "Screenshot format",
   .store = SETTINGS_GAME,
   .key = "ScreenshotFormat",
   CHOICES(SHOTS)},
  {.kind = ITEM_CHECK,
   .caption = "Show menu cursor in screenshots",
   .store = SETTINGS_GAME,
   .key = "ScreenshotCaptureMenuCursor"},
};

static const item_def VIDEO[] = {
  {.kind = ITEM_CHECK,
   .caption = "Use hardware acceleration",
   .store = SETTINGS_FRAMEWORK,
   .key = "HardwareVideoDecoder",
   .def = 1,
   .on = "Any",
   .off = "None"},
};

static const subsection_def GRAPHICS[] = {
  {.header = "Renderer", ITEMS(RENDERER)},
  {.header = "Layout", ITEMS(LAYOUT)},
  {.header = "Screenshots", ITEMS(SCREENSHOTS)},
  {.header = "Video Playback", ITEMS(VIDEO)},
};

/* ========================================================================== */
/* online.                                                                    */
/* ========================================================================== */

static const item_def DOWNLOADS[] = {
  {.kind = ITEM_CHECK,
   .caption = "Warn before opening external links",
   .store = SETTINGS_GAME,
   .key = "ExternalLinkWarning",
   .def = 1},
  {.kind = ITEM_CHECK,
   .caption = "Prefer downloads without video",
   .keywords = KEYS("no-video"),
   .store = SETTINGS_GAME,
   .key = "PreferNoVideo"},
  {.kind = ITEM_CHECK,
   .caption = "Automatically download missing beatmaps",
   .keywords = KEYS("spectator", "replay"),
   .store = SETTINGS_GAME,
   .key = "AutomaticallyDownloadMissingBeatmaps",
   .def = 1},
  {.kind = ITEM_CHECK,
   .caption = "Show explicit content in search results",
   .keywords = KEYS("nsfw", "18+", "offensive"),
   .store = SETTINGS_GAME,
   .key = "ShowOnlineExplicitContent"},
  {.kind = ITEM_CHECK,
   .caption = "Hide all country flags",
   .store = SETTINGS_GAME,
   .key = "HideCountryFlags"},
};

static const item_def ALERTS[] = {
  {.kind = ITEM_CHECK,
   .caption = "Show a notification when someone mentions your name",
   .store = SETTINGS_GAME,
   .key = "NotifyOnUsernameMentioned",
   .def = 1},
  {.kind = ITEM_CHECK,
   .caption = "Show a notification when you receive a private message",
   .store = SETTINGS_GAME,
   .key = "NotifyOnPrivateMessage",
   .def = 1},
  {.kind = ITEM_CHECK,
   .caption = "Show notification popups when friends change status",
   .hint = "Notifications will be shown when friends go online/offline.",
   .store = SETTINGS_GAME,
   .key = "NotifyOnFriendPresenceChange",
   .def = 1},
  {.kind = ITEM_CHECK,
   .caption = "Block private messages from people not on your friends list",
   .hint = "This block also applies to osu!lazer multiplayer invites and "
           "ranked play duel requests",
   .store = SETTINGS_GAME,
   .key = "PMFriendsOnly"},
};

static const item_def INTEGRATIONS[] = {
  {.kind = ITEM_DROPDOWN,
   .caption = "Discord Rich Presence",
   .store = SETTINGS_GAME,
   .key = "DiscordRichPresence",
   CHOICES(PRESENCES),
   .def = 2},
};

static const subsection_def ONLINE[] = {
  {.header = "External content and downloads", ITEMS(DOWNLOADS)},
  {.header = "Alerts and Privacy", ITEMS(ALERTS)},
  {.header = "Integrations", ITEMS(INTEGRATIONS)},
};

/* ========================================================================== */
/* maintenance.                                                               */
/* ========================================================================== */

static const item_def KEEPING[] = {
  {.kind = ITEM_BUTTON,
   .caption = "Import files...",
   .action = SETTINGS_ACTION_IMPORT},
  {.kind = ITEM_BUTTON,
   .caption = "Run latency certifier...",
   .action = SETTINGS_ACTION_LATENCY},
};

static const item_def BEATMAPS[] = {
  {.kind = ITEM_BUTTON,
   .caption = "Delete ALL beatmaps",
   .action = SETTINGS_ACTION_DELETE_BEATMAPS,
   .dangerous = true,
   .body = "Are you sure you want to delete all beatmaps?"},
  {.kind = ITEM_BUTTON,
   .caption = "Delete ALL beatmap videos",
   .action = SETTINGS_ACTION_DELETE_VIDEOS,
   .dangerous = true,
   .body = "Are you sure you want to delete all beatmaps videos? This cannot "
           "be undone!"},
  {.kind = ITEM_BUTTON,
   .caption = "Reset ALL beatmap offsets",
   .action = SETTINGS_ACTION_RESET_OFFSETS,
   .dangerous = true,
   .body = "Are you sure you want to reset all local beatmap offsets? This "
           "cannot be undone!"},
  {.kind = ITEM_BUTTON,
   .caption = "Restore all hidden difficulties",
   .action = SETTINGS_ACTION_RESTORE_HIDDEN},
  {.kind = ITEM_BUTTON,
   .caption = "Restore all recently deleted beatmaps",
   .action = SETTINGS_ACTION_UNDELETE_BEATMAPS},
};

static const item_def SKINS_KEPT[] = {
  {.kind = ITEM_BUTTON,
   .caption = "Delete ALL skins",
   .action = SETTINGS_ACTION_DELETE_SKINS,
   .dangerous = true,
   .body = "Are you sure you want to delete all skins? This cannot be "
           "undone!"},
};

static const item_def COLLECTIONS[] = {
  {.kind = ITEM_BUTTON,
   .caption = "Delete ALL collections",
   .action = SETTINGS_ACTION_DELETE_COLLECTIONS,
   .dangerous = true,
   .body = "Are you sure you want to delete all collections? This cannot be "
           "undone!"},
};

static const item_def SCORES[] = {
  {.kind = ITEM_BUTTON,
   .caption = "Delete ALL scores",
   .action = SETTINGS_ACTION_DELETE_SCORES,
   .dangerous = true,
   .body = "Are you sure you want to delete all scores? This cannot be "
           "undone!"},
};

static const item_def PRESETS[] = {
  {.kind = ITEM_BUTTON,
   .caption = "Delete ALL mod presets",
   .action = SETTINGS_ACTION_DELETE_PRESETS,
   .dangerous = true,
   .body = "Are you sure you want to delete all mod presets?"},
  {.kind = ITEM_BUTTON,
   .caption = "Restore all recently deleted mod presets",
   .action = SETTINGS_ACTION_UNDELETE_PRESETS},
};

static const subsection_def MAINTENANCE[] = {
  {.header = "General", ITEMS(KEEPING)},
  {.header = "Beatmaps", ITEMS(BEATMAPS)},
  {.header = "Skins", ITEMS(SKINS_KEPT)},
  {.header = "Collections", ITEMS(COLLECTIONS)},
  {.header = "Scores", ITEMS(SCORES)},
  {.header = "Mod presets", ITEMS(PRESETS)},
};

const section_def SETTINGS_SECTIONS[] = {
  {.header = "General", .icon = ICON_GEAR, SUBS(GENERAL)},
  {.header = "Skin", .icon = ICON_SKIN, SUBS(SKINS)},
  {.header = "Input", .icon = ICON_INPUT, SUBS(INPUT)},
  {.header = "User Interface", .icon = ICON_INTERFACE, SUBS(USER_INTERFACE)},
  {.header = "Gameplay", .icon = ICON_GAMEPLAY, SUBS(GAMEPLAY)},
  {.header = "osu!", .icon = ICON_OSU, .small = true, SUBS(RULESET_OSU)},
  {.header = "osu!taiko",
   .icon = ICON_TAIKO,
   .small = true,
   SUBS(RULESET_TAIKO)},
  {.header = "osu!mania",
   .icon = ICON_MANIA,
   .small = true,
   SUBS(RULESET_MANIA)},
  {.header = "Audio", .icon = ICON_AUDIO, SUBS(AUDIO)},
  {.header = "Graphics", .icon = ICON_GRAPHICS, SUBS(GRAPHICS)},
  {.header = "Online", .icon = ICON_PEOPLE, SUBS(ONLINE)},
  {.header = "Maintenance", .icon = ICON_MAINTENANCE, SUBS(MAINTENANCE)},
};

const uint32_t SETTINGS_NSECTIONS = countof(SETTINGS_SECTIONS);

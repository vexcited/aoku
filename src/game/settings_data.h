#ifndef AOKU_SETTINGS_DATA_H
#define AOKU_SETTINGS_DATA_H

#include "settings.h"

// what lazer's SettingsOverlay has in it, section by section, as its
// sections build their SettingsItemV2 and their buttons.

typedef enum : uint8_t {
  // lazer's FormCheckBox.
  ITEM_CHECK,
  // its FormSliderBar.
  ITEM_SLIDER,
  // its FormDropdown.
  ITEM_DROPDOWN,
  // its SettingsButtonV2, or DangerousSettingsButtonV2.
  ITEM_BUTTON,
  // a SettingsNote alone.
  ITEM_NOTE,
  // the three buttons of the skin under its dropdown.
  ITEM_SKIN_BUTTONS,
  // what AudioOffsetAdjustControl adds under its slider: its note and its
  // button.
  ITEM_OFFSET_HINT,
  // the NoTabletMessage of TabletSettings.
  ITEM_NO_TABLET,
} item_kind;

typedef enum : uint8_t {
  NOTE_INFO,
  NOTE_WARNING,
  NOTE_CRITICAL,
} note_kind;

// how a slider writes its value, lazer's LabelFormat.
typedef enum : uint8_t {
  LABEL_PLAIN,
  // {v:0.##}x.
  LABEL_TIMES,
  // {v:N0} ms.
  LABEL_MS,
  // Disabled at 0, as a percentage otherwise.
  LABEL_DISABLED,
  // the time a note of mania scrolls for, and its speed.
  LABEL_SCROLL,
} label_kind;

// where the choices of a dropdown come from when they are not its own.
typedef enum : uint8_t {
  CHOICES_OWN,
  CHOICES_SKINS,
  CHOICES_DEVICES,
  CHOICES_RESOLUTIONS,
} choices_kind;

typedef struct {
  // what lazer writes, and what it shows.
  const char *name, *label;
} item_choice;

typedef struct item_def {
  item_kind kind;
  const char *caption;
  // lazer's HintText, or TooltipText of a button.
  const char *hint;
  // nullptr ended.
  const char *const *keywords;
  settings_store store;
  // the key it is kept under, and the ruleset or the input handler it is
  // of.
  const char *key, *owner;
  // its Default, MinValue, MaxValue and Precision, and its KeyboardStep.
  double def, min, max, precision, step;
  // what a dropdown chooses among, the index of the default being `def`.
  const item_choice *choices;
  uint32_t nchoices;
  choices_kind from;
  // for a check written as two names instead of True and False.
  const char *on, *off;
  label_kind label;
  // lazer's DisplayAsPercentage, TransferValueOnCommit and AlwaysShowSearchBar,
  // and a ShowRevertToDefaultButton of false.
  bool percent, commit, search, no_revert;
  // lazer's CanBeShown, nullptr when always.
  bool (*shown)(const settings *s);
  // whether it is disabled, and the hint it has then.
  bool (*disabled)(const settings *s, const char **hint);
  // the SettingsNote under it, nullptr when none.
  const char *(*note)(const settings *s, note_kind *kind);
  // a note that is always there.
  const char *text;
  note_kind text_kind;
  // what a button does, its colour when not lazer's Colour3, and whether it
  // is dangerous. a dangerous one asks first, with `body`.
  settings_action action;
  uint32_t color;
  bool dangerous;
  const char *body;
} item_def;

typedef struct {
  const char *header;
  // more words it is found by.
  const char *const *keywords;
  const item_def *items;
  uint32_t nitems;
  // the input handler it is of, with lazer's switch in its header, and
  // whether the switch can be used.
  const char *handler;
  bool toggleable;
} subsection_def;

typedef struct {
  const char *header;
  canvas_icon_kind icon;
  // lazer's UseSmallerSidebarButton, of the rulesets.
  bool small;
  const subsection_def *subs;
  uint32_t nsubs;
} section_def;

extern const section_def SETTINGS_SECTIONS[];
extern const uint32_t SETTINGS_NSECTIONS;

// what the setting kept under `key` is now, 0 when there is none.
[[gnu::pure]] double settings_number(const settings *s, const char *key);
// the name of the choice of a dropdown, or the text, "" when none.
[[gnu::pure]] const char *settings_text(const settings *s, const char *key);
// whoever plays is an osu!supporter, by what lazer kept of them.
[[gnu::pure]] bool settings_supporter(const settings *s);
// what AudioOffsetAdjustControl's note says, nullptr for none.
const char *settings_offset_note(const settings *s, note_kind *kind);

#endif

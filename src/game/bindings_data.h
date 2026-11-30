#ifndef AOKU_BINDINGS_DATA_H
#define AOKU_BINDINGS_DATA_H

#include "canvas.h"

#include <stdint.h>

// the variant of a ruleset its editor binds with, lazer's EDITOR_VARIANT.
static constexpr int32_t BINDINGS_EDITOR = 2147483647;

// the GlobalAction the panel itself heeds.
enum {
  BINDINGS_BACK = 13,
  BINDINGS_SELECT = 16,
};

// a binding lazer has by default, `keys` of its InputKey.
typedef struct {
  int32_t action;
  uint16_t keys[3];
  uint8_t nkeys;
} binding_default;

// a KeyBindingsSubsection: GlobalKeyBindingsSubsection when `ruleset` is
// nullptr, else a VariantBindingsSubsection or a
// RulesetEditorBindingsSubsection.
typedef struct {
  const char *header;
  const char *ruleset;
  int32_t variant;
  const binding_default *defaults;
  uint32_t ndefaults;
  // AllowMainMouseButtons of its rows, and its AutoAdvanceTarget.
  bool mouse, advance;
} bindings_sub_def;

typedef struct {
  const char *header;
  canvas_icon_kind icon;
  // its UseSmallerSidebarButton.
  bool small;
  const bindings_sub_def *subs;
  uint32_t nsubs;
} bindings_section_def;

// the sections of lazer's KeyBindingPanel, in its order.
extern const bindings_section_def BINDINGS_SECTIONS[];
extern const uint32_t BINDINGS_NSECTIONS;

// how lazer describes an action of the game, or of a ruleset by its short
// name. "" for one it has no name for.
[[gnu::pure]] const char *bindings_action_name(const char *ruleset,
                                               int32_t action);
// how lazer writes a key of its InputKey on macOS, "" for one it does not.
[[gnu::pure]] const char *bindings_key_name(uint16_t key);

#endif

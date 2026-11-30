#ifndef AOKU_MODSELECT_H
#define AOKU_MODSELECT_H

#include "canvas.h"

#include <aoku/mods.h>
#include <cirface/cirface.h>
#include <library/library.h>

// lazer's mod select of the osu! ruleset: the presets of the player and the
// mods in their columns, the settings of those on, the search over them,
// and what they make of the beatmap along the footer. it is drawn over the
// song select and under its footer. it reads no clock, every call is given
// the time it happens at, in milliseconds.

typedef struct mod_select mod_select;

typedef enum : uint8_t {
  MOD_SELECT_NONE,
  // the mods on are others, or their settings are.
  MOD_SELECT_CHANGED,
  // the player wants the preset `preset` of the library deleted. lazer asks
  // them first, then mod_select_delete_preset deletes it.
  MOD_SELECT_DELETE,
  // the speed was changed by a key to `speed`, which lazer shows in a
  // toast. 1 when the mods changing it went.
  MOD_SELECT_SPEED,
  // it closed.
  MOD_SELECT_CLOSED,
} mod_select_ask;

typedef struct {
  mod_select_ask ask;
  uint32_t preset;
  double speed;
} mod_select_request;

// how the player set it in lazer, as its game.ini names them.
typedef struct {
  // ModSelectHotkeyStyle, Sequential when nullptr.
  const char *hotkeys;
  // ModSelectTextSearchStartsActive.
  bool search_starts_active;
} mod_select_settings;

// the beatmap selected, as it is without mods.
typedef struct {
  double stars, bpm;
  float cs, ar, od, hp;
} mod_select_map;

// where it is drawn: `unit` pixels to a unit of lazer, under the toolbar
// ending at `top` pixels.
typedef struct {
  float unit, top;
} mod_select_place;

// what it wants heard, a bit each, in the order of the samples named after
// them.
enum {
  // UI/default-hover.
  MOD_SELECT_SOUND_HOVER = 1 << 0,
  // UI/default-select.
  MOD_SELECT_SOUND_SELECT = 1 << 1,
  // UI/default-select-disabled.
  MOD_SELECT_SOUND_DISABLED = 1 << 2,
  // UI/check-on.
  MOD_SELECT_SOUND_CHECK_ON = 1 << 3,
  // UI/check-off.
  MOD_SELECT_SOUND_CHECK_OFF = 1 << 4,
  // UI/notch-tick.
  MOD_SELECT_SOUND_NOTCH = 1 << 5,
  // SongSelect/mod-column-pop-in, as loud and as far to a side as
  // mod_select_pop says.
  MOD_SELECT_SOUND_COLUMN = 1 << 6,
  // SongSelect/mod-select-overlay-pop-out.
  MOD_SELECT_SOUND_POP_OUT = 1 << 7,
  // UI/overlay-pop-in.
  MOD_SELECT_SOUND_POPOVER_IN = 1 << 8,
  // UI/overlay-pop-out.
  MOD_SELECT_SOUND_POPOVER_OUT = 1 << 9,
  // UI/menu-open.
  MOD_SELECT_SOUND_MENU_OPEN = 1 << 10,
  // UI/menu-open-select.
  MOD_SELECT_SOUND_MENU_SELECT = 1 << 11,
  // UI/menu-close.
  MOD_SELECT_SOUND_MENU_CLOSE = 1 << 12,
  // UI/dropdown-open.
  MOD_SELECT_SOUND_DROPDOWN_OPEN = 1 << 13,
  // UI/dropdown-close.
  MOD_SELECT_SOUND_DROPDOWN_CLOSE = 1 << 14,
  // Keyboard/key-press-1 to 4, one of them at random.
  MOD_SELECT_SOUND_TYPE = 1 << 15,
  // Keyboard/key-caps.
  MOD_SELECT_SOUND_CAPS = 1 << 16,
  // Keyboard/key-delete.
  MOD_SELECT_SOUND_DELETE = 1 << 17,
  // Keyboard/key-confirm.
  MOD_SELECT_SOUND_CONFIRM = 1 << 18,
  // Keyboard/key-invalid.
  MOD_SELECT_SOUND_INVALID = 1 << 19,
  // Keyboard/key-movement.
  MOD_SELECT_SOUND_MOVE = 1 << 20,
  // Keyboard/select-char.
  MOD_SELECT_SOUND_SELECT_CHAR = 1 << 21,
  // Keyboard/select-word.
  MOD_SELECT_SOUND_SELECT_WORD = 1 << 22,
  // Keyboard/select-all.
  MOD_SELECT_SOUND_SELECT_ALL = 1 << 23,
  // Keyboard/deselect.
  MOD_SELECT_SOUND_DESELECT = 1 << 24,
  MOD_SELECT_SOUND_COUNT = 25,
};

// a mod select drawing on `c` the presets of `l`, kept in `s`. all must
// outlive it. it starts hidden, with no mods.
mod_select *mod_select_new(canvas *c, library *l, const storage *s);
void mod_select_free(mod_select *m);
void mod_select_set(mod_select *m, const mod_select_settings *set);
// the beatmap selected is `map`, none when nullptr.
void mod_select_beatmap(mod_select *m, const mod_select_map *map, double time);
// its stars with the mods on, NAN while they are worked out.
void mod_select_stars(mod_select *m, double stars, double time);
void mod_select_show(mod_select *m, bool shown, double time);
[[gnu::pure]] bool mod_select_shown(const mod_select *m);
// how much of it is there, from 0 to 1.
[[gnu::pure]] float mod_select_presence(const mod_select *m, double time);
[[gnu::pure]] const aoku_mods *mod_select_mods(const mod_select *m);
void mod_select_set_mods(mod_select *m, const aoku_mods *mods, double time);
// lazer's mod speed keys: faster when `way` is over 0, slower when under,
// shown or not.
void mod_select_speed(mod_select *m, int32_t way, double time);
// every mod off, as the song select's mods button does when right clicked.
void mod_select_clear(mod_select *m, double time);
// a key, a button, the wheel or a move of the pointer. false when it is
// not for it: it is hidden, or the pointer is on what is drawn over it.
bool mod_select_event(mod_select *m, const cirface_event *e,
                      const mod_select_place *at, double time);
// adds it at `time` to the list of the canvas, under the footer.
void mod_select_draw(mod_select *m, const mod_select_place *at, double time);
// adds what it puts in the footer, over the footer: from `x` units, where
// the button that opened it ends, to the right of the screen.
void mod_select_draw_footer(mod_select *m, const mod_select_place *at, float x,
                            double time);
// what was asked since the last call, one at a time. false when nothing is
// left.
bool mod_select_asked(mod_select *m, mod_select_request *out);
// deletes the preset `which` of the library, once the player said so.
void mod_select_delete_preset(mod_select *m, uint32_t which, double time);
// the MOD_SELECT_SOUND bits asked since the last call.
uint32_t mod_select_sounds(mod_select *m);
// how the last column that came in is heard: its volume from 0 to 1, and
// its balance from -1 on the left to 1 on the right.
void mod_select_pop(const mod_select *m, float *volume, float *balance);

// lazer's ExtendedIconInformation of `mod` with its settings in `with`,
// empty when it has none.
void mod_icon_extended(aoku_mod mod, const aoku_mods *with, char *out,
                       size_t size);
// lazer's ModIcon of `mod` with its top left at `at`, `unit` pixels to
// one of its units: 80 high, and wider with what its settings in `with`
// tell when `extended`. `selected` lightens it. returns its width in
// pixels.
float mod_icon_draw(mod_select *m, aoku_mod mod, const aoku_mods *with,
                    aoku_vec2 at, float unit, bool selected, bool extended,
                    float alpha);
// lazer's ModDisplay of the mods on in `mods`, its icons at 0.6 of their
// size from the left at `at`: together when `expanded` is 0, apart when 1.
// returns its width in pixels.
float mod_display_draw(mod_select *m, const aoku_mods *mods, aoku_vec2 at,
                       float unit, float expanded, float alpha);
// the same, each icon extended or not, flowing down when `down`. returns
// how big it is in pixels.
aoku_vec2 mod_display_flow(mod_select *m, const aoku_mods *mods, aoku_vec2 at,
                           float unit, float expanded, bool extended, bool down,
                           float alpha);
// where the icons mod_display_draw draws are, in the order they are laid
// out, the first over the others. returns how many.
uint32_t mod_display_icons(mod_select *m, const aoku_mods *mods, aoku_vec2 at,
                           float unit, float expanded,
                           aoku_mod list[AOKU_MOD_COUNT],
                           civue_rect places[AOKU_MOD_COUNT]);

#endif

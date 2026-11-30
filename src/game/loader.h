#ifndef AOKU_LOADER_H
#define AOKU_LOADER_H

#include "canvas.h"
#include "modselect.h"

#include <aoku/mods.h>
#include <cirface/cirface.h>
#include <library/library.h>

// lazer's PlayerLoader: the beatmap about to be played in the middle, under
// the logo, what the player is warned of on the left, and on the right the
// settings of a play, changed there. it is drawn over what is behind the
// screens and under the toolbar. it reads no clock, every call is given the
// time it happens at, in milliseconds.

typedef struct loader loader;

// what it sets, as lazer's game.ini names them. the last is kept with the
// beatmap instead.
typedef enum : uint8_t {
  // DimLevel and BlurLevel.
  LOADER_DIM,
  LOADER_BLUR,
  // ShowStoryboard, BeatmapSkins and BeatmapColours.
  LOADER_STORYBOARD,
  LOADER_SKINS,
  LOADER_COLOURS,
  // ComboColourNormalisationAmount.
  LOADER_NORMALISATION,
  // BeatmapHitsounds and HitsoundVolume.
  LOADER_HITSOUNDS,
  LOADER_HITSOUND_VOLUME,
  // the offset of the beatmap, in milliseconds.
  LOADER_OFFSET,
  // MouseDisableButtons.
  LOADER_NO_CLICKS,
  LOADER_SETTING_COUNT,
} loader_setting;

typedef enum : uint8_t {
  LOADER_NONE,
  // `setting` changed, to what loader_value says.
  LOADER_SET,
  // the play starts: the screen is going.
  LOADER_PUSH,
  // back to the song select.
  LOADER_BACK,
} loader_ask;

typedef struct {
  loader_ask ask;
  loader_setting setting;
} loader_request;

// what the screen wants heard, a bit each, in the order of LOADER_SAMPLES.
enum {
  LOADER_SOUND_HOVER = 1 << 0,
  LOADER_SOUND_SELECT = 1 << 1,
  LOADER_SOUND_CHECK_ON = 1 << 2,
  LOADER_SOUND_CHECK_OFF = 1 << 3,
  // a slider moved, heard at the rate loader_sounds gives.
  LOADER_SOUND_NOTCH = 1 << 4,
  LOADER_SOUND_BACK = 1 << 5,
  LOADER_SOUND_DISABLED = 1 << 6,
  // lazer's Gameplay/restart, which a skin may have its own of.
  LOADER_SOUND_RESTART = 1 << 7,
  LOADER_SOUND_COUNT = 8,
};

// where each but the last is in osu-resources, under its Samples.
static const char *const LOADER_SAMPLES[LOADER_SOUND_COUNT - 1] = {
  "UI/default-hover",
  "UI/default-select",
  "UI/check-on",
  "UI/check-off",
  "UI/notch-tick",
  "UI/screen-back",
  "UI/default-select-disabled",
};

// the beatmap it is about, and how it is come to.
typedef struct {
  // the beatmap of the library, its number there, and its stars with the
  // mods, NAN while they are worked out.
  const library_map *map;
  uint32_t index;
  double stars;
  const aoku_mods *mods;
  // lazer's EpilepsyWarning.
  bool flashes;
  // back from a play that starts over, and at once when `quick`: with the
  // key of lazer's quick retry.
  bool restart, quick;
} loader_entry;

// a hit of the last play, as lazer's HitEvent: how late it was in
// milliseconds, what it was judged, and how fast the song went.
typedef struct {
  float offset, rate;
  uint8_t result;
} loader_hit;

// where it is drawn, and what is around it.
typedef struct {
  // where the toolbar ends, in pixels.
  float top;
  // the pointer is on the logo, or holds it.
  bool logo_over, logo_held;
  // the window is the one used.
  bool focused;
  // where the song is among its beats, as select_beat, and how loud it is,
  // from 0 to 1.
  int32_t beat;
  double since, length;
  float level;
} loader_place;

// a screen drawing on `c`, its mods with `icons`. both must outlive it.
loader *loader_new(canvas *c, mod_select *icons);
void loader_free(loader *l);
// what a setting is in lazer, read before the screen is first shown. a
// checkbox is 0 or 1.
void loader_set(loader *l, loader_setting which, double value);
[[gnu::pure]] double loader_value(const loader *l, loader_setting which);
// lazer's AutomaticallyAdjustBeatmapOffset.
void loader_set_automatic(loader *l, bool on);
// shows the screen from `time` on. what `e` points to must outlive it.
void loader_open(loader *l, const loader_entry *e, double time);
// its stars are known.
void loader_stars(loader *l, double stars, double time);
// the hits of the play that just ended of beatmap `index` of the library,
// and whether its mods let it be told from: lazer's LastLocalUserScore.
void loader_played(loader *l, uint32_t index, const loader_hit *hits,
                   uint32_t count, bool usable);
// a key, a button, the wheel or a move of the pointer, which it is given
// whether it is shown or not. true when the screen took it, never for a
// move.
bool loader_event(loader *l, const cirface_event *e, double time);
// lazer's IncreaseOffset and DecreaseOffset.
void loader_nudge(loader *l, double by, double time);
// the screen goes back to the song select, as its back button does.
void loader_back(loader *l, double time);
// adds the screen at `time` to the list of the canvas.
void loader_draw(loader *l, double time, const loader_place *p);
// whether anything of it is left to draw.
[[gnu::pure]] bool loader_shown(const loader *l, double time);
// where the middle of the logo goes, in pixels, as it was last drawn.
[[gnu::pure]] aoku_vec2 loader_facade(const loader *l);
// the logo follows it: not once the screen goes.
[[gnu::pure]] bool loader_tracks(const loader *l);
// what is behind is dimmed and blurred as in a play: the pointer is on its
// settings of it, or the play starts over at once.
[[gnu::pure]] bool loader_previews(const loader *l);
// the cutoffs of lazer's filters over the song at `time`, in hertz: a low
// pass, INFINITY for none, and a high pass, 0 for none.
void loader_filters(const loader *l, double time, float *low_pass,
                    float *high_pass);
// what was asked since the last call, one at a time. false when nothing is
// left.
bool loader_asked(loader *l, loader_request *out);
// the LOADER_SOUND bits asked since the last call, and the rate its notch is
// heard at.
uint32_t loader_sounds(loader *l, float *notch_rate);

#endif

#ifndef AOKU_HITSOUNDS_H
#define AOKU_HITSOUNDS_H

#include "library/library.h"

#include <aoku/play.h>
#include <ciren/ciren.h>

// what a play sounds like, as lazer has it: which file each sound of an
// object is, among those of the beatmap, of the skin and of lazer's own,
// and when it is heard.
typedef struct hitsounds hitsounds;

typedef struct {
  // lazer's BeatmapHitsounds and BeatmapSkins.
  bool beatmap_sounds, beatmap_skins;
  // lazer's PositionalHitsoundsLevel.
  float positional;
  // lazer's AlwaysPlayFirstComboBreak.
  bool first_break;
} hitsounds_settings;

hitsounds *hitsounds_new(ciren *audio);
void hitsounds_free(hitsounds *h);
void hitsounds_set(hitsounds *h, const hitsounds_settings *s);
// the skin in use, read from `l`, which outlives it.
void hitsounds_skin(hitsounds *h, const library *l, const storage *st);
// the beatmap to be played and the files of its set, which become its own.
// every sound it can ask for is read now.
void hitsounds_beatmap(hitsounds *h, const storage *st, const aoku_beatmap *b,
                       library_file *files, uint32_t count);
// a play starts over: nothing loops and no combo was broken.
void hitsounds_start(hitsounds *h);
// what was judged is heard. `gain` is how loud hit sounds are.
void hitsounds_judged(hitsounds *h, const aoku_play *p, const aoku_judgement *j,
                      float gain);
// once a frame of a play, at `time` of its map: the sounds that last while a
// slider is followed and a spinner turned, the turns past its last bonus and
// the combo breaking, which is as loud as `effects`. nothing lasts while
// `paused`.
void hitsounds_frame(hitsounds *h, const aoku_play *p, double time, float gain,
                     float effects, bool paused);
// what lasts is cut, a play being left.
void hitsounds_stop(hitsounds *h);

#endif

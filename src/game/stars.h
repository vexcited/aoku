#ifndef AOKU_STARS_H
#define AOKU_STARS_H

#include <aoku/mods.h>
#include <library/library.h>

// lazer's BeatmapDifficultyCache: the stars of the beatmaps with the mods
// on, worked out on a thread of its own as they are asked for.
typedef struct stars stars;

// the stars of the beatmaps of `l`, read from `s`. both must outlive it.
stars *stars_new(const library *l, const storage *s);
void stars_free(stars *w);
// the mods they are rated with from now on, none when nullptr. what was
// worked out with others is forgotten.
void stars_mods(stars *w, const aoku_mods *m);
// the stars of the beatmap `map` with the mods, the ones lazer keeps
// without any. NAN until they are worked out, which this asks for.
double stars_of(stars *w, uint32_t map);
// whether stars were worked out since the last call.
bool stars_changed(stars *w);

#endif

#ifndef AOKU_CONVERT_H
#define AOKU_CONVERT_H

#include <aoku/beatmap.h>

// the Random of .NET seeded as lazer seeds it, the one it had before .NET 6
// and still has when given a seed.
typedef struct {
  int32_t seeds[56];
  int32_t next, nextp;
} aoku__random;

void aoku__random_init(aoku__random *r, int32_t seed);
int32_t aoku__random_next(aoku__random *r);
double aoku__random_double(aoku__random *r);

// the paths of the sliders while a beatmap is prepared.
typedef struct aoku__paths aoku__paths;

// builds the path of a slider again from its controls, as lazer does when a
// mod moves them: the length the map asks for is kept, its timings too.
void aoku__path_rebuild(aoku__paths *p, aoku_beatmap *b, aoku_object *o);
// sets where an object ends from where it is.
void aoku__end_at(const aoku_beatmap *b, aoku_object *o);

// how far a slider may move each way and stay in the playfield: lazer's
// RectangleF of CalculatePossibleMovementBounds.
typedef struct {
  float left, top, width, height;
} aoku__bounds;

aoku__bounds aoku__movement(const aoku_beatmap *b, const aoku_slider *s);

void aoku__hard_rock(aoku_beatmap *b);
void aoku__mirror(aoku_beatmap *b, const aoku_mods *m);
void aoku__hidden(aoku_beatmap *b);
void aoku__target_practice(aoku_beatmap *b, const aoku_mods *m);
void aoku__randomize(aoku__paths *p, aoku_beatmap *b, const aoku_mods *m);
void aoku__freeze_frame(aoku_beatmap *b);

#endif

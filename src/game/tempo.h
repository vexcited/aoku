#ifndef AOKU_TEMPO_H
#define AOKU_TEMPO_H

#include <aoku/mods.h>
#include <ciren/ciren.h>

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

/* ========================================================================== */
/* how fast a song goes along it. lazer changes the tempo of its track, which */
/* keeps the pitch, and its frequency, which moves it: the speed is both.     */
/* ========================================================================== */

// the most stretches a plan has: a ramp of lazer goes by hundredths, from
// half the speed to twice it.
constexpr uint32_t TEMPO_STEPS = 256;

typedef struct {
  // where it starts, seconds into the song, and where that is heard,
  // seconds into the sound made of it.
  double from, at;
  double tempo, freq;
} tempo_step;

// the song at one speed and pitch up to the next step, the first one from
// its start and before it.
typedef struct {
  tempo_step steps[TEMPO_STEPS];
  uint32_t nsteps;
} tempo_plan;

void tempo_plan_constant(tempo_plan *p, double tempo, double freq);
// what the rate mods of `m` do to the track. wind up and wind down ramp
// from the first object at `first` to `last`, seconds into the song, when
// `ramps`: in a play. the song select hears them at their final rate.
void tempo_plan_mods(tempo_plan *p, const aoku_mods *m, double first,
                     double last, bool ramps);
[[gnu::pure]] bool tempo_plan_same(const tempo_plan *a, const tempo_plan *b);
[[gnu::pure]] bool tempo_plan_still(const tempo_plan *p);

// how fast the song goes `song` seconds into it.
[[gnu::pure]] double tempo_rate(const tempo_plan *p, double song);
// where the song is when the sound made of it is heard `heard` seconds in,
// and the other way. both go on before and after it at the first and the
// last speed.
[[gnu::pure]] double tempo_song_at(const tempo_plan *p, double heard);
[[gnu::pure]] double tempo_heard_at(const tempo_plan *p, double song);

// `frames` interleaved stereo frames of `pcm` at `rate` frames a second as
// `p` has them heard at `to`: `*heard` interleaved stereo floats. a tempo is
// stretched as BASS_FX does it for lazer, its attacks kept where they go,
// a frequency resampled. nullptr once `cancel` is set, or out of memory.
float *tempo_render(const int16_t *pcm, size_t frames, uint32_t rate,
                    uint32_t to, const tempo_plan *p, size_t *heard,
                    const _Atomic(bool) *cancel);

/* ========================================================================== */
/* a song kept as it was decoded, made into a sound at the speed asked on a   */
/* thread of its own.                                                         */
/* ========================================================================== */

typedef struct tempo_song tempo_song;

// takes `pcm`, `frames` stereo frames at the rate of `c`, and makes the
// sound of `p` before it returns. nullptr when it cannot.
tempo_song *tempo_song_of(ciren *c, int16_t *pcm, size_t frames,
                          const tempo_plan *p);

// what reads a song, stopped when the song is freed before it is read. one
// heard as it is read is read with `read`: `frames` frames of it from frame
// `at` into `pcm`, on one thread, and how many there are.
typedef struct {
  void *ctx;
  void (*stop)(void *ctx);
  size_t (*read)(void *ctx, int64_t at, int16_t *pcm, size_t frames);
} tempo_source;

// the song around a piece given to tempo_song_piece, on each side.
constexpr uint32_t TEMPO_MARGIN = 256;

// a song of `frames` stereo frames at `rate`, as it tells it holds, to be
// read by `from` in pieces. its sound is heard as they come, a voice
// waiting where it is not made yet: of the pieces at once when the plan
// keeps the tempo, as the song is read in order otherwise.
tempo_song *tempo_song_open(ciren *c, uint32_t rate, size_t frames,
                            const tempo_plan *p, const tempo_source *from);
// its sound is made from the start of the song on: best read in order.
[[gnu::pure]] bool tempo_song_in_order(const tempo_song *s);
// frames `at` to `at + frames` of the song, with TEMPO_MARGIN frames of it
// on each side in `pcm`, and where it ends when that is in reach, under 0
// otherwise. from any thread, each piece once.
void tempo_song_piece(tempo_song *s, int64_t at, size_t frames,
                      const int16_t *pcm, int64_t end);
// every piece was given: the song is `frames` long.
void tempo_song_end(tempo_song *s, size_t frames);
// a song of `frames` stereo frames at `rate`, as it tells it holds, heard
// as `from` reads it: only a few seconds of its sound are kept, around
// where its voice is, first `first` seconds into the song. a voice that
// goes elsewhere waits a moment there, and one voice plays it at a time.
tempo_song *tempo_song_stream(ciren *c, uint32_t rate, size_t frames,
                              const tempo_plan *p, const tempo_source *from,
                              double first);
// stops what plays it and frees it, the render and the read going on too.
void tempo_free(tempo_song *s);

// seconds of the song at its own speed.
[[gnu::pure]] double tempo_seconds(const tempo_song *s);
// `count` frames of the song from `seconds` into it, at its own rate and
// speed, both sides as one from -1 to 1, and the loudest sample of either
// side in the sixtieth of a second there, from 0 to 1. false out of the
// song and where it is not read yet. one heard as it is read gives what is
// heard there instead, at the speed and the pitch of its plan, and only
// around where its voice is.
bool tempo_song_frames(const tempo_song *s, double seconds, uint32_t count,
                       float *mono, float *loudest);
// the sound heard, and the plan it was made at.
[[gnu::pure]] const ciren_sound *tempo_sound(const tempo_song *s);
[[gnu::pure]] const tempo_plan *tempo_heard(const tempo_song *s);

// the song at `p`, made apart. what was asked last is what comes, the
// plan heard drops what was asked before it.
void tempo_ask(tempo_song *s, const tempo_plan *p);
// whether the plan asked is ready and became the one heard. the voices of
// the sound before are the caller's to stop at once, it is freed later.
bool tempo_take(tempo_song *s);
// whether a sound is made apart still, or waits for the song to be read,
// false once it could not be.
[[gnu::pure]] bool tempo_busy(const tempo_song *s);

#endif

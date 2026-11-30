#ifndef AOKU_SOUND_H
#define AOKU_SOUND_H

#include <ciren/ciren.h>

// a sound of osu-resources built into aoku, by its name there, decoded for
// the device of `c`. nullptr when it is not built in or cannot be read.
ciren_sound *sound_built(ciren *c, const char *name);

// a song read on threads of its own, in pieces, at its own rate.
typedef struct sound_job sound_job;

// frames `at` to `at + frames` of the song, interleaved stereo frames of 16
// bits, with the margin asked of the song on each side in `pcm`: silence
// before it and past its end. `end` is where it ends when that is in
// reach, under 0 otherwise.
typedef void (*sound_piece)(void *ctx, int64_t at, size_t frames,
                            const int16_t *pcm, int64_t end);
// every piece was given: the song is `frames` long.
typedef void (*sound_end)(void *ctx, size_t frames);

// opens `path`: `rate` frames a second, `frames` of them as it tells,
// never less than what is read and at most 0.1% more. nullptr when the
// system cannot read it.
sound_job *sound_open(const char *path, uint32_t *rate, size_t *frames);
// the same of a file held in memory, which must outlive the job.
sound_job *sound_open_bytes(const uint8_t *data, size_t size, uint32_t *rate,
                            size_t *frames);
// how many threads the fast cores run at once.
uint32_t sound_cores(void);
// reads it on `threads` threads, the pieces from frame `first` on first,
// each given with `margin` frames around it, in any order and at once. the
// last thread done tells it ends. false when it cannot start.
bool sound_start(sound_job *j, int64_t first, uint32_t margin, uint32_t threads,
                 sound_piece give, sound_end done, void *ctx);
// until every piece is given.
void sound_wait(sound_job *j);
// `frames` frames of it from frame `at` into `pcm`, on the thread that asks
// and one at a time, of a job that was never started. how many there are:
// fewer where it ends.
size_t sound_read(sound_job *j, int64_t at, int16_t *pcm, size_t frames);
// stops it, waits for its threads and frees it.
void sound_stop(sound_job *j);

#endif

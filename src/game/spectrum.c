#include "spectrum.h"

#include "sound.h"
#include "tempo.h"

#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

constexpr uint32_t WINDOW = SPECTRUM_NOTES * 2;
// the song is read on so many threads, the song itself taking the others.
constexpr uint32_t THREADS = 2;

struct spectrum {
  // both sides of the song as one, at its own rate, `frames` of it as the
  // song tells.
  int16_t *mono;
  // the loudest sample of either side for each sixtieth of a second, and
  // how many of its frames were read: none is heard before all are.
  _Atomic(uint16_t) *peaks;
  _Atomic(uint32_t) *filled;
  size_t frames, blocks;
  uint32_t block;
  double rate;
  sound_job *job;
  // read through, and how long it is then.
  _Atomic(bool) read_all;
  _Atomic(size_t) length;
};

static float window[WINDOW];
static float turns_re[WINDOW / 2], turns_im[WINDOW / 2];
static uint16_t swaps[WINDOW];
static bool ready;

static void prepare(void) {
  uint32_t bits = 0;

  while (1u << bits < WINDOW) {
    bits++;
  }

  for (uint32_t i = 0; i < WINDOW; i++) {
    uint32_t swapped = 0;

    for (uint32_t b = 0; b < bits; b++) {
      swapped |= (i >> b & 1) << (bits - 1 - b);
    }

    swaps[i] = (uint16_t)swapped;
    // BASS takes a Hann window over what it reads.
    window[i] = 0.5f - 0.5f * cosf(2 * (float)M_PI * (float)i / WINDOW);
  }

  for (uint32_t i = 0; i < WINDOW / 2; i++) {
    turns_re[i] = cosf(-2 * (float)M_PI * (float)i / WINDOW);
    turns_im[i] = sinf(-2 * (float)M_PI * (float)i / WINDOW);
  }

  ready = true;
}

// the frames of sixtieth `b`.
static uint32_t block_size(const spectrum *s, size_t b) {
  size_t start = b * s->block;

  return s->frames - start < s->block ? (uint32_t)(s->frames - start)
                                      : s->block;
}

static void take_piece(void *ctx, int64_t at, size_t frames, const int16_t *pcm,
                       int64_t end) {
  spectrum *s = ctx;

  (void)end;

  for (size_t i = 0; i < frames;) {
    size_t frame = (size_t)at + i;
    size_t b = frame / s->block;
    size_t until = (b + 1) * s->block - frame;
    uint16_t loudest = 0;

    until = until < frames - i ? until : frames - i;

    // the peaks are of each side, which the two as one would lose.
    for (size_t k = i; k < i + until; k++) {
      int32_t left = pcm[k * 2];
      int32_t right = pcm[k * 2 + 1];
      int32_t loud = abs(left) > abs(right) ? abs(left) : abs(right);

      s->mono[at + (int64_t)k] = (int16_t)((left + right) / 2);
      loudest = loud > loudest ? (uint16_t)loud : loudest;
    }

    uint16_t peak = atomic_load_explicit(&s->peaks[b], memory_order_relaxed);

    while (loudest > peak && !atomic_compare_exchange_weak_explicit(
                               &s->peaks[b], &peak, loudest,
                               memory_order_relaxed, memory_order_relaxed)) {}

    atomic_fetch_add_explicit(&s->filled[b], (uint32_t)until,
                              memory_order_release);
    i += until;
  }
}

static void read_through(void *ctx, size_t frames) {
  spectrum *s = ctx;

  atomic_store(&s->length, frames);
  atomic_store_explicit(&s->read_all, true, memory_order_release);
}

// reads what `job` opened, from `first` seconds into it first.
static spectrum *read_job(sound_job *job, uint32_t rate, size_t frames,
                          double first) {
  spectrum *s = job ? calloc(1, sizeof *s) : nullptr;

  if (!s) {
    sound_stop(job);
    return nullptr;
  }

  s->job = job;
  s->rate = rate;
  s->frames = frames;
  s->block = rate / 60;
  s->blocks = (frames + s->block - 1) / s->block;
  s->mono = calloc(frames, sizeof *s->mono);
  s->peaks = calloc(s->blocks, sizeof *s->peaks);
  s->filled = calloc(s->blocks, sizeof *s->filled);

  if (!s->mono || !s->peaks || !s->filled ||
      !sound_start(job, (int64_t)(first * rate), 0, THREADS, take_piece,
                   read_through, s)) {
    spectrum_free(s);
    return nullptr;
  }

  return s;
}

spectrum *spectrum_load(const char *path, double first) {
  uint32_t rate = 0;
  size_t frames = 0;
  sound_job *job = sound_open(path, &rate, &frames);

  return read_job(job, rate, frames, first);
}

spectrum *spectrum_load_bytes(const uint8_t *data, size_t size, double first) {
  uint32_t rate = 0;
  size_t frames = 0;
  sound_job *job = sound_open_bytes(data, size, &rate, &frames);

  return read_job(job, rate, frames, first);
}

void spectrum_wait(spectrum *s) {
  if (s) {
    sound_wait(s->job);
  }
}

void spectrum_free(spectrum *s) {
  if (!s) {
    return;
  }

  sound_stop(s->job);
  free(s->mono);
  free(s->peaks);
  free(s->filled);
  free(s);
}

// all of the sixtieths from `from` to `to` are read.
static bool read_in(const spectrum *s, size_t from, size_t to) {
  for (size_t b = from / s->block; b * s->block < to && b < s->blocks; b++) {
    if (atomic_load_explicit(&s->filled[b], memory_order_acquire) <
        block_size(s, b)) {
      return false;
    }
  }

  return true;
}

// the notes of WINDOW samples from -1 to 1.
static void notes_of(const float *samples, float notes[SPECTRUM_NOTES]) {
  float re[WINDOW], im[WINDOW];

  if (!ready) {
    prepare();
  }

  for (uint32_t i = 0; i < WINDOW; i++) {
    re[swaps[i]] = samples[i] * window[i];
    im[swaps[i]] = 0;
  }

  for (uint32_t half = 1; half < WINDOW; half *= 2) {
    uint32_t step = WINDOW / (half * 2);

    for (uint32_t start = 0; start < WINDOW; start += half * 2) {
      for (uint32_t k = 0; k < half; k++) {
        float wr = turns_re[k * step];
        float wi = turns_im[k * step];
        float xr = re[start + half + k] * wr - im[start + half + k] * wi;
        float xi = re[start + half + k] * wi + im[start + half + k] * wr;

        re[start + half + k] = re[start + k] - xr;
        im[start + half + k] = im[start + k] - xi;
        re[start + k] += xr;
        im[start + k] += xi;
      }
    }
  }

  for (uint32_t i = 0; i < SPECTRUM_NOTES; i++) {
    notes[i] = hypotf(re[i], im[i]) * 2 / WINDOW;
  }
}

float spectrum_at(const spectrum *s, double seconds,
                  float notes[SPECTRUM_NOTES]) {
  float samples[WINDOW];

  memset(notes, 0, SPECTRUM_NOTES * sizeof *notes);

  if (!s) {
    return 0;
  }

  bool all = atomic_load_explicit(&s->read_all, memory_order_acquire);
  size_t frames = all ? atomic_load(&s->length) : s->frames;

  if (!(seconds >= 0) || seconds * s->rate >= (double)frames) {
    return 0;
  }

  // what is not read yet is silence.
  size_t from = (size_t)(seconds * s->rate);

  if (!all && !read_in(s, from, from + WINDOW)) {
    return 0;
  }

  for (uint32_t i = 0; i < WINDOW; i++) {
    size_t at = from + i;

    samples[i] = at < frames ? (float)s->mono[at] / 32768 : 0;
  }

  notes_of(samples, notes);

  size_t block = from / s->block;

  return block < s->blocks ? (float)atomic_load_explicit(&s->peaks[block],
                                                         memory_order_relaxed) /
                               32768
                           : 0;
}

float spectrum_of_song(const tempo_song *song, double seconds,
                       float notes[SPECTRUM_NOTES]) {
  float samples[WINDOW];
  float loudest = 0;

  memset(notes, 0, SPECTRUM_NOTES * sizeof *notes);

  if (!song || !tempo_song_frames(song, seconds, WINDOW, samples, &loudest)) {
    return 0;
  }

  notes_of(samples, notes);
  return loudest;
}

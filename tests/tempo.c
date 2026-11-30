#include "nightcore.h"
#include "tempo.h"

#include <math.h>
#include <stdcountof.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int failures;

#define CHECK(what)                                     \
  do {                                                  \
    if (!(what)) {                                      \
      printf("%s:%d: %s\n", __FILE__, __LINE__, #what); \
      failures++;                                       \
    }                                                   \
  } while (0)

static constexpr uint32_t RATE = 48000;
static constexpr double TAU = 6.283185307179586;

typedef float (*wave)(double t, uint32_t side);

static float tone(double t, uint32_t side) {
  (void)side;
  return 0.5f * (float)sin(TAU * 440 * t);
}

static float chord(double t, uint32_t side) {
  return 0.25f * (float)(sin(TAU * 440 * t) + sin(TAU * 554.37 * t)) +
         (side ? 0.1f : -0.1f) * (float)sin(TAU * 659.25 * t);
}

static float high(double t, uint32_t side) {
  (void)side;
  return 0.5f * (float)sin(TAU * 20000 * t);
}

// a hit every quarter of a second: a tone that dies in a few milliseconds.
static float hits(double t, uint32_t side) {
  double since = fmod(t, 0.25);

  (void)side;
  return since < 0.08
           ? 0.8f * (float)(exp(-since / 0.008) * sin(TAU * 1000 * since))
           : 0;
}

static uint64_t seed = 1;

// something like music, for the time it takes: tones, a beat and noise.
static float music(double t, uint32_t side) {
  seed = seed * 6364136223846793005u + 1442695040888963407u;

  double noise = (double)(seed >> 40) / (double)(1 << 24) - 0.5;

  return (float)(0.2 * sin(TAU * 110 * t + side) +
                 0.15 * sin(TAU * 523.25 * t) * sin(TAU * 0.5 * t) +
                 0.1 * noise) +
         0.5f * hits(t, side);
}

static int16_t *song_of(wave f, double seconds, size_t *frames) {
  *frames = (size_t)(seconds * RATE);

  int16_t *pcm = malloc(*frames * 2 * sizeof *pcm);

  for (size_t i = 0; i < *frames; i++) {
    for (uint32_t side = 0; side < 2; side++) {
      pcm[i * 2 + side] = (int16_t)lrintf(f((double)i / RATE, side) * 32767);
    }
  }

  return pcm;
}

static float *render(const int16_t *pcm, size_t frames, const tempo_plan *p,
                     size_t *heard) {
  return tempo_render(pcm, frames, RATE, RATE, p, heard, nullptr);
}

// the same of a song at `rate`, heard at the rate of the device.
static float *render_at(const int16_t *pcm, size_t frames, uint32_t rate,
                        const tempo_plan *p, size_t *heard) {
  return tempo_render(pcm, frames, rate, RATE, p, heard, nullptr);
}

// how much of `count` frames from `from` of the left side are sines of
// `freqs`: the least squares fit of them whatever their phases, and all.
static void fit_sines(const float *out, size_t from, size_t count,
                      const double *freqs, uint32_t n, double *fitted,
                      double *all) {
  double a[6][6] = {};
  double rhs[6] = {};
  double fit[6] = {};
  uint32_t m = n * 2;

  *all = 0;

  for (size_t i = from; i < from + count; i++) {
    double x = out[i * 2];
    double b[6];

    for (uint32_t k = 0; k < n; k++) {
      b[k * 2] = sin(TAU * freqs[k] * (double)i / RATE);
      b[k * 2 + 1] = cos(TAU * freqs[k] * (double)i / RATE);
    }

    for (uint32_t r = 0; r < m; r++) {
      for (uint32_t c = 0; c < m; c++) {
        a[r][c] += b[r] * b[c];
      }

      rhs[r] += b[r] * x;
    }

    *all += x * x;
  }

  double y[6];

  memcpy(y, rhs, sizeof y);

  for (uint32_t r = 0; r < m; r++) {
    for (uint32_t below = r + 1; below < m; below++) {
      double f = a[below][r] / a[r][r];

      for (uint32_t c = r; c < m; c++) {
        a[below][c] -= f * a[r][c];
      }

      y[below] -= f * y[r];
    }
  }

  for (uint32_t r = m; r-- > 0;) {
    double sum = y[r];

    for (uint32_t c = r + 1; c < m; c++) {
      sum -= a[r][c] * fit[c];
    }

    fit[r] = sum / a[r][r];
  }

  *fitted = 0;

  for (uint32_t r = 0; r < m; r++) {
    *fitted += fit[r] * rhs[r];
  }
}

// the sines of `freqs` over the rest in decibels, by stretches of 20 ms:
// a stretched tone drifts in phase from a splice to the next without it
// being heard.
static double purity(const float *out, size_t from, size_t count,
                     const double *freqs, uint32_t n) {
  double fitted = 0;
  double all = 0;

  for (size_t at = from; at + RATE / 50 <= from + count; at += RATE / 50) {
    double f, a;

    fit_sines(out, at, RATE / 50, freqs, n, &f, &a);
    fitted += f;
    all += a;
  }

  return 10 * log10(fitted / fmax(all - fitted, 1e-30));
}

static double rms(const float *out, size_t from, size_t count) {
  double all = 0;

  for (size_t i = from; i < from + count; i++) {
    all += out[i * 2] * out[i * 2];
  }

  return sqrt(all / (double)count);
}

// the onsets of the hits heard: where the sound first rises over a
// threshold after 20 ms of silence.
static uint32_t onsets(const float *out, size_t frames, double *at,
                       uint32_t most) {
  uint32_t n = 0;
  size_t last = 0;

  for (size_t i = RATE / 50; i < frames && n < most; i++) {
    if (fabsf(out[i * 2]) <= 0.2f || (last && i < last + RATE / 20)) {
      continue;
    }

    size_t rise = i;
    bool quiet = true;

    while (rise > RATE / 50 && fabsf(out[(rise - 1) * 2]) > 0.01f) {
      rise--;
    }

    for (size_t k = rise - RATE / 50; quiet && k < rise; k++) {
      quiet = fabsf(out[k * 2]) <= 0.01f;
    }

    if (quiet) {
      at[n++] = (double)i / RATE;
    }

    last = i;
  }

  return n;
}

// the worst error in milliseconds of the song a hit is heard at, by the
// plan, against where it is in the song.
static double timing(const tempo_plan *p, double *mean) {
  size_t frames, heard;
  int16_t *pcm = song_of(hits, 20, &frames);
  float *out = render(pcm, frames, p, &heard);
  double at[256];
  uint32_t n = onsets(out, heard, at, 256);
  double worst = 0;
  double sum = 0;

  for (uint32_t i = 0; i < n; i++) {
    double song = tempo_song_at(p, at[i]);
    // the first rise of a hit is a quarter of a cycle of its tone in.
    double error = (song - round(song * 4) / 4) * 1000;

    worst = fmax(worst, fabs(error));
    sum += fabs(error);
  }

  CHECK(n >= 78);
  *mean = n ? sum / n : 0;
  free(pcm);
  free(out);
  return worst;
}

static void plans(void) {
  tempo_plan p;
  aoku_mods m = {};

  // double time keeps the pitch unless told otherwise.
  m.on = AOKU_MOD_BIT(AOKU_MOD_DT);
  m.values[AOKU_MOD_DT][AOKU_DT_SPEED] = 1.5;
  tempo_plan_mods(&p, &m, 0, 0, true);
  CHECK(p.nsteps == 1 && p.steps[0].tempo == 1.5 && p.steps[0].freq == 1);
  CHECK(tempo_song_at(&p, 2) == 3);
  CHECK(tempo_heard_at(&p, 3) == 2);
  CHECK(tempo_heard_at(&p, -1.5) == -1);
  m.values[AOKU_MOD_DT][AOKU_DT_PITCH] = 1;
  tempo_plan_mods(&p, &m, 0, 0, true);
  CHECK(p.steps[0].tempo == 1 && p.steps[0].freq == 1.5);

  // nightcore moves the pitch by its default, the tempo makes the rest.
  m.on = AOKU_MOD_BIT(AOKU_MOD_NC);
  m.values[AOKU_MOD_NC][AOKU_NC_SPEED] = 1.2;
  tempo_plan_mods(&p, &m, 0, 0, true);
  CHECK(p.steps[0].freq == 1.5 && fabs(p.steps[0].tempo - 0.8) < 1e-12);
  m.on = AOKU_MOD_BIT(AOKU_MOD_DC);
  m.values[AOKU_MOD_DC][AOKU_DC_SPEED] = 0.75;
  tempo_plan_mods(&p, &m, 0, 0, true);
  CHECK(p.steps[0].freq == 0.75 && p.steps[0].tempo == 1);

  // wind up: its final rate in the song select, a ramp in a play from the
  // first object to three quarters of the way to the end of the last.
  m.on = AOKU_MOD_BIT(AOKU_MOD_WU);
  m.values[AOKU_MOD_WU][AOKU_WU_INITIAL] = 1;
  m.values[AOKU_MOD_WU][AOKU_WU_FINAL] = 1.5;
  m.values[AOKU_MOD_WU][AOKU_WU_PITCH] = 1;
  tempo_plan_mods(&p, &m, 10, 110, false);
  CHECK(p.nsteps == 1 && p.steps[0].freq == 1.5);
  tempo_plan_mods(&p, &m, 10, 110, true);
  CHECK(p.nsteps == 51);
  CHECK(tempo_rate(&p, 0) == 1 && tempo_rate(&p, 9.99) == 1);
  CHECK(tempo_rate(&p, 85) == 1.5 && tempo_rate(&p, 500) == 1.5);

  // as lazer rounds it: halfway through the ramp is 1.25.
  CHECK(fabs(tempo_rate(&p, 10 + 37.5) - 1.25) < 1e-9);
  CHECK(fabs(tempo_rate(&p, 10 + 75 * 0.0099) - 1) < 1e-9);
  CHECK(fabs(tempo_rate(&p, 10 + 75 * 0.0101) - 1.01) < 1e-9);

  double worst = 0;

  for (double s = -5; s < 200; s += 0.37) {
    worst = fmax(worst, fabs(tempo_song_at(&p, tempo_heard_at(&p, s)) - s));
  }

  CHECK(worst < 1e-9);

  // what is heard runs as the rates have it.
  double heard = 0;

  for (double s = 0; s < 100; s += 0.0001) {
    heard += 0.0001 / tempo_rate(&p, s + 0.00005);
  }

  CHECK(fabs(heard - tempo_heard_at(&p, 100)) < 1e-6);

  // wind down goes the other way, adaptive speed starts at its rate.
  m.on = AOKU_MOD_BIT(AOKU_MOD_WD);
  m.values[AOKU_MOD_WD][AOKU_WD_INITIAL] = 1;
  m.values[AOKU_MOD_WD][AOKU_WD_FINAL] = 0.75;
  m.values[AOKU_MOD_WD][AOKU_WD_PITCH] = 0;
  tempo_plan_mods(&p, &m, 0, 100, true);
  CHECK(p.nsteps == 26 && tempo_rate(&p, 80) == 0.75);
  CHECK(p.steps[25].tempo == 0.75 && p.steps[25].freq == 1);
  m.on = AOKU_MOD_BIT(AOKU_MOD_AS);
  m.values[AOKU_MOD_AS][AOKU_AS_INITIAL] = 0.8;
  m.values[AOKU_MOD_AS][AOKU_AS_PITCH] = 1;
  tempo_plan_mods(&p, &m, 0, 100, true);
  CHECK(p.steps[0].freq == 0.8 && p.steps[0].tempo == 1);

  m.on = 0;
  tempo_plan_mods(&p, &m, 0, 100, true);
  CHECK(tempo_plan_still(&p));
}

static void lengths(void) {
  size_t frames, heard;
  int16_t *pcm = song_of(tone, 10, &frames);
  tempo_plan p;

  tempo_plan_constant(&p, 1, 1);
  free(render(pcm, frames, &p, &heard));
  CHECK(heard == frames);

  tempo_plan_constant(&p, 1.5, 1);
  free(render(pcm, frames, &p, &heard));
  CHECK(heard == (size_t)ceil(frames / 1.5));

  tempo_plan_constant(&p, 1, 0.75);
  free(render(pcm, frames, &p, &heard));
  CHECK(heard == (size_t)ceil(frames / 0.75));

  tempo_plan_constant(&p, 0.8, 1.5);
  free(render(pcm, frames, &p, &heard));
  CHECK(heard == (size_t)ceil(frames / 1.2));
  free(pcm);
}

static void sound(void) {
  size_t frames, heard;
  int16_t *pcm = song_of(tone, 4, &frames);
  int16_t *notes = song_of(chord, 4, &frames);
  int16_t *top = song_of(high, 4, &frames);
  tempo_plan p;
  float *out;

  // the tempo keeps a tone what it was, and a chord.
  double speeds[] = {0.5, 0.75, 1.5, 2};
  double a[] = {440};
  double notes3[] = {440, 554.37, 659.25};

  for (uint32_t i = 0; i < countof(speeds); i++) {
    tempo_plan_constant(&p, speeds[i], 1);
    out = render(pcm, frames, &p, &heard);

    double one = purity(out, RATE / 2, RATE, a, 1);

    free(out);
    out = render(notes, frames, &p, &heard);

    double three = purity(out, RATE / 2, RATE, notes3, 3);

    printf("tempo %.2f: a tone %.1f dB over the rest, a chord %.1f dB\n",
           speeds[i], one, three);
    CHECK(one > 30 && three > 15);
    free(out);
  }

  // the frequency moves it, and what it would fold over the top is cut.
  tempo_plan_constant(&p, 1, 1.5);
  out = render(pcm, frames, &p, &heard);

  double pure = purity(out, RATE / 2, RATE, (double[]){660}, 1);

  printf("frequency 1.50: a tone %.1f dB over the rest\n", pure);
  CHECK(pure > 80);
  free(out);

  out = render(top, frames, &p, &heard);

  double folded = 20 * log10(rms(out, RATE / 2, RATE) / (0.5 / sqrt(2)));

  printf("frequency 1.50: 20 kHz folds back %.1f dB under\n", folded);
  CHECK(folded < -60);
  free(out);

  tempo_plan_constant(&p, 1, 0.75);
  out = render(pcm, frames, &p, &heard);
  pure = purity(out, RATE / 2, RATE, (double[]){330}, 1);
  printf("frequency 0.75: a tone %.1f dB over the rest\n", pure);
  CHECK(pure > 80);
  free(out);

  free(pcm);
  free(notes);
  free(top);
}

static void timings(void) {
  tempo_plan p;
  aoku_mods m = {};
  double mean;
  double worst;

  tempo_plan_constant(&p, 1.5, 1);
  worst = timing(&p, &mean);
  printf("tempo 1.50: hits off by %.2f ms at most, %.2f on average\n", worst,
         mean);
  CHECK(worst < 2);

  tempo_plan_constant(&p, 0.75, 1);
  worst = timing(&p, &mean);
  printf("tempo 0.75: hits off by %.2f ms at most, %.2f on average\n", worst,
         mean);
  CHECK(worst < 2);

  tempo_plan_constant(&p, 1, 1.5);
  worst = timing(&p, &mean);
  printf("frequency 1.50: hits off by %.3f ms at most\n", worst);
  CHECK(worst < 0.5);

  tempo_plan_constant(&p, 0.8, 1.5);
  worst = timing(&p, &mean);
  printf("nightcore at 1.20: hits off by %.2f ms at most\n", worst);
  CHECK(worst < 2);

  m.on = AOKU_MOD_BIT(AOKU_MOD_WU);
  m.values[AOKU_MOD_WU][AOKU_WU_INITIAL] = 0.75;
  m.values[AOKU_MOD_WU][AOKU_WU_FINAL] = 2;
  m.values[AOKU_MOD_WU][AOKU_WU_PITCH] = 1;
  tempo_plan_mods(&p, &m, 2, 18, true);
  worst = timing(&p, &mean);
  printf("wind up by its frequency: hits off by %.3f ms at most\n", worst);
  CHECK(worst < 0.5);

  m.values[AOKU_MOD_WU][AOKU_WU_PITCH] = 0;
  tempo_plan_mods(&p, &m, 2, 18, true);
  worst = timing(&p, &mean);
  printf("wind up by its tempo: hits off by %.2f ms at most\n", worst);
  CHECK(worst < 2);
}

// a sound made on its thread takes the place of the one heard, and plays
// where the plan says.
static void songs(void) {
  ciren *c = CIREN_OPEN(.offline = true, .sample_rate = RATE);
  size_t frames;
  int16_t *pcm = song_of(music, 30, &frames);
  tempo_plan still, fast, slow;

  tempo_plan_constant(&still, 1, 1);
  tempo_plan_constant(&fast, 1.5, 1);
  tempo_plan_constant(&slow, 1, 0.75);

  tempo_song *s = tempo_song_of(c, pcm, frames, &still);

  CHECK(ciren_sound_frames(tempo_sound(s)) == frames);
  CHECK(fabs(tempo_seconds(s) - 30) < 1e-9);

  // the one asked last comes, the first one dropped.
  tempo_ask(s, &fast);
  tempo_ask(s, &slow);
  CHECK(tempo_busy(s));

  uint32_t taken = 0;

  for (int i = 0; i < 10000 && !tempo_plan_same(tempo_heard(s), &slow); i++) {
    taken += tempo_take(s);
    nanosleep(&(struct timespec){.tv_nsec = 1000000}, nullptr);
  }

  CHECK(taken == 1 && tempo_plan_same(tempo_heard(s), &slow));
  CHECK(!tempo_busy(s));
  CHECK(ciren_sound_frames(tempo_sound(s)) == (size_t)ceil(frames / 0.75));

  // what plays two seconds into the song for a second is three quarters of
  // a second further into it.
  ciren_voice v = CIREN_PLAY(c, tempo_sound(s),
                             .from = tempo_heard_at(&slow, 2), .keep = true);
  float *mix = malloc(RATE * 2 * sizeof *mix);

  ciren_render(c, mix, RATE);
  CHECK(fabs(tempo_song_at(&slow, ciren_position(c, v)) - 2.75) < 1e-6);

  // the plan heard drops what is being made.
  tempo_ask(s, &fast);
  tempo_ask(s, &slow);

  for (int i = 0; i < 500; i++) {
    CHECK(!tempo_take(s));
    nanosleep(&(struct timespec){.tv_nsec = 1000000}, nullptr);
  }

  CHECK(!tempo_busy(s));

  free(mix);
  tempo_free(s);
  ciren_close(c);
}

static void stop_nothing(void *ctx) {
  (void)ctx;
}

// until all of a stream is made: a voice at its end ends once it is.
static void made_whole(ciren *c, const ciren_sound *s) {
  double last = (double)(ciren_sound_frames(s) - 1) / RATE;
  ciren_voice v = CIREN_PLAY(c, s, .from = last);
  float out[2 * 64];

  for (int i = 0; i < 10000 && ciren_playing(c, v); i++) {
    ciren_render(c, out, 64);
    nanosleep(&(struct timespec){.tv_nsec = 1000000}, nullptr);
  }

  ciren_stop(c, v);
}

// all of a sound as the mixer has it.
static float *heard_all(ciren *c, const ciren_sound *s, size_t *frames) {
  *frames = ciren_sound_frames(s);

  float *out = malloc((*frames ? *frames : 1) * 2 * sizeof *out);

  CIREN_PLAY(c, s);
  ciren_render(c, out, (uint32_t)*frames);
  return out;
}

// a song given in pieces, in any order and each alone, at a rate other
// than the device's, is heard as the song made whole.
static void pieces(void) {
  static constexpr uint32_t FROM = 44100;
  static constexpr size_t PIECE = 30011;
  ciren *c = CIREN_OPEN(.offline = true, .sample_rate = RATE);
  size_t frames;
  int16_t *pcm = song_of(music, 20, &frames);
  size_t room = PIECE + 2 * TEMPO_MARGIN;
  int16_t *window = malloc(room * 2 * sizeof *window);
  size_t count = (frames + PIECE - 1) / PIECE;
  aoku_mods m = {};
  tempo_plan plans[6];

  tempo_plan_constant(&plans[0], 1, 1);
  tempo_plan_constant(&plans[1], 1, 1.5);
  tempo_plan_constant(&plans[2], 1, 0.75);
  m.on = AOKU_MOD_BIT(AOKU_MOD_WU);
  m.values[AOKU_MOD_WU][AOKU_WU_INITIAL] = 1;
  m.values[AOKU_MOD_WU][AOKU_WU_FINAL] = 1.5;
  m.values[AOKU_MOD_WU][AOKU_WU_PITCH] = 1;
  tempo_plan_mods(&plans[3], &m, 2, 18, true);
  tempo_plan_constant(&plans[4], 1.5, 1);
  tempo_plan_constant(&plans[5], 0.75, 1.25);

  for (uint32_t rate = 0; rate < 2; rate++) {
    uint32_t from = rate ? FROM : RATE;

    for (uint32_t i = 0; i < countof(plans); i++) {
      tempo_song *s = tempo_song_open(c, from, frames, &plans[i],
                                      &(tempo_source){.stop = stop_nothing});

      // from the middle on, then those before, as a song is read.
      for (size_t k = 0; k < count; k++) {
        size_t at = (k + count / 2) % count * PIECE;
        size_t n = frames - at < PIECE ? frames - at : PIECE;

        for (size_t f = 0; f < n + 2 * TEMPO_MARGIN; f++) {
          int64_t of = (int64_t)(at + f) - TEMPO_MARGIN;
          bool in = of >= 0 && of < (int64_t)frames;

          window[f * 2] = in ? pcm[of * 2] : 0;
          window[f * 2 + 1] = in ? pcm[of * 2 + 1] : 0;
        }

        tempo_song_piece(s, (int64_t)at, n, window,
                         at + n + TEMPO_MARGIN > frames ? (int64_t)frames : -1);
      }

      tempo_song_end(s, frames);
      made_whole(c, tempo_sound(s));

      size_t heard = 0, whole = 0;
      float *made = render_at(pcm, frames, from, &plans[i], &heard);
      ciren_sound *alone = ciren_sound_of(c, made, heard, 2);
      float *a = heard_all(c, tempo_sound(s), &heard);
      float *b = heard_all(c, alone, &whole);

      CHECK(heard == whole && !memcmp(a, b, heard * 2 * sizeof *a));

      free(a);
      free(b);
      free(made);
      ciren_sound_free(c, alone);
      tempo_free(s);
    }
  }

  free(window);
  free(pcm);
  ciren_close(c);
}

typedef struct {
  const int16_t *pcm;
  size_t frames;
} memory;

static size_t read_memory(void *ctx, int64_t at, int16_t *pcm, size_t frames) {
  const memory *m = ctx;
  size_t left = at < (int64_t)m->frames ? m->frames - (size_t)at : 0;
  size_t n = frames < left ? frames : left;

  memcpy(pcm, m->pcm + at * 2, n * 2 * sizeof *pcm);
  return n;
}

// `count` frames of a song heard as it is read, from where its voice is,
// frame `from` of its sound: each buffer once it is made. nullptr when it
// never is.
static float *heard_fed(ciren *c, tempo_song *s, size_t from, size_t count) {
  float *out = malloc((count ? count : 1) * 2 * sizeof *out);

  for (size_t done = 0; done < count;) {
    uint32_t n = count - done < 256 ? (uint32_t)(count - done) : 256;
    uint32_t waited = 0;

    while (!ciren_sound_written(tempo_sound(s), from + done, from + done + n)) {
      if (++waited > 20000) {
        free(out);
        return nullptr;
      }

      tempo_take(s);
      nanosleep(&(struct timespec){.tv_nsec = 100000}, nullptr);
    }

    ciren_render(c, out + done * 2, n);
    done += n;
  }

  return out;
}

// a song heard as it is read is the song made whole wherever it is heard
// from when its tempo is kept, and from its start on otherwise. it goes on
// at another plan from where it was, and ends where the song does.
static void fed(void) {
  static constexpr uint32_t FROM = 44100;
  ciren *c = CIREN_OPEN(.offline = true, .sample_rate = RATE);
  size_t frames;
  int16_t *pcm = song_of(music, 20, &frames);
  memory held = {pcm, frames};
  aoku_mods m = {};
  tempo_plan plans[6];

  tempo_plan_constant(&plans[0], 1, 1);
  tempo_plan_constant(&plans[1], 1, 1.5);
  tempo_plan_constant(&plans[2], 1, 0.75);
  m.on = AOKU_MOD_BIT(AOKU_MOD_WU);
  m.values[AOKU_MOD_WU][AOKU_WU_INITIAL] = 1;
  m.values[AOKU_MOD_WU][AOKU_WU_FINAL] = 1.5;
  m.values[AOKU_MOD_WU][AOKU_WU_PITCH] = 1;
  tempo_plan_mods(&plans[3], &m, 2, 18, true);
  tempo_plan_constant(&plans[4], 1.5, 1);
  tempo_plan_constant(&plans[5], 0.75, 1.25);

  for (uint32_t rate = 0; rate < 2; rate++) {
    uint32_t from = rate ? FROM : RATE;

    for (uint32_t i = 0; i < countof(plans); i++) {
      const tempo_plan *p = &plans[i];
      size_t heard = 0, whole = 0;
      float *made = render_at(pcm, frames, from, p, &heard);
      ciren_sound *alone = ciren_sound_of(c, made, heard, 2);
      float *b = heard_all(c, alone, &whole);
      // it tells a little more than it holds.
      tempo_song *s = tempo_song_stream(c, from, frames + 40, p,
                                        &(tempo_source){.ctx = &held,
                                                        .stop = stop_nothing,
                                                        .read = read_memory},
                                        0);
      ciren_voice v = CIREN_PLAY(c, tempo_sound(s), .keep = true);
      size_t span = 5 * RATE;
      float *a = heard_fed(c, s, 0, span);

      CHECK(a && !memcmp(a, b, span * 2 * sizeof *a));
      free(a);

      // what is heard there, of the song at its own rate.
      if (!i && !rate) {
        float mono[512];
        float loudest = 0;
        size_t at = (size_t)(4.5 * RATE);
        bool same = tempo_song_frames(s, 4.5, 512, mono, &loudest);

        for (uint32_t k = 0; same && k < 512; k++) {
          same = mono[k] ==
                 (float)(pcm[(at + k) * 2] + pcm[(at + k) * 2 + 1]) / 65536;
        }

        CHECK(same && loudest > 0);
        CHECK(!tempo_song_frames(s, 15, 512, mono, &loudest));
      }

      // further, then back: where its tempo is kept it is the same there.
      for (uint32_t k = 0; k < 2; k++) {
        size_t at = (size_t)((k ? 1.03 : 9.37) * RATE);

        span = RATE;
        ciren_seek(c, v, (double)at / RATE);
        a = heard_fed(c, s, at, span);

        if (a && i < 4) {
          CHECK(!memcmp(a, b + at * 2, span * 2 * sizeof *a));
        }
        else if (a) {
          double loud = rms(a, 0, span) / rms(b, at, span);

          CHECK(loud > 0.8 && loud < 1.25);
        }

        CHECK(a);
        free(a);
      }

      // the plan after it, from where the song is: 2.03 seconds heard.
      const tempo_plan *q = &plans[(i + 1) % countof(plans)];
      double song = tempo_song_at(p, 2.03);
      size_t at = (size_t)llround(tempo_heard_at(q, song) * RATE);
      bool taken = false;

      tempo_ask(s, &plans[(i + 2) % countof(plans)]);
      tempo_ask(s, q);
      CHECK(tempo_busy(s));

      for (uint32_t k = 0; k < 20000 && !taken; k++) {
        taken = tempo_take(s);
        nanosleep(&(struct timespec){.tv_nsec = 100000}, nullptr);
      }

      CHECK(taken && !tempo_busy(s) && tempo_plan_same(tempo_heard(s), q));
      ciren_stop(c, v);
      free(made);
      free(b);
      ciren_sound_free(c, alone);
      made = render_at(pcm, frames, from, q, &heard);
      alone = ciren_sound_of(c, made, heard, 2);
      b = heard_all(c, alone, &whole);
      v = CIREN_PLAY(c, tempo_sound(s), .from = (double)at / RATE);
      span = RATE / 2;
      a = heard_fed(c, s, at, span);
      CHECK(a);

      if (a) {
        double loud = rms(a, 0, span) / rms(b, at, span);

        CHECK(loud > 0.8 && loud < 1.25);
      }

      free(a);

      // it is as long as the song once that is known, and ends there.
      CHECK(tempo_seconds(s) == (double)frames / from);
      CHECK(ciren_sound_frames(tempo_sound(s)) == whole);
      ciren_seek(c, v, (double)(whole - RATE / 10) / RATE);

      for (uint32_t k = 0; k < 20000 && ciren_playing(c, v); k++) {
        float out[2 * 256];

        ciren_render(c, out, 256);
        tempo_take(s);
        nanosleep(&(struct timespec){.tv_nsec = 100000}, nullptr);
      }

      CHECK(!ciren_playing(c, v));

      // one asked once it is over is taken all the same.
      taken = false;
      tempo_ask(s, p);

      for (uint32_t k = 0; k < 20000 && !taken; k++) {
        taken = tempo_take(s);
        nanosleep(&(struct timespec){.tv_nsec = 100000}, nullptr);
      }

      CHECK(taken && tempo_plan_same(tempo_heard(s), p));
      ciren_stop(c, v);
      free(made);
      free(b);
      ciren_sound_free(c, alone);
      tempo_free(s);
    }
  }

  free(pcm);
  ciren_close(c);
}

static void beats(void) {
  aoku_timing points[1] = {{.time = 1000,
                            .beat_length = 500,
                            .velocity = 1,
                            .meter = 4,
                            .uninherited = true}};
  aoku_beatmap b = {.timings = points,
                    .ntimings = 1,
                    .lead = {.time = -INFINITY, .beat_length = 500},
                    .slider_tick_rate = 2};
  nightcore n;
  uint32_t heard[40] = {};
  double when[40] = {};

  nightcore_start(&n);

  for (double t = -1000; t < 10000; t += 4) {
    uint32_t bits = nightcore_at(&n, &b, t, true);
    int64_t beat = (int64_t)floor((t - 1000) / 250);

    if (bits && beat >= 0 && beat < 40) {
      heard[beat] |= bits;
      when[beat] = t;
    }
  }

  // half beats, four bars a segment: a finish to each, kick, hat, clap,
  // hat.
  CHECK(heard[0] == (NIGHTCORE_FINISH | NIGHTCORE_KICK));
  CHECK(heard[1] == NIGHTCORE_HAT && heard[2] == NIGHTCORE_CLAP);
  CHECK(heard[3] == NIGHTCORE_HAT && heard[4] == NIGHTCORE_KICK);
  CHECK(heard[31] == NIGHTCORE_HAT);
  CHECK(heard[32] == (NIGHTCORE_FINISH | NIGHTCORE_KICK));
  CHECK(when[1] >= 1250 && when[1] < 1254);

  // no hats without an even tick rate, nor while the clock is stopped.
  b.slider_tick_rate = 1;
  nightcore_start(&n);

  uint32_t all = 0;

  for (double t = 1000; t < 3000; t += 4) {
    all |= nightcore_at(&n, &b, t, true);
  }

  CHECK(!(all & NIGHTCORE_HAT) && all & NIGHTCORE_CLAP);

  all = 0;

  for (double t = 3000; t < 5000; t += 4) {
    all |= nightcore_at(&n, &b, t, false);
  }

  CHECK(!all);

  // a first bar left out shifts the beats, and its finish is not played.
  points[0].omit_first_bar = true;
  nightcore_start(&n);

  uint32_t first = 0;

  for (double t = 1000; t < 1300; t += 4) {
    first |= nightcore_at(&n, &b, t, true);
  }

  CHECK(first == NIGHTCORE_KICK);
}

static double seconds_since(struct timespec from) {
  struct timespec now;

  clock_gettime(CLOCK_MONOTONIC, &now);
  return (double)(now.tv_sec - from.tv_sec) +
         (double)(now.tv_nsec - from.tv_nsec) / 1e9;
}

// how long a song of three minutes takes to make.
static void bench(void) {
  ciren *c = CIREN_OPEN(.offline = true, .sample_rate = RATE);
  size_t frames;
  int16_t *pcm = song_of(music, 180, &frames);
  aoku_mods m = {};
  tempo_plan p;

  struct {
    const char *name;
    double tempo, freq;
  } cases[] = {
    {"double time", 1.5, 1},      {"double time, pitch", 1, 1.5},
    {"half time", 0.75, 1},       {"nightcore", 1, 1.5},
    {"nightcore 1.20", 0.8, 1.5},
  };

  for (uint32_t i = 0; i < countof(cases); i++) {
    struct timespec began;
    size_t heard;

    tempo_plan_constant(&p, cases[i].tempo, cases[i].freq);
    clock_gettime(CLOCK_MONOTONIC, &began);
    free(render(pcm, frames, &p, &heard));
    printf("3 minutes, %s: %.0f ms\n", cases[i].name,
           seconds_since(began) * 1000);
  }

  m.on = AOKU_MOD_BIT(AOKU_MOD_WU);
  m.values[AOKU_MOD_WU][AOKU_WU_INITIAL] = 1;
  m.values[AOKU_MOD_WU][AOKU_WU_FINAL] = 1.5;

  for (int pitch = 1; pitch >= 0; pitch--) {
    struct timespec began;
    size_t heard;

    m.values[AOKU_MOD_WU][AOKU_WU_PITCH] = pitch;
    tempo_plan_mods(&p, &m, 5, 175, true);
    clock_gettime(CLOCK_MONOTONIC, &began);
    free(render(pcm, frames, &p, &heard));
    printf("3 minutes, wind up by its %s: %.0f ms\n",
           pitch ? "frequency" : "tempo", seconds_since(began) * 1000);
  }

  // the whole of it as a song is made: the sound at the rate too.
  struct timespec began;

  clock_gettime(CLOCK_MONOTONIC, &began);
  tempo_plan_constant(&p, 1.5, 1);

  tempo_song *s = tempo_song_of(c, pcm, frames, &p);

  printf("3 minutes, double time into a sound: %.0f ms\n",
         seconds_since(began) * 1000);
  tempo_free(s);
  ciren_close(c);
}

int main(void) {
  plans();
  lengths();
  sound();
  timings();
  songs();
  pieces();
  fed();
  beats();
  bench();

  if (failures) {
    printf("%d failed\n", failures);
  }

  return failures != 0;
}

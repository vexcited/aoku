#include "tempo.h"

#include <math.h>
#include <pthread.h>

#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#include <stdlib.h>
#include <string.h>

// lazer stretches its track with BASS_FX, set to segments of 30 ms
// overlapped by 4. they overlap by 8 here and fit on 15, for chords to
// hold.
static constexpr double SEQUENCE = 0.030;
static constexpr double OVERLAP = 0.008;
// how far a segment moves each way to go on from the one before it, and
// how much of what that one goes on with it is compared with.
static constexpr double SEEK = 0.0075;
static constexpr double COMPARE = 0.015;
// the first search compares sums of this many frames, and the best of
// what it finds are looked at closer.
static constexpr uint32_t COARSE = 4;
static constexpr uint32_t BEST = 3;
// an attack: a millisecond whose changes are ONSET_RISE times as loud as
// those of the ONSET_BEFORE before it, none within ONSET_GAP seconds of the
// last. its segment moves ONSET_SEEK each way at most to fit.
static constexpr float ONSET_RISE = 6;
static constexpr uint32_t ONSET_BEFORE = 10;
static constexpr float ONSET_FLOOR = 1e-6f;
static constexpr double ONSET_GAP = 0.03;
static constexpr double ONSET_SEEK = 0.001;

// the resampler: a sinc of so many zero crossings each side, in a Kaiser
// window, cut a little under what is heard so nothing folds back.
static constexpr uint32_t ZEROS = 16;
static constexpr double KAISER = 8.6;
static constexpr double CUTOFF = 0.98;
static constexpr uint32_t PHASES = 256;
// frames of silence before the song for the resampler to start in, more
// than half its widest sinc.
static constexpr uint32_t PAD = 256;

// lazer's ModTimeRamp: the final rate is reached three quarters of the way
// to the end, by hundredths.
static constexpr double FINAL_RATE_PROGRESS = 0.75;
static constexpr double HUNDREDTH = 0.01;

// frames made at once, and between two looks at whether to stop.
static constexpr size_t CHUNK = 16384;
// nanoseconds a sound no longer heard is kept, for the audio thread to let
// go of it before it is freed.
static constexpr uint64_t RETIRE = 100000000;

static constexpr float S16 = 1.0f / 32767;

/* ========================================================================== */
/* the plan.                                                                  */
/* ========================================================================== */

static double step_rate(const tempo_step *s) {
  return s->tempo * s->freq;
}

void tempo_plan_constant(tempo_plan *p, double tempo, double freq) {
  p->nsteps = 1;
  p->steps[0] = (tempo_step){.tempo = tempo, .freq = freq};
}

// one more step from `from` seconds into the song. one that starts before
// the song is the first.
static void add_step(tempo_plan *p, double from, double tempo, double freq) {
  tempo_step *last = &p->steps[p->nsteps - 1];

  if (from <= 0) {
    tempo_plan_constant(p, tempo, freq);
    return;
  }

  if (from <= last->from) {
    last->tempo = tempo;
    last->freq = freq;
    return;
  }

  if (p->nsteps < TEMPO_STEPS) {
    p->steps[p->nsteps++] = (tempo_step){
      .from = from,
      .at = last->at + (from - last->from) / step_rate(last),
      .tempo = tempo,
      .freq = freq,
    };
  }
}

static bool on(const aoku_mods *m, aoku_mod mod) {
  return m->on & AOKU_MOD_BIT(mod);
}

// a speed of a mod, `fallback` when it was never set.
static double speed(const aoku_mods *m, aoku_mod mod, uint8_t setting,
                    double fallback) {
  double v = m->values[mod][setting];

  return v > 0 ? v : fallback;
}

// lazer's RateAdjustModHelper: the speed is a tempo, or a frequency when
// the pitch goes with it.
static void adjust(tempo_plan *p, double from, double rate, bool pitch) {
  add_step(p, from, pitch ? 1 : rate, pitch ? rate : 1);
}

// lazer's ModTimeRamp, by its steps: the rate rounded to a hundredth as it
// goes from `initial` at the first object to `final`.
static void ramp(tempo_plan *p, double initial, double final, bool pitch,
                 double first, double last) {
  double span = fmax(0.001, FINAL_RATE_PROGRESS * (last - first));
  uint32_t n = (uint32_t)lround(fabs(final - initial) / HUNDREDTH);

  n = n < TEMPO_STEPS - 1 ? n : TEMPO_STEPS - 1;
  adjust(p, 0, initial, pitch);

  for (uint32_t k = 1; k <= n; k++) {
    double rate = initial + (final - initial) * k / n;

    // each rate holds from halfway after the one before it.
    adjust(p, first + span * (k - 0.5) / n, round(rate * 100) / 100, pitch);
  }
}

void tempo_plan_mods(tempo_plan *p, const aoku_mods *m, double first,
                     double last, bool ramps) {
  tempo_plan_constant(p, 1, 1);

  if (on(m, AOKU_MOD_DT)) {
    adjust(p, 0, speed(m, AOKU_MOD_DT, AOKU_DT_SPEED, 1.5),
           m->values[AOKU_MOD_DT][AOKU_DT_PITCH] != 0);
  }
  else if (on(m, AOKU_MOD_HT)) {
    adjust(p, 0, speed(m, AOKU_MOD_HT, AOKU_HT_SPEED, 0.75),
           m->values[AOKU_MOD_HT][AOKU_HT_PITCH] != 0);
  }
  // nightcore and daycore move the pitch as their default speed does, the
  // tempo makes the rest.
  else if (on(m, AOKU_MOD_NC)) {
    tempo_plan_constant(p, speed(m, AOKU_MOD_NC, AOKU_NC_SPEED, 1.5) / 1.5,
                        1.5);
  }
  else if (on(m, AOKU_MOD_DC)) {
    tempo_plan_constant(p, speed(m, AOKU_MOD_DC, AOKU_DC_SPEED, 0.75) / 0.75,
                        0.75);
  }
  // adaptive speed starts at its initial rate.
  else if (on(m, AOKU_MOD_AS)) {
    adjust(p, 0, speed(m, AOKU_MOD_AS, AOKU_AS_INITIAL, 1),
           m->values[AOKU_MOD_AS][AOKU_AS_PITCH] != 0);
  }
  else if (on(m, AOKU_MOD_WU) || on(m, AOKU_MOD_WD)) {
    bool up = on(m, AOKU_MOD_WU);
    aoku_mod mod = up ? AOKU_MOD_WU : AOKU_MOD_WD;
    double initial = speed(m, mod, AOKU_WU_INITIAL, 1);
    double final = speed(m, mod, AOKU_WU_FINAL, up ? 1.5 : 0.75);
    bool pitch = m->values[mod][AOKU_WU_PITCH] != 0;

    if (ramps) {
      ramp(p, initial, final, pitch, first, last);
    }
    else {
      adjust(p, 0, final, pitch);
    }
  }
}

bool tempo_plan_same(const tempo_plan *a, const tempo_plan *b) {
  if (a->nsteps != b->nsteps) {
    return false;
  }

  for (uint32_t i = 0; i < a->nsteps; i++) {
    const tempo_step *x = &a->steps[i];
    const tempo_step *y = &b->steps[i];

    if (x->from != y->from || x->tempo != y->tempo || x->freq != y->freq) {
      return false;
    }
  }

  return true;
}

bool tempo_plan_still(const tempo_plan *p) {
  for (uint32_t i = 0; i < p->nsteps; i++) {
    if (p->steps[i].tempo != 1 || p->steps[i].freq != 1) {
      return false;
    }
  }

  return true;
}

// the step in effect `x` seconds into the song, or into what is heard.
static const tempo_step *step_at(const tempo_plan *p, double x, bool heard) {
  uint32_t lo = 0;
  uint32_t hi = p->nsteps;

  while (hi - lo > 1) {
    uint32_t mid = (lo + hi) / 2;
    double key = heard ? p->steps[mid].at : p->steps[mid].from;

    if (key <= x) {
      lo = mid;
    }
    else {
      hi = mid;
    }
  }

  return &p->steps[lo];
}

double tempo_rate(const tempo_plan *p, double song) {
  return step_rate(step_at(p, song, false));
}

double tempo_song_at(const tempo_plan *p, double heard) {
  const tempo_step *s = step_at(p, heard, true);

  return s->from + (heard - s->at) * step_rate(s);
}

double tempo_heard_at(const tempo_plan *p, double song) {
  const tempo_step *s = step_at(p, song, false);

  return s->at + (song - s->from) / step_rate(s);
}

/* ========================================================================== */
/* the warps a render goes through, in frames: the tempo makes frames of the  */
/* song, the frequency reads those faster or slower.                          */
/* ========================================================================== */

// a line in pieces: from x[i] on, it is at y[i] and goes up by slope[i].
typedef struct {
  double x[TEMPO_STEPS], y[TEMPO_STEPS], slope[TEMPO_STEPS];
  uint32_t n;
} warp;

static uint32_t piece_at(const double *keys, uint32_t n, double key) {
  uint32_t lo = 0;
  uint32_t hi = n;

  while (hi - lo > 1) {
    uint32_t mid = (lo + hi) / 2;

    if (keys[mid] <= key) {
      lo = mid;
    }
    else {
      hi = mid;
    }
  }

  return lo;
}

static double warp_at(const warp *w, double x) {
  uint32_t i = piece_at(w->x, w->n, x);

  return w->y[i] + (x - w->x[i]) * w->slope[i];
}

static double warp_back(const warp *w, double y) {
  uint32_t i = piece_at(w->y, w->n, y);

  return w->x[i] + (y - w->y[i]) / w->slope[i];
}

static bool warp_flat(const warp *w) {
  for (uint32_t i = 0; i < w->n; i++) {
    if (w->slope[i] != 1) {
      return false;
    }
  }

  return true;
}

// `made` takes a frame made by the tempo to the frame of the song it is
// of, both at `rate`, and `heard` a frame heard at `to` to the frame made
// it is of.
static void warps_of(const tempo_plan *p, uint32_t rate, uint32_t to,
                     warp *made, warp *heard) {
  double u = 0;
  double h = 0;
  double scale = (double)rate / to;

  for (uint32_t i = 0; i < p->nsteps; i++) {
    const tempo_step *s = &p->steps[i];

    if (i) {
      const tempo_step *b = &p->steps[i - 1];
      double gone = (s->from - b->from) * rate / b->tempo;

      u += gone;
      h += gone / b->freq / scale;
    }

    made->x[i] = u;
    made->y[i] = s->from * rate;
    made->slope[i] = s->tempo;
    heard->x[i] = h;
    heard->y[i] = u;
    heard->slope[i] = s->freq * scale;
  }

  made->n = heard->n = p->nsteps;
}

/* ========================================================================== */
/* the song as floats, silence around it.                                     */
/* ========================================================================== */

// `frames` frames of the song, the first of them its frame `base`, of the
// `end` it has as far as it is known. one with a `read` keeps what is
// around where it was last asked, in `kept`, and reads on as it is.
typedef struct {
  const int16_t *pcm;
  int64_t frames;
  int64_t base;
  int64_t end;
  int16_t *kept;
  size_t room;
  size_t (*read)(void *ctx, int64_t at, int16_t *pcm, size_t frames);
  void *ctx;
} source;

// frames a song read as it goes keeps at most, those of them behind what
// is asked, and how many it reads at once.
static constexpr size_t SOURCE_ROOM = 65536;
static constexpr int64_t SOURCE_BACK = 16384;
static constexpr size_t SOURCE_READ = 8192;

// frames `from` to `from + count` of a song read as it goes are at hand,
// those it has.
static void hold(source *s, int64_t from, uint32_t count) {
  if (!s->read) {
    return;
  }

  int64_t lo = from > 0 ? from : 0;
  int64_t hi = from + count < s->end ? from + count : s->end;

  if (hi <= lo || (lo >= s->base && hi <= s->base + s->frames)) {
    return;
  }

  // elsewhere: it is read from a little before there on.
  if (lo < s->base || lo > s->base + s->frames) {
    s->base = lo > SOURCE_BACK / 4 ? lo - SOURCE_BACK / 4 : 0;
    s->frames = 0;
  }

  if (hi - s->base > (int64_t)s->room) {
    int64_t drop = lo - SOURCE_BACK - s->base;

    drop = drop < s->frames ? drop : s->frames;

    if (drop > 0) {
      memmove(s->kept, s->kept + drop * 2,
              (size_t)(s->frames - drop) * 2 * sizeof *s->kept);
      s->base += drop;
      s->frames -= drop;
    }
  }

  while (s->base + s->frames < hi) {
    int64_t at = s->base + s->frames;
    size_t want =
      (size_t)(hi - at) > SOURCE_READ ? (size_t)(hi - at) : SOURCE_READ;
    size_t room = s->room - (size_t)s->frames;

    want = want < room ? want : room;
    want = want < (size_t)(s->end - at) ? want : (size_t)(s->end - at);

    size_t got = want ? s->read(s->ctx, at, s->kept + s->frames * 2, want) : 0;

    s->frames += (int64_t)got;

    // it ends there.
    if (got < want) {
      s->end = s->base + s->frames;
    }

    if (got < want || !want) {
      break;
    }
  }
}

// where of `count` frames from `from` the song is.
static void inside(const source *s, int64_t from, uint32_t count, int64_t *lo,
                   int64_t *hi) {
  *lo = from < 0 ? -from : 0;
  *lo = *lo < count ? *lo : count;
  *hi = s->frames - from;
  *hi = *hi < count ? *hi : count;
  *hi = *hi > *lo ? *hi : *lo;
}

static void read_stereo(source *s, int64_t from, uint32_t count,
                        float *restrict out) {
  int64_t lo, hi;

  hold(s, from, count);
  from -= s->base;
  inside(s, from, count, &lo, &hi);
  memset(out, 0, (size_t)lo * 2 * sizeof *out);

  for (int64_t i = lo * 2; i < hi * 2; i++) {
    out[i] = s->pcm[from * 2 + i] * S16;
  }

  memset(out + hi * 2, 0, (size_t)(count - hi) * 2 * sizeof *out);
}

// both sides as one.
static void read_mono(source *s, int64_t from, uint32_t count,
                      float *restrict out) {
  int64_t lo, hi;

  hold(s, from, count);
  from -= s->base;
  inside(s, from, count, &lo, &hi);
  memset(out, 0, (size_t)lo * sizeof *out);

  for (int64_t i = lo; i < hi; i++) {
    const int16_t *in = s->pcm + (from + i) * 2;

    out[i] = (float)(in[0] + in[1]) * (S16 * 0.5f);
  }

  memset(out + hi, 0, (size_t)(count - hi) * sizeof *out);
}

// in lanes, for the compiler to make vectors of.
static float dot(const float *restrict a, const float *restrict b, uint32_t n) {
  float lanes[8] = {};
  float sum = 0;
  uint32_t i = 0;

  for (; i + 8 <= n; i += 8) {
    for (uint32_t k = 0; k < 8; k++) {
      lanes[k] += a[i + k] * b[i + k];
    }
  }

  for (; i < n; i++) {
    sum += a[i] * b[i];
  }

  for (uint32_t k = 0; k < 8; k++) {
    sum += lanes[k];
  }

  return sum;
}

/* ========================================================================== */
/* the tempo, as SoundTouch has it in BASS_FX: segments of the song taken     */
/* where the warp has them, each moved a little to fit the one before it and  */
/* crossfaded with it. an attack is put where it belongs instead, never left  */
/* out nor heard twice.                                                       */
/* ========================================================================== */

typedef struct {
  source src;
  const warp *warp;
  // frames made in all, and given so far. a tempo of 1 throughout is the
  // song as it is.
  int64_t total, given;
  bool copy;
  uint32_t hop, overlap, seek, compare, close;
  // frames made before the next segment, and where the last one goes on in
  // the song.
  int64_t made, follow;
  bool started;
  // the attacks of the song, and the first not heard yet. they are looked
  // for as the song goes: `scanned` milliseconds of it, what is kept of the
  // ten before, and the last one struck.
  int64_t *onsets;
  uint32_t nonsets, next, room;
  // those before `floor` are before what is made first, and not kept.
  int64_t scanned, struck, floor;
  uint32_t ms, gap;
  float energies[ONSET_BEFORE + 1];
  float last;
  // the last segment, `taken` of its `hop` frames given.
  float *segment, *tail;
  uint32_t taken;
  float *fade, *weight;
  float *ref, *region, *energy;
  float *ref4, *region4, *energy4;
  float *block;
} stretch;

// one more attack, at `first`. false out of memory.
static bool add_onset(stretch *st, int64_t first) {
  if (st->nonsets == st->room) {
    uint32_t room = st->room ? st->room * 2 : 256;
    int64_t *grown = realloc(st->onsets, room * sizeof *grown);

    if (!grown) {
      return false;
    }

    st->onsets = grown;
    st->room = room;
  }

  st->onsets[st->nonsets++] = first;
  return true;
}

// where the song is struck: a millisecond whose changes are many times
// louder than those of the ten before it, the highs of a drum over what
// holds. none closer than ONSET_GAP to the last. those before frame `to`
// are all found once it returns, out of memory aside.
static void find_onsets(stretch *st, int64_t to) {
  source *s = &st->src;
  uint32_t block = st->ms;
  int64_t blocks = s->end / block;
  // what is found of a millisecond starts a millisecond before it at most.
  int64_t until = to / block + 2;

  until = until < blocks ? until : blocks;

  for (; st->scanned < until; st->scanned++) {
    int64_t b = st->scanned;

    hold(s, b ? (b - 1) * block : 0, 2 * block);

    // a song read as it goes was found to end before it.
    if ((b + 1) * block > s->base + s->frames) {
      break;
    }

    const int16_t *in = s->pcm + (b * block - s->base) * 2;
    float energy = 0;
    float peak = 0;

    for (uint32_t i = 0; i < block; i++) {
      float x = (float)(in[i * 2] + in[i * 2 + 1]) * (S16 * 0.5f);

      energy += (x - st->last) * (x - st->last);
      peak = fmaxf(peak, fabsf(x));
      st->last = x;
    }

    // the ones before the last, as the rise may start in it.
    float before = 0;
    int64_t at = b * block;

    for (uint32_t k = 1; k <= ONSET_BEFORE; k++) {
      before += st->energies[k] / ONSET_BEFORE;
    }

    // before the song is silence, it may start struck.
    if (energy > ONSET_RISE * before + ONSET_FLOOR &&
        at - st->struck >= st->gap) {
      // it starts where it first gets a quarter as loud.
      int64_t first = b ? at - block : 0;
      const int16_t *from = s->pcm + (first - s->base) * 2;

      while (first < at + block &&
             fabsf((float)(from[0] + from[1]) * (S16 * 0.5f)) < peak / 4) {
        from += 2;
        first++;
      }

      st->struck = at;

      // one before what is made first is only known of.
      if (first >= st->floor && !add_onset(st, first)) {
        st->scanned = blocks;
        return;
      }
    }

    memmove(st->energies + 1, st->energies,
            ONSET_BEFORE * sizeof *st->energies);
    st->energies[0] = energy;
  }
}

static bool stretch_init(stretch *st, const int16_t *pcm, size_t frames,
                         uint32_t rate, const warp *w, int64_t total) {
  uint32_t sequence = (uint32_t)lround(SEQUENCE * rate);

  *st = (stretch){
    .src = {.pcm = pcm, .frames = (int64_t)frames, .end = (int64_t)frames},
    .warp = w,
    .total = total,
    .copy = warp_flat(w),
    .overlap = (uint32_t)lround(OVERLAP * rate),
    .seek = COARSE * (uint32_t)ceil(SEEK * rate / COARSE),
    .compare = COARSE * (uint32_t)ceil(COMPARE * rate / COARSE),
    .close = (uint32_t)lround(ONSET_SEEK * rate),
    .struck = INT64_MIN / 2,
    .ms = rate / 1000,
    .gap = (uint32_t)(ONSET_GAP * rate),
  };
  st->hop = sequence - st->overlap;
  st->taken = st->hop;

  if (st->copy) {
    return true;
  }

  uint32_t span = 2 * st->seek + st->compare;
  size_t floats = (size_t)st->hop * 2 + st->overlap * 2 + st->overlap +
                  st->compare * 2 + span * 2 + 1 +
                  (st->compare + span) / COARSE + span / COARSE + 1;

  st->block = malloc(floats * sizeof *st->block);

  if (!st->block) {
    return false;
  }

  float *at = st->block;

  st->segment = at, at += st->hop * 2;
  st->tail = at, at += st->overlap * 2;
  st->fade = at, at += st->overlap;
  st->weight = at, at += st->compare;
  st->ref = at, at += st->compare;
  st->region = at, at += span;
  st->energy = at, at += span + 1;
  st->ref4 = at, at += st->compare / COARSE;
  st->region4 = at, at += span / COARSE;
  st->energy4 = at;

  // equal gain, the two being alike once fitted.
  for (uint32_t i = 0; i < st->overlap; i++) {
    float x = ((float)i + 0.5f) / (float)st->overlap;

    st->fade[i] = sinf(x * (float)M_PI_2) * sinf(x * (float)M_PI_2);
  }

  // SoundTouch weighs the middle of what it compares the most.
  for (uint32_t i = 0; i < st->compare; i++) {
    float x = ((float)i + 0.5f) / (float)st->compare;

    st->weight[i] = x * (1 - x);
  }

  return true;
}

// starts it over at frame `from` made, as if nothing was made before it.
static void stretch_from(stretch *st, int64_t from) {
  int64_t first = (int64_t)floor(warp_at(st->warp, (double)from));
  // the attacks are looked for from before it, far enough to know of the
  // last one struck.
  int64_t lead = st->gap + (int64_t)(ONSET_BEFORE + 2) * st->ms;

  st->given = st->made = from;
  st->started = false;
  st->taken = st->hop;
  st->nonsets = st->next = 0;
  st->struck = INT64_MIN / 2;
  st->last = 0;
  st->floor = first > 0 ? first : 0;
  st->scanned = st->floor > lead ? (st->floor - lead) / st->ms : 0;
  memset(st->energies, 0, sizeof st->energies);
}

// sums of squares from the start, for the energy of any stretch of `in`.
static void prefix(const float *in, uint32_t n, float *out) {
  out[0] = 0;

  for (uint32_t i = 0; i < n; i++) {
    out[i + 1] = out[i] + in[i] * in[i];
  }
}

// how well a candidate `moved` frames from where it belongs fits. SoundTouch
// likes the ones nearer where they belong a little better.
static float fit(float corr, float energy, int64_t moved, uint32_t seek) {
  float x = fminf(fabsf((float)moved / (float)seek), 1);

  return (corr / sqrtf(fmaxf(energy, 0) + 1e-9f) + 0.1f) * (1 - 0.25f * x * x);
}

// how far from `centre`, from `lo` to `hi`, the segment is moved to go on
// best from the last.
static int64_t best_offset(stretch *st, int64_t centre, int64_t lo,
                           int64_t hi) {
  uint32_t seek = st->seek;
  uint32_t compare = st->compare;
  uint32_t span = (uint32_t)(hi - lo) + compare;
  uint32_t compare4 = compare / COARSE;
  uint32_t span4 = span / COARSE;
  uint32_t moves4 = (uint32_t)(hi - lo) / COARSE + 1;

  if (hi <= lo) {
    return lo;
  }

  read_mono(&st->src, st->follow, compare, st->ref);
  read_mono(&st->src, centre + lo, span, st->region);

  for (uint32_t i = 0; i < compare; i++) {
    st->ref[i] *= st->weight[i];
  }

  float norm = sqrtf(dot(st->ref, st->ref, compare));

  // nothing to fit to.
  if (norm < 1e-6f) {
    return lo > 0 ? lo : hi < 0 ? hi : 0;
  }

  for (uint32_t i = 0; i < compare; i++) {
    st->ref[i] /= norm;
  }

  for (uint32_t i = 0; i < compare4; i++) {
    float sum = 0;

    for (uint32_t k = 0; k < COARSE; k++) {
      sum += st->ref[i * COARSE + k];
    }

    st->ref4[i] = sum;
  }

  for (uint32_t i = 0; i < span4; i++) {
    float sum = 0;

    for (uint32_t k = 0; k < COARSE; k++) {
      sum += st->region[i * COARSE + k];
    }

    st->region4[i] = sum;
  }

  float norm4 = sqrtf(dot(st->ref4, st->ref4, compare4)) + 1e-9f;

  prefix(st->region, span, st->energy);
  prefix(st->region4, span4, st->energy4);

  uint32_t best[BEST] = {};
  float scores[BEST];

  for (uint32_t k = 0; k < BEST; k++) {
    scores[k] = -INFINITY;
  }

  for (uint32_t j = 0; j < moves4; j++) {
    float corr = dot(st->ref4, st->region4 + j, compare4) / norm4;
    float score = fit(corr, st->energy4[j + compare4] - st->energy4[j],
                      lo + (int64_t)(j * COARSE), seek);
    uint32_t k = BEST;

    while (k > 0 && score > scores[k - 1]) {
      k--;
    }

    if (k < BEST) {
      memmove(best + k + 1, best + k, (BEST - 1 - k) * sizeof *best);
      memmove(scores + k + 1, scores + k, (BEST - 1 - k) * sizeof *scores);
      best[k] = j;
      scores[k] = score;
    }
  }

  int64_t chosen = 0;
  float top = -INFINITY;

  for (uint32_t k = 0; k < BEST && k < moves4; k++) {
    int64_t coarse = (int64_t)(best[k] * COARSE);

    for (int64_t d = coarse - COARSE + 1; d < coarse + COARSE; d++) {
      if (d < 0 || d > hi - lo) {
        continue;
      }

      float score = fit(dot(st->ref, st->region + d, compare),
                        st->energy[d + compare] - st->energy[d], lo + d, seek);

      if (score > top) {
        top = score;
        chosen = d;
      }
    }
  }

  return lo + chosen;
}

static void stretch_segment(stretch *st) {
  uint32_t hop = st->hop;
  uint32_t fade = st->started ? st->overlap : 0;
  // a segment plays at the speed of the song: it is taken for its middle to
  // be where the warp has it.
  double middle = warp_at(st->warp, (double)st->made + hop * 0.5);
  int64_t centre = (int64_t)llround(middle - hop * 0.5);
  int64_t lo = -(int64_t)st->seek;
  int64_t hi = st->seek;
  // the attacks that may matter here: up to the end of what fades out after
  // it, and of where the warp has it end.
  double reach = fmax((double)(centre + hi + hop + st->overlap),
                      warp_at(st->warp, (double)st->made + hop));

  find_onsets(st, (int64_t)ceil(reach) + 1);

  while (st->next < st->nonsets && st->started &&
         st->onsets[st->next] < st->follow) {
    st->next++;
  }

  if (st->next < st->nonsets) {
    int64_t onset = st->onsets[st->next];
    double due = warp_back(st->warp, (double)onset) - (double)st->made;

    // it belongs in this segment: it is put there, the crossfade ending
    // before it.
    if (due < hop) {
      int64_t placed = (int64_t)llround(fmin(fmax(due, 0), hop - 1));

      centre = onset - placed;
      fade = placed < fade ? (uint32_t)placed : fade;
      lo = -(int64_t)st->close;
      lo = lo > placed + 1 - hop ? lo : placed + 1 - hop;
      hi = placed - fade;
      hi = hi < st->close ? hi : st->close;
    }
    // it belongs further: this segment and what fades out after it end
    // before it.
    else if (centre + hi + hop + st->overlap > onset) {
      hi = onset - hop - st->overlap - centre;
      lo = lo < hi ? lo : hi;
    }
  }

  int64_t at = centre + (st->started ? best_offset(st, centre, lo, hi) : 0);

  read_stereo(&st->src, at, hop, st->segment);

  if (fade) {
    read_stereo(&st->src, st->follow, fade, st->tail);

    for (uint32_t i = 0; i < fade * 2; i++) {
      float in = st->fade[i / 2 * st->overlap / fade];

      st->segment[i] = st->tail[i] + (st->segment[i] - st->tail[i]) * in;
    }
  }

  st->follow = at + hop;
  st->started = true;
  st->made += hop;
  st->taken = 0;
}

// the next `want` frames made, fewer at the end.
static size_t stretch_pull(stretch *st, float *out, size_t want) {
  size_t left = (size_t)(st->total - st->given);
  size_t done = 0;

  want = want < left ? want : left;

  if (st->copy) {
    read_stereo(&st->src, st->given, (uint32_t)want, out);
    st->given += (int64_t)want;
    return want;
  }

  while (done < want) {
    if (st->taken == st->hop) {
      stretch_segment(st);
    }

    size_t n = st->hop - st->taken;

    n = n < want - done ? n : want - done;
    memcpy(out + done * 2, st->segment + st->taken * 2, n * 2 * sizeof *out);
    st->taken += (uint32_t)n;
    done += n;
  }

  st->given += (int64_t)done;
  return done;
}

/* ========================================================================== */
/* the frequency: what the tempo made, read faster or slower through a        */
/* windowed sinc, cut under what is heard when read faster.                   */
/* ========================================================================== */

typedef struct {
  stretch *in;
  const warp *warp;
  uint32_t piece;
  // the frames made from `base` on, `len` of them.
  float *buf;
  int64_t base;
  size_t len, room;
  // what the sinc is cut at, its taps, and the taps of each phase.
  double cutoff;
  uint32_t half, taps;
  float *table;
} resample;

static double bessel0(double x) {
  double sum = 1;
  double term = 1;

  for (uint32_t k = 1; k < 32; k++) {
    term *= x / (2 * k) * (x / (2 * k));
    sum += term;
  }

  return sum;
}

static bool kernel(resample *r, double cutoff) {
  uint32_t half = (uint32_t)ceil(ZEROS / cutoff);

  half = half + (half & 1);
  half = half < PAD - 1 ? half : PAD - 2;

  uint32_t taps = half * 2;
  float *table = malloc((size_t)(PHASES + 1) * taps * sizeof *table);

  if (!table) {
    return false;
  }

  double unit = bessel0(KAISER);

  for (uint32_t p = 0; p <= PHASES; p++) {
    float *row = table + (size_t)p * taps;
    double sum = 0;

    for (uint32_t k = 0; k < taps; k++) {
      double x = (double)k - (half - 1) - (double)p / PHASES;
      double t = x / half;
      double window =
        fabs(t) < 1 ? bessel0(KAISER * sqrt(1 - t * t)) / unit : 0;
      double sinc = x == 0 ? 1 : sin(M_PI * cutoff * x) / (M_PI * cutoff * x);

      row[k] = (float)(sinc * window);
      sum += row[k];
    }

    for (uint32_t k = 0; k < taps; k++) {
      row[k] = (float)(row[k] / sum);
    }
  }

  free(r->table);
  r->table = table;
  r->cutoff = cutoff;
  r->half = half;
  r->taps = taps;
  return true;
}

// a frame of both sides through the taps of a phase, `a` of the way to
// those of the next, over `taps` frames of `x`.
static void sinc(const float *restrict k0, const float *restrict k1, float a,
                 const float *restrict x, uint32_t taps, float *restrict out) {
#if defined(__ARM_NEON)
  float32x4_t by = vdupq_n_f32(a);
  float32x4_t left = vdupq_n_f32(0);
  float32x4_t right = vdupq_n_f32(0);

  for (uint32_t k = 0; k < taps; k += 4) {
    float32x4_t w0 = vld1q_f32(k0 + k);
    float32x4_t weight = vfmaq_f32(w0, by, vsubq_f32(vld1q_f32(k1 + k), w0));
    float32x4x2_t sides = vld2q_f32(x + k * 2);

    left = vfmaq_f32(left, sides.val[0], weight);
    right = vfmaq_f32(right, sides.val[1], weight);
  }

  out[0] = vaddvq_f32(left);
  out[1] = vaddvq_f32(right);
#else
  float left[4] = {};
  float right[4] = {};

  for (uint32_t k = 0; k < taps; k += 4) {
    for (uint32_t q = 0; q < 4; q++) {
      float weight = k0[k + q] + a * (k1[k + q] - k0[k + q]);

      left[q] += x[(k + q) * 2] * weight;
      right[q] += x[(k + q) * 2 + 1] * weight;
    }
  }

  out[0] = left[0] + left[1] + left[2] + left[3];
  out[1] = right[0] + right[1] + right[2] + right[3];
#endif
}

static bool resample_init(resample *r, stretch *in, const warp *w) {
  *r = (resample){
    .in = in,
    .warp = w,
    .base = -(int64_t)PAD,
    .len = PAD,
    .room = PAD + CHUNK * 2,
  };
  r->buf = calloc(r->room * 2, sizeof *r->buf);
  return r->buf != nullptr;
}

// starts it over where frame `from` heard is, and the tempo before it.
static void resample_from(resample *r, int64_t from) {
  const warp *w = r->warp;
  int64_t first = (int64_t)floor(warp_at(w, (double)from)) - (int64_t)PAD;

  r->piece = piece_at(w->x, w->n, (double)from);
  r->base = first;
  // before the song is silence.
  r->len = first < 0 ? (size_t)-first : 0;
  memset(r->buf, 0, r->len * 2 * sizeof *r->buf);
  stretch_from(r->in, first > 0 ? first : 0);
}

// the frames made from `first` to `end` at hand.
static bool reach(resample *r, int64_t first, int64_t end) {
  // what is behind is dropped once it is half of what is kept.
  if (first - r->base > (int64_t)r->room / 2) {
    size_t drop = (size_t)(first - r->base);

    drop = drop < r->len ? drop : r->len;
    memmove(r->buf, r->buf + drop * 2, (r->len - drop) * 2 * sizeof *r->buf);
    r->base += (int64_t)drop;
    r->len -= drop;
  }

  while (r->base + (int64_t)r->len < end) {
    if (r->len + CHUNK > r->room) {
      size_t room = r->room * 2;
      float *grown = realloc(r->buf, room * 2 * sizeof *grown);

      if (!grown) {
        return false;
      }

      r->buf = grown;
      r->room = room;
    }

    float *out = r->buf + r->len * 2;
    size_t got = stretch_pull(r->in, out, CHUNK);

    // silence past the end.
    memset(out + got * 2, 0, (CHUNK - got) * 2 * sizeof *out);
    r->len += CHUNK;
  }

  return true;
}

static bool resample_pull(resample *r, float *out, int64_t from, size_t count) {
  const warp *w = r->warp;

  for (size_t j = 0; j < count; j++) {
    double h = (double)(from + (int64_t)j);

    while (r->piece + 1 < w->n && w->x[r->piece + 1] <= h) {
      r->piece++;
    }

    double freq = w->slope[r->piece];
    double cutoff = CUTOFF * fmin(1, 1 / freq);

    if (cutoff != r->cutoff && !kernel(r, cutoff)) {
      return false;
    }

    double u = w->y[r->piece] + (h - w->x[r->piece]) * freq;
    double whole = floor(u);
    int64_t first = (int64_t)whole - (r->half - 1);

    if (!reach(r, first, first + r->taps)) {
      return false;
    }

    double phase = (u - whole) * PHASES;
    uint32_t p = (uint32_t)phase;

    p = p < PHASES ? p : PHASES - 1;

    const float *k0 = r->table + (size_t)p * r->taps;

    sinc(k0, k0 + r->taps, (float)(phase - p), r->buf + (first - r->base) * 2,
         r->taps, out + j * 2);
  }

  return true;
}

// the frames heard of `frames` of the song through `made` and `hear`.
static size_t heard_of(const warp *made, const warp *hear, size_t frames) {
  double made_end = warp_back(made, (double)frames);

  return (size_t)fmax(0, ceil(warp_back(hear, made_end)));
}

// what is heard is given a chunk at a time, from the first frame on.
typedef bool (*chunk_made)(void *ctx, size_t at, const float *out,
                           size_t frames);
// until the song is read up to frame `to`: how long it is known to be.
typedef size_t (*song_read_to)(void *ctx, int64_t to);

// `total` frames of what `made` and `hear` make of `pcm` at `rate`, given
// to `give`. a song still read is waited for with `wait`, when there is
// one. false once `cancel` is set, or out of memory.
static bool render(const int16_t *pcm, size_t frames, uint32_t rate,
                   const warp *made, const warp *hear, size_t total,
                   const _Atomic(bool) *cancel, chunk_made give,
                   song_read_to wait, void *ctx) {
  double made_end = warp_back(made, (double)frames);
  float *out = malloc(CHUNK * 2 * sizeof *out);
  stretch st = {};
  resample rs = {};
  bool resampled = !warp_flat(hear);
  bool ok = out && stretch_init(&st, pcm, frames, rate, made,
                                (int64_t)fmax(0, ceil(made_end)));

  ok = ok && (!resampled || resample_init(&rs, &st, hear));

  for (size_t done = 0; ok && done < total;) {
    size_t n = total - done < CHUNK ? total - done : CHUNK;

    if (cancel && atomic_load_explicit(cancel, memory_order_relaxed)) {
      ok = false;
      break;
    }

    // what is made next reads the song this far at most: a chunk the sinc
    // pulls ahead, a segment, its seek and what it fits to, the attacks.
    if (wait) {
      double end = resampled ? warp_at(hear, (double)(done + n)) + PAD + CHUNK
                             : (double)(done + n);
      double to = warp_at(made, end + st.hop) +
                  2 * (st.seek + st.hop + st.overlap + st.compare) + 4 * st.ms +
                  PAD;

      st.src.frames = st.src.end = (int64_t)wait(ctx, (int64_t)ceil(to));
    }

    if (resampled) {
      ok = resample_pull(&rs, out, (int64_t)done, n);
    }
    else {
      size_t got = stretch_pull(&st, out, n);

      memset(out + got * 2, 0, (n - got) * 2 * sizeof *out);
    }

    ok = ok && give(ctx, done, out, n);
    done += n;
  }

  free(out);
  free(st.block);
  free(st.onsets);
  free(rs.buf);
  free(rs.table);
  return ok;
}

static bool keep_chunk(void *ctx, size_t at, const float *out, size_t n) {
  memcpy((float *)ctx + at * 2, out, n * 2 * sizeof *out);
  return true;
}

float *tempo_render(const int16_t *pcm, size_t frames, uint32_t rate,
                    uint32_t to, const tempo_plan *p, size_t *heard,
                    const _Atomic(bool) *cancel) {
  warp made, hear;

  warps_of(p, rate, to, &made, &hear);

  size_t total = heard_of(&made, &hear, frames);
  float *out = malloc((total ? total : 1) * 2 * sizeof *out);

  if (!out || !render(pcm, frames, rate, &made, &hear, total, cancel,
                      keep_chunk, nullptr, out)) {
    free(out);
    return nullptr;
  }

  *heard = total;
  return out;
}

/* ========================================================================== */
/* a part of what is heard alone, when the tempo is 1 throughout: each frame  */
/* is the sinc around where it falls in the song, the same as made in turn.   */
/* ========================================================================== */

// where in the song frame `h` heard is, and the piece of `w` it is in.
static double falls(const warp *w, double h, uint32_t *piece) {
  *piece = piece_at(w->x, w->n, h);
  return w->y[*piece] + (h - w->x[*piece]) * w->slope[*piece];
}

// the first frame heard at or after frame `at` of the song.
static int64_t heard_from(const warp *w, int64_t at) {
  uint32_t piece;
  int64_t h = (int64_t)floor(warp_back(w, (double)at));

  h = h > 0 ? h : 0;

  while (falls(w, (double)h, &piece) < (double)at) {
    h++;
  }

  while (h > 0 && falls(w, (double)(h - 1), &piece) >= (double)at) {
    h--;
  }

  return h;
}

// frames `first` to `first + count` heard of `src` through `hear`, as
// resample_pull makes them. false out of memory.
static bool resample_part(source *src, const warp *hear, int64_t first,
                          size_t count, float *out) {
  resample k = {};
  float x[PAD * 4];
  bool ok = true;

  for (size_t j = 0; ok && j < count; j++) {
    uint32_t piece;
    double h = (double)(first + (int64_t)j);
    double u = falls(hear, h, &piece);
    double freq = hear->slope[piece];
    double cutoff = CUTOFF * fmin(1, 1 / freq);

    if (cutoff != k.cutoff && !kernel(&k, cutoff)) {
      ok = false;
      break;
    }

    double whole = floor(u);
    int64_t from = (int64_t)whole - (k.half - 1);
    double phase = (u - whole) * PHASES;
    uint32_t p = (uint32_t)phase;

    p = p < PHASES ? p : PHASES - 1;
    read_stereo(src, from, k.taps, x);

    const float *k0 = k.table + (size_t)p * k.taps;

    sinc(k0, k0 + k.taps, (float)(phase - p), x, k.taps, out + j * 2);
  }

  free(k.table);
  return ok;
}

/* ========================================================================== */
/* a song.                                                                    */
/* ========================================================================== */

typedef struct run run;

struct tempo_song {
  ciren *audio;
  // the song at `rate`, `frames` of it: as many as it tells while it is
  // read.
  int16_t *pcm;
  size_t frames;
  uint32_t rate;
  ciren_sound *sound;
  tempo_plan plan;
  // the sound read by pieces when its plan leaves the song as it is: the
  // only copy of the song then, `pcm` being its frames at the rate of the
  // device once all is read, and the sound of that plan whenever it is
  // asked again. `own` is the rate the song was read at.
  ciren_sound *base;
  uint32_t own;
  // read by `from` still, as long as it `told`. the sound of the plan is
  // made of the pieces as they come when its tempo is 1 throughout, on
  // `streamer` from the start on otherwise, as far as the song is read in
  // order: how many frames of each block of it are, and how many blocks
  // from the start are whole.
  tempo_source from;
  bool reading, by_pieces;
  size_t told;
  warp to_song, to_heard;
  _Atomic(uint32_t) *filled;
  size_t whole;
  _Atomic(size_t) read;
  _Atomic(bool) read_all;
  pthread_t streamer;
  bool streams;
  _Atomic(bool) stop_streaming;
  // the sound heard before, freed once the audio thread let go of it.
  ciren_sound *retired;
  uint64_t retired_at;
  // the render going on, of `job`, and what was asked while it went. one
  // of the plan of `base` is that sound, which no thread makes.
  pthread_t worker;
  bool working, pending, unmade;
  tempo_plan job, next;
  _Atomic(bool) cancel, finished;
  ciren_sound *made;
  // heard as it is read, when `feeding`: what makes the sound heard, what
  // makes the one asked until it is taken, and those to free once the
  // audio thread let go of them. `feeder` makes them, the three and what
  // tells it to stop or to look again being under `lock`.
  bool feeding, stop, woken;
  run *fed, *asked, *gone;
  pthread_mutex_t lock;
  pthread_cond_t wake;
  pthread_t feeder;
  // how long the song is as far as it is known, and whether it was looked
  // for.
  _Atomic(int64_t) end;
  _Atomic(bool) found;
};

static_assert(TEMPO_MARGIN >= PAD);

// the song is known read in order a block of so many frames at a time.
static constexpr size_t SONG_BLOCK = 4096;

// as ciren_sound_of has floats.
static void to_s16(const float *in, int16_t *out, size_t frames) {
  for (size_t i = 0; i < frames * 2; i++) {
    float f = in[i] * 32767.0f;

    f = f > 32767.0f ? 32767.0f : f < -32768.0f ? -32768.0f : f;
    out[i] = (int16_t)lrintf(f);
  }
}

static ciren_sound *make(ciren *c, const int16_t *pcm, size_t frames,
                         uint32_t rate, const tempo_plan *p,
                         const _Atomic(bool) *cancel) {
  size_t heard = 0;
  float *out =
    tempo_render(pcm, frames, rate, ciren_sample_rate(c), p, &heard, cancel);
  ciren_sound *sound = out ? ciren_sound_of(c, out, heard, 2) : nullptr;

  free(out);
  return sound;
}

static void *work(void *ctx) {
  tempo_song *s = ctx;

  s->made = make(s->audio, s->pcm, s->frames, s->rate, &s->job, &s->cancel);
  atomic_store_explicit(&s->finished, true, memory_order_release);
  return nullptr;
}

static void start(tempo_song *s, const tempo_plan *p) {
  s->job = *p;
  s->made = nullptr;
  atomic_store(&s->cancel, false);
  atomic_store(&s->finished, false);
  s->unmade = s->base && tempo_plan_still(p);

  if (s->unmade) {
    s->made = s->base;
    s->working = true;
    atomic_store_explicit(&s->finished, true, memory_order_release);
    return;
  }

  s->working = !pthread_create(&s->worker, nullptr, work, s);
}

// the render is over, and what it made is let go of.
static void end_work(tempo_song *s) {
  if (!s->unmade) {
    pthread_join(s->worker, nullptr);
  }

  s->working = false;
}

static void free_made(tempo_song *s, ciren_sound *made) {
  if (made != s->base) {
    ciren_sound_free(s->audio, made);
  }
}

tempo_song *tempo_song_of(ciren *c, int16_t *pcm, size_t frames,
                          const tempo_plan *p) {
  tempo_song *s = calloc(1, sizeof *s);

  if (!s) {
    free(pcm);
    return nullptr;
  }

  s->audio = c;
  s->pcm = pcm;
  s->frames = frames;
  s->rate = s->own = ciren_sample_rate(c);
  s->plan = *p;
  s->sound = make(c, pcm, frames, s->rate, p, nullptr);

  if (!s->sound) {
    free(pcm);
    free(s);
    return nullptr;
  }

  return s;
}

static void *stream_render(void *ctx);

tempo_song *tempo_song_open(ciren *c, uint32_t rate, size_t frames,
                            const tempo_plan *p, const tempo_source *from) {
  tempo_song *s = calloc(1, sizeof *s);

  if (!s) {
    return nullptr;
  }

  s->audio = c;
  s->rate = s->own = rate;
  s->frames = s->told = frames;
  s->plan = *p;
  s->from = *from;
  s->reading = true;
  s->by_pieces = true;
  warps_of(p, rate, ciren_sample_rate(c), &s->to_song, &s->to_heard);

  for (uint32_t i = 0; i < p->nsteps; i++) {
    s->by_pieces = s->by_pieces && p->steps[i].tempo == 1;
  }

  // a song left as it is has its sound for only copy. what is never read
  // is silence.
  bool plain = tempo_plan_still(p);

  s->pcm = plain ? nullptr : calloc(frames ? frames * 2 : 2, sizeof *s->pcm);
  s->filled = calloc(frames / SONG_BLOCK + 1, sizeof *s->filled);
  s->sound =
    (plain || s->pcm) && s->filled
      ? ciren_sound_stream(c, heard_of(&s->to_song, &s->to_heard, frames))
      : nullptr;

  if (!s->sound) {
    free(s->pcm);
    free(s->filled);
    free(s);
    return nullptr;
  }

  if (plain) {
    s->base = s->sound;
  }

  // it waits for the song as it is read.
  if (!s->by_pieces) {
    s->streams = !pthread_create(&s->streamer, nullptr, stream_render, s);
  }

  return s;
}

bool tempo_song_in_order(const tempo_song *s) {
  return !s->by_pieces;
}

void tempo_song_piece(tempo_song *s, int64_t at, size_t frames,
                      const int16_t *pcm, int64_t end) {
  const int16_t *own = pcm + TEMPO_MARGIN * 2;

  if (s->pcm) {
    memcpy(s->pcm + at * 2, own, frames * 2 * sizeof *own);
  }

  for (size_t i = (size_t)at; i < (size_t)at + frames;) {
    size_t next = (i / SONG_BLOCK + 1) * SONG_BLOCK;

    next = next < (size_t)at + frames ? next : (size_t)at + frames;
    atomic_fetch_add_explicit(&s->filled[i / SONG_BLOCK], (uint32_t)(next - i),
                              memory_order_release);
    i = next;
  }

  if (!s->by_pieces) {
    return;
  }

  if (warp_flat(&s->to_heard)) {
    ciren_sound_write(s->sound, (size_t)at, own, frames);
    return;
  }

  // the frames heard that fall in it, and those up to the end in the last.
  source src = {.pcm = pcm,
                .frames = (int64_t)frames + 2 * TEMPO_MARGIN,
                .base = at - TEMPO_MARGIN};
  int64_t first = heard_from(&s->to_heard, at);
  int64_t last = end >= 0 && at + (int64_t)frames >= end
                   ? (int64_t)heard_of(&s->to_song, &s->to_heard, (size_t)end)
                   : heard_from(&s->to_heard, at + (int64_t)frames);
  float *out = malloc(CHUNK * 2 * sizeof *out);
  int16_t *made = malloc(CHUNK * 2 * sizeof *made);

  for (int64_t h = first; out && made && h < last;) {
    size_t n = last - h < (int64_t)CHUNK ? (size_t)(last - h) : CHUNK;

    if (!resample_part(&src, &s->to_heard, h, n, out)) {
      break;
    }

    to_s16(out, made, n);
    ciren_sound_write(s->sound, (size_t)h, made, n);
    h += (int64_t)n;
  }

  free(out);
  free(made);
}

static bool write_chunk(void *ctx, size_t at, const float *out, size_t n) {
  tempo_song *s = ctx;
  int16_t made[CHUNK * 2];

  to_s16(out, made, n);
  ciren_sound_write(s->sound, at, made, n);
  return true;
}

// until the song is read in order up to `to`, or through.
static size_t wait_read(void *ctx, int64_t to) {
  tempo_song *s = ctx;
  size_t blocks = s->told / SONG_BLOCK + 1;

  while (!atomic_load_explicit(&s->stop_streaming, memory_order_relaxed)) {
    if (atomic_load_explicit(&s->read_all, memory_order_acquire)) {
      return atomic_load(&s->read);
    }

    while (s->whole < blocks) {
      size_t start = s->whole * SONG_BLOCK;
      size_t size = s->told - start < SONG_BLOCK ? s->told - start : SONG_BLOCK;

      if (atomic_load_explicit(&s->filled[s->whole], memory_order_acquire) <
          size) {
        break;
      }

      s->whole++;
    }

    if ((int64_t)(s->whole * SONG_BLOCK) >= to) {
      return s->told;
    }

    nanosleep(&(struct timespec){.tv_nsec = 100000}, nullptr);
  }

  return s->told;
}

static void *stream_render(void *ctx) {
  tempo_song *s = ctx;
  size_t total = heard_of(&s->to_song, &s->to_heard, s->told);

  if (render(s->pcm, s->told, s->rate, &s->to_song, &s->to_heard, total,
             &s->stop_streaming, write_chunk, wait_read, s)) {
    // it ends where the song does, once that is known.
    size_t frames = wait_read(s, INT64_MAX);

    if (!atomic_load(&s->stop_streaming)) {
      ciren_sound_close(s->sound, heard_of(&s->to_song, &s->to_heard, frames));
    }
  }

  return nullptr;
}

void tempo_song_end(tempo_song *s, size_t frames) {
  atomic_store(&s->read, frames);

  if (s->by_pieces) {
    ciren_sound_close(s->sound, heard_of(&s->to_song, &s->to_heard, frames));
  }

  atomic_store_explicit(&s->read_all, true, memory_order_release);

  // no thread could be had for it.
  if (!s->by_pieces && !s->streams) {
    stream_render(s);
  }
}

// the sound of the plan is made no more.
static void end_streaming(tempo_song *s) {
  if (s->streams) {
    atomic_store(&s->stop_streaming, true);
    pthread_join(s->streamer, nullptr);
    s->streams = false;
  }
}

// all of the song is read: it is as long as it was.
static void end_reading(tempo_song *s) {
  s->from.stop(s->from.ctx);
  s->reading = false;
  s->frames = atomic_load(&s->read);

  // the sound is the song from now on, for the plans made of it.
  if (s->base) {
    s->pcm = (int16_t *)ciren_sound_pcm(s->base);
    s->frames = ciren_sound_frames(s->base);
    s->rate = ciren_sample_rate(s->audio);
  }
}

/* ========================================================================== */
/* a song heard as it is read: only what is around where it is heard is       */
/* made, a block at a time, into a sound that keeps a few seconds.            */
/* ========================================================================== */

// seconds of the sound kept, how far ahead of where it is heard it is
// made, and how far past what is made a voice may be before it is made
// from there instead.
static constexpr double KEPT = 4;
static constexpr double AHEAD = 3;
static constexpr double SKIP = 0.25;
// seconds of the sound asked made before it is taken.
static constexpr double READY = 0.5;
// nanoseconds between two looks at where it is heard, nothing to make.
static constexpr long IDLE = 40000000;

// what makes the sound of a plan from where it is heard on, in order.
struct run {
  tempo_plan plan;
  warp to_song, to_heard;
  ciren_sound *sound;
  stretch st;
  resample rs;
  bool resampled;
  float *out;
  int16_t *made;
  // the frames heard it made in order and its sound keeps, `room` at
  // most, once it has `begun`.
  int64_t lo, hi, room;
  bool begun;
  // how long a song its sound was closed for, under 0 when not yet.
  int64_t closed;
  // where it is heard first, until a voice plays it.
  _Atomic(int64_t) hint;
  // enough of it is made for it to be heard.
  _Atomic(bool) ready;
  // when it may be freed, and the next to be.
  uint64_t free_at;
  run *after;
};

static void run_free(tempo_song *s, run *r) {
  if (!r) {
    return;
  }

  ciren_sound_free(s->audio, r->sound);
  free(r->st.block);
  free(r->st.onsets);
  free(r->st.src.kept);
  free(r->rs.buf);
  free(r->rs.table);
  free(r->out);
  free(r->made);
  free(r);
}

// what makes the song at `p`, heard first at frame `hint` of its sound.
static run *run_new(tempo_song *s, const tempo_plan *p, int64_t hint) {
  run *r = calloc(1, sizeof *r);
  uint32_t to = ciren_sample_rate(s->audio);

  if (!r) {
    return nullptr;
  }

  r->plan = *p;
  warps_of(p, s->own, to, &r->to_song, &r->to_heard);
  r->resampled = !warp_flat(&r->to_heard);
  r->room = (int64_t)(((size_t)(KEPT * to) + CIREN_BLOCK - 1) / CIREN_BLOCK *
                      CIREN_BLOCK);
  r->closed = -1;
  r->out = malloc(CIREN_BLOCK * 2 * sizeof *r->out);
  r->made = malloc(CIREN_BLOCK * 2 * sizeof *r->made);
  r->sound = ciren_sound_window(
    s->audio, heard_of(&r->to_song, &r->to_heard, s->told), (size_t)r->room);
  atomic_store(&r->hint, hint);

  int16_t *kept = malloc(SOURCE_ROOM * 2 * sizeof *kept);
  bool ok =
    r->out && r->made && r->sound && kept &&
    stretch_init(&r->st, nullptr, 0, s->own, &r->to_song, INT64_MAX / 2) &&
    (!r->resampled || resample_init(&r->rs, &r->st, &r->to_heard));

  r->st.src = (source){
    .pcm = kept,
    .end = atomic_load(&s->end),
    .kept = kept,
    .room = SOURCE_ROOM,
    .read = s->from.read,
    .ctx = s->from.ctx,
  };

  if (!ok) {
    run_free(s, r);
    return nullptr;
  }

  return r;
}

// where `r` is heard, or to be.
static int64_t wanted(const run *r) {
  int64_t at;

  return ciren_sound_head(r->sound, &at) ? at : atomic_load(&r->hint);
}

// the sound of `r` is as long as the song is known to be.
static void close_run(tempo_song *s, run *r) {
  int64_t end = atomic_load(&s->end);

  r->st.src.end = r->st.src.end < end ? r->st.src.end : end;

  if (atomic_load(&s->found) && r->closed != end) {
    ciren_sound_close(r->sound,
                      heard_of(&r->to_song, &r->to_heard, (size_t)end));
    r->closed = end;
  }
}

// makes the next block of `r` towards frame `want` of its sound, where it
// is heard. true when more is to be made after it.
static bool serve(tempo_song *s, run *r, int64_t want) {
  uint32_t rate = ciren_sample_rate(s->audio);
  int64_t block = CIREN_BLOCK;

  close_run(s, r);

  int64_t total =
    (int64_t)heard_of(&r->to_song, &r->to_heard, (size_t)r->st.src.end);

  want = want > 0 ? want : 0;

  if (want >= total) {
    return false;
  }

  // heard out of what was made in order: it is made from there, and what
  // was kept is not heard after it.
  if (!r->begun || want < r->lo || want > r->hi + (int64_t)(SKIP * rate)) {
    r->lo = r->hi = want / block * block;
    r->begun = true;
    ciren_sound_clear(r->sound);

    if (r->resampled) {
      resample_from(&r->rs, r->lo);
    }
    else {
      stretch_from(&r->st, r->lo);
    }
  }

  int64_t until = want + (int64_t)(AHEAD * rate);

  until = until < total ? until : total;

  if (r->hi >= until) {
    return false;
  }

  size_t got = 0;

  if (!r->resampled) {
    got = stretch_pull(&r->st, r->out, (size_t)block);
  }
  else if (resample_pull(&r->rs, r->out, r->hi, (size_t)block)) {
    got = (size_t)block;
  }

  memset(r->out + got * 2, 0, ((size_t)block - got) * 2 * sizeof *r->out);
  to_s16(r->out, r->made, (size_t)block);
  ciren_sound_write(r->sound, (size_t)r->hi, r->made, (size_t)block);
  r->hi += block;
  r->lo = r->lo > r->hi - r->room ? r->lo : r->hi - r->room;

  // reading it may have found where the song ends.
  if (r->st.src.end < atomic_load(&s->end)) {
    atomic_store(&s->end, r->st.src.end);
  }

  return r->hi < until;
}

// where the song ends: it tells a little more than it holds at times, and
// its last frames are read to know.
static void find_end(tempo_song *s) {
  int16_t *pcm = malloc(SOURCE_READ * 2 * sizeof *pcm);
  int64_t told = (int64_t)s->told;
  int64_t at = told - told / 500 - s->own;

  at = at > 0 ? at : 0;

  while (pcm && at < told) {
    size_t want =
      (size_t)(told - at) < SOURCE_READ ? (size_t)(told - at) : SOURCE_READ;
    size_t got = s->from.read(s->from.ctx, at, pcm, want);

    at += (int64_t)got;

    if (got < want) {
      break;
    }
  }

  free(pcm);

  if (pcm && at < atomic_load(&s->end)) {
    atomic_store(&s->end, at);
  }

  atomic_store_explicit(&s->found, true, memory_order_release);
}

static void *feed(void *ctx) {
  tempo_song *s = ctx;
  uint32_t rate = ciren_sample_rate(s->audio);
  bool looked = false;

  pthread_mutex_lock(&s->lock);

  while (!s->stop) {
    uint64_t time = ciren_now();
    run *due = nullptr;

    for (run **link = &s->gone; *link;) {
      run *r = *link;

      if (time >= r->free_at) {
        *link = r->after;
        r->after = due;
        due = r;
      }
      else {
        link = &r->after;
      }
    }

    run *now = s->fed;
    run *next = s->asked;

    s->woken = false;
    pthread_mutex_unlock(&s->lock);

    while (due) {
      run *r = due;

      due = r->after;
      run_free(s, r);
    }

    int64_t at = wanted(now);
    bool more = serve(s, now, at);

    // once what is heard first is there.
    if (!looked) {
      find_end(s);
      looked = true;
    }

    if (next) {
      // it is heard from where the song is by then.
      double song = tempo_song_at(&now->plan, (double)(at > 0 ? at : 0) / rate);
      int64_t to = llround(tempo_heard_at(&next->plan, song) * rate);
      int64_t total = (int64_t)heard_of(&next->to_song, &next->to_heard,
                                        (size_t)next->st.src.end);
      int64_t enough = to + (int64_t)(READY * rate);

      atomic_store(&next->hint, to);
      more = serve(s, next, to) || more;
      enough = enough < total ? enough : total;

      // past its end there is nothing to make.
      if (to >= total ||
          (next->begun && next->lo <= to && next->hi >= enough)) {
        atomic_store_explicit(&next->ready, true, memory_order_release);
      }
    }

    pthread_mutex_lock(&s->lock);

    if (!more && !s->stop && !s->woken) {
      pthread_cond_timedwait_relative_np(&s->wake, &s->lock,
                                         &(struct timespec){.tv_nsec = IDLE});
    }
  }

  pthread_mutex_unlock(&s->lock);
  return nullptr;
}

tempo_song *tempo_song_stream(ciren *c, uint32_t rate, size_t frames,
                              const tempo_plan *p, const tempo_source *from,
                              double first) {
  tempo_song *s = calloc(1, sizeof *s);

  if (!s) {
    return nullptr;
  }

  s->audio = c;
  s->rate = s->own = rate;
  s->frames = s->told = frames;
  s->plan = *p;
  s->from = *from;
  atomic_store(&s->end, (int64_t)frames);
  s->fed =
    run_new(s, p, llround(tempo_heard_at(p, first) * ciren_sample_rate(c)));

  if (!s->fed) {
    free(s);
    return nullptr;
  }

  s->sound = s->fed->sound;
  pthread_mutex_init(&s->lock, nullptr);
  pthread_cond_init(&s->wake, nullptr);

  // what is heard waits on it.
  pthread_attr_t attr;

  pthread_attr_init(&attr);
  pthread_attr_set_qos_class_np(&attr, QOS_CLASS_USER_INTERACTIVE, 0);
  s->feeding = !pthread_create(&s->feeder, &attr, feed, s);
  pthread_attr_destroy(&attr);

  if (!s->feeding) {
    pthread_mutex_destroy(&s->lock);
    pthread_cond_destroy(&s->wake);
    run_free(s, s->fed);
    free(s);
    return nullptr;
  }

  return s;
}

// the feeder looks again at once.
static void wake(tempo_song *s) {
  s->woken = true;
  pthread_cond_signal(&s->wake);
}

static void free_fed(tempo_song *s) {
  pthread_mutex_lock(&s->lock);
  s->stop = true;
  wake(s);
  pthread_mutex_unlock(&s->lock);
  pthread_join(s->feeder, nullptr);
  s->from.stop(s->from.ctx);
  run_free(s, s->fed);
  run_free(s, s->asked);

  while (s->gone) {
    run *r = s->gone;

    s->gone = r->after;
    run_free(s, r);
  }

  pthread_mutex_destroy(&s->lock);
  pthread_cond_destroy(&s->wake);
  free(s);
}

// `r` is heard no more, and freed at `time`.
static void retire(tempo_song *s, run *r, uint64_t time) {
  r->free_at = time;
  r->after = s->gone;
  s->gone = r;
}

static void ask_fed(tempo_song *s, const tempo_plan *p) {
  bool heard = tempo_plan_same(p, &s->plan);

  if (heard && !s->asked) {
    return;
  }

  pthread_mutex_lock(&s->lock);

  if (s->asked && (heard || !tempo_plan_same(p, &s->asked->plan))) {
    retire(s, s->asked, 0);
    s->asked = nullptr;
  }

  if (!heard && !s->asked) {
    uint32_t rate = ciren_sample_rate(s->audio);
    int64_t at = wanted(s->fed);
    double song = tempo_song_at(&s->plan, (double)(at > 0 ? at : 0) / rate);

    s->asked = run_new(s, p, llround(tempo_heard_at(p, song) * rate));
  }

  wake(s);
  pthread_mutex_unlock(&s->lock);
}

static bool take_fed(tempo_song *s, uint64_t time) {
  pthread_mutex_lock(&s->lock);

  bool taken =
    s->asked && atomic_load_explicit(&s->asked->ready, memory_order_acquire);

  if (taken) {
    retire(s, s->fed, time + RETIRE);
    s->fed = s->asked;
    s->asked = nullptr;
    s->sound = s->fed->sound;
    s->plan = s->fed->plan;
  }

  // a voice that went where nothing is made yet is not left to wait.
  int64_t at = wanted(s->fed);

  at = at > 0 ? at : 0;

  if (taken || !ciren_sound_written(s->sound, (size_t)at, (size_t)at + 1)) {
    wake(s);
  }

  pthread_mutex_unlock(&s->lock);

  if (atomic_load_explicit(&s->found, memory_order_acquire)) {
    s->frames = (size_t)atomic_load(&s->end);
  }

  return taken;
}

// frames read of its sound at once for tempo_song_frames.
static constexpr size_t SPAN = 8192;

// as tempo_song_frames has them, of the sound as it is heard.
static bool fed_frames(const tempo_song *s, double seconds, uint32_t count,
                       float *mono, float *loudest) {
  int16_t pcm[SPAN * 2];
  uint32_t rate = ciren_sample_rate(s->audio);
  size_t length = ciren_sound_frames(s->sound);
  double step = (double)rate / s->own;
  double first = tempo_heard_at(&s->plan, seconds) * rate;
  size_t from = (size_t)first;
  size_t block = rate / 60 ? rate / 60 : 1;
  size_t start = from / block * block;
  size_t span = from - start + (size_t)(count * step) + 2;

  *loudest = 0;
  span = span > block ? span : block;

  if (!(seconds >= 0) || from >= length || span > SPAN) {
    return false;
  }

  span = span < length - start ? span : length - start;

  if (ciren_sound_read(s->sound, start, pcm, span) < span) {
    return false;
  }

  for (uint32_t i = 0; i < count; i++) {
    double at = first + i * step - (double)start;
    size_t a = (size_t)at;
    size_t b = a + 1;
    float part = rate == s->own ? 0 : (float)(at - (double)a);
    float here = a < span ? (float)(pcm[a * 2] + pcm[a * 2 + 1]) : 0;
    float next = b < span ? (float)(pcm[b * 2] + pcm[b * 2 + 1]) : 0;

    mono[i] = (here + (next - here) * part) / 65536;
  }

  int32_t most = 0;

  for (size_t i = 0; i < (block < span ? block : span) * 2; i++) {
    int32_t loud = abs(pcm[i]);

    most = loud > most ? loud : most;
  }

  *loudest = (float)most / 32768;
  return true;
}

void tempo_free(tempo_song *s) {
  if (!s) {
    return;
  }

  if (s->feeding) {
    free_fed(s);
    return;
  }

  if (s->reading) {
    s->from.stop(s->from.ctx);
  }

  end_streaming(s);

  if (s->working) {
    atomic_store(&s->cancel, true);
    end_work(s);
    free_made(s, s->made);
  }

  free_made(s, s->sound);
  ciren_sound_free(s->audio, s->retired);

  if (!s->base) {
    free(s->pcm);
  }

  ciren_sound_free(s->audio, s->base);
  free(s->filled);
  free(s);
}

double tempo_seconds(const tempo_song *s) {
  return (double)s->frames / s->rate;
}

// whether frames `from` to `to` of the song as it is kept are read.
static bool kept(const tempo_song *s, size_t from, size_t to) {
  if (s->base) {
    return ciren_sound_written(s->base, from, to);
  }

  if (!s->reading || atomic_load_explicit(&s->read_all, memory_order_acquire)) {
    return true;
  }

  for (size_t b = from / SONG_BLOCK; b * SONG_BLOCK < to; b++) {
    size_t start = b * SONG_BLOCK;
    size_t size = s->told - start < SONG_BLOCK ? s->told - start : SONG_BLOCK;

    if (start < s->told &&
        atomic_load_explicit(&s->filled[b], memory_order_acquire) < size) {
      return false;
    }
  }

  return true;
}

bool tempo_song_frames(const tempo_song *s, double seconds, uint32_t count,
                       float *mono, float *loudest) {
  if (s->feeding) {
    return fed_frames(s, seconds, count, mono, loudest);
  }

  // the song as it is kept: its own frames, or those of its sound at the
  // rate of the device.
  const int16_t *pcm = s->base ? ciren_sound_pcm(s->base) : s->pcm;
  uint32_t rate = s->base ? ciren_sample_rate(s->audio) : s->rate;
  size_t frames = s->base      ? ciren_sound_frames(s->base)
                  : s->reading ? s->told
                               : s->frames;
  double step = (double)rate / s->own;
  double first = seconds * rate;
  size_t from = (size_t)first;
  size_t to = (size_t)(first + count * step) + 2;

  *loudest = 0;

  if (!pcm || !(seconds >= 0) || from >= frames || !kept(s, from, to)) {
    return false;
  }

  // read at the rate of the song, between the frames kept where the
  // device has another.
  for (uint32_t i = 0; i < count; i++) {
    double at = first + i * step;
    size_t a = (size_t)at;
    size_t b = a + 1;
    float part = rate == s->own ? 0 : (float)(at - (double)a);
    float here = a < frames ? (float)(pcm[a * 2] + pcm[a * 2 + 1]) : 0;
    float next = b < frames ? (float)(pcm[b * 2] + pcm[b * 2 + 1]) : 0;

    mono[i] = (here + (next - here) * part) / 65536;
  }

  size_t block = rate / 60 ? rate / 60 : 1;
  size_t start = from / block * block;
  size_t end = start + block < frames ? start + block : frames;
  int32_t most = 0;

  for (size_t i = start * 2; i < end * 2; i++) {
    int32_t loud = abs(pcm[i]);

    most = loud > most ? loud : most;
  }

  *loudest = (float)most / 32768;
  return true;
}

const ciren_sound *tempo_sound(const tempo_song *s) {
  return s->sound;
}

const tempo_plan *tempo_heard(const tempo_song *s) {
  return &s->plan;
}

void tempo_ask(tempo_song *s, const tempo_plan *p) {
  if (s->feeding) {
    ask_fed(s, p);
    return;
  }

  // made once all of it is read.
  if (s->reading) {
    s->pending = !tempo_plan_same(p, &s->plan);

    if (s->pending) {
      s->next = *p;
    }

    return;
  }

  if (!s->working) {
    if (!tempo_plan_same(p, &s->plan)) {
      start(s, p);
    }

    return;
  }

  if (tempo_plan_same(p, &s->job) && !atomic_load(&s->cancel)) {
    s->pending = false;
    return;
  }

  atomic_store(&s->cancel, true);
  s->pending = !tempo_plan_same(p, &s->plan);

  if (s->pending) {
    s->next = *p;
  }
}

bool tempo_busy(const tempo_song *s) {
  return s->feeding ? s->asked != nullptr
                    : s->working || (s->reading && s->pending);
}

bool tempo_take(tempo_song *s) {
  uint64_t now = ciren_now();

  if (s->feeding) {
    return take_fed(s, now);
  }

  if (s->retired && now - s->retired_at > RETIRE) {
    ciren_sound_free(s->audio, s->retired);
    s->retired = nullptr;
  }

  if (s->reading) {
    if (!atomic_load_explicit(&s->read_all, memory_order_acquire)) {
      return false;
    }

    end_reading(s);

    if (s->pending) {
      s->pending = false;
      start(s, &s->next);
    }

    return false;
  }

  if (!s->working ||
      !atomic_load_explicit(&s->finished, memory_order_acquire)) {
    return false;
  }

  end_work(s);

  ciren_sound *made = s->made;
  bool taken = made && !atomic_load(&s->cancel);

  s->made = nullptr;

  if (taken) {
    // what is still made of the sound heard is not wanted.
    end_streaming(s);
    ciren_sound_free(s->audio, s->retired);
    s->retired = s->sound == s->base ? nullptr : s->sound;
    s->retired_at = now;
    s->sound = made;
    s->plan = s->job;
  }
  else {
    free_made(s, made);
  }

  if (s->pending) {
    s->pending = false;

    if (!tempo_plan_same(&s->next, &s->plan)) {
      start(s, &s->next);
    }
  }

  return taken;
}

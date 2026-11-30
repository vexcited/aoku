#include <aoku/beatmap.h>

#include "scan.h"

#include <fcntl.h>
#include <stddefer.h>
#include <sys/stat.h>
#include <unistd.h>

// the most a coordinate and a time may be, as the game refuses the rest.
static constexpr double MAX_COORDINATE = 131072;
static constexpr double MAX_VALUE = 2147483647;
// the first version written by lazer, which keeps positions as decimals.
static constexpr uint32_t LAZER_VERSION = 128;
// maps older than version 5 were timed 24 ms early.
static constexpr double EARLY_OFFSET = 24;

typedef enum {
  SECTION_NONE,
  SECTION_GENERAL,
  SECTION_METADATA,
  SECTION_DIFFICULTY,
  SECTION_EVENTS,
  SECTION_TIMING,
  SECTION_COLOURS,
  SECTION_OBJECTS,
  SECTION_OTHER,
} section;

// a line of [TimingPoints] as written.
typedef struct {
  double time, beat_length, velocity;
  uint32_t meter;
  uint32_t order;
  uint8_t volume;
  aoku_bank bank;
  int32_t custom;
  bool uninherited, omit_first_bar, kiai, ticks;
} raw_timing;

typedef struct {
  aoku_path_type type;
  uint8_t degree;
  uint32_t start;
} segment;

typedef struct {
  aoku_beatmap *b;
  double offset;
  bool has_ar;
  bool after_spinner;
  uint32_t max_objects, max_controls;
  // what [General] gives the timings that say nothing.
  aoku_bank bank;
  uint8_t volume;

  raw_timing *raws;
  uint32_t nraws, max_raws;

  // one slider's path while it is read.
  aoku_vec2 *points;
  segment *segments;
  aoku_control *vertices;
  uint32_t room;
} decoder;

static bool is(const char *p, const char *e, const char *word) {
  size_t n = strlen(word);

  return (size_t)(e - p) == n && !memcmp(p, word, n);
}

static bool starts(const char *p, const char *e, const char *word) {
  size_t n = strlen(word);

  return (size_t)(e - p) >= n && !memcmp(p, word, n);
}

static aoku_str str_of(const char *p, const char *e) {
  aoku__trim(&p, &e);
  return (aoku_str){p, (uint32_t)(e - p)};
}

static bool number(const char *p, const char *e, double limit, double *out) {
  return aoku__double(p, e, out) && fabs(*out) <= limit;
}

static bool whole(const char *p, const char *e, int64_t *out) {
  return aoku__int(p, e, out) && llabs(*out) <= (int64_t)MAX_VALUE;
}

/* ========================================================================== */
/* key: value sections.                                                       */
/* ========================================================================== */

static uint8_t volume_of(int64_t n) {
  return (uint8_t)(n < 0 ? 0 : n > 100 ? 100 : n);
}

// lazer's LegacySampleBank: what it does not know is normal.
static aoku_bank bank_of(int64_t n) {
  return n >= AOKU_BANK_NONE && n <= AOKU_BANK_DRUM ? (aoku_bank)n
                                                    : AOKU_BANK_NORMAL;
}

static void general(decoder *d, const char *k, const char *ke, const char *v,
                    const char *ve) {
  aoku_beatmap *b = d->b;
  double x;
  int64_t n;

  if (is(k, ke, "AudioFilename")) {
    b->audio = str_of(v, ve);
  }
  else if (is(k, ke, "AudioLeadIn") && number(v, ve, MAX_VALUE, &x)) {
    b->lead_in = x;
  }
  else if (is(k, ke, "PreviewTime") && whole(v, ve, &n)) {
    b->preview = n == -1 ? -1 : (double)n + d->offset;
  }
  else if (is(k, ke, "StackLeniency") && number(v, ve, MAX_VALUE, &x)) {
    b->stack_leniency = (float)x;
  }
  else if (is(k, ke, "Mode") && whole(v, ve, &n)) {
    b->mode = (uint32_t)n;
  }
  else if (is(k, ke, "EpilepsyWarning") && whole(v, ve, &n)) {
    b->flashes = n == 1;
  }
  else if (is(k, ke, "SampleSet")) {
    static const char *const NAMES[] = {"None", "Normal", "Soft", "Drum"};

    for (uint32_t i = 0; i < countof(NAMES); i++) {
      if (is(v, ve, NAMES[i]) || (ve - v == 1 && *v == (char)('0' + i))) {
        d->bank = (aoku_bank)i;
      }
    }
  }
  else if (is(k, ke, "SampleVolume") && whole(v, ve, &n)) {
    d->volume = volume_of(n);
  }
}

static void metadata(decoder *d, const char *k, const char *ke, const char *v,
                     const char *ve) {
  aoku_beatmap *b = d->b;
  int64_t n;

  if (is(k, ke, "Title")) {
    b->title = str_of(v, ve);
  }
  else if (is(k, ke, "TitleUnicode")) {
    b->title_unicode = str_of(v, ve);
  }
  else if (is(k, ke, "Artist")) {
    b->artist = str_of(v, ve);
  }
  else if (is(k, ke, "ArtistUnicode")) {
    b->artist_unicode = str_of(v, ve);
  }
  else if (is(k, ke, "Creator")) {
    b->creator = str_of(v, ve);
  }
  else if (is(k, ke, "Version")) {
    b->difficulty_name = str_of(v, ve);
  }
  else if (is(k, ke, "Source")) {
    b->source = str_of(v, ve);
  }
  else if (is(k, ke, "Tags")) {
    b->tags = str_of(v, ve);
  }
  else if (is(k, ke, "BeatmapID") && whole(v, ve, &n)) {
    b->id = (int32_t)n;
  }
  else if (is(k, ke, "BeatmapSetID") && whole(v, ve, &n)) {
    b->set_id = (int32_t)n;
  }
}

static void difficulty(decoder *d, const char *k, const char *ke, const char *v,
                       const char *ve) {
  aoku_beatmap *b = d->b;
  double x;

  if (!number(v, ve, MAX_VALUE, &x)) {
    return;
  }

  if (is(k, ke, "HPDrainRate")) {
    b->hp = (float)x;
  }
  else if (is(k, ke, "CircleSize")) {
    b->cs = (float)x;
  }
  else if (is(k, ke, "OverallDifficulty")) {
    b->od = (float)x;

    // maps from before the approach rate existed use this one for it.
    if (!d->has_ar) {
      b->ar = b->od;
    }
  }
  else if (is(k, ke, "ApproachRate")) {
    b->ar = (float)x;
    d->has_ar = true;
  }
  else if (is(k, ke, "SliderMultiplier")) {
    b->slider_multiplier = x < 0.4 ? 0.4 : x > 3.6 ? 3.6 : x;
  }
  else if (is(k, ke, "SliderTickRate")) {
    b->slider_tick_rate = x < 0.5 ? 0.5 : x > 8 ? 8 : x;
  }
}

static void colour(decoder *d, const char *k, const char *ke, const char *v,
                   const char *ve) {
  aoku_beatmap *b = d->b;
  uint32_t commas[3];
  uint32_t n = aoku__split(v, ve, ',', commas, 3);

  if (!starts(k, ke, "Combo") || n < 2 || b->ncolors == countof(b->colors)) {
    return;
  }

  int64_t r, g, blue;
  const char *last = n > 2 ? v + commas[2] : ve;

  if (!whole(v, v + commas[0], &r) ||
      !whole(v + commas[0] + 1, v + commas[1], &g) ||
      !whole(v + commas[1] + 1, last, &blue)) {
    return;
  }

  b->colors[b->ncolors++] = ((uint32_t)r & 255) << 16 |
                            ((uint32_t)g & 255) << 8 | ((uint32_t)blue & 255);
}

/* ========================================================================== */
/* comma separated sections.                                                  */
/* ========================================================================== */

// the fields of a line, cut at its commas. only the first `max` are kept.
typedef struct {
  const char *line, *end;
  uint32_t commas[10];
  uint32_t count;
} fields;

static fields fields_of(const char *p, const char *e) {
  fields f = {.line = p, .end = e};
  uint32_t commas = aoku__split(p, e, ',', f.commas, countof(f.commas));

  f.count = commas + 1;
  return f;
}

static const char *field_start(const fields *f, uint32_t i) {
  return i ? f->line + f->commas[i - 1] + 1 : f->line;
}

static const char *field_end(const fields *f, uint32_t i) {
  return i + 1 < f->count && i < countof(f->commas) ? f->line + f->commas[i]
                                                    : f->end;
}

static void event(decoder *d, const char *p, const char *e) {
  aoku_beatmap *b = d->b;
  fields f = fields_of(p, e);
  const char *kind = field_start(&f, 0);
  const char *kind_end = field_end(&f, 0);

  aoku__trim(&kind, &kind_end);

  if ((is(kind, kind_end, "0") || is(kind, kind_end, "Background")) &&
      f.count >= 3) {
    const char *name = field_start(&f, 2);
    const char *name_end = field_end(&f, 2);

    aoku__trim(&name, &name_end);

    if (name_end - name >= 2 && *name == '"' && name_end[-1] == '"') {
      name++;
      name_end--;
    }

    b->background = (aoku_str){name, (uint32_t)(name_end - name)};
  }
  else if ((is(kind, kind_end, "2") || is(kind, kind_end, "Break")) &&
           f.count >= 3) {
    double start, end;

    if (!number(field_start(&f, 1), field_end(&f, 1), MAX_VALUE, &start) ||
        !number(field_start(&f, 2), field_end(&f, 2), MAX_VALUE, &end)) {
      return;
    }

    start += d->offset;
    end += d->offset;
    b->breaks[b->nbreaks++] = (aoku_break){start, end > start ? end : start};
  }
}

static void timing(decoder *d, const char *p, const char *e) {
  fields f = fields_of(p, e);
  raw_timing raw = {
    .velocity = 1,
    .meter = 4,
    .order = d->nraws,
    .volume = d->volume,
    .bank = d->bank,
    .uninherited = true,
    .ticks = true,
  };
  int64_t n;

  if (f.count < 2 ||
      !number(field_start(&f, 0), field_end(&f, 0), MAX_VALUE, &raw.time)) {
    return;
  }

  raw.time += d->offset;

  const char *beat = field_start(&f, 1);
  const char *beat_end = field_end(&f, 1);

  aoku__trim(&beat, &beat_end);

  // a beat length that is no number turns the ticks of sliders off.
  if (is(beat, beat_end, "NaN")) {
    raw.ticks = false;
  }
  else if (!number(beat, beat_end, MAX_VALUE, &raw.beat_length)) {
    return;
  }

  if (f.count >= 3 && field_end(&f, 2) > field_start(&f, 2) &&
      *field_start(&f, 2) != '0') {
    if (!whole(field_start(&f, 2), field_end(&f, 2), &n) || n < 1) {
      return;
    }

    raw.meter = (uint32_t)n;
  }

  if (f.count >= 4 && whole(field_start(&f, 3), field_end(&f, 3), &n)) {
    raw.bank = bank_of(n);
  }

  if (f.count >= 5 && whole(field_start(&f, 4), field_end(&f, 4), &n)) {
    raw.custom = (int32_t)n;
  }

  if (f.count >= 6 && whole(field_start(&f, 5), field_end(&f, 5), &n)) {
    raw.volume = volume_of(n);
  }

  if (f.count >= 7) {
    const char *flag = field_start(&f, 6);

    raw.uninherited = flag < field_end(&f, 6) && *flag == '1';
  }

  if (f.count >= 8 && whole(field_start(&f, 7), field_end(&f, 7), &n)) {
    raw.kiai = n & 1;
    raw.omit_first_bar = n & 8;
  }

  if (raw.uninherited) {
    if (!raw.ticks) {
      return;
    }

    raw.beat_length = raw.beat_length < 6       ? 6
                      : raw.beat_length > 60000 ? 60000
                                                : raw.beat_length;
  }
  else if (raw.beat_length < 0) {
    double velocity = 100.0 / -raw.beat_length;

    raw.velocity = velocity < 0.1 ? 0.1 : velocity > 10 ? 10 : velocity;
  }

  if (d->nraws < d->max_raws) {
    d->raws[d->nraws++] = raw;
  }
}

static int by_time(const void *a, const void *b) {
  const raw_timing *x = a;
  const raw_timing *y = b;

  if (x->time != y->time) {
    return x->time < y->time ? -1 : 1;
  }

  return x->order < y->order ? -1 : x->order > y->order;
}

// one timing for each time the map changes anything. where a point setting
// the tempo and an inherited one share a time, the inherited one decides the
// velocity and the effects whichever was written first, as the game has it.
static void resolve_timings(decoder *d) {
  aoku_beatmap *b = d->b;
  double beat = 1000;

  qsort(d->raws, d->nraws, sizeof *d->raws, by_time);

  for (uint32_t i = 0; i < d->nraws; i++) {
    if (d->raws[i].uninherited) {
      beat = d->raws[i].beat_length;
      break;
    }
  }

  b->lead = (aoku_timing){
    .time = -INFINITY,
    .beat_length = beat,
    .velocity = 1,
    .meter = 4,
    .volume = 100,
    .ticks = true,
  };
  b->timings = cilo_arena_alloc_array(&b->arena, d->nraws + 1,
                                      sizeof *b->timings, alignof(aoku_timing));

  uint32_t meter = 4;

  for (uint32_t i = 0; i < d->nraws;) {
    const raw_timing *red = nullptr;
    const raw_timing *green = nullptr;
    uint32_t j = i;

    for (; j < d->nraws && d->raws[j].time == d->raws[i].time; j++) {
      if (d->raws[j].uninherited) {
        // of those at one time lazer keeps the one written first.
        red = red ? red : &d->raws[j];
      }
      else {
        green = &d->raws[j];
      }
    }

    const raw_timing *effects = green ? green : red;

    if (red) {
      beat = red->beat_length;
      meter = red->meter;
    }

    b->timings[b->ntimings++] = (aoku_timing){
      .time = d->raws[i].time,
      .beat_length = beat,
      .velocity = green ? green->velocity : 1,
      .meter = meter,
      .volume = effects->volume,
      // no bank is the normal one.
      .bank = effects->bank ? effects->bank : AOKU_BANK_NORMAL,
      .custom = effects->custom,
      .uninherited = red != nullptr,
      .omit_first_bar = red && red->omit_first_bar,
      .kiai = effects->kiai,
      .ticks = green ? green->ticks : true,
    };
    i = j;
  }
}

/* ========================================================================== */
/* hit objects.                                                               */
/* ========================================================================== */

static bool letter(char c) {
  return (uint8_t)((c | 32) - 'a') < 26 || (uint8_t)c >= 0x80;
}

static void path_room(decoder *d, uint32_t tokens) {
  if (tokens + 2 <= d->room) {
    return;
  }

  d->room = (tokens + 2) * 2;
  d->points = realloc(d->points, d->room * sizeof *d->points);
  d->segments = realloc(d->segments, d->room * sizeof *d->segments);
  d->vertices = realloc(d->vertices, d->room * sizeof *d->vertices);

  if (!d->points || !d->segments || !d->vertices) {
    cilo_oom(d->room * sizeof *d->vertices);
  }
}

static bool same(aoku_vec2 a, aoku_vec2 b) {
  return a.x == b.x && a.y == b.y;
}

// whether three points are on a line, to the game's tolerance.
static bool in_line(aoku_vec2 a, aoku_vec2 b, aoku_vec2 c) {
  return fabsf((b.y - a.y) * (c.x - a.x) - (b.x - a.x) * (c.y - a.y)) <= 1e-3f;
}

// the control points of one written segment. a point written twice in a row
// ends a segment and starts the next, and is kept once.
static bool convert_segment(decoder *d, const segment *seg, uint32_t count,
                            const aoku_vec2 *end, aoku_slider *out) {
  aoku_beatmap *b = d->b;
  const aoku_vec2 *points = d->points + seg->start;
  aoku_control *vertices = d->vertices;
  aoku_path_type type = seg->type;
  uint8_t degree = seg->degree;
  bool legacy = b->version < LAZER_VERSION;

  if (!count) {
    return false;
  }

  for (uint32_t i = 0; i < count; i++) {
    vertices[i] = (aoku_control){.at = points[i], .type = AOKU_PATH_NONE};
  }

  if (type == AOKU_PATH_PERFECT) {
    uint32_t total = count + (end ? 1 : 0);

    // a perfect curve is three points that are not on a line.
    if (legacy && total != 3) {
      type = AOKU_PATH_BEZIER;
    }
    else if (legacy && in_line(points[0], points[1], end ? *end : points[2])) {
      type = AOKU_PATH_LINEAR;
    }
    else if (!legacy && total > 3) {
      type = AOKU_PATH_BEZIER;
    }
  }

  vertices[0].type = type;
  vertices[0].degree = degree;

  uint32_t start = 0;
  uint32_t at = 0;

  while (++at < count) {
    if (!same(vertices[at].at, vertices[at - 1].at)) {
      continue;
    }

    // catmull paths of old maps keep their doubled points, but the first.
    if (type == AOKU_PATH_CATMULL && at > 1 && legacy) {
      continue;
    }

    if (at == count - 1) {
      continue;
    }

    vertices[at - 1].type = type;
    vertices[at - 1].degree = degree;

    for (uint32_t i = start; i < at; i++) {
      b->controls[b->ncontrols++] = vertices[i];
    }

    start = at + 1;
  }

  for (uint32_t i = start; i < at; i++) {
    b->controls[b->ncontrols++] = vertices[i];
  }

  out->ncontrols = b->ncontrols - out->controls;
  return true;
}

// reads `B|x:y|x:y`, the points from `head`.
static bool path(decoder *d, const char *p, const char *e, aoku_vec2 head,
                 aoku_slider *out) {
  aoku_beatmap *b = d->b;
  bool legacy = b->version < LAZER_VERSION;
  uint32_t npoints = 0;
  uint32_t nsegments = 0;

  path_room(d, (uint32_t)aoku__count(p, e, '|') + 1);

  for (;;) {
    const char *end = aoku__find_in(p, e, '|');

    if (end == p) {
      return false;
    }

    if (letter(*p)) {
      segment seg = {.type = AOKU_PATH_CATMULL, .start = npoints};
      int64_t degree;

      switch (*p) {
        case 'B':
          seg.type = AOKU_PATH_BEZIER;

          if (end - p > 1 && aoku__int(p + 1, end, &degree) && degree > 0) {
            seg.degree = (uint8_t)(degree > 255 ? 255 : degree);
          }

          break;

        case 'L':
          seg.type = AOKU_PATH_LINEAR;
          break;

        case 'P':
          seg.type = AOKU_PATH_PERFECT;
          break;
      }

      d->segments[nsegments++] = seg;

      if (!npoints) {
        d->points[npoints++] = (aoku_vec2){};
      }
    }
    else {
      const char *colon = aoku__find_in(p, end, ':');
      double x, y;

      if (colon == end || !number(p, colon, MAX_COORDINATE, &x) ||
          !number(colon + 1, end, MAX_COORDINATE, &y)) {
        return false;
      }

      float fx = legacy ? (float)(int)(float)x : (float)x;
      float fy = legacy ? (float)(int)(float)y : (float)y;

      d->points[npoints++] = (aoku_vec2){fx - head.x, fy - head.y};
    }

    if (end == e) {
      break;
    }

    p = end + 1;
  }

  // what a type written last would read as the point after it.
  d->points[npoints] = (aoku_vec2){};
  out->controls = b->ncontrols;
  out->ncontrols = 0;

  for (uint32_t i = 0; i < nsegments; i++) {
    const segment *seg = &d->segments[i];
    bool last = i == nsegments - 1;
    uint32_t stop = last ? npoints : d->segments[i + 1].start;

    if (!convert_segment(d, seg, stop - seg->start,
                         last ? nullptr : &d->points[stop], out)) {
      b->ncontrols = out->controls;
      return false;
    }
  }

  return true;
}

// lazer's readCustomSampleBanks: `normal:additions:custom:volume:file`, the
// last three left alone when only the banks are wanted.
static void sample_banks(aoku_sample *s, const char *p, const char *e,
                         bool only_banks) {
  uint32_t colons[8];
  int64_t n;

  if (p >= e) {
    return;
  }

  uint32_t count = aoku__split(p, e, ':', colons, countof(colons));
  const char *starts[5];
  const char *ends[5];

  for (uint32_t i = 0; i < 5; i++) {
    starts[i] = i == 0 ? p : i <= count ? p + colons[i - 1] + 1 : e;
    ends[i] = i < count ? p + colons[i] : e;
  }

  aoku_bank bank = aoku__int(starts[0], ends[0], &n) ? bank_of(n) : 0;
  aoku_bank additions =
    count >= 1 && aoku__int(starts[1], ends[1], &n) ? bank_of(n) : 0;

  s->own_bank = bank;
  s->own_addition_bank = additions ? additions : bank;

  if (only_banks) {
    return;
  }

  if (count >= 2) {
    s->own_custom = aoku__int(starts[2], ends[2], &n) ? (int32_t)n : 0;
  }

  if (count >= 3) {
    s->own_volume = aoku__int(starts[3], ends[3], &n) ? volume_of(n) : 0;
  }

  s->file = count >= 4 ? str_of(starts[4], ends[4]) : (aoku_str){};
}

// the sounds of the ends of the spans of a slider: the slider's own where
// the lists of the line say nothing.
static void node_samples(decoder *d, aoku_slider *s, const aoku_sample *own,
                         const fields *f) {
  uint32_t nodes = s->spans + 1;

  s->samples = cilo_arena_alloc_array(&d->b->arena, nodes, sizeof *s->samples,
                                      alignof(aoku_sample));
  s->nsamples = nodes;

  for (uint32_t i = 0; i < nodes; i++) {
    s->samples[i] = *own;
  }

  for (uint32_t list = 8; list <= 9 && list < f->count; list++) {
    const char *p = field_start(f, list);
    const char *e = field_end(f, list);

    for (uint32_t i = 0; i < nodes && p < e; i++) {
      const char *bar = aoku__find_in(p, e, '|');
      const char *stop = bar ? bar : e;
      int64_t n;

      if (list == 9) {
        sample_banks(&s->samples[i], p, stop, false);
      }
      else {
        // what is no number is no sound.
        s->samples[i].sounds = aoku__int(p, stop, &n) ? (uint8_t)n : 0;
      }

      p = bar ? bar + 1 : e;
    }
  }
}

static void object(decoder *d, const char *p, const char *e) {
  aoku_beatmap *b = d->b;
  fields f = fields_of(p, e);
  double x, y, time;
  int64_t type, sounds;

  if (f.count < 5 || b->nobjects == d->max_objects ||
      !number(field_start(&f, 0), field_end(&f, 0), MAX_COORDINATE, &x) ||
      !number(field_start(&f, 1), field_end(&f, 1), MAX_COORDINATE, &y) ||
      !number(field_start(&f, 2), field_end(&f, 2), MAX_VALUE, &time) ||
      !whole(field_start(&f, 3), field_end(&f, 3), &type) ||
      !whole(field_start(&f, 4), field_end(&f, 4), &sounds)) {
    return;
  }

  float fx = (float)x < 0 ? 0 : (float)x > 512 ? 512 : (float)x;
  float fy = (float)y < 0 ? 0 : (float)y > 512 ? 512 : (float)y;

  if (b->version < LAZER_VERSION) {
    fx = (float)(int)fx;
    fy = (float)(int)fy;
  }

  bool combo = type & 4;
  aoku_object o = {
    .time = time + d->offset,
    .at = {fx, fy},
    .combo_skip = combo ? (uint8_t)((type >> 4) & 7) : 0,
    .sounds = (uint8_t)sounds,
    .sample = {.sounds = (uint8_t)sounds},
  };

  o.end_time = o.time;
  o.end_at = o.at;

  if (type & 1) {
    o.kind = AOKU_CIRCLE;
    o.new_combo = combo || !b->nobjects || d->after_spinner;

    if (f.count > 5) {
      sample_banks(&o.sample, field_start(&f, 5), field_end(&f, 5), false);
    }
  }
  else if (type & 2) {
    int64_t slides;
    aoku_slider s = {};

    if (f.count < 7 || !whole(field_start(&f, 6), field_end(&f, 6), &slides) ||
        slides > 9000 ||
        !path(d, field_start(&f, 5), field_end(&f, 5), o.at, &s)) {
      return;
    }

    if (f.count > 7) {
      if (!number(field_start(&f, 7), field_end(&f, 7), MAX_COORDINATE,
                  &s.length)) {
        b->ncontrols = s.controls;
        return;
      }

      s.length = s.length > 0 ? s.length : 0;
    }

    s.spans = slides > 1 ? (uint32_t)slides : 1;

    if (f.count > 10) {
      sample_banks(&o.sample, field_start(&f, 10), field_end(&f, 10), true);
    }

    node_samples(d, &s, &o.sample, &f);
    o.kind = AOKU_SLIDER;
    o.new_combo = combo || !b->nobjects || d->after_spinner;
    o.slider = b->nsliders;
    b->sliders[b->nsliders++] = s;
  }
  else if (type & 8) {
    double end;

    if (f.count < 6 ||
        !number(field_start(&f, 5), field_end(&f, 5), MAX_VALUE, &end)) {
      return;
    }

    end += d->offset;
    o.kind = AOKU_SPINNER;
    o.end_time = end > o.time ? end : o.time;
    o.at = o.end_at = (aoku_vec2){AOKU_FIELD_WIDTH / 2, AOKU_FIELD_HEIGHT / 2};
    o.new_combo = combo;

    if (f.count > 6) {
      sample_banks(&o.sample, field_start(&f, 6), field_end(&f, 6), false);
    }
  }
  else {
    return;
  }

  d->after_spinner = o.kind == AOKU_SPINNER;
  b->objects[b->nobjects++] = o;
}

static int by_start(const void *a, const void *b) {
  const aoku_object *x = a;
  const aoku_object *y = b;

  if (x->time != y->time) {
    return x->time < y->time ? -1 : 1;
  }

  // `stack` holds the order they were written in while they are sorted.
  return x->stack < y->stack ? -1 : x->stack > y->stack;
}

static void sort_objects(aoku_beatmap *b) {
  bool sorted = true;

  for (uint32_t i = 1; i < b->nobjects && sorted; i++) {
    sorted = b->objects[i - 1].time <= b->objects[i].time;
  }

  if (sorted) {
    return;
  }

  for (uint32_t i = 0; i < b->nobjects; i++) {
    b->objects[i].stack = (int32_t)i;
  }

  qsort(b->objects, b->nobjects, sizeof *b->objects, by_start);

  for (uint32_t i = 0; i < b->nobjects; i++) {
    b->objects[i].stack = 0;
  }
}

/* ========================================================================== */
/* the file.                                                                  */
/* ========================================================================== */

static void line(decoder *d, section in, const char *p, const char *e) {
  if (in == SECTION_EVENTS) {
    event(d, p, e);
    return;
  }

  if (in == SECTION_TIMING) {
    timing(d, p, e);
    return;
  }

  if (in == SECTION_OBJECTS) {
    object(d, p, e);
    return;
  }

  const char *colon = aoku__find_in(p, e, ':');
  const char *k = p;
  const char *ke = colon;
  const char *v = colon < e ? colon + 1 : e;
  const char *ve = e;

  aoku__trim(&k, &ke);
  aoku__trim(&v, &ve);

  switch (in) {
    case SECTION_GENERAL:
      general(d, k, ke, v, ve);
      break;

    case SECTION_METADATA:
      metadata(d, k, ke, v, ve);
      break;

    case SECTION_DIFFICULTY:
      difficulty(d, k, ke, v, ve);
      break;

    case SECTION_COLOURS:
      colour(d, k, ke, v, ve);
      break;

    default:
      break;
  }
}

static section section_of(const char *p, const char *e) {
  static const struct {
    const char *name;
    section is;
  } known[] = {
    {"General", SECTION_GENERAL},       {"Metadata", SECTION_METADATA},
    {"Difficulty", SECTION_DIFFICULTY}, {"Events", SECTION_EVENTS},
    {"TimingPoints", SECTION_TIMING},   {"Colours", SECTION_COLOURS},
    {"HitObjects", SECTION_OBJECTS},
  };

  for (size_t i = 0; i < countof(known); i++) {
    if (is(p, e, known[i].name)) {
      return known[i].is;
    }
  }

  return SECTION_OTHER;
}

// where a `//` comment starts in a line, its end when it has none. one at the
// very start is no comment here, such lines are skipped whole before.
static const char *comment(const char *p, const char *e) {
  for (const char *at = p + 1; at < e; at++) {
    at = aoku__find_in(at, e, '/');

    if (at + 1 < e && at[1] == '/') {
      return at;
    }
  }

  return e;
}

aoku_error aoku_beatmap_decode(aoku_beatmap *b, const char *source,
                               size_t len) {
  *b = (aoku_beatmap){
    .preview = -1,
    .stack_leniency = 0.7f,
    .hp = 5,
    .cs = 5,
    .od = 5,
    .ar = 5,
    .slider_multiplier = 1.4,
    .slider_tick_rate = 1,
  };

  // the strings of the beatmap point into this copy, and the scan reads past
  // its end into newlines.
  char *text = cilo_arena_alloc(&b->arena, len + AOKU_PAD, 16);

  memcpy(text, source, len);
  memset(text + len, '\n', AOKU_PAD);
  b->text = (aoku_str){text, (uint32_t)len};

  const char *p = text;
  const char *end = text + len;

  if (len >= 3 && !memcmp(p, "\xef\xbb\xbf", 3)) {
    p += 3;
  }

  // the first line that says anything names the format.
  static const char magic[] = "osu file format v";

  for (;;) {
    if (p >= end) {
      cilo_arena_drop(&b->arena);
      return AOKU_ERROR_FORMAT;
    }

    const char *nl = aoku__find(p, '\n');
    const char *s = p;
    const char *e = nl;

    aoku__trim(&s, &e);
    p = nl + 1;

    if (s == e) {
      continue;
    }

    const char *at = nullptr;

    for (const char *c = s; c + sizeof magic - 1 <= e; c++) {
      if (!memcmp(c, magic, sizeof magic - 1)) {
        at = c + sizeof magic - 1;
        break;
      }
    }

    int64_t version;

    if (!at || !aoku__int(at, e, &version) || version < 1) {
      cilo_arena_drop(&b->arena);
      return AOKU_ERROR_FORMAT;
    }

    b->version = (uint32_t)version;
    break;
  }

  // every array is sized once from what the text can hold at most: an object
  // or a timing a line, a control point a bar and two more a slider.
  uint32_t lines = (uint32_t)aoku__count(p, end, '\n') + 1;
  uint32_t bars = (uint32_t)aoku__count(p, end, '|');
  decoder d = {
    .b = b,
    .offset = b->version < 5 ? EARLY_OFFSET : 0,
    .max_objects = lines,
    .max_controls = bars + lines * 2,
    .max_raws = lines,
    .volume = 100,
  };

  b->objects = cilo_arena_alloc(&b->arena, (size_t)lines * sizeof *b->objects,
                                alignof(aoku_object));
  b->sliders = cilo_arena_alloc(&b->arena, (size_t)lines * sizeof *b->sliders,
                                alignof(aoku_slider));
  b->breaks = cilo_arena_alloc(&b->arena, (size_t)lines * sizeof *b->breaks,
                               alignof(aoku_break));
  b->controls =
    cilo_arena_alloc(&b->arena, (size_t)d.max_controls * sizeof *b->controls,
                     alignof(aoku_control));
  d.raws = malloc((size_t)lines * sizeof *d.raws);

  if (!d.raws) {
    cilo_oom((size_t)lines * sizeof *d.raws);
  }

  defer {
    free(d.raws);
    free(d.points);
    free(d.segments);
    free(d.vertices);
  }

  section in = SECTION_NONE;

  while (p < end) {
    const char *nl = aoku__find(p, '\n');
    const char *s = p;
    const char *e = nl < end ? nl : end;

    p = nl + 1;

    // blank lines and whole line comments say nothing.
    const char *first = s;

    while (first < e && aoku__space(*first)) {
      first++;
    }

    if (first == e || (first + 1 < e && first[0] == '/' && first[1] == '/')) {
      continue;
    }

    // metadata may hold `//` as part of a title.
    if (in != SECTION_METADATA) {
      e = comment(s, e);
    }

    while (e > s && aoku__space(e[-1])) {
      e--;
    }

    if (e > s && *s == '[' && e[-1] == ']') {
      in = section_of(s + 1, e - 1);
      continue;
    }

    line(&d, in, s, e);
  }

  resolve_timings(&d);
  sort_objects(b);
  return AOKU_OK;
}

aoku_error aoku_beatmap_load(aoku_beatmap *b, const char *path) {
  int fd = open(path, O_RDONLY | O_CLOEXEC);

  if (fd < 0) {
    return AOKU_ERROR_IO;
  }

  defer {
    close(fd);
  }

  struct stat st;

  if (fstat(fd, &st) || st.st_size < 0) {
    return AOKU_ERROR_IO;
  }

  size_t len = (size_t)st.st_size;
  char *text = malloc(len ? len : 1);

  if (!text) {
    return AOKU_ERROR_IO;
  }

  defer {
    free(text);
  }

  for (size_t got = 0; got < len;) {
    ssize_t n = read(fd, text + got, len - got);

    if (n <= 0) {
      return AOKU_ERROR_IO;
    }

    got += (size_t)n;
  }

  return aoku_beatmap_decode(b, text, len);
}

void aoku_beatmap_free(aoku_beatmap *b) {
  cilo_arena_drop(&b->arena);
  *b = (aoku_beatmap){};
}

const aoku_timing *aoku_timing_at(const aoku_beatmap *b, double time) {
  uint32_t lo = 0;
  uint32_t hi = b->ntimings;

  // the last one at or before `time`.
  while (lo < hi) {
    uint32_t mid = lo + (hi - lo) / 2;

    if (b->timings[mid].time <= time) {
      lo = mid + 1;
    }
    else {
      hi = mid;
    }
  }

  return lo ? &b->timings[lo - 1] : &b->lead;
}

const aoku_timing *aoku_sample_timing_at(const aoku_beatmap *b, double time) {
  const aoku_timing *t = aoku_timing_at(b, time);

  return t != &b->lead ? t : b->ntimings ? &b->timings[0] : nullptr;
}

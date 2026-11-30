#include "hitsounds.h"

#include "resources.h"
#include "sound.h"

#include <ctype.h>
#include <math.h>
#include <stdcountof.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// lazer's SAMPLE_CONCURRENCY: a sound is heard this many times at once, the
// oldest giving way.
static constexpr uint32_t CONCURRENCY = 6;
// lazer's MINIMUM_SAMPLE_VOLUME, out of 100.
static constexpr float QUIETEST = 5;
// sliders followed at once.
static constexpr uint32_t SLIDES = 4;
// how far past the first object not judged a slider is looked for.
static constexpr uint32_t AHEAD = 32;
// lazer's spinner: turns between what it asks and its first bonus, the
// milliseconds its sound comes and goes in, and the pitch of that sound
// as it fills, from the first game.
static constexpr uint32_t BONUS_GAP = 2;
static constexpr double SPIN_IN = 300;
static constexpr double SPIN_OUT = 240;
static constexpr float SPIN_LOW = 20000.0f / 44100;
static constexpr float SPIN_RISE = 40000.0f / 44100;
static constexpr float SPIN_HIGH = 100000.0f / 44100;
// degrees the spinner shown is behind the one turned for it to be spinning.
static constexpr float SPINNING = 10;
// lazer's ComboEffects: a combo over this is always heard breaking.
static constexpr uint32_t BREAK_OVER = 20;

// nothing is heard, and nothing further is asked.
static constexpr int32_t SILENT = -1;
static constexpr int32_t MISSING = -2;

static const char *const BANKS[] = {"normal", "normal", "soft", "drum"};
static const char *const KINDS[] = {".wav", ".mp3", ".ogg"};

// a sound read, by where it came from, and the voices it is heard on.
typedef struct {
  char from[96];
  ciren_sound *sound;
  ciren_voice voices[CONCURRENCY];
  uint32_t turn;
} source;

// what a sound asked for turned out to be.
typedef struct {
  char asked[200];
  int32_t source;
} answer;

// a skin of the kind the first game had: its files, the folder of lazer's
// resources that fills in for them, and what its skin.ini says.
typedef struct {
  const library_file *files;
  uint32_t count;
  const char *built;
  // it leaves out the normal sound under the others.
  bool unlayered;
  // it names its own sets of sounds by a number.
  bool numbered;
} legacy;

typedef struct {
  uint32_t object;
  bool wanted;
  ciren_voice slide, whistle;
} slide;

struct hitsounds {
  ciren *audio;
  const storage *st;
  hitsounds_settings set;

  source *sources;
  uint32_t nsources;
  answer *answers;
  uint32_t nanswers;

  library_skin_kind kind;
  legacy skin, map;
  library_file *map_files;
  // what the skin and the beatmap say of the pitch of a spinner, 0 when
  // nothing, 1 for steady and 2 for rising.
  uint8_t skin_rises, map_rises;

  slide slides[SLIDES];
  // the spinner turned: which, its sound, how loud that goes from and to
  // since when, and the turn shown catching up with the one made.
  int64_t spinner;
  ciren_voice spin;
  double spin_from, spin_to, spin_since, spin_over;
  bool spinning;
  double shown;
  uint32_t spins;
  double last;
  uint32_t combo;
  bool broke;
};

/* ========================================================================== */
/* files.                                                                     */
/* ========================================================================== */

// what a skin.ini says of `key`: 0 when nothing, 1 for no and 2 for yes, as
// lazer reads a flag written as a word or as a number.
static uint8_t ini_flag(const hitsounds *h, const library_file *files,
                        uint32_t count, const char *key) {
  const char *hash = library_file_named(files, count, "skin.ini");
  char path[1200];
  char line[512];
  uint8_t said = 0;

  if (!hash || !storage_file(h->st, hash, path, sizeof path)) {
    return 0;
  }

  FILE *f = fopen(path, "r");

  if (!f) {
    return 0;
  }

  while (fgets(line, sizeof line, f)) {
    char *at = line + strspn(line, " \t");
    char *colon = strchr(at, ':');
    size_t len = strlen(key);

    if (!colon || strncmp(at, key, len) ||
        at + len + strspn(at + len, " \t") != colon) {
      continue;
    }

    char *value = colon + 1 + strspn(colon + 1, " \t");

    said = !strncasecmp(value, "true", 4)    ? 2
           : !strncasecmp(value, "false", 5) ? 1
           : atoi(value)                     ? 2
                                             : 1;
  }

  fclose(f);
  return said;
}

// the sound at `from`, read once: a file of the store when `path`, one built
// in otherwise.
static int32_t source_of(hitsounds *h, const char *from, const char *path) {
  for (uint32_t i = 0; i < h->nsources; i++) {
    if (!strcmp(h->sources[i].from, from)) {
      return (int32_t)i;
    }
  }

  source *grown = realloc(h->sources, (h->nsources + 1) * sizeof *grown);

  if (!grown) {
    return SILENT;
  }

  h->sources = grown;

  source *s = &h->sources[h->nsources];

  *s = (source){};
  snprintf(s->from, sizeof s->from, "%s", from);
  // a file that cannot be read is there all the same, and silent.
  s->sound = path ? ciren_load(h->audio, path) : sound_built(h->audio, from);
  return (int32_t)h->nsources++;
}

// lazer's sample stores: the name as it is, then as a wav, an mp3 and an
// ogg.
static int32_t from_files(hitsounds *h, const library_file *files,
                          uint32_t count, const char *name) {
  char file[256];
  char path[1200];

  for (int32_t kind = -1; kind < (int32_t)countof(KINDS); kind++) {
    snprintf(file, sizeof file, "%s%s", name, kind < 0 ? "" : KINDS[kind]);

    for (char *c = file; *c; c++) {
      *c = *c == '\\' ? '/' : (char)tolower((unsigned char)*c);
    }

    const char *hash = library_file_named(files, count, file);

    if (hash && storage_file(h->st, hash, path, sizeof path)) {
      return source_of(h, hash, path);
    }
  }

  return MISSING;
}

static int32_t from_built(hitsounds *h, const char *folder, const char *name) {
  char file[256];

  for (uint32_t kind = 0; kind < 2; kind++) {
    snprintf(file, sizeof file, "%s%s%s", folder, name, KINDS[kind]);

    if (resource_find(file)) {
      return source_of(h, file, nullptr);
    }
  }

  return MISSING;
}

/* ========================================================================== */
/* which file a sound is.                                                     */
/* ========================================================================== */

// a sound asked for: lazer's lookup names in their order, the number of its
// own set when it has one, and the name it has without a bank, which a hit
// sound falls back on.
typedef struct {
  char names[6][128];
  uint32_t count;
  char number[12];
  const char *plain;
  bool layered;
  // it may be the beatmap's.
  bool of_map;
} asked;

static bool ends_with(const char *s, const char *end) {
  size_t a = strlen(s);
  size_t b = strlen(end);

  return a >= b && !strcmp(s + a - b, end);
}

// lazer's LegacySkin.GetSample, under its LegacySkinTransformer.
static int32_t in_legacy(hitsounds *h, const legacy *l, const asked *a) {
  if (a->layered && l->unlayered) {
    return SILENT;
  }

  for (uint32_t i = 0; i <= a->count * 2; i++) {
    const char *name;

    if (i == a->count * 2) {
      // the name without a bank comes last, for a hit sound.
      if (!a->plain) {
        break;
      }

      name = a->plain;
    }
    else {
      // each as it is, then without its folder.
      name = a->names[i / 2];

      if (i % 2) {
        const char *slash = strrchr(name, '/');

        if (!slash) {
          continue;
        }

        name = slash + 1;
      }

      // a set with a number is only ever asked of a skin that numbers its
      // own, and by that number.
      if (a->number[0] && ends_with(name, a->number) != l->numbered) {
        continue;
      }
    }

    int32_t found = from_files(h, l->files, l->count, name);

    if (found == MISSING && l->built) {
      found = from_built(h, l->built, name);
    }

    if (found != MISSING) {
      return found;
    }
  }

  return MISSING;
}

// lazer's own skins: the files of a copy of one, then its folders of the
// resources in turn.
static int32_t in_own(hitsounds *h, const library_file *files, uint32_t count,
                      const char *const *folders, const asked *a) {
  for (uint32_t i = 0; i < a->count; i++) {
    const char *name = a->names[i];
    const char *piece = strncmp(name, "Gameplay/", 9) ? nullptr : name + 9;
    int32_t found = from_files(h, files, count, name);

    for (const char *const *f = folders; found == MISSING && *f; f++) {
      // the folder of a skin is under Gameplay, where the name says so.
      found = **f && piece ? from_built(h, *f, piece)
                           : from_built(h, "Samples/", name);
    }

    if (found != MISSING) {
      return found;
    }
  }

  return MISSING;
}

// every skin lazer asks in turn: the beatmap, the one in use, then its own.
static int32_t find(hitsounds *h, const asked *a) {
  static const char *const ARGON_PRO[] = {
    "Samples/Gameplay/ArgonPro/", "Samples/Gameplay/Argon/", "", nullptr};
  static const char *const ARGON[] = {"Samples/Gameplay/Argon/", "", nullptr};
  static const char *const TRIANGLES[] = {"", nullptr};
  static const legacy CLASSIC = {.built = "Skins/Legacy/"};
  int32_t found = MISSING;

  if (h->set.beatmap_sounds && a->of_map) {
    found = in_legacy(h, &h->map, a);
  }

  if (found != MISSING) {
    return found;
  }

  switch (h->kind) {
    case LIBRARY_SKIN_ARGON_PRO:
      found = in_own(h, h->skin.files, h->skin.count, ARGON_PRO, a);
      break;

    case LIBRARY_SKIN_ARGON:
      found = in_own(h, h->skin.files, h->skin.count, ARGON, a);
      break;

    case LIBRARY_SKIN_TRIANGLES:
      found = in_own(h, h->skin.files, h->skin.count, TRIANGLES, a);
      break;

    default:
      found = in_legacy(h, &h->skin, a);

      // a legacy skin has lazer's classic one behind it.
      if (found == MISSING && h->kind != LIBRARY_SKIN_CLASSIC) {
        found = in_legacy(h, &CLASSIC, a);
      }

      break;
  }

  if (found == MISSING && h->kind != LIBRARY_SKIN_TRIANGLES) {
    found = in_own(h, nullptr, 0, TRIANGLES, a);
  }

  return found == MISSING ? SILENT : found;
}

// the answer for `key`, asked once.
static int32_t answered(hitsounds *h, const char *key, const asked *a) {
  for (uint32_t i = 0; i < h->nanswers; i++) {
    if (!strcmp(h->answers[i].asked, key)) {
      return h->answers[i].source;
    }
  }

  int32_t found = find(h, a);
  answer *grown = realloc(h->answers, (h->nanswers + 1) * sizeof *grown);

  if (grown) {
    h->answers = grown;
    snprintf(grown[h->nanswers].asked, sizeof grown->asked, "%s", key);
    grown[h->nanswers++].source = found;
  }

  return found;
}

// lazer's HitSampleInfo: `name` of `bank`, of the set `s` names. one made
// `of_normal`, from the normal sound, is left out by the skins that leave
// that one out, and stays the file that one is.
static int32_t hit_sound(hitsounds *h, const aoku_sample *s, const char *name,
                         uint8_t bank, bool of_normal) {
  asked a = {.plain = name, .of_map = s->custom >= 1};
  char key[200];
  const char *of = BANKS[bank < countof(BANKS) ? bank : 0];
  int32_t custom = s->custom;

  if (of_normal && s->file.len) {
    const char *dot = memchr(s->file.at, '.', s->file.len);
    uint32_t len = s->file.len;

    // the last dot starts the extension.
    for (const char *c = dot; c && c < s->file.at + len; c++) {
      dot = *c == '.' ? c : dot;
    }

    snprintf(a.names[a.count++], sizeof *a.names, "%.*s", (int)len, s->file.at);
    snprintf(a.names[a.count++], sizeof *a.names, "%.*s",
             (int)(dot ? dot - s->file.at : len), s->file.at);
    // what is left is the normal sound of the normal bank.
    name = a.plain = "hitnormal";
    of = BANKS[AOKU_BANK_NORMAL];
    custom = 1;
  }
  else {
    a.layered = of_normal && s->layered;
  }

  if (custom >= 2) {
    snprintf(a.number, sizeof a.number, "%d", custom);
    snprintf(a.names[a.count++], sizeof *a.names, "Gameplay/%s-%s%s", of, name,
             a.number);
  }

  snprintf(a.names[a.count++], sizeof *a.names, "Gameplay/%s-%s", of, name);
  snprintf(a.names[a.count++], sizeof *a.names, "Gameplay/%s", name);
  snprintf(key, sizeof key, "%s|%d|%d|%s", a.names[0], custom, a.layered,
           a.number);
  return answered(h, key, &a);
}

// the bank and the set of whatever is made from the others of an object:
// those of its first other sound, of its normal one without any.
static uint8_t addition_bank(const aoku_sample *s) {
  return s->sounds & ~AOKU_SOUND_NORMAL & 0xf ? s->addition_bank : s->bank;
}

// the bonus of a spinner: made from the first other sound, from the normal
// one without any.
static int32_t bonus(hitsounds *h, const aoku_sample *s) {
  return hit_sound(h, s, "spinnerbonus", addition_bank(s),
                   !(s->sounds & ~AOKU_SOUND_NORMAL & 0xf));
}

// a sound that is no hit sound, like the combo breaking.
static int32_t other_sound(hitsounds *h, const char *name) {
  asked a = {.count = 1, .of_map = true};

  snprintf(a.names[0], sizeof *a.names, "%s", name);
  return answered(h, name, &a);
}

// lazer's SpinnerBonusMaxSampleInfo: its own names, then those of the bonus.
// it is never the beatmap's.
static int32_t most_bonus(hitsounds *h, const aoku_sample *s) {
  static const char *const NAMES[] = {"spinnerbonus-max", "spinnerbonus"};
  asked a = {.plain = NAMES[0]};
  bool file = s->file.len;
  const char *of = BANKS[!file && s->bank < countof(BANKS) ? s->bank : 0];
  char key[200];

  if (!file && s->custom >= 2) {
    snprintf(a.number, sizeof a.number, "%d", s->custom);
  }

  for (uint32_t i = 0; i < countof(NAMES); i++) {
    if (a.number[0]) {
      snprintf(a.names[a.count++], sizeof *a.names, "Gameplay/%s-%s%s", of,
               NAMES[i], a.number);
    }

    snprintf(a.names[a.count++], sizeof *a.names, "Gameplay/%s-%s", of,
             NAMES[i]);
    snprintf(a.names[a.count++], sizeof *a.names, "Gameplay/%s", NAMES[i]);
  }

  snprintf(key, sizeof key, "most|%s|%s", of, a.number);
  return answered(h, key, &a);
}

/* ========================================================================== */
/* hearing them.                                                              */
/* ========================================================================== */

static float loudness(uint8_t volume) {
  return fmaxf(volume, QUIETEST) / 100;
}

// lazer's CalculateSamplePlaybackBalance, `x` across the playfield.
static float balance(const hitsounds *h, float x) {
  return roundf(h->set.positional * 2 * (x / AOKU_FIELD_WIDTH - 0.5f) * 100) /
         100;
}

static ciren_voice hear(hitsounds *h, int32_t which, float gain, float pan,
                        bool loop, float rate) {
  if (which < 0 || !h->sources[which].sound || (gain <= 0 && !loop)) {
    return 0;
  }

  source *s = &h->sources[which];
  uint32_t slot = CONCURRENCY;

  // a voice that is over is taken first, the oldest otherwise.
  for (uint32_t i = 0; i < CONCURRENCY && slot == CONCURRENCY; i++) {
    if (!ciren_playing(h->audio, s->voices[i])) {
      slot = i;
    }
  }

  if (slot == CONCURRENCY) {
    slot = s->turn;
    ciren_stop(h->audio, s->voices[slot]);
    s->turn = (s->turn + 1) % CONCURRENCY;
  }

  s->voices[slot] =
    CIREN_PLAY(h->audio, s->sound, .gain = gain, .silent = gain <= 0,
               .pan = pan, .loop = loop, .rate = rate);
  return s->voices[slot];
}

// every sound of `s`: the normal one, or its file, and the others asked for.
static void hear_sample(hitsounds *h, const aoku_sample *s, float gain,
                        float pan, bool only_load) {
  static const struct {
    uint8_t bit;
    const char *name;
  } OTHERS[] = {{AOKU_SOUND_FINISH, "hitfinish"},
                {AOKU_SOUND_WHISTLE, "hitwhistle"},
                {AOKU_SOUND_CLAP, "hitclap"}};

  int32_t which[4];
  uint32_t n = 0;

  which[n++] = hit_sound(h, s, "hitnormal", s->bank, true);

  for (uint32_t i = 0; i < countof(OTHERS); i++) {
    if (s->sounds & OTHERS[i].bit) {
      which[n++] = hit_sound(h, s, OTHERS[i].name, s->addition_bank, false);
    }
  }

  for (uint32_t i = 0; i < n && !only_load; i++) {
    hear(h, which[i], gain * loudness(s->volume), pan, false, 1);
  }
}

static bool classic_tails(const aoku_play *p) {
  const aoku_mods *m = &p->map->mods;

  return m->on & AOKU_MOD_BIT(AOKU_MOD_CL) &&
         m->values[AOKU_MOD_CL][AOKU_CL_TAIL_SAMPLE];
}

// across the middle of the body of a slider, where lazer hears its end.
static float body_middle(const aoku_play *p, uint32_t object) {
  const aoku_beatmap *b = p->map;
  const aoku_slider *s = &b->sliders[b->objects[object].slider];
  float low = 0;
  float high = 0;

  for (uint32_t i = 0; i < s->npoints; i++) {
    float x = b->points[s->points + i].x;

    low = fminf(low, x);
    high = fmaxf(high, x);
  }

  return aoku_play_position(p, object).x + (low + high) / 2;
}

void hitsounds_judged(hitsounds *h, const aoku_play *p, const aoku_judgement *j,
                      float gain) {
  const aoku_beatmap *b = p->map;
  const aoku_object *o = &b->objects[j->object];
  bool hit = j->result == AOKU_RESULT_MEH || j->result == AOKU_RESULT_OK ||
             j->result == AOKU_RESULT_GREAT ||
             j->result == AOKU_RESULT_TICK_HIT ||
             j->result == AOKU_RESULT_IGNORE_HIT;
  float pan = balance(h, j->at.x);

  if (j->shake) {
    return;
  }

  if (o->kind == AOKU_SPINNER) {
    if (j->result == AOKU_RESULT_SPIN_BONUS) {
      hear(h, bonus(h, &o->sample), gain * loudness(o->sample.volume), 0, false,
           1);
    }
    else if (j->part == AOKU_PART_OBJECT && hit) {
      hear_sample(h, &o->sample, gain, 0, false);
    }

    return;
  }

  if (o->kind == AOKU_CIRCLE) {
    if (hit) {
      hear_sample(h, &o->sample, gain, pan, false);
    }

    return;
  }

  const aoku_slider *s = &b->sliders[o->slider];

  if (!s->nsamples) {
    return;
  }

  switch (j->part) {
    case AOKU_PART_HEAD:
      if (hit) {
        hear_sample(h, &s->samples[0], gain, pan, false);
      }

      break;

    case AOKU_PART_REPEAT:
      if (hit) {
        uint32_t node = j->span + 1;

        hear_sample(h, &s->samples[node < s->nsamples ? node : s->nsamples - 1],
                    gain, pan, false);
      }

      break;

    case AOKU_PART_TICK:
      if (hit) {
        hear(h, hit_sound(h, &o->sample, "slidertick", o->sample.bank, true),
             gain * loudness(o->sample.volume), pan, false, 1);
      }

      break;

    case AOKU_PART_OBJECT:
      // the slider itself sounds its tail, once it ended with anything hit:
      // only when the tail was, unless classic says always.
      if (hit && (p->states[j->object].tail_hit || classic_tails(p))) {
        hear_sample(h, &s->samples[s->nsamples - 1], gain,
                    balance(h, body_middle(p, j->object)), false);
      }

      break;

    default:
      break;
  }
}

static void end_slide(hitsounds *h, slide *s) {
  ciren_stop(h->audio, s->slide);
  ciren_stop(h->audio, s->whistle);
  *s = (slide){};
}

// the sounds of following a slider, from its start for as long as it is.
static void slides(hitsounds *h, const aoku_play *p, double time, float gain,
                   bool paused) {
  const aoku_beatmap *b = p->map;

  for (uint32_t i = 0; i < SLIDES; i++) {
    h->slides[i].wanted = false;
  }

  for (uint32_t i = p->first;
       !paused && i < b->nobjects && i < p->first + AHEAD; i++) {
    const aoku_object *o = &b->objects[i];

    if (o->time > time) {
      break;
    }

    if (o->kind != AOKU_SLIDER || p->states[i].done || !p->states[i].tracking ||
        time >= o->end_time) {
      continue;
    }

    slide *s = nullptr;

    for (uint32_t k = 0; k < SLIDES; k++) {
      slide *at = &h->slides[k];
      bool taken = at->slide || at->whistle;

      if (taken && at->object == i) {
        s = at;
        break;
      }

      s = !s && !taken ? at : s;
    }

    if (!s) {
      continue;
    }

    float pan = balance(h, aoku_play_ball(p, i, time).x);
    float loud = gain * loudness(o->sample.volume);

    if (!s->slide && !s->whistle) {
      s->object = i;
      s->slide =
        hear(h, hit_sound(h, &o->sample, "sliderslide", o->sample.bank, true),
             loud, pan, true, 1);

      if (o->sample.sounds & AOKU_SOUND_WHISTLE) {
        s->whistle = hear(h,
                          hit_sound(h, &o->sample, "sliderwhistle",
                                    o->sample.addition_bank, false),
                          loud, pan, true, 1);
      }

      // nothing to hear: the slot is free again.
      if (!s->slide && !s->whistle) {
        continue;
      }
    }

    s->wanted = true;

    for (uint32_t v = 0; v < 2; v++) {
      ciren_voice voice = v ? s->whistle : s->slide;

      ciren_voice_gain(h->audio, voice, loud);
      ciren_voice_pan(h->audio, voice, pan);
    }
  }

  for (uint32_t i = 0; i < SLIDES; i++) {
    if (!h->slides[i].wanted && (h->slides[i].slide || h->slides[i].whistle)) {
      end_slide(h, &h->slides[i]);
    }
  }
}

static double spin_loud(const hitsounds *h, double time) {
  double span = h->spin_to > h->spin_from ? SPIN_IN : SPIN_OUT;
  double t = (time - h->spin_since) / span;

  t = t < 0 ? 0 : t > 1 ? 1 : t;
  return h->spin_from + (h->spin_to - h->spin_from) * t;
}

static void spin_to(hitsounds *h, double to, double time) {
  h->spin_from = spin_loud(h, time);
  h->spin_to = to;
  h->spin_since = time;
}

static void end_spin(hitsounds *h) {
  ciren_stop(h->audio, h->spin);
  h->spin = 0;
  h->spinner = -1;
  h->spinning = false;
  h->spin_from = h->spin_to = 0;
  h->spin_over = NAN;
}

// lazer's DrawableSpinner: its sound comes in while it turns and goes out
// when it does not, higher as it fills, and each turn past its last bonus
// is heard.
static void spinner(hitsounds *h, const aoku_play *p, double time, float gain,
                    bool paused) {
  const aoku_beatmap *b = p->map;
  int64_t now = -1;

  for (uint32_t i = p->first; i < b->nobjects && i < p->first + AHEAD; i++) {
    const aoku_object *o = &b->objects[i];

    if (o->time > time) {
      break;
    }

    if (o->kind == AOKU_SPINNER && !p->states[i].done && time < o->end_time) {
      now = i;
      break;
    }
  }

  // the one before is over: its sound goes out, then stops.
  if (h->spinner >= 0 && now != h->spinner) {
    if (now >= 0 || !h->spin || paused) {
      end_spin(h);
    }
    else {
      if (isnan(h->spin_over)) {
        h->spinning = false;
        spin_to(h, 0, time);
        h->spin_over = time + SPIN_OUT;
      }

      if (time >= h->spin_over || time < h->spin_since) {
        end_spin(h);
      }
    }
  }

  if (now >= 0 && h->spinner < 0) {
    h->spinner = now;
    h->shown = p->states[now].spin * 180 / M_PI;
    h->spins = p->states[now].spins;
  }

  if (paused) {
    if (h->spin) {
      ciren_stop(h->audio, h->spin);
      h->spin = 0;
    }

    return;
  }

  if (h->spinner < 0) {
    return;
  }

  const aoku_object *o = &b->objects[h->spinner];
  const aoku_state *st = &p->states[h->spinner];
  float loud = gain * loudness(o->sample.volume);

  if (now == h->spinner) {
    double turned = st->spin * 180 / M_PI;
    double elapsed = fabs(time - h->last);
    bool spinning = fabs(turned - h->shown) > SPINNING;

    // what is shown comes closer by a hundredth every millisecond.
    h->shown = turned + (h->shown - turned) * pow(0.99, elapsed);

    if (spinning != h->spinning) {
      h->spinning = spinning;
      spin_to(h, spinning ? 1 : 0, time);
    }

    if (spinning && !h->spin) {
      // a file in place of the normal sound is this one too.
      h->spin =
        hear(h, hit_sound(h, &o->sample, "spinnerspin", o->sample.bank, true),
             0, 0, true, SPIN_LOW);
    }

    // the turns past the last bonus still sound like one.
    uint32_t most = st->spins_required + BONUS_GAP + st->spins_bonus;

    for (; h->spins < st->spins; h->spins++) {
      if (h->spins + 1 > most) {
        hear(h, most_bonus(h, &o->sample), loud, 0, false, 1);
      }
    }
  }

  if (h->spin) {
    uint8_t rises = h->set.beatmap_skins && h->map_rises ? h->map_rises
                    : h->skin_rises                      ? h->skin_rises
                                                         : 2;
    double filled =
      st->spins_required ? st->spin / (2 * M_PI) / st->spins_required : 1;

    ciren_voice_gain(h->audio, h->spin, loud * (float)spin_loud(h, time));
    ciren_voice_rate(
      h->audio, h->spin,
      rises == 2 ? fminf(SPIN_HIGH, SPIN_LOW + (float)filled * SPIN_RISE) : 1);
  }
}

void hitsounds_frame(hitsounds *h, const aoku_play *p, double time, float gain,
                     float effects, bool paused) {
  slides(h, p, time, gain, paused);
  spinner(h, p, time, gain, paused);
  h->last = time;

  // lazer's ComboEffects.
  if (!p->combo && h->combo &&
      (h->combo > BREAK_OVER || (h->set.first_break && !h->broke))) {
    h->broke = true;

    if (!paused) {
      hear(h, other_sound(h, "Gameplay/combobreak"), effects, 0, false, 1);
    }
  }

  h->combo = p->combo;
}

/* ========================================================================== */
/* the skin and the beatmap.                                                  */
/* ========================================================================== */

static void forget(hitsounds *h) {
  hitsounds_stop(h);

  for (uint32_t i = 0; i < h->nsources; i++) {
    ciren_sound_free(h->audio, h->sources[i].sound);
  }

  free(h->sources);
  free(h->answers);
  h->sources = nullptr;
  h->answers = nullptr;
  h->nsources = h->nanswers = 0;
}

hitsounds *hitsounds_new(ciren *audio) {
  hitsounds *h = calloc(1, sizeof *h);

  if (h) {
    h->audio = audio;
    h->spinner = -1;
    h->set = (hitsounds_settings){.beatmap_sounds = true,
                                  .beatmap_skins = true,
                                  .positional = 0.2f,
                                  .first_break = true};
    h->map.numbered = true;
  }

  return h;
}

void hitsounds_free(hitsounds *h) {
  if (h) {
    forget(h);
    library_files_free(h->map_files, h->map.count);
    free(h);
  }
}

void hitsounds_set(hitsounds *h, const hitsounds_settings *s) {
  if (h->set.beatmap_sounds != s->beatmap_sounds ||
      h->set.beatmap_skins != s->beatmap_skins ||
      h->set.positional != s->positional ||
      h->set.first_break != s->first_break) {
    h->set = *s;
    forget(h);
  }
}

void hitsounds_skin(hitsounds *h, const library *l, const storage *st) {
  forget(h);
  h->st = st;
  h->kind = l->skin_kind;
  h->skin = (legacy){.files = l->skin, .count = l->nskin};
  h->skin_rises = 0;

  // lazer's own legacy skins keep their sounds in its resources. the retro
  // one says so itself: the normal sound stays under the others.
  if (h->kind == LIBRARY_SKIN_CLASSIC) {
    h->skin.built = "Skins/Legacy/";
  }
  else if (h->kind == LIBRARY_SKIN_RETRO) {
    h->skin.built = "Skins/Retro/";
    h->skin_rises = 2;
  }

  if (h->kind == LIBRARY_SKIN_LEGACY) {
    h->skin.unlayered = ini_flag(h, l->skin, l->nskin, "LayeredHitSounds") == 1;
    h->skin_rises = ini_flag(h, l->skin, l->nskin, "SpinnerFrequencyModulate");
  }
}

void hitsounds_beatmap(hitsounds *h, const storage *st, const aoku_beatmap *b,
                       library_file *files, uint32_t count) {
  forget(h);
  library_files_free(h->map_files, h->map.count);
  h->st = st;
  h->map_files = files;
  h->map = (legacy){.files = files, .count = count, .numbered = true};
  h->map.unlayered = ini_flag(h, files, count, "LayeredHitSounds") == 1;
  h->map_rises = ini_flag(h, files, count, "SpinnerFrequencyModulate");

  // everything it can ask for, so that nothing is read while it is played.
  for (uint32_t i = 0; b && i < b->nobjects; i++) {
    const aoku_object *o = &b->objects[i];
    const aoku_sample *s = &o->sample;

    if (o->kind == AOKU_SLIDER) {
      const aoku_slider *sl = &b->sliders[o->slider];

      for (uint32_t n = 0; n < sl->nsamples; n++) {
        hear_sample(h, &sl->samples[n], 0, 0, true);
      }

      hit_sound(h, s, "slidertick", s->bank, true);
      hit_sound(h, s, "sliderslide", s->bank, true);

      if (s->sounds & AOKU_SOUND_WHISTLE) {
        hit_sound(h, s, "sliderwhistle", s->addition_bank, false);
      }

      continue;
    }

    hear_sample(h, s, 0, 0, true);

    if (o->kind == AOKU_SPINNER) {
      hit_sound(h, s, "spinnerspin", s->bank, true);
      bonus(h, s);
      most_bonus(h, s);
    }
  }

  other_sound(h, "Gameplay/combobreak");
}

void hitsounds_start(hitsounds *h) {
  hitsounds_stop(h);
  h->combo = 0;
  h->broke = false;
  h->last = 0;
}

void hitsounds_stop(hitsounds *h) {
  for (uint32_t i = 0; i < SLIDES; i++) {
    end_slide(h, &h->slides[i]);
  }

  end_spin(h);
}

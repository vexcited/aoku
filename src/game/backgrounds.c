#include "backgrounds.h"

#include "gpu.h"
#include "online.h"
#include "resources.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// how many pictures of its own lazer has.
static constexpr uint32_t OWN = 8;
// lazer waits this long before it loads the next, in milliseconds.
static constexpr double WAIT = 500;
// no side of a picture is over this many pixels.
static constexpr uint32_t LARGEST = 1920;
// what lazer shows when a picture of the season cannot be had.
static const char *const SPARE = "Textures/Backgrounds/bg1.jpg";

enum {
  JOB_RUNNING,
  JOB_DONE,
  // nobody waits for it anymore, it frees itself.
  JOB_LEFT,
};

typedef enum {
  KIND_NONE,
  KIND_OWN,
  KIND_SKIN,
  KIND_BEATMAP,
  KIND_SEASONAL,
} kind;

// a picture lazer would show: two are the same when lazer says so.
typedef struct {
  kind kind;
  uint32_t beatmap;
  // the file, the address, or the name of one built in.
  char where[2048];
  // the one built in shown when that cannot be read.
  char spare[96];
} picture;

typedef struct {
  _Atomic uint32_t state;
  picture of;
  uint8_t *rgba;
  uint32_t width, height;
} job;

typedef struct {
  _Atomic uint32_t state;
  char urls[ONLINE_SEASONAL][512];
  uint32_t count;
  double ends;
  // what the request is signed with, wiped once it is.
  char access[4096];
} season;

struct backgrounds {
  backgrounds_settings set;
  bool waiting;
  char skin[2048];
  // lazer's currentDisplay: how many pictures were shown, from a random
  // start.
  uint32_t display;
  picture shown;
  // the one to load once `due`.
  picture next;
  bool queued;
  double due;
  job *loading;
  season *season;
  // the site was asked for it, once.
  bool asked;
  // the season was looked at once it came.
  bool seasoned;
  // the picture of the season last given.
  uint32_t current;
  // what was last playing, for when the season comes.
  uint32_t beatmap;
  char beatmap_picture[2048];
};

static bool built(const char *name, uint8_t **rgba, uint32_t *width,
                  uint32_t *height) {
  const resource *r = resource_find(name);

  return r &&
         gpu_decode_image_of(r->data, r->size, LARGEST, rgba, width, height);
}

static void *load(void *ctx) {
  job *j = ctx;
  const picture *p = &j->of;
  uint32_t running = JOB_RUNNING;
  bool read = false;

  switch (p->kind) {
    case KIND_OWN:
      read = built(p->where, &j->rgba, &j->width, &j->height);
      break;

    case KIND_SKIN:
    case KIND_BEATMAP:
      read = p->where[0] && gpu_decode_image(p->where, LARGEST, &j->rgba,
                                             &j->width, &j->height);
      break;

    case KIND_SEASONAL:
      read = online_picture(p->where, LARGEST, &j->rgba, &j->width, &j->height);
      break;

    case KIND_NONE:
      break;
  }

  if (!read && !built(p->spare, &j->rgba, &j->width, &j->height)) {
    j->rgba = nullptr;
  }

  if (!atomic_compare_exchange_strong(&j->state, &running, JOB_DONE)) {
    free(j->rgba);
    free(j);
  }

  return nullptr;
}

static void *ask_season(void *ctx) {
  season *s = ctx;
  uint32_t running = JOB_RUNNING;

  s->count = online_seasonal(s->access, s->urls, &s->ends);
  memset_s(s->access, sizeof s->access, 0, sizeof s->access);

  if (!atomic_compare_exchange_strong(&s->state, &running, JOB_DONE)) {
    free(s);
  }

  return nullptr;
}

// runs `work` on a thread of its own, or here when everything is waited
// for. false when it could not start.
static bool start(const backgrounds *b, void *(*work)(void *), void *ctx) {
  pthread_t thread;

  if (b->waiting) {
    work(ctx);
    return true;
  }

  if (pthread_create(&thread, nullptr, work, ctx)) {
    return false;
  }

  pthread_detach(thread);
  return true;
}

// whoever made it is gone: it frees itself when it is not done, and is
// freed here when it is.
static void leave(job *j) {
  uint32_t running = JOB_RUNNING;

  if (j && !atomic_compare_exchange_strong(&j->state, &running, JOB_LEFT)) {
    free(j->rgba);
    free(j);
  }
}

backgrounds *backgrounds_new(bool waiting) {
  backgrounds *b = calloc(1, sizeof *b);

  if (!b) {
    return nullptr;
  }

  b->waiting = waiting;
  b->display = arc4random_uniform(OWN);
  b->set.seasonal = SEASONAL_SOMETIMES;
  b->set.own_skin = true;
  return b;
}

void backgrounds_season(backgrounds *b, const char *access) {
  if (b->season || b->asked) {
    return;
  }

  b->asked = true;
  b->season = calloc(1, sizeof *b->season);

  if (!b->season) {
    return;
  }

  snprintf(b->season->access, sizeof b->season->access, "%s",
           access ? access : "");
  atomic_store(&b->season->state, JOB_RUNNING);

  if (!start(b, ask_season, b->season)) {
    free(b->season);
    b->season = nullptr;
  }
}

void backgrounds_free(backgrounds *b) {
  uint32_t running = JOB_RUNNING;

  if (!b) {
    return;
  }

  leave(b->loading);

  if (b->season &&
      !atomic_compare_exchange_strong(&b->season->state, &running, JOB_LEFT)) {
    free(b->season);
  }

  free(b);
}

void backgrounds_set(backgrounds *b, const backgrounds_settings *s) {
  b->set = *s;
  b->skin[0] = 0;

  if (s->skin) {
    snprintf(b->skin, sizeof b->skin, "%s", s->skin);
  }

  b->set.skin = b->skin[0] ? b->skin : nullptr;
}

// the season has pictures and the player wants them.
static bool in_season(const backgrounds *b) {
  const season *s = b->season;

  if (!s || atomic_load(&s->state) != JOB_DONE || !s->count ||
      b->set.seasonal == SEASONAL_NEVER) {
    return false;
  }

  return b->set.seasonal == SEASONAL_ALWAYS || online_now() < s->ends;
}

// lazer's createBackground.
static picture create(backgrounds *b, uint32_t beatmap, const char *file) {
  picture p = {.kind = KIND_OWN};

  if (b->set.welcome) {
    snprintf(p.spare, sizeof p.spare,
             "Textures/Intro/Welcome/menu-background.jpg");
  }
  else {
    snprintf(p.spare, sizeof p.spare, "Textures/Menu/menu-background-%u.jpg",
             b->display % OWN + 1);
  }

  // the season comes before anything, a picture further each time.
  if (in_season(b)) {
    b->current = (b->current + 1) % b->season->count;
    p.kind = KIND_SEASONAL;
    snprintf(p.where, sizeof p.where, "%s", b->season->urls[b->current]);
    snprintf(p.spare, sizeof p.spare, "%s", SPARE);
    return p;
  }

  if (b->set.supporter && b->set.source == BACKGROUNDS_BEATMAP) {
    p.kind = KIND_BEATMAP;
    p.beatmap = beatmap;
    snprintf(p.where, sizeof p.where, "%s", file ? file : "");
    return p;
  }

  // lazer's own skins have lazer's own pictures, in turn.
  if (b->set.supporter && b->set.source == BACKGROUNDS_SKIN &&
      !b->set.own_skin) {
    p.kind = KIND_SKIN;
    snprintf(p.where, sizeof p.where, "%s", b->set.skin ? b->set.skin : "");
    return p;
  }

  snprintf(p.where, sizeof p.where, "%s", p.spare);
  return p;
}

static bool same(const picture *a, const picture *b) {
  return a->kind == b->kind && a->beatmap == b->beatmap &&
         !strcmp(a->where, b->where);
}

void backgrounds_next(backgrounds *b, uint32_t beatmap, const char *file,
                      double time) {
  b->beatmap = beatmap;
  snprintf(b->beatmap_picture, sizeof b->beatmap_picture, "%s",
           file ? file : "");

  picture p = create(b, beatmap, file);

  // the one shown would be shown again: what loads goes on.
  if (same(&p, &b->shown)) {
    return;
  }

  leave(b->loading);
  b->loading = nullptr;
  b->next = p;
  b->queued = true;
  b->due = time + WAIT;
}

bool backgrounds_take(backgrounds *b, double time, uint8_t **rgba,
                      uint32_t *width, uint32_t *height) {
  // the site answered: lazer changes for the season then.
  if (!b->seasoned && b->season && atomic_load(&b->season->state) == JOB_DONE) {
    b->seasoned = true;
    b->current = b->season->count ? arc4random_uniform(b->season->count) : 0;

    if (in_season(b)) {
      backgrounds_next(b, b->beatmap,
                       b->beatmap_picture[0] ? b->beatmap_picture : nullptr,
                       time);
    }
  }

  if (b->queued && (time >= b->due || b->waiting)) {
    job *j = calloc(1, sizeof *j);

    b->queued = false;

    if (j) {
      j->of = b->next;
      atomic_store(&j->state, JOB_RUNNING);

      if (start(b, load, j)) {
        b->loading = j;
      }
      else {
        free(j);
      }
    }
  }

  job *j = b->loading;

  if (!j || atomic_load(&j->state) != JOB_DONE) {
    return false;
  }

  b->loading = nullptr;
  b->shown = j->of;
  b->display++;
  *rgba = j->rgba;
  *width = j->width;
  *height = j->height;

  bool read = j->rgba != nullptr;

  free(j);
  return read;
}

#include "stars.h"

#include <aoku/difficulty.h>

#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

// the beatmaps asked for and not worked out yet. the last asked goes first,
// those asked long ago are dropped.
static constexpr uint32_t WAITING = 64;

// what the stars of a beatmap that cannot be rated are, the ones lazer
// keeps being shown.
static constexpr double UNRATED = -1;

typedef struct {
  uint32_t map;
  char path[1024];
} wanted;

struct stars {
  const library *l;
  const storage *s;
  pthread_t thread;
  pthread_mutex_t lock;
  pthread_cond_t wake;
  bool quit;
  aoku_mods mods;
  // what was worked out with other mods is dropped.
  uint64_t generation;
  // NAN until known, and whether each was asked for.
  double *values;
  bool *asked;
  uint32_t count;
  wanted waiting[WAITING];
  uint32_t nwaiting;
  bool changed;
};

static void *work(void *arg) {
  stars *w = arg;

  pthread_mutex_lock(&w->lock);

  while (!w->quit) {
    if (!w->nwaiting) {
      pthread_cond_wait(&w->wake, &w->lock);
      continue;
    }

    wanted job = w->waiting[--w->nwaiting];
    aoku_mods mods = w->mods;
    uint64_t generation = w->generation;

    pthread_mutex_unlock(&w->lock);

    aoku_beatmap b;
    aoku_difficulty_attributes a;
    double value = UNRATED;

    if (aoku_beatmap_load(&b, job.path) == AOKU_OK) {
      if (aoku_difficulty(&b, &mods, &a)) {
        value = a.stars;
      }

      aoku_beatmap_free(&b);
    }

    pthread_mutex_lock(&w->lock);

    if (generation == w->generation && job.map < w->count) {
      w->values[job.map] = value;
      w->changed = true;
    }
  }

  pthread_mutex_unlock(&w->lock);
  return nullptr;
}

stars *stars_new(const library *l, const storage *s) {
  stars *w = calloc(1, sizeof *w);

  if (!w) {
    return nullptr;
  }

  w->l = l;
  w->s = s;
  aoku_mods_init(&w->mods);
  pthread_mutex_init(&w->lock, nullptr);
  pthread_cond_init(&w->wake, nullptr);

  if (pthread_create(&w->thread, nullptr, work, w)) {
    pthread_cond_destroy(&w->wake);
    pthread_mutex_destroy(&w->lock);
    free(w);
    return nullptr;
  }

  return w;
}

void stars_free(stars *w) {
  if (!w) {
    return;
  }

  pthread_mutex_lock(&w->lock);
  w->quit = true;
  pthread_cond_signal(&w->wake);
  pthread_mutex_unlock(&w->lock);
  pthread_join(w->thread, nullptr);
  pthread_cond_destroy(&w->wake);
  pthread_mutex_destroy(&w->lock);
  free(w->values);
  free(w->asked);
  free(w);
}

// whether `a` and `b` rate the same: the same mods on, set the same.
static bool same_mods(const aoku_mods *a, const aoku_mods *b) {
  if (a->on != b->on) {
    return false;
  }

  for (uint32_t i = 0; i < AOKU_MOD_COUNT; i++) {
    if (a->on & AOKU_MOD_BIT(i) &&
        memcmp(a->values[i], b->values[i], sizeof a->values[i])) {
      return false;
    }
  }

  return true;
}

void stars_mods(stars *w, const aoku_mods *m) {
  aoku_mods none;

  if (!m) {
    aoku_mods_init(&none);
    m = &none;
  }

  pthread_mutex_lock(&w->lock);

  if (!same_mods(&w->mods, m)) {
    w->mods = *m;
    w->generation++;
    w->nwaiting = 0;

    for (uint32_t i = 0; i < w->count; i++) {
      w->values[i] = NAN;
      w->asked[i] = false;
    }

    w->changed = true;
  }

  pthread_mutex_unlock(&w->lock);
}

// the room for each beatmap of the library, made again when it grew.
static bool fit(stars *w) {
  uint32_t n = w->l->nmaps;

  if (n == w->count) {
    return true;
  }

  double *values = realloc(w->values, (n ? n : 1) * sizeof *values);

  if (!values) {
    return false;
  }

  w->values = values;

  bool *asked = realloc(w->asked, (n ? n : 1) * sizeof *asked);

  if (!asked) {
    return false;
  }

  w->asked = asked;

  for (uint32_t i = w->count; i < n; i++) {
    w->values[i] = NAN;
    w->asked[i] = false;
  }

  w->count = n;
  return true;
}

double stars_of(stars *w, uint32_t map) {
  if (map >= w->l->nmaps) {
    return NAN;
  }

  double base = w->l->maps[map].stars;

  pthread_mutex_lock(&w->lock);

  if (!w->mods.on || !fit(w)) {
    pthread_mutex_unlock(&w->lock);
    return base;
  }

  double value = w->values[map];

  if (isnan(value) && !w->asked[map]) {
    wanted job = {.map = map};

    if (storage_file(w->s, w->l->maps[map].map, job.path, sizeof job.path)) {
      // the oldest goes when there is no room.
      if (w->nwaiting == WAITING) {
        w->asked[w->waiting[0].map] = false;
        memmove(w->waiting, w->waiting + 1, (WAITING - 1) * sizeof *w->waiting);
        w->nwaiting--;
      }

      w->waiting[w->nwaiting++] = job;
      w->asked[map] = true;
      pthread_cond_signal(&w->wake);
    }
    else {
      value = w->values[map] = UNRATED;
    }
  }

  pthread_mutex_unlock(&w->lock);
  return value == UNRATED ? base : value;
}

bool stars_changed(stars *w) {
  pthread_mutex_lock(&w->lock);

  bool changed = w->changed;

  w->changed = false;
  pthread_mutex_unlock(&w->lock);
  return changed;
}

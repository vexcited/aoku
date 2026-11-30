#include "presence.h"

#include <quarrel/rpc.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// lazer's application on discord.
static const char *const CLIENT = "1216669957799018608";
// nanoseconds lazer waits for changes to settle before it shows them.
static const uint64_t SETTLE = 200000000u;

enum {
  // bytes discord takes of a text at most.
  TEXT_MAX = 128,
};

static const char *const DOING[] = {
  [PRESENCE_IDLE] = "Idle",
  [PRESENCE_CHOOSING] = "Choosing a beatmap",
  [PRESENCE_PLAYING] = "Clicking circles",
};

struct presence {
  qrpc_client *client;
  // lazer's Timestamps.Now, in milliseconds since 1970.
  int64_t started;
  presence_state wanted;
  // `wanted` is not shown yet, it changed at `changed`.
  bool waiting;
  uint64_t changed;
  // lazer leaves the button of the last beatmap there while idle.
  char button[96];
};

presence *presence_new(void) {
  presence *p = calloc(1, sizeof *p);

  if (!p) {
    return nullptr;
  }

  p->client = qrpc_client_open(CLIENT);

  if (!p->client) {
    free(p);
    return nullptr;
  }

  struct timespec now;

  clock_gettime(CLOCK_REALTIME, &now);
  p->started = (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
  p->waiting = true;
  return p;
}

void presence_free(presence *p) {
  if (!p) {
    return;
  }

  qrpc_client_close(p->client);
  free(p);
}

void presence_title(char *out, size_t size, aoku_str artist, aoku_str title,
                    aoku_str author, aoku_str difficulty) {
  if (!artist.len) {
    artist = (aoku_str){"unknown artist", 14};
  }

  if (!title.len) {
    title = (aoku_str){"unknown title", 13};
  }

  int len = snprintf(out, size, "%.*s - %.*s", (int)artist.len, artist.at,
                     (int)title.len, title.at);

  if (len >= 0 && (size_t)len < size && author.len) {
    len += snprintf(out + len, size - (size_t)len, " (%.*s)", (int)author.len,
                    author.at);
  }

  if (len >= 0 && (size_t)len < size && difficulty.len) {
    snprintf(out + len, size - (size_t)len, " [%.*s]", (int)difficulty.len,
             difficulty.at);
  }
}

static bool space(unsigned char c) {
  return c == ' ' || (c >= '\t' && c <= '\r');
}

// lazer's clampLength. discord refuses a text under two characters, which
// is padded with zero width spaces, and one over its bytes ends in an
// ellipsis.
static void clamp(char out[TEXT_MAX + 1], const char *in) {
  size_t len = strlen(in);
  const char *from = in;
  const char *to = in + len;

  if (!len) {
    out[0] = 0;
    return;
  }

  while (from < to && space(*from)) {
    from++;
  }

  while (to > from && space(to[-1])) {
    to--;
  }

  // characters as .NET counts them, in utf-16.
  size_t units = 0;

  for (const char *c = from; c < to && units < 2; c++) {
    unsigned char byte = (unsigned char)*c;

    if ((byte & 0xc0) != 0x80) {
      units += byte >= 0xf0 ? 2 : 1;
    }
  }

  if (units < 2) {
    size_t n = (size_t)(to - from);

    memcpy(out, from, n);

    for (; units < 2; units++, n += 3) {
      memcpy(out + n, "\xe2\x80\x8b", 3);
    }

    out[n] = 0;
    return;
  }

  if (len <= TEXT_MAX) {
    memcpy(out, in, len + 1);
    return;
  }

  size_t keep = TEXT_MAX - 3;

  while (keep && ((unsigned char)in[keep] & 0xc0) == 0x80) {
    keep--;
  }

  memcpy(out, in, keep);
  memcpy(out + keep, "\xe2\x80\xa6", 4);
}

static void show(presence *p) {
  const presence_state *s = &p->wanted;

  if (s->mode == PRESENCE_OFF || s->offline) {
    qrpc_client_set(p->client, nullptr);
    return;
  }

  char state[TEXT_MAX + 1] = "Idle";
  char details[TEXT_MAX + 1] = "";

  if (s->doing != PRESENCE_IDLE) {
    clamp(state, DOING[s->doing]);
    clamp(details, s->doing == PRESENCE_PLAYING ? s->title : "");

    if (s->doing == PRESENCE_PLAYING && s->beatmap > 0) {
      snprintf(p->button, sizeof p->button,
               "https://osu.ppy.sh/beatmaps/%d?mode=osu", s->beatmap);
    }
    else {
      p->button[0] = 0;
    }
  }

  qrpc_client_set(p->client, &(qrpc_activity){
                               .state = state,
                               .details = details,
                               .start = p->started,
                               .large_image = "osu_logo_lazer",
                               .small_image = "mode_0",
                               .small_text = "osu!",
                               .buttons = {{"View beatmap", p->button}},
                             });
}

static bool same(const presence_state *a, const presence_state *b) {
  return a->mode == b->mode && a->offline == b->offline &&
         a->doing == b->doing && a->beatmap == b->beatmap &&
         !strcmp(a->title, b->title);
}

void presence_update(presence *p, const presence_state *s, uint64_t nanos) {
  if (!p) {
    return;
  }

  if (!same(s, &p->wanted)) {
    p->wanted = *s;
    p->waiting = true;
    p->changed = nanos;
  }

  if (p->waiting && nanos - p->changed >= SETTLE) {
    p->waiting = false;
    show(p);
  }
}

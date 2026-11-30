#ifndef AOKU_PLAYER_H
#define AOKU_PLAYER_H

#include "canvas.h"

#include <cirface/cirface.h>

// lazer's "now playing": the song over its picture, the buttons that go to
// another, how far it is, and the songs there are under it. it reads no
// clock, every call is given the time it happens at, as the main screen.

typedef struct player player;

typedef enum : uint8_t {
  PLAYER_NONE,
  // pauses the song, or plays it again.
  PLAYER_TOGGLE,
  PLAYER_NEXT,
  PLAYER_PREVIOUS,
  // goes to `at` milliseconds of it.
  PLAYER_SEEK,
  // hears the song `pick` of the list.
  PLAYER_PICK,
  // goes through the songs at random, or in their order.
  PLAYER_SHUFFLE,
} player_ask;

typedef struct {
  player_ask ask;
  double at;
  uint32_t pick;
} player_request;

typedef struct {
  const char *title, *artist;
} player_song;

// what there is to hear, as of this frame.
typedef struct {
  // the song, nullptr without one.
  const char *title, *artist;
  // it is not paused, and the next one is taken at random.
  bool running, shuffle;
  // milliseconds into it, and how long it is.
  double position, length;
  // the songs there are to go to, none when this one is the only one, and
  // which of them it is.
  const player_song *songs;
  uint32_t nsongs, current;
} player_state;

// where it is drawn: `unit` pixels to a unit of lazer, against the `right`
// of the surface, between the `top` the toolbar leaves and the `bottom`.
typedef struct {
  float unit, right, top, bottom;
} player_place;

enum {
  PLAYER_SOUND_HOVER = 1 << 0,
  PLAYER_SOUND_SELECT = 1 << 1,
};

// a player drawing on `c`, which must outlive it. it starts closed.
player *player_new(canvas *c);
void player_free(player *p);
// what `s` points to must outlive the player.
void player_set(player *p, const player_state *s);
// the picture shown when the song has none, which must outlive it.
void player_fallback(player *p, canvas_spare *image);
// another song is there since `time`: the one after when `way` is over 0,
// the one before when under. the backdrop of the canvas is its picture.
void player_changed(player *p, double time, int32_t way);
// whether the picture of the song before has slid out by `time`.
[[gnu::pure]] bool player_settled(const player *p, double time);
void player_show(player *p, bool open, double time);
[[gnu::pure]] bool player_shown(const player *p);
// how much of it is there, from 0 to 1.
[[gnu::pure]] float player_presence(const player *p, double time);
// the pointer is on it.
[[gnu::pure]] bool player_over(const player *p, const player_place *at,
                               double time);
// a move of the pointer, a button or the wheel. false when it is not for
// the player: it is closed, or a button went down or the wheel turned
// beside it.
bool player_event(player *p, const cirface_event *e, const player_place *at,
                  double time);
// adds it at `time` to the list of the canvas.
void player_draw(player *p, const player_place *at, double time);
// what was asked of the song since the last call, one at a time. false
// when nothing is left.
bool player_asked(player *p, player_request *out);
// the PLAYER_SOUND bits asked since the last call.
uint32_t player_sounds(player *p);

#endif

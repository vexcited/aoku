#ifndef AOKU_PRESENCE_H
#define AOKU_PRESENCE_H

#include <aoku/beatmap.h>

#include <stddef.h>
#include <stdint.h>

// lazer's DiscordRichPresence, what the player does shown in discord. it is
// the guest's: there is no name or rank, and nobody to invite.

// lazer's DiscordRichPresenceMode, as game.ini writes it.
typedef enum : uint8_t {
  PRESENCE_OFF,
  PRESENCE_LIMITED,
  PRESENCE_FULL,
} presence_mode;

// lazer's UserActivity, null being idle.
typedef enum : uint8_t {
  PRESENCE_IDLE,
  PRESENCE_CHOOSING,
  PRESENCE_PLAYING,
} presence_doing;

typedef struct {
  presence_mode mode;
  // lazer's UserOnlineStatus is Offline.
  bool offline;
  presence_doing doing;
  // what is played, as lazer's GetDisplayTitle writes it, and its id on the
  // website, 0 or under for none.
  char title[512];
  int32_t beatmap;
} presence_state;

typedef struct presence presence;

// connects to discord on a thread of its own. null when it cannot.
presence *presence_new(void);
void presence_free(presence *p);

// lazer's GetDisplayTitle of a beatmap. any of them may be empty.
void presence_title(char *out, size_t size, aoku_str artist, aoku_str title,
                    aoku_str author, aoku_str difficulty);

// what there is at `nanos`. a change is sent 200 ms after the last one, as
// lazer schedules it.
void presence_update(presence *p, const presence_state *s, uint64_t nanos);

#endif

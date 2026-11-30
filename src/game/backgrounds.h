#ifndef AOKU_BACKGROUNDS_H
#define AOKU_BACKGROUNDS_H

#include <stdint.h>

// what is behind lazer's main screen, its BackgroundScreenDefault: the
// pictures of the season first, then for those lazer thanks the picture of
// the skin or of the beatmap, then lazer's own, one after the other.

typedef enum {
  BACKGROUNDS_SKIN,
  BACKGROUNDS_BEATMAP,
} backgrounds_source;

typedef enum {
  SEASONAL_ALWAYS,
  SEASONAL_SOMETIMES,
  SEASONAL_NEVER,
} backgrounds_seasonal;

// how the player set lazer.
typedef struct {
  // lazer thanks the player, who alone chooses what is behind.
  bool supporter;
  backgrounds_source source;
  backgrounds_seasonal seasonal;
  // the opening is lazer's "welcome", which has a picture of its own.
  bool welcome;
  // the skin is one of lazer's own, which have lazer's pictures.
  bool own_skin;
  // the file of the picture of the skin, nullptr when it has none.
  const char *skin;
} backgrounds_settings;

typedef struct backgrounds backgrounds;

// everything is waited for when `waiting`, otherwise it is made on threads.
backgrounds *backgrounds_new(bool waiting);
// asks the site for the pictures of the season, once: as `access` signs in,
// or as nobody when it is empty or nullptr.
void backgrounds_season(backgrounds *b, const char *access);
void backgrounds_free(backgrounds *b);
void backgrounds_set(backgrounds *b, const backgrounds_settings *s);
// lazer's Next(): the picture after the one shown is asked for at `time`,
// in milliseconds, unless it would be the same. `beatmap` is the one
// playing, whatever tells it from another, and `picture` the file of its
// picture, nullptr without one.
void backgrounds_next(backgrounds *b, uint32_t beatmap, const char *picture,
                      double time);
// the picture to show from `time` on, once: premultiplied rgba8 from
// malloc. false when there is none yet.
bool backgrounds_take(backgrounds *b, double time, uint8_t **rgba,
                      uint32_t *width, uint32_t *height);

#endif

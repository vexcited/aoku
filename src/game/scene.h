#ifndef AOKU_SCENE_H
#define AOKU_SCENE_H

#include "canvas.h"
#include "hud.h"
#include "skin.h"

#include <aoku/mods.h>
#include <aoku/play.h>

// what a play looks like at a time, drawn on a canvas. a scene keeps what is
// costly to draw: the body of each slider on screen is drawn once into a
// texture and shown as one quad from then on.

typedef struct scene scene;

typedef struct {
  // frames a second and milliseconds a frame, 0 to show neither.
  double fps, frame_ms;
  // the play is the perfect player's.
  bool watching;
  // when the clock of the play started.
  double start;
  // lazer's KeyOverlay: the keys show in a play that is not watched too.
  bool keys;
  // the play failed: milliseconds since, and the time of the map it failed
  // at. how many times the play was started over.
  bool failing;
  double failed, fail_time;
  uint32_t retries;
  // how fast the song goes, and where the pointer is in pixels.
  double rate;
  aoku_vec2 pointer;
  // the time that passes, in milliseconds, and the play is paused or done.
  // lazer's trail of the pointer goes by the first, and nothing of it moves
  // while the play is stopped but for a replay watched.
  double now;
  bool stopped;
  // lazer's resume overlay waits for its orange cursor: the pointer of the
  // play hides. what is drawn over the playfield and under the hud, none
  // when nullptr.
  bool resuming;
  void (*above)(void *ctx);
  void *above_ctx;
} scene_hud;

// how the player set lazer to show a play.
typedef struct {
  // the skin of the player, nullptr to draw aoku's own.
  skin *skin;
  // how big the pointer is, 1 as it is made. grows with the circles when
  // `cursor_follows`, as lazer sizes it.
  float cursor_size;
  bool cursor_follows;
  // the pointer leaves a trail.
  bool trail;
  // the score, the accuracy and the combo show.
  bool hud;
  // the colors of the beatmap come before those of the skin.
  bool map_colors;
  // lazer's ComboColourNormalisationAmount: how far the colors of combos
  // are brought to the same brightness, from 0 to 1.
  float normalise;
  // the score shows as osu! used to count it, in the millions.
  bool classic;
  // lazer's GameplayLeaderboard.
  bool leaderboard;
  // lazer's settings of osu!: the bodies of sliders grow in and shrink out,
  // and what is hit grows as it fades.
  bool snake_in, snake_out, hit_animations;
  // lazer's UIScale, 1 when 0.
  float ui_scale;
  // lazer's HideCountryFlags.
  bool flagless;
  // lazer's FadePlayfieldWhenHealthLow, which flashes a failing play red.
  bool fade_low;
} scene_settings;

// a scene drawing on `c`, which must outlive it.
scene *scene_new(canvas *c);
// what `s->skin` points to must outlive the scene.
void scene_set(scene *s, const scene_settings *st);
void scene_free(scene *s);
// the beatmap drawn from now on, from its start: `original` made playable
// with `mods`. `b` must outlive the play.
void scene_load(scene *s, const aoku_beatmap *original, const aoku_mods *mods,
                const aoku_beatmap *b);
// the scores the leaderboard of the play has, and who plays from which
// country, as hud_scores takes them.
void scene_scores(scene *s, const hud_score *scores, uint32_t count,
                  const char *player, const char *country);
// what lazer's library knows of the map played and what draws the icons of
// mods, for the hud, as hud_details and hud_mod_icons take them.
void scene_details(scene *s, const library_map *m);
void scene_mod_icons(scene *s, mod_select *m);
// the HUD_SOUND bits the hud asked for since the last call.
uint32_t scene_sounds(scene *s);
// shows what `p` judged where it was.
void scene_judged(scene *s, const aoku_play *p, const aoku_judgement *j);
// where a pixel of the surface is in the playfield, as turned by barrel roll
// when it last drew.
aoku_vec2 scene_to_field(const scene *s, float x, float y);
// where a point of the playfield is drawn, as turned by barrel roll when it
// last drew.
aoku_vec2 scene_to_screen(const scene *s, aoku_vec2 at);

// lazer's playfield adjustment container: the top left of its 512 by 384
// in pixels, and the pixels of one of its units, without the shift down
// the playfield itself has.
typedef struct {
  float x, y, k;
} scene_box;

[[gnu::pure]] scene_box scene_box_of(const scene *s);
// lays the playfield out in a surface of `width` by `height` pixels.
void scene_resize(scene *s, uint32_t width, uint32_t height);
// adds the play at `time` to the list of the canvas, over what is behind
// it, which the caller draws.
void scene_draw(scene *s, const aoku_play *p, double time,
                const scene_hud *hud);

// lazer's pointer of a play: where it is on the screen, how big it is made,
// what a press grew of it, how far it turned in radians and how much of it
// shows.
typedef struct {
  aoku_vec2 at;
  float size, grown, turn, alpha;
} scene_cursor;

// lazer's local cursor of the resume overlay. its trail is its own, left at
// `time` of the overlay.
void scene_local_cursor(scene *s, const scene_cursor *p, double time);

#endif

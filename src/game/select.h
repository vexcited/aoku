#ifndef AOKU_SELECT_H
#define AOKU_SELECT_H

#include "canvas.h"
#include "collections.h"
#include "dialog.h"
#include "modselect.h"
#include "online.h"

#include <aoku/beatmap.h>
#include <cirface/cirface.h>
#include <library/library.h>

// lazer's song select: the beatmaps of the library in a list on the right,
// the one selected on the left with its scores, and the ways to filter
// them above. it is drawn over what is behind the main screen and under its
// toolbar, the main screen keeps its logo in the corner. it reads no clock,
// every call is given the time it happens at, in milliseconds.

typedef struct song_select song_select;

typedef enum : uint8_t {
  SELECT_NONE,
  // the beatmap `map` of the library is the one heard and shown now.
  SELECT_PREVIEW,
  // a play of `map` starts.
  SELECT_START,
  // back to the main screen, once the screen is done leaving.
  SELECT_BACK,
  // the results of the score `play` of the library, clicked on the
  // leaderboard, or of `score` when it is one of the internet.
  SELECT_SCORE,
  // lazer's LoginOverlay is shown, as its leaderboard asks who is not
  // signed in.
  SELECT_LOGIN,
} select_ask;

typedef struct {
  select_ask ask;
  uint32_t map, play;
  // a score the library has not. it lasts until the screen is called next.
  const library_play *score;
  // the play is watched, started with ctrl.
  bool autoplay;
} select_request;

// lazer's GetScoresRequest, as online_scores is.
typedef online_reply select_fetch(const char *access, int64_t beatmap,
                                  online_scope scope, const char *const *mods,
                                  uint32_t count, online_board *out);

// lazer's IsLoggedIn, and whether its requests wait for who signs in.
typedef enum : uint8_t {
  SELECT_SIGNED_OUT,
  SELECT_SIGNING_IN,
  SELECT_SIGNED_IN,
} select_signed;

// who is signed in, as lazer's leaderboards of the internet need them.
typedef struct {
  select_signed signed_in;
  bool supporter, teamed;
  // who they follow, by what each is on the site.
  const int64_t *friends;
  uint32_t nfriends;
  // lazer's AccessToken: what a request is signed with now, empty when
  // nobody is signed in. false while it is not known.
  bool (*access)(void *ctx, char *out, size_t size);
  void *ctx;
  // what asks the site, online_scores when nullptr. another is asked on
  // the thread of the frames, for a test or a picture.
  select_fetch *fetch;
} select_account;

// what the screen wants heard, a bit each, in the order of the sounds of
// lazer they are.
enum {
  SELECT_SOUND_HOVER = 1 << 0,
  SELECT_SOUND_CLICK = 1 << 1,
  SELECT_SOUND_BACK = 1 << 2,
  SELECT_SOUND_DIFFICULTY = 1 << 3,
  SELECT_SOUND_EXPAND = 1 << 4,
  SELECT_SOUND_RANDOM = 1 << 5,
  SELECT_SOUND_SPIN = 1 << 6,
  SELECT_SOUND_CONFIRM = 1 << 7,
  SELECT_SOUND_SCORE = 1 << 8,
  SELECT_SOUND_TAB = 1 << 9,
  SELECT_SOUND_OPEN = 1 << 10,
  SELECT_SOUND_CLOSE = 1 << 11,
  SELECT_SOUND_CHECK_ON = 1 << 12,
  SELECT_SOUND_CHECK_OFF = 1 << 13,
  SELECT_SOUND_TYPE = 1 << 14,
  SELECT_SOUND_ERASE = 1 << 15,
  SELECT_SOUND_ERROR = 1 << 16,
  SELECT_SOUND_GROUP = 1 << 17,
  SELECT_SOUND_MENU_OPEN = 1 << 18,
  SELECT_SOUND_MENU_CLOSE = 1 << 19,
  SELECT_SOUND_MENU_SUB = 1 << 20,
  SELECT_SOUND_MENU_CLICK = 1 << 21,
  SELECT_SOUND_POP_IN = 1 << 22,
  SELECT_SOUND_POP_OUT = 1 << 23,
  SELECT_SOUND_COUNT = 24,
};

// how the player set the screen in lazer, as its game.ini names them.
typedef struct {
  // SongSelectSortingMode, SongSelectGroupMode, and the scope or tab of
  // BeatmapDetailTab.
  const char *sort, *group, *tab;
  // SongSelectCollectionFilter, the id of a collection, all when empty.
  const char *collection;
  // RandomSelectAlgorithm.
  const char *random;
  // BeatmapLeaderboardSortMode.
  const char *order;
  double stars_min, stars_max;
  // ShowConvertedBeatmaps, and BeatmapDetailModsFilter for the scores of
  // the mods selected only.
  bool converts, mod_filter;
  // ScoreDisplayMode is Classic, and HideCountryFlags.
  bool classic, flagless;
  // who plays, and their avatar. lazer's guest when nullptr.
  const char *player;
  const canvas_image *avatar;
  // how its mod select is set.
  mod_select_settings mods;
} select_settings;

// a screen drawing on `c` the beatmaps of `l`, whose files are in `s`. all
// must outlive it. what lazer's song select changes is written to both.
song_select *select_new(canvas *c, library *l, const storage *s);
void select_free(song_select *s);
void select_set(song_select *s, const select_settings *set);
// who is signed in changed. nobody is until this is called.
void select_set_account(song_select *s, const select_account *who);
// shows the screen from `time` on with the beatmap `map` of the library
// selected, none when under 0.
void select_open(song_select *s, double time, int32_t map);
// lazer's OnResuming: back from a play the screen went for, which fades in
// again over what it kept, with the beatmap `map` chosen.
void select_resume(song_select *s, double time, int32_t map);
// the beatmap heard and shown is `map` of the library, read into `b`, which
// must outlive the call after the next one. a play of it ended when
// `played`, its scores are read again.
void select_current(song_select *s, int32_t map, const aoku_beatmap *b,
                    double time);
// the plays of the library changed.
void select_plays_changed(song_select *s);
// the collections of the library changed elsewhere than on the screen.
void select_collections_changed(song_select *s, double time);
// at most `max` of the scores its leaderboard shows, which last until the
// screen is called next.
uint32_t select_board(const song_select *s, const library_play **out,
                      uint32_t max);
// the logo in the corner was pressed.
void select_logo(song_select *s);
// a key, a button, the wheel or a move of the pointer.
void select_event(song_select *s, const cirface_event *e, double time);

// where the song heard is among its beats: the one it is on, under 0
// before the first, how far into it and how long they are in
// milliseconds, and how many of them make a bar.
typedef struct {
  int32_t index;
  double since, length;
  int32_t meter;
} select_beat;

// adds the screen at `time` to the list of the canvas, under a toolbar
// ending at `top`.
void select_draw(song_select *s, double time, float top, select_beat beat);
// what was asked since the last call, one at a time. false when nothing is
// left.
bool select_asked(song_select *s, select_request *out);
// the SELECT_SOUND bits asked since the last call.
uint32_t select_sounds(song_select *s);
// the dialogs over the screen, for their sounds to be heard.
dialog *select_dialog(song_select *s);
collections *select_collections(song_select *s);
// its mod select, for its sounds too.
mod_select *select_overlay(song_select *s);
// the mods on, and whether they changed since the last call.
[[gnu::pure]] const aoku_mods *select_mods(const song_select *s);
bool select_mods_changed(song_select *s);
// the mods on are `mods`, as when a play was started with some.
void select_set_mods(song_select *s, const aoku_mods *mods, double time);
// how much of the logo in its corner is there, gone while its mod select
// is shown.
[[gnu::pure]] float select_logo_alpha(const song_select *s, double time);
// how far down lazer's footer is, in units. the logo in its corner goes
// with it until the screen leaves.
[[gnu::pure]] float select_footer_down(const song_select *s, double time);
// a press shows the background alone: lazer hides the pointer and unblurs
// it.
[[gnu::pure]] bool select_revealed(const song_select *s);
// how much of the screen is there, from 0 to 1.
[[gnu::pure]] float select_presence(const song_select *s, double time);
// the screen goes for the one a play is loaded on, as it goes back, without
// asking for anything.
void select_suspend(song_select *s, double time);
// the screen goes back to the main one, as its back button does.
void select_back(song_select *s, double time);
// the stars of the beatmap `map` of the library with the mods on, NAN while
// they are worked out.
[[gnu::pure]] double select_stars(const song_select *s, uint32_t map);
// the colour lazer gives to that many stars, and the one it writes over it.
[[gnu::const]] civue_color select_star_color(double stars);
[[gnu::const]] civue_color select_star_text(double stars);

#endif

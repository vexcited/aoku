#include "account.h"
#include "clipboard.h"
#include "creation.h"
#include "gpu.h"
#include "keys.h"
#include "library/library.h"
#include "library/replay.h"
#include "login.h"
#include "menu.h"
#include "nightcore.h"
#include "online.h"
#include "playmenu.h"
#include "presence.h"
#include "resources.h"
#include "backgrounds.h"
#include "hitsounds.h"
#include "intro.h"
#include "scene.h"
#include "settings.h"
#include "skin.h"
#include "sound.h"
#include "tempo.h"
#include "tween.h"
#include "volume.h"

#include <aoku/mods.h>
#include <aoku/play.h>
#include <cirface/cirface.h>
#include <ciren/ciren.h>

#include <ctype.h>
#include <libgen.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdcountof.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

// milliseconds of nothing before the first object, at least.
static constexpr double LEAD = 1500;
// milliseconds the last frame stays once everything was judged.
static constexpr double TRAIL = 1500;
// lazer's RESULTS_DISPLAY_DELAY, from a play that passed to its results.
static constexpr double RESULTS_DELAY = 1000;
// milliseconds a play takes to come out of the dark.
static constexpr double REVEAL = 400;
// how loud the song and the other sounds are when lazer was not set.
static constexpr float SONG_GAIN = 0.7f;
static constexpr float SOUND_GAIN = 0.6f;
// milliseconds lazer waits for its settings to stop changing before it
// writes them.
static constexpr double SAVE_DELAY = 100;
// milliseconds before the first object a skipped start goes to, lazer's.
static constexpr double SKIP_LEAD = 2000;
// milliseconds into a song from which going back starts it over, lazer's.
static constexpr double RESTART = 5000;
// how far left and right lazer lets its sounds go, and how far to the
// right its player is heard coming and going.
static constexpr float STEREO = 0.6f;
static constexpr float PLAYER_PAN = STEREO * 0.75f;
// turns of a spinner past what it asks for that are counted as its own.
static constexpr uint32_t SPIN_GAP = 2;
// how long lazer's fail animation is, the song slowing to a stop.
static constexpr double FAIL_FALL = 2500;
// milliseconds of the map after a pause before another, lazer's
// PauseCooldownDuration.
static constexpr double PAUSE_COOLDOWN = 1000;

// the two buttons of osu!, as a play is told of them.
enum {
  BUTTON_LEFT = 1 << 0,
  BUTTON_RIGHT = 1 << 1,
};

enum {
  // a play failing, and the beat of the metronome of target practice and
  // muted.
  SAMPLE_FAIL,
  SAMPLE_METRONOME,
  // the beat of nightcore, in the order of its NIGHTCORE bits.
  SAMPLE_NIGHTCORE,
  // lazer's sound of a play started over, and the loop of its overlays.
  SAMPLE_RESTART = SAMPLE_NIGHTCORE + 4,
  SAMPLE_PAUSE_LOOP,
  // the sounds of the menu, in the order of its MENU_SOUND bits. the last
  // of them is the one before it, quieter.
  SAMPLE_MENU,
  // those of the song select, in the order of its SELECT_SOUND bits.
  SAMPLE_SELECT = SAMPLE_MENU + MENU_SOUND_COUNT - 1,
  // the three other keys lazer is heard typing with.
  SAMPLE_KEYS = SAMPLE_SELECT + SELECT_SOUND_COUNT,
  // those of the dialogs and of the collections, in the order of their
  // bits too.
  SAMPLE_DIALOG = SAMPLE_KEYS + 3,
  SAMPLE_COLLECTIONS = SAMPLE_DIALOG + DIALOG_SOUND_COUNT,
  // those of the mod select and of the volume, the same way.
  SAMPLE_MODS = SAMPLE_COLLECTIONS + COLLECTIONS_SOUND_COUNT,
  SAMPLE_VOLUME = SAMPLE_MODS + MOD_SELECT_SOUND_COUNT,
  // those of the settings, the same way.
  SAMPLE_SETTINGS = SAMPLE_VOLUME + VOLUME_SOUND_COUNT,
  // those of the overlays of a play, the same way.
  SAMPLE_PLAY_MENU = SAMPLE_SETTINGS + SETTINGS_SOUND_COUNT,
  // those of the loader but the last, SAMPLE_RESTART, in the order of its
  // bits too.
  SAMPLE_LOADER = SAMPLE_PLAY_MENU + PLAY_MENU_SOUND_COUNT,
  // those of the hud, which only skins have, in the order of its bits.
  SAMPLE_HUD = SAMPLE_LOADER + LOADER_SOUND_COUNT - 1,
  // those of the results, in the order of their sounds.
  SAMPLE_RESULTS = SAMPLE_HUD + HUD_SOUND_COUNT,
  SAMPLE_COUNT = SAMPLE_RESULTS + RESULTS_SOUND_COUNT,
};

// where the sounds of the mod select are in osu-resources, in the order of
// its MOD_SELECT_SOUND bits.
static const char *const MOD_SELECT_SAMPLES[MOD_SELECT_SOUND_COUNT] = {
  "UI/default-hover",
  "UI/default-select",
  "UI/default-select-disabled",
  "UI/check-on",
  "UI/check-off",
  "UI/notch-tick",
  "SongSelect/mod-column-pop-in",
  "SongSelect/mod-select-overlay-pop-out",
  "UI/overlay-pop-in",
  "UI/overlay-pop-out",
  "UI/menu-open",
  "UI/menu-open-select",
  "UI/menu-close",
  "UI/dropdown-open",
  "UI/dropdown-close",
  "Keyboard/key-press-1.mp3",
  "Keyboard/key-caps.mp3",
  "Keyboard/key-delete.mp3",
  "Keyboard/key-confirm.mp3",
  "Keyboard/key-invalid",
  "Keyboard/key-movement.mp3",
  "Keyboard/select-char",
  "Keyboard/select-word",
  "Keyboard/select-all",
  "Keyboard/deselect",
};

// what a song gone to is to the ones heard before it.
typedef enum : uint8_t {
  // one of them, or one chosen by its name.
  TRAIL_KEEP,
  // one more after them, or before the first of them.
  TRAIL_AFTER,
  TRAIL_BEFORE,
} trailing;

typedef enum : uint8_t {
  SCREEN_MENU,
  SCREEN_PLAY,
} screen;

enum {
  FETCH_IDLE,
  FETCH_RUNNING,
  FETCH_DONE,
  // nobody waits for it anymore, what was fetched is its own to free.
  FETCH_LEFT,
};

// the pictures of the bottom of the main screen, asked of the site of osu!
// on a thread nobody waits for.
typedef struct {
  _Atomic uint32_t state;
  online_banner list[ONLINE_BANNERS];
  uint32_t count;
} banner_fetch;

// a beatmap of the library and what goes with it, read off the frames.
typedef struct {
  aoku_beatmap map;
  tempo_song *song;
  spectrum *heard;
  uint8_t *image;
  uint32_t image_w, image_h;
  uint32_t set;
  // the beatmap of the library it is, under 0 for the first of its set.
  int32_t index;
  bool found;
} entry;

typedef struct {
  const char *map_path;
  const char *data;
  const char *shot;
  // lazer's mods to play with, as acronyms or the json it keeps them in.
  const char *mods;
  double at;
  double start;
  uint32_t width, height;
  uint32_t frames;
  uint32_t bench;
  uint32_t max_fps;
  // the share of the pixels of the window that is drawn, each way. what
  // the panel has of them when 0.
  float scale;
  bool play, watch, menu, mute, vsync, fullscreen;
  // how fast the song goes without the song select, and whether its pitch
  // goes with it.
  double rate;
  bool pitch;
  // with --shot, the row of the play buttons is opened too, and where the
  // pointer is.
  bool stage;
  bool pointer_set;
  float pointer_x, pointer_y;
  // the song select is opened from the row of the play buttons, and the
  // loader from it, or the results of its beatmap watched to its end.
  bool select, loader, results;
  // the player of the song is opened too, and something is clicked.
  bool player;
  // the settings are opened too, searched for `search` when it is given.
  bool settings;
  const char *search;
  // lazer's login overlay is opened too, as it is in the state of that
  // name: form, error, connecting, failing, mail, totp or online. `typed`
  // is typed in the box it gives its focus to.
  const char *login, *typed, *registering;
  // with --select, lazer's leaderboard of the internet as it is in the
  // state of that name, without asking the site: scores, far, empty,
  // failed, loading, signed-out, supporter or team.
  const char *board;
  // with --shot, lazer's startup with the intro of that name.
  const char *intro;
  // the back key is held over the logo alone, and how many times the
  // window is asked to close.
  bool quit;
  uint32_t closes;
  bool click_set, click_right, click_held;
  float click_x, click_y;
  // with --shot of a play, how long before the frame it was paused, it was
  // continued, or it failed. NAN for none.
  double pause_for, resume_for, fail_for;
  // --size, --fps or --vsync was given, lazer's are not looked at then.
  bool sized, paced;
} options;

typedef struct {
  options o;
  aoku_beatmap map;
  // there is a beatmap, the menu opens without one.
  bool has_map;
  aoku_play play;
  aoku_auto player;
  // the mods a play starts with, and the beatmap played: the one there is,
  // made playable with them as lazer does. `used` are the mods it was made
  // with, seeded.
  aoku_mods mods, used;
  aoku_beatmap played;
  // when the play failed, in the time of the menu, the time of the map it
  // failed at and how fast its song went then. the fail sound, which a play
  // leaving stops, and whether the FailOverlay came.
  double failed_at, fail_time, fail_rate;
  ciren_voice fail_voice;
  bool fail_shown;
  // the score kept last, its replay exported from there.
  library_score kept;
  // lazer's PauseOverlay, FailOverlay and resume overlay, the voice of
  // their pause loop and the round of it it plays. the time of the map of
  // the last pause, NAN for none. the play waits for the orange cursor, or
  // left the window and pauses once it can. whether the window was the one
  // used and the play was in a break at the last frame.
  play_menu *pause_menu;
  ciren_voice loop_voice;
  uint32_t loop_round;
  double paused_at;
  bool resuming, want_pause, play_focused, rested;
  // the time of the menu of the frame being drawn.
  double overlay_time;
  // muted's volume of the song: where it goes from and to, since when, in
  // the time of the map, and the combo it was for. the last beat heard of
  // the metronome.
  double mute_from, mute_to, mute_since;
  uint32_t mute_combo;
  int64_t beat;
  // lazer's setting: the mods that hide leave the first object as it is.
  bool first_visible;
  canvas *canvas;
  scene *scene;
  menu *menu;
  // lazer's PlayerLoader, what it is about, and what it sets as lazer had
  // them. the play there is came through it, and is one started over.
  loader *loader;
  loader_entry entry;
  double values[LOADER_SETTING_COUNT];
  bool automatic, loaded, again;
  // what it changed and is not written yet, a bit each, and when it is.
  uint32_t unset;
  double set_at;
  // the hits of the play that count for its offset, as lazer's HitEvents.
  loader_hit *events;
  uint32_t nevents, events_room;
  // lazer's results, and the HitEvents of the play they show: what was
  // judged of its circles and of the heads of its sliders, and where the
  // object judged last ends. when the play passed, in the time of the menu,
  // NAN before. the results came after a play, and their applause.
  results *results;
  results_hit *judged;
  uint32_t njudged, judged_room;
  aoku_vec2 judged_end;
  bool judged_any, after_play;
  double passed_at;
  ciren_voice applause;
  // lazer's Prefer24HourTime.
  bool clock24;
  // when a play that starts over left, in the time of the menu, and where
  // it was then. NAN while none leaves.
  double left_at, left_time;
  // lazer's LightenDuringBreaks.
  bool lighten;
  // the files of the beatmap given when starting, empty when it names none.
  char song_path[2048], image_path[2048];

  // the folder of lazer when there is one, and what was read from it.
  storage storage;
  bool stored;
  library library;
  // no beatmap was given: the main screen goes through those of the
  // library, one set after the other. `set` is the one there is.
  bool roams;
  uint32_t set;
  // the next of them, made ready on a thread of its own. `dropped` when it
  // is no longer wanted once ready.
  pthread_t fetcher;
  _Atomic uint32_t fetching;
  bool dropped;
  entry next;
  // the set asked of it, one at random when under 0, or the beatmap of
  // the library when `wanted_map` is not. the side lazer's player shows it
  // from, and what it is to the ones heard.
  int32_t wanted, wanted_map, way;
  trailing trails;
  // the sets heard, in the order they were, and which of them is. lazer
  // goes back and forth through them before it takes another at random.
  uint32_t trail[64];
  uint32_t ntrail, trail_at;
  // the next song is taken at random, as lazer does unless told not to.
  bool shuffle;
  // every set by its name, for the list of the player.
  player_song *songs;
  uint32_t nsongs;
  // the song there is, as the player writes it.
  char title[512], artist[512];
  player_state now;
  // lazer's pictures of the bottom of the main screen, once fetched.
  banner_fetch *asked;
  menu_banner banners[ONLINE_BANNERS];
  uint32_t nbanners;

  // the beatmap there is as the library has it, nullptr when it has not.
  const library_map *playing;
  // lazer's song select, over the menu: whether it is opened, and the play
  // came from it. the beatmap it asked to hear once what is fetched now is
  // taken, and the one it asked to play once it is there, under 0 none.
  song_select *select;
  bool selecting, selected;
  int32_t pending_map, start_map;
  // the one asked to play is watched, started with ctrl.
  bool start_watching;
  select_settings choices;
  char sort[32], group[32], tab[32], order[32], random[32], hotkeys[32];
  char collection[64];
  keys keys;
  skin skin;
  menu_settings settings;
  scene_settings looks;
  // which picture is behind the main screen, as lazer has it.
  backgrounds *backs;
  // lazer's own picture of a guest, the one behind the song select for a
  // beatmap without a picture, and the one its player has for a song
  // without one.
  canvas_image guest;
  canvas_spare fallback, cover;
  // who plays, their avatar, and whether the badged thanks is shown.
  const canvas_image *avatar;
  bool supporter;
  // how loud everything, the song, the sounds and those of a play are. the
  // last is a share of the sounds. `away` is a share of everything while
  // the window is not the one used.
  float master, music, effects, hits, away;
  bool muted, focused;
  // how far left and right a sound goes with where it comes from.
  float positional;
  // milliseconds the player moved every beatmap by, in lazer.
  double offset;
  // lazer's MouseDisableWheel: the wheel alone is not the volume in a play.
  bool menu_music, mouse_plays, show_fps, wheel_off;
  // lazer's ConfineMouseMode, never, during a play or always, its window in
  // full screen with MinimiseOnFocusLossInFullscreen, and whether the pointer
  // is kept in for now.
  uint32_t confine;
  bool exclusive, minimises, confined;
  // lazer's startup: its Loader, then the intro chosen, its plan and the
  // voices it says, `starting` until the main screen came. `made` is how
  // many of the steps of the game are made, one a frame while it plays.
  // its song is the theme when `themed`, `song_file` the bytes it is read
  // from.
  intro *intro;
  intro_kind intro_kind;
  intro_plan opening;
  bool menu_voice, starting, themed, song_started, seen_off, spinning;
  uint32_t made;
  // when the Loader came, when it is done with its spinner, when the intro
  // started, and what the intro is behind the menu once it came.
  double loader_at, loaded_at, intro_at, intro_shift;
  ciren_sound *voices[3];
  uint8_t *song_file;
  bitmaps_ahead *ahead;
  // the device opens on a thread of its own as the Loader is there, which
  // reads the sounds with it: nothing of them is touched while `unheard`.
  pthread_t opener;
  _Atomic bool opened;
  bool unheard, sounds_loaded;
  // how much of the music is heard, which the intro and the farewell
  // ease, and how much earlier than where it is best heard a song fetched
  // is read from.
  tween share[2];
  double fetch_lead;
  // how loud everything is as lazer's hold to exit quietens it, and the
  // window was asked to close: the screens over the main one go first.
  float hold_volume;
  bool closing;
  // lazer's BeatmapHitsounds and BeatmapSkins.
  bool beatmap_sounds, beatmap_skins;
  // lazer's VolumeOverlay, and when the levels it changed are written, the
  // ones still to write a bit each.
  volume *volume;
  double save_at;
  uint32_t unsaved;
  // lazer's SettingsOverlay, and whether it was open at the last frame.
  settings *panel;
  bool configuring;
  // lazer's APIAccess and its LoginOverlay: who is signed in as of the last
  // look, what they were then, their pictures, and whether the overlay was
  // open at the last frame.
  account *account;
  account_view viewed;
  // who the player follows, and what the song select was last told of who
  // is signed in.
  int64_t friends[1024];
  uint32_t nfriends, befriended;
  song_select *told;
  select_account told_of;
  account_state was;
  bool greeted;
  login *login;
  // lazer's AccountCreationOverlay, and whether it is over the screen.
  creation *creation;
  bool creating;
  // the link lazer's ExternalLinkDialog asks about.
  char leaving[256];
  bool logging;
  canvas_image portrait, user_cover, team_flag;
  // the site was asked for the pictures of the season.
  bool seasoned;
  // lazer's SaveUsername, SavePassword and UserOnlineStatus.
  bool save_name, save_login;
  login_status status;
  // who the library read as playing, before anyone signed in, and whether
  // lazer kept them signed in.
  char saved_user[64], saved_country[8];
  int64_t saved_id;
  bool kept_login;
  // the screen of this frame drew it already.
  bool overlaid;
  // lazer's DiscordRichPresence, its mode, and its UserOnlineStatus is
  // Offline.
  presence *presence;
  presence_mode rich;
  bool offline;

  // what the player did in the play.
  replay replay;
  uint8_t buttons;

  screen screen;
  // the play is the perfect player's.
  bool watching;
  // when the window opened, the time of the menu counts from it.
  uint64_t epoch;
  // when the play came on screen.
  uint64_t revealed;

  // the song, and the clock when there is none: `origin` is when the map was
  // at `start`. `loops` when it starts over once it ended.
  ciren *audio;
  tempo_song *song;
  // how fast what is heard of it goes, which the clock follows, and the
  // mods on set it.
  tempo_plan plan;
  // the plan the next song is made at, and a play waiting for its own.
  tempo_plan fetch_plan;
  bool waiting;
  nightcore beats;
  // the song read apart for the main screen to show what is heard of it.
  spectrum *heard;
  ciren_sound *samples[SAMPLE_COUNT];
  // the long ones, a song of minutes for some of a skin: where each is, a
  // file or a sound built in, and the song it is read as while it is about
  // to be heard. its sound is among the samples meanwhile, and nothing is
  // kept of it otherwise.
  char *late[SAMPLE_COUNT];
  bool late_built[SAMPLE_COUNT];
  tempo_song *late_songs[SAMPLE_COUNT];
  // what a play sounds like.
  hitsounds *sounds;
  ciren_voice track;
  uint64_t origin;
  double start;
  bool loops;
  // the player paused the song.
  bool paused;
  // where the pointer is, from the left for a click to be heard there.
  float pointer_x, pointer_y;
  // where a play starts and ends, and where the menu starts the song.
  double from, end, preview;

  uint32_t frames;
  // the keys a run that closes by itself was given on its way to the song
  // select, and when the main screen came.
  uint32_t keyed;
  uint64_t keyed_since;
  // frames and time spent drawing since the numbers on screen were made.
  uint64_t since;
  uint32_t counted;
  double spent;
  scene_hud hud;
} game;

/* ========================================================================== */
/* time. the map runs on the song: where the player hears it is where the     */
/* map is, for a frame and for a key alike.                                   */
/* ========================================================================== */

static double menu_time(const game *g, uint64_t nanos);

static double map_time(const game *g, uint64_t nanos) {
  // lazer's fail animation takes the frequency of the song from 1 to 0, the
  // map going on as far as it is heard.
  if (!isnan(g->failed_at)) {
    double t = fmin(fmax(menu_time(g, nanos) - g->failed_at, 0), FAIL_FALL);

    return g->fail_time + g->fail_rate * (t - t * t / (2 * FAIL_FALL));
  }

  // a clock that is paused stays where it was.
  if (g->paused) {
    return g->start;
  }

  if (g->track) {
    double heard = ciren_position_at(g->audio, g->track, nanos);
    double song = tempo_song_at(&g->plan, heard) * 1000;
    // lazer adds what the player set for every beatmap and for this one,
    // in real time: more of the map the faster it goes.
    double offset = g->offset + (g->playing ? g->playing->offset : 0);

    return song + offset * tempo_rate(&g->plan, song / 1000);
  }

  // the song would have been heard that long since it was at `start`.
  double heard = ((double)nanos - (double)g->origin) / 1e9 +
                 tempo_heard_at(&g->plan, g->start / 1000);
  double time = tempo_song_at(&g->plan, heard) * 1000;

  return g->loops && g->end > 0 ? fmod(time, g->end + TRAIL) : time;
}

// milliseconds since the window opened, the time of the menu.
static double menu_time(const game *g, uint64_t nanos) {
  return ((double)nanos - (double)g->epoch) / 1e6;
}

// the play was asked for when starting, there is no menu around it.
static bool direct(const game *g) {
  return g->o.play || g->o.watch;
}

// how long the farewell of the main screen lasts, as lazer's intro has it:
// longer for its voice to be heard.
static double farewell_of(const game *g) {
  return g->menu_voice ? 3000 : 500;
}

// how much of the music is heard at `time` of the menu, as the intro and
// the farewell ease it.
static float share_at(const game *g, double time) {
  return time < g->share[1].start ? tween_at(&g->share[0], time)
                                  : tween_at(&g->share[1], time);
}

static void join(char *out, size_t size, const char *folder, aoku_str name) {
  if (!name.len) {
    out[0] = 0;
    return;
  }

  snprintf(out, size, "%s/%.*s", folder, (int)name.len, name.at);

  // maps written on windows name their files with its slashes.
  for (char *c = out + strlen(folder); *c; c++) {
    if (*c == '\\') {
      *c = '/';
    }
  }
}

// everything is as loud as the player set it, less while away or muted.
static void apply_volume(game *g) {
  if (g->audio && !g->unheard) {
    ciren_set_gain(g->audio, g->muted ? 0
                                      : g->master * (g->focused ? 1 : g->away) *
                                          g->hold_volume);
  }
}

// the plan the rate mods set for the beatmap there is, its ramps only in a
// play: from its first object to the end of its last.
static void plan_for(const game *g, tempo_plan *p, bool playing) {
  double first = 0;
  double last = 0;

  if (g->has_map && g->map.nobjects) {
    first = last = g->map.objects[0].time;

    for (uint32_t i = 0; i < g->map.nobjects; i++) {
      last = fmax(last, g->map.objects[i].end_time);
    }
  }

  tempo_plan_mods(p, &g->mods, first / 1000, last / 1000, playing);
}

// the plan of the song on the screen there is: lazer leaves the mods out of
// the song of its main menu, and ramps the rate in a play only.
static void screen_plan(const game *g, tempo_plan *p) {
  if (g->screen == SCREEN_MENU && !g->selecting) {
    tempo_plan_constant(p, 1, 1);
  }
  else {
    plan_for(g, p, g->screen == SCREEN_PLAY);
  }
}

static void song_piece(void *ctx, int64_t at, size_t frames, const int16_t *pcm,
                       int64_t end) {
  tempo_song_piece(ctx, at, frames, pcm, end);
}

static void song_read(void *ctx, size_t frames) {
  tempo_song_end(ctx, frames);
}

static void stop_job(void *ctx) {
  sound_stop(ctx);
}

// where a song `length` seconds long is heard from first, in seconds, as
// find_preview has it: `preview` milliseconds in, or two fifths of it
// under 0.
static double first_of(double preview, double length) {
  double at = preview >= 0 ? preview / 1000 : length * 0.4;

  return at < length ? at : 0;
}

static double first_heard(double preview, const tempo_song *song) {
  return first_of(preview, song ? tempo_seconds(song) : INFINITY);
}

static size_t read_job(void *ctx, int64_t at, int16_t *pcm, size_t frames) {
  return sound_read(ctx, at, pcm, frames);
}

// the song `job` opened made at `plan`, heard as it is read: from `before`
// milliseconds before `preview` first, as first_heard has it. nullptr when
// it cannot be read.
static tempo_song *read_song(ciren *c, sound_job *job, uint32_t rate,
                             size_t frames, const tempo_plan *plan,
                             double preview, double before) {
  double length = rate ? (double)frames / rate : 0;
  double from = fmax(first_of(preview, length) - before / 1000, 0);
  tempo_song *s =
    job
      ? tempo_song_stream(
          c, rate, frames, plan,
          &(tempo_source){.ctx = job, .stop = stop_job, .read = read_job}, from)
      : nullptr;

  if (!s) {
    sound_stop(job);
  }

  return s;
}

// the sound `job` opened, all of it kept as it is read on threads of its
// own: one short enough, heard by many voices at once. nullptr when it
// cannot be read.
static tempo_song *read_sound(ciren *c, sound_job *job, uint32_t rate,
                              size_t frames) {
  tempo_plan plan;

  tempo_plan_constant(&plan, 1, 1);

  tempo_song *s =
    job ? tempo_song_open(c, rate, frames, &plan,
                          &(tempo_source){.ctx = job, .stop = stop_job})
        : nullptr;

  if (!s) {
    sound_stop(job);
    return nullptr;
  }

  // two of the fast cores are left to the frames and the spectrum.
  uint32_t cores = sound_cores();

  if (!sound_start(job, 0, TEMPO_MARGIN, cores > 3 ? cores - 2 : 1, song_piece,
                   song_read, s)) {
    tempo_free(s);
    return nullptr;
  }

  return s;
}

// the same of the song at `path`.
static tempo_song *load_song(ciren *c, const char *path, const tempo_plan *plan,
                             double preview, double before) {
  uint32_t rate = 0;
  size_t frames = 0;
  sound_job *job = path[0] ? sound_open(path, &rate, &frames) : nullptr;

  return read_song(c, job, rate, frames, plan, preview, before);
}

// a sound this long or longer is read when it is to be heard, in seconds,
// and one this long or longer is not kept.
static constexpr double LATE = 2;
static constexpr double STREAMED = 20;

// the sound at `from`, a file, or one built in when `built`.
static sound_job *open_sample(const char *from, bool built, uint32_t *rate,
                              size_t *frames) {
  if (!built) {
    return sound_open(from, rate, frames);
  }

  const resource *r = resource_find(from);

  return r ? sound_open_bytes(r->data, r->size, rate, frames) : nullptr;
}

// the sample `at` is the sound at `from`: kept decoded, or only where it is
// when it is long.
static void set_sample(game *g, uint32_t at, const char *from, bool built) {
  uint32_t rate = 0;
  size_t frames = 0;
  sound_job *job = open_sample(from, built, &rate, &frames);
  bool late = job && (double)frames >= LATE * rate;

  sound_stop(job);

  if (late) {
    g->late[at] = strdup(from);
    g->late_built[at] = built;
  }
  else {
    g->samples[at] =
      built ? sound_built(g->audio, from) : ciren_load(g->audio, from);
  }
}

// the sample at `at`, a long one read from now on and heard as it is.
static ciren_sound *sample_at(game *g, uint32_t at) {
  if (!g->samples[at] && g->late[at] && g->audio) {
    uint32_t rate = 0;
    size_t frames = 0;
    sound_job *job =
      open_sample(g->late[at], g->late_built[at], &rate, &frames);

    tempo_plan plan;

    tempo_plan_constant(&plan, 1, 1);
    // a skin may have a whole song for one, which is heard as it is read.
    g->late_songs[at] = (double)frames >= STREAMED * rate
                          ? read_song(g->audio, job, rate, frames, &plan, 0, 0)
                          : read_sound(g->audio, job, rate, frames);

    if (g->late_songs[at]) {
      g->samples[at] = (ciren_sound *)tempo_sound(g->late_songs[at]);
    }
  }

  return g->samples[at];
}

// `count` samples from `at` on are heard no more: the long ones go.
static void rest_samples(game *g, uint32_t at, uint32_t count) {
  for (uint32_t i = at; i < at + count; i++) {
    if (g->late_songs[i]) {
      tempo_free(g->late_songs[i]);
      g->late_songs[i] = nullptr;
      g->samples[i] = nullptr;
    }
  }
}

static void open_device(game *g) {
  if (g->o.mute) {
    return;
  }

  g->audio = CIREN_OPEN(.frames = 128);

  if (!g->audio) {
    fputs("aoku: no audio output, playing without sound\n", stderr);
    return;
  }

  apply_volume(g);
}

// the song of the beatmap given, read from `before` milliseconds before
// where it is best heard on the main screen.
static void load_given(game *g, double before) {
  tempo_plan plan;

  if (!g->audio || !g->has_map) {
    return;
  }

  // a play started at once is made at its own rate from the start, the
  // main menu at none.
  tempo_plan_constant(&plan, 1, 1);

  if (direct(g)) {
    plan_for(g, &plan, true);
  }

  // a play is heard from its start.
  g->song = load_song(g->audio, g->song_path, &plan,
                      direct(g) ? fmax(g->from, 0) : g->map.preview,
                      direct(g) ? 0 : before);

  if (g->song) {
    g->plan = plan;
  }
  else {
    fprintf(stderr, "aoku: cannot read %s, playing without its song\n",
            g->song_path);
  }
}

// the samples of the screens and of a play.
static void load_sounds(game *g) {
  // where each is in osu-resources, under its Samples.
  static const char *const names[SAMPLE_DIALOG] = {
    "Gameplay/failsound",
    "Gameplay/catch-banana",
    "Gameplay/nightcore-hat",
    "Gameplay/nightcore-clap",
    "Gameplay/nightcore-kick",
    "Gameplay/nightcore-finish",
    "Gameplay/restart",
    "Gameplay/pause-loop.mp3",
    "Menu/osu-logo-select",
    "Menu/button-hover",
    "Menu/button-play-select",
    "Menu/back-to-logo",
    "Menu/button-default-select",
    "Menu/button-daily-select",
    "Menu/back-to-top",
    "Menu/osu-logo-swoosh",
    "Menu/osu-logo-heartbeat",
    "Menu/osu-logo-downbeat",
    "UI/button-select",
    "UI/toolbar-hover",
    "UI/toolbar-select",
    "UI/button-hover",
    "UI/overlay-pop-in",
    "UI/overlay-pop-out",
    "UI/cursor-tap",
    "UI/default-hover",
    "UI/default-select",
    "UI/screen-back",
    "SongSelect/select-difficulty",
    "SongSelect/select-expand",
    "SongSelect/select-random",
    "SongSelect/random-spin",
    "SongSelect/confirm-selection",
    "SongSelect/leaderboard-score",
    "UI/tabselect-select",
    "UI/dropdown-open",
    "UI/dropdown-close",
    "UI/check-on",
    "UI/check-off",
    "Keyboard/key-press-1.mp3",
    "Keyboard/key-delete.mp3",
    "UI/generic-error",
    "SongSelect/select-group",
    "UI/menu-open",
    "UI/menu-close",
    "UI/menu-sub-open",
    "UI/menu-open-select",
    "UI/overlay-pop-in",
    "UI/overlay-pop-out",
    "Keyboard/key-press-2.mp3",
    "Keyboard/key-press-3.mp3",
    "Keyboard/key-press-4.mp3",
  };
  static const char *const SOUNDS[] = {".wav", ".mp3", ".ogg", nullptr};
  char path[2048];

  g->sounds_loaded = true;

  if (!g->audio) {
    return;
  }

  // the sounds of a play are the skin's when it has them, named without
  // their folder and their extension.
  for (uint32_t i = 0; g->stored && i < SAMPLE_MENU; i++) {
    char name[64];

    snprintf(name, sizeof name, "%s", strchr(names[i], '/') + 1);
    name[strcspn(name, ".")] = 0;

    if (skin_path(&g->library, &g->storage, name, SOUNDS, path, sizeof path)) {
      // a skin may have a whole song for a play that fails or pauses.
      if (i == SAMPLE_FAIL || i == SAMPLE_PAUSE_LOOP) {
        set_sample(g, i, path, false);
      }
      else {
        g->samples[i] = ciren_load(g->audio, path);
      }
    }
  }

  // lazer looks for its restart under an older name too.
  if (g->stored && !g->samples[SAMPLE_RESTART] &&
      skin_path(&g->library, &g->storage, "pause-retry-click", SOUNDS, path,
                sizeof path)) {
    g->samples[SAMPLE_RESTART] = ciren_load(g->audio, path);
  }

  for (uint32_t i = 0; g->stored && i < HUD_SOUND_COUNT; i++) {
    if (skin_path(&g->library, &g->storage, strchr(HUD_SAMPLES[i], '/') + 1,
                  SOUNDS, path, sizeof path)) {
      g->samples[SAMPLE_HUD + i] = ciren_load(g->audio, path);
    }
  }

  // lazer's results look for the sounds of their accuracy circle and of
  // their applause in the skin, the others not.
  for (uint32_t i = 0; g->stored && i < RESULTS_SOUND_COUNT; i++) {
    bool skinned =
      i == RESULTS_SOUND_TICK ||
      (i >= RESULTS_SOUND_SWOOSH && i <= RESULTS_SOUND_IMPACT_SS) ||
      i >= RESULTS_SOUND_APPLAUSE_D;
    const char *name = i == RESULTS_SOUND_APPLAUSE
                         ? "applause"
                         : strchr(RESULTS_SAMPLES[i], '/') + 1;

    if (skinned &&
        skin_path(&g->library, &g->storage, name, SOUNDS, path, sizeof path)) {
      set_sample(g, SAMPLE_RESULTS + i, path, false);
    }
  }

  for (uint32_t i = 0; i < RESULTS_SOUND_APPLAUSE; i++) {
    if (!g->samples[SAMPLE_RESULTS + i] && !g->late[SAMPLE_RESULTS + i]) {
      snprintf(path, sizeof path, "Samples/%s.wav", RESULTS_SAMPLES[i]);
      set_sample(g, SAMPLE_RESULTS + i, path, true);
    }
  }

  // the others are the ones lazer has built in, and so has aoku.
  for (uint32_t i = 0; i < SAMPLE_HUD; i++) {
    const char *name = names[i < SAMPLE_DIALOG ? i : 0];

    if (i >= SAMPLE_LOADER) {
      name = LOADER_SAMPLES[i - SAMPLE_LOADER];
    }
    else if (i >= SAMPLE_PLAY_MENU) {
      name = PLAY_MENU_SAMPLES[i - SAMPLE_PLAY_MENU];
    }
    else if (i >= SAMPLE_SETTINGS) {
      name = SETTINGS_SAMPLES[i - SAMPLE_SETTINGS];
    }
    else if (i >= SAMPLE_VOLUME) {
      name = VOLUME_SAMPLES[i - SAMPLE_VOLUME];
    }
    else if (i >= SAMPLE_MODS) {
      name = MOD_SELECT_SAMPLES[i - SAMPLE_MODS];
    }
    else if (i >= SAMPLE_COLLECTIONS) {
      name = COLLECTIONS_SAMPLES[i - SAMPLE_COLLECTIONS];
    }
    else if (i >= SAMPLE_DIALOG) {
      name = DIALOG_SAMPLES[i - SAMPLE_DIALOG];
    }

    if (!g->samples[i] && !g->late[i]) {
      snprintf(path, sizeof path, "Samples/%s%s", name,
               strchr(name, '.') ? "" : ".wav");
      set_sample(g, i, path, true);
    }
  }

  g->sounds = hitsounds_new(g->audio);
}

// the song heard from `from` of the map, at the rate it was made at.
static ciren_voice play_track(game *g, double from) {
  float gain = g->music * share_at(g, menu_time(g, ciren_now()));

  return CIREN_PLAY(g->audio, tempo_sound(g->song),
                    .from = tempo_heard_at(&g->plan, from / 1000),
                    .keep = !g->loops, .loop = g->loops, .gain = gain,
                    .silent = gain <= 0, .paused = g->paused);
}

// starts the song over at `from` of the map, and the clock with it. a play
// waiting for its song holds its clock there.
static void start_clock(game *g, double from, bool loops) {
  if (g->track) {
    ciren_stop(g->audio, g->track);
    g->track = 0;
  }

  g->origin = ciren_now();
  g->start = from;
  g->loops = loops;
  g->paused = g->waiting;

  if (g->song && !g->waiting) {
    g->track = play_track(g, from);
  }
}

// the clock alone goes at `plan` from where it is.
static void rebase(game *g, const tempo_plan *plan, uint64_t now) {
  double time = map_time(g, now);

  g->plan = *plan;

  if (!g->paused) {
    g->start = time;
    g->origin = now;
  }
}

// the rate mods of `m` go to the song, where it is in it kept: the song of
// the song select, and that of a play as it starts, with the ramps of wind
// up and wind down then. the main menu keeps them for later. true when the
// song is heard at its rate at once, false while it is made on a thread,
// the song going on as it was meanwhile.
static bool apply_rate(game *g, const aoku_mods *m) {
  tempo_plan plan;

  g->mods = *m;
  screen_plan(g, &plan);

  if (g->song) {
    tempo_ask(g->song, &plan);
    return tempo_plan_same(&plan, &g->plan);
  }

  if (!tempo_plan_same(&plan, &g->plan)) {
    rebase(g, &plan, ciren_now());
  }

  return true;
}

// the song made at the rate asked takes the place of the one heard, where
// it was in the song. a play that waited for it starts, with the song as
// it is when it could not be made.
static void follow_rate(game *g, uint64_t now) {
  if (!g->song || g->unheard) {
    return;
  }

  bool taken = tempo_take(g->song);

  if (g->waiting && (taken || !tempo_busy(g->song))) {
    g->plan = *tempo_heard(g->song);
    g->waiting = false;
    start_clock(g, g->start, false);
    return;
  }

  if (!taken) {
    return;
  }

  if (!g->track) {
    rebase(g, tempo_heard(g->song), now);
    return;
  }

  // where the song is once the new sound reaches the ear.
  uint64_t heard = now + (uint64_t)(ciren_latency(g->audio) * 1e9);
  double song =
    tempo_song_at(&g->plan, ciren_position_at(g->audio, g->track, heard));

  g->plan = *tempo_heard(g->song);
  ciren_stop(g->audio, g->track);
  g->track = play_track(g, song * 1000);
}

/* ========================================================================== */
/* muted: the song fades out as the combo grows, a metronome in its place.    */
/* ========================================================================== */

static bool mod_on(const game *g, aoku_mod mod) {
  return g->has_map && g->play.map && g->play.map->mods.on & AOKU_MOD_BIT(mod);
}

static double mod_value(const game *g, aoku_mod mod, uint8_t setting) {
  return g->play.map->mods.values[mod][setting];
}

// what muted has the song at: 1 less the share of its combo the combo is,
// eased over half a second. the metronome is at the rest.
static double muted(const game *g, double time) {
  double t = fmin(fmax((time - g->mute_since) / 500, 0), 1);

  // lazer's OutQuint.
  t = 1 - pow(1 - t, 5);
  return fmin(fmax(g->mute_from + (g->mute_to - g->mute_from) * t, 0), 1);
}

static float hit_gain(const game *g) {
  if (!mod_on(g, AOKU_MOD_MU) ||
      !mod_value(g, AOKU_MOD_MU, AOKU_MU_HIT_SOUNDS)) {
    return 1;
  }

  return (float)muted(g, map_time(g, ciren_now()));
}

// the song as muted has it, and at half once the play failed, as lazer's
// fail animation does.
static void mute(game *g, double time) {
  bool failed = !isnan(g->failed_at);

  if (!mod_on(g, AOKU_MOD_MU)) {
    if (failed && g->track) {
      ciren_voice_gain(g->audio, g->track, g->music * 0.5f);
    }

    return;
  }

  double count = mod_value(g, AOKU_MOD_MU, AOKU_MU_COMBO);
  double dim = count == 0 ? 1 : g->play.combo / count;

  if (mod_value(g, AOKU_MOD_MU, AOKU_MU_INVERSE)) {
    dim = 1 - dim;
  }

  if (g->play.combo != g->mute_combo) {
    g->mute_from = muted(g, time);
    g->mute_to = 1 - dim;
    g->mute_since = time;
    g->mute_combo = g->play.combo;
  }

  if (g->track) {
    ciren_voice_gain(g->audio, g->track,
                     g->music * (float)muted(g, time) * (failed ? 0.5f : 1));
  }
}

// the beat of target practice's metronome and muted's, from a bar before the
// first object on. all but the first of a bar are an octave down, as lazer
// has them.
static void metronome(game *g, double time) {
  const aoku_beatmap *b = g->play.map;
  bool practice =
    mod_on(g, AOKU_MOD_TP) && mod_value(g, AOKU_MOD_TP, AOKU_TP_METRONOME);
  bool mute =
    mod_on(g, AOKU_MOD_MU) && mod_value(g, AOKU_MOD_MU, AOKU_MU_METRONOME);

  if ((!practice && !mute) || !g->audio || !b->nobjects ||
      !sample_at(g, SAMPLE_METRONOME)) {
    return;
  }

  const aoku_timing *red = nullptr;

  for (uint32_t i = 0; i < b->ntimings; i++) {
    if (!b->timings[i].uninherited) {
      continue;
    }

    if (red && b->timings[i].time > time) {
      break;
    }

    red = &b->timings[i];
  }

  if (!red || time < b->objects[0].time - red->beat_length * red->meter) {
    return;
  }

  double since = time - red->time;
  int64_t beat = (int64_t)floor(since / red->beat_length);
  int64_t key = (int64_t)(red - b->timings) << 32 | (beat & 0xffffffff);

  if (key == g->beat) {
    return;
  }

  g->beat = key;

  // lazer lets a beat go when the frame came too late for it.
  float gain = g->effects * (mute ? (float)(1 - muted(g, time)) : 1);

  if (since - (double)beat * red->beat_length < 16 && gain > 0) {
    CIREN_PLAY(g->audio, sample_at(g, SAMPLE_METRONOME), .gain = gain,
               .rate = red->meter && beat % red->meter ? 0.5f : 1);
  }
}

// the settings of lazer that decide what a play sounds like.
static void tune_sounds(game *g) {
  if (g->sounds && g->stored) {
    const storage *s = &g->storage;

    hitsounds_set(g->sounds,
                  &(hitsounds_settings){
                    .beatmap_sounds = g->beatmap_sounds,
                    .beatmap_skins = g->beatmap_skins,
                    .positional = g->positional,
                    .first_break = storage_flag(
                      s, "game.ini", "AlwaysPlayFirstComboBreak", true),
                  });
  }
}

// the same, and the sounds of the skin of the player.
static void skin_sounds(game *g) {
  tune_sounds(g);

  if (g->sounds && g->stored) {
    hitsounds_skin(g->sounds, &g->library, &g->storage);
  }
}

// the same, but not while the device opens apart: it does them itself.
static void dress_sounds(game *g) {
  if (!g->unheard) {
    skin_sounds(g);
  }
}

// how loud a hit sound is: lazer's own volume for them, not the one of its
// other sounds, and what muted leaves of it.
static float hits_gain(const game *g) {
  return g->hits * hit_gain(g);
}

/* ========================================================================== */
/* the beatmap there is, and the one after it.                                */
/* ========================================================================== */

// reads the beatmap at `path`, ready to be played. says why not when `loud`.
static bool read_map(aoku_beatmap *map, const char *path, bool loud) {
  const char *why = nullptr;

  if (aoku_beatmap_load(map, path) != AOKU_OK) {
    if (loud) {
      fprintf(stderr, "aoku: cannot read %s\n", path);
    }

    return false;
  }

  if (map->mode != 0) {
    why = "aoku: only osu! maps are played, not the other modes\n";
  }
  else {
    aoku_beatmap_prepare(map);

    if (!map->nobjects) {
      why = "aoku: the map has no objects\n";
    }
  }

  if (why) {
    if (loud) {
      fputs(why, stderr);
    }

    aoku_beatmap_free(map);
    return false;
  }

  return true;
}

// the menu plays the song from where the map says it is best heard, or from
// two fifths of it when it says nothing, as lazer does.
static void find_preview(game *g) {
  double length = g->song ? tempo_seconds(g->song) * 1000 : g->end;

  g->preview = g->map.preview >= 0 ? g->map.preview : length * 0.4;

  if (g->preview >= length) {
    g->preview = 0;
  }
}

// a play of the beatmap there is with the mods chosen, on the beatmap lazer
// would make playable of it. random and target practice take a new seed
// each time, kept with the score.
static void start_play(game *g) {
  aoku_mods mods = g->mods;

  aoku_play_free(&g->play);
  aoku_beatmap_free(&g->played);
  aoku_mods_seed(&mods);

  if (aoku_beatmap_playable(&g->played, &g->map, &mods) != AOKU_OK ||
      !g->played.nobjects) {
    aoku_beatmap_free(&g->played);
    aoku_mods_init(&mods);
    aoku_beatmap_playable(&g->played, &g->map, &mods);
  }

  g->used = mods;
  aoku_play_init(&g->play, &g->played);
  g->play.first_visible = g->first_visible;
  g->failed_at = NAN;
  g->fail_shown = false;
  g->paused_at = NAN;
  // muted starts from half and eases to where the combo has it.
  g->mute_from = g->mute_to = 0.5;
  g->mute_since = -INFINITY;
  g->mute_combo = UINT32_MAX;
  g->beat = INT64_MIN;
}

// the beatmap just read is the one there is.
static void adopt(game *g) {
  aoku_str title = g->map.title.len ? g->map.title : g->map.title_unicode;
  aoku_str artist = g->map.artist.len ? g->map.artist : g->map.artist_unicode;

  snprintf(g->title, sizeof g->title, "%.*s", (int)title.len, title.at);
  snprintf(g->artist, sizeof g->artist, "%.*s", (int)artist.len, artist.at);
  start_play(g);

  // a moment to get ready before the first object, and the lead the map asks.
  // the beatmap of an intro may have none, it ends with its song.
  uint32_t n = g->map.nobjects;
  double first = n ? g->map.objects[0].time : 0;
  double lead = first - LEAD < -g->map.lead_in ? first - LEAD : -g->map.lead_in;

  g->from = isnan(g->o.start) ? (lead < 0 ? lead : 0) : g->o.start;
  g->end = n         ? g->map.objects[n - 1].end_time
           : g->song ? tempo_seconds(g->song) * 1000 - TRAIL
                     : 0;
  g->has_map = true;
  find_preview(g);
}

// the set `wanted` of the library, or one other than the one there is as
// lazer shuffles when it is under 0 or cannot be read: its beatmap read
// into `map`, and where its song and its image are.
static bool choose(const game *g, int32_t wanted, int32_t wanted_map,
                   aoku_beatmap *map, char *song, char *image, size_t size,
                   uint32_t *set) {
  const library *l = &g->library;
  char path[2048];

  // a beatmap asked for by its place is that one or none.
  for (int tries = 0; tries < (wanted_map >= 0 ? 1 : 8); tries++) {
    bool asked = wanted >= 0 && tries == 0;
    uint32_t pick = wanted_map >= 0 ? l->maps[wanted_map].set
                    : asked         ? (uint32_t)wanted
                                    : arc4random_uniform(l->nsets);

    if (!asked && wanted_map < 0 && pick == g->set && g->has_map &&
        l->nsets > 1) {
      continue;
    }

    const library_map *m =
      wanted_map >= 0 ? &l->maps[wanted_map] : library_first(l, pick);

    if (!m || !storage_file(&g->storage, m->map, path, sizeof path) ||
        !read_map(map, path, false)) {
      continue;
    }

    if (!storage_file(&g->storage, m->audio, song, size)) {
      song[0] = 0;
    }

    if (!storage_file(&g->storage, m->background, image, size)) {
      image[0] = 0;
    }

    *set = pick;
    return true;
  }

  return false;
}

// the picture of the beatmap fetched, read on a thread of its own while its
// song is opened.
typedef struct {
  const char *path;
  entry *e;
  pthread_t thread;
  bool apart;
} picture_read;

static void *read_picture(void *ctx) {
  picture_read *r = ctx;

  if (!gpu_decode_image(r->path, 1920, &r->e->image, &r->e->image_w,
                        &r->e->image_h)) {
    r->e->image = nullptr;
  }

  return nullptr;
}

// starts it, or reads it in `wait_picture` when no thread can be had.
static void start_picture(picture_read *r) {
  r->apart =
    r->path[0] && !pthread_create(&r->thread, nullptr, read_picture, r);
}

static void wait_picture(picture_read *r) {
  if (r->apart) {
    pthread_join(r->thread, nullptr);
  }
  else if (r->path[0]) {
    read_picture(r);
  }
}

// makes the next beatmap ready into `next`. everything slow is here, the
// frames go on meanwhile.
static void *fetch(void *ctx) {
  game *g = ctx;
  entry *e = &g->next;
  char song[2048];
  char image[2048];
  int32_t wanted = g->wanted;
  int32_t wanted_map = g->wanted_map;

  *e = (entry){.index = -1};

  // a set whose song the system cannot read is passed over while another
  // may do, lazer reads formats macos does not.
  for (int tries = 0; tries < 4 && !e->song; tries++) {
    if (e->found) {
      aoku_beatmap_free(&e->map);
      spectrum_free(e->heard);
      free(e->image);
      e->heard = nullptr;
      e->image = nullptr;
      e->found = false;
    }

    if (!choose(g, wanted, wanted_map, &e->map, song, image, sizeof song,
                &e->set)) {
      break;
    }

    // the one asked for is asked for once.
    wanted = -1;
    e->index = wanted_map;
    e->found = true;

    picture_read picture = {.path = image, .e = e};

    start_picture(&picture);

    if (g->audio) {
      e->song = load_song(g->audio, song, &g->fetch_plan, e->map.preview,
                          g->fetch_lead);
    }

    // a song that is played tells its notes itself.
    if (song[0] && !e->song) {
      e->heard = spectrum_load(
        song,
        fmax(first_heard(e->map.preview, e->song) - g->fetch_lead / 1000, 0));
    }

    wait_picture(&picture);

    // a beatmap asked for by its place is kept even without its song.
    if (!g->audio || wanted_map >= 0) {
      break;
    }
  }

  atomic_store(&g->fetching, FETCH_DONE);
  return nullptr;
}

static void drop(game *g) {
  entry *e = &g->next;

  if (e->found) {
    aoku_beatmap_free(&e->map);
  }

  tempo_free(e->song);
  spectrum_free(e->heard);
  free(e->image);
  *e = (entry){};
  g->dropped = false;
  atomic_store(&g->fetching, FETCH_IDLE);
}

// the set there is now is one more of those heard, unless it is one of them.
static void remember(game *g) {
  constexpr uint32_t most = countof(g->trail);

  switch (g->trails) {
    case TRAIL_AFTER:
      if (g->ntrail == most) {
        memmove(g->trail, g->trail + 1, (most - 1) * sizeof *g->trail);
        g->ntrail--;
      }

      g->trail_at = g->ntrail;
      g->trail[g->ntrail++] = g->set;
      break;

    case TRAIL_BEFORE:
      if (g->ntrail == most) {
        g->ntrail--;
      }

      memmove(g->trail + 1, g->trail, g->ntrail * sizeof *g->trail);
      g->trail[0] = g->set;
      g->trail_at = 0;
      g->ntrail++;
      break;

    default:
      break;
  }
}

// where the beatmap there is is in the library, under 0 when it is not.
static int32_t playing_index(const game *g) {
  return g->playing ? (int32_t)(g->playing - g->library.maps) : -1;
}

// lazer's Next() for what is behind the main screen: the picture after the
// one there is asked for.
static void next_background(game *g, double time) {
  char path[2048] = "";

  if (!g->backs) {
    return;
  }

  if (!g->playing ||
      !storage_file(&g->storage, g->playing->background, path, sizeof path)) {
    snprintf(path, sizeof path, "%s", g->image_path);
  }

  backgrounds_next(g->backs, (uint32_t)playing_index(g),
                   path[0] ? path : nullptr, time);
}

// gives it to the main screen once it is read.
static void take_background(game *g, double time) {
  uint8_t *rgba;
  uint32_t width, height;

  if (g->backs && g->menu &&
      backgrounds_take(g->backs, time, &rgba, &width, &height)) {
    menu_background(g->menu, canvas_image_of(g->canvas, rgba, width, height),
                    time);
    free(rgba);
  }
}

// the beatmap made ready takes the place of the one there is, at `time` of
// the menu. false when none could be.
static bool take(game *g, double time) {
  entry *e = &g->next;

  if (!e->found) {
    drop(g);
    return false;
  }

  if (g->track) {
    ciren_stop(g->audio, g->track);
    g->track = 0;
  }

  // the theme was read from its bytes, which go once nothing reads them.
  tempo_free(g->song);
  aoku_play_free(&g->play);
  aoku_beatmap_free(&g->map);
  spectrum_free(g->heard);
  free(g->song_file);
  g->song_file = nullptr;
  g->map = e->map;
  g->song = e->song;

  if (g->song) {
    g->plan = *tempo_heard(g->song);
  }

  g->heard = e->heard;
  g->set = e->set;
  g->playing = e->index >= 0 ? &g->library.maps[e->index]
                             : library_first(&g->library, e->set);
  adopt(g);
  remember(g);
  // the mods may have changed while it was made.
  apply_rate(g, &g->mods);
  canvas_set_backdrop(
    g->canvas, e->image
                 ? canvas_image_of(g->canvas, e->image, e->image_w, e->image_h)
                 : (canvas_image){});

  if (g->menu) {
    menu_load(g->menu, &g->map, time);
  }

  if (g->select) {
    select_current(g->select, playing_index(g), &g->map, time);
  }

  // lazer goes on to its next picture with every beatmap.
  next_background(g, time);
  free(e->image);
  *e = (entry){};
  atomic_store(&g->fetching, FETCH_IDLE);
  return true;
}

// the song of the menu ended: it does not start over when there are others.
static bool song_over(game *g, uint64_t now) {
  if (g->paused) {
    return false;
  }

  return g->track ? !ciren_playing(g->audio, g->track)
                  : map_time(g, now) > g->end + TRAIL;
}

// a setting of skin.ini lazer reads as a bool, `otherwise` when not set.
static bool skin_flag(const skin *sk, const char *key, bool otherwise) {
  const char *value = skin_set(sk, key);

  return value ? !strcasecmp(value, "true") || atoi(value) != 0 : otherwise;
}

// lazer's pointer of a play for the skin: the images of the first skin with
// a cursor for a legacy one, set as that skin says, or argon's or
// triangles' own.
static void dress_cursor(game *g) {
  canvas *c = g->canvas;
  skin *sk = &g->skin;
  bool argon = !sk->l || sk->l->skin_kind == LIBRARY_SKIN_ARGON ||
               sk->l->skin_kind == LIBRARY_SKIN_ARGON_PRO;

  c->cursor = c->cursor_middle = nullptr;
  c->cursor_kind = argon ? CANVAS_CURSOR_ARGON : CANVAS_CURSOR_TRIANGLES;
  c->cursor_expands = skin_flag(sk, "CursorExpand", true);

  if (!sk->legacy) {
    return;
  }

  skin_from from = skin_image(sk, "cursor", SKIN_OWN) ? SKIN_OWN : SKIN_CLASSIC;
  const skin_texture *cursor = skin_image(sk, "cursor", from);
  const skin_texture *middle = skin_image(sk, "cursormiddle", from);
  bool own = from == SKIN_OWN;

  c->cursor_kind = CANVAS_CURSOR_LEGACY;
  c->cursor_centred = !own || skin_flag(sk, "CursorCentre", true);
  c->cursor_spins = !own || skin_flag(sk, "CursorRotate", true);

  if (cursor) {
    c->cursor = &cursor->image;
    c->cursor_density = cursor->density;
  }

  if (middle) {
    c->cursor_middle = &middle->image;
    c->cursor_middle_density = middle->density;
  }
}

// what the player made of lazer is put on the screens: the skin, its
// pointer, and its image behind the menu when lazer shows it there.
// how lazer is set, for its results.
static void tell_results(game *g) {
  if (g->results) {
    results_set(g->results, &(results_settings){
                              .clock24 = g->clock24,
                              .classic = g->looks.classic,
                              .hold_delay = g->settings.hold_delay,
                              .avatar = g->settings.avatar,
                            });
  }
}

// who plays is lazer's LocalUser: the player its site told of, the name
// signed in with until it does, and its guest while nobody is signed in. a
// run that asks the site nothing has who lazer kept signed in.
static void who_plays(game *g) {
  const account_view *v = &g->viewed;
  library *l = &g->library;
  const char *name = "Guest", *country = "Unknown";
  int64_t id = 1;

  if (!g->account && !g->o.login) {
    if (g->kept_login) {
      name = g->saved_user;
      country = g->saved_country;
      id = g->saved_id;
    }
  }
  else if (v->state != ACCOUNT_OFFLINE && v->known) {
    name = v->user.name;
    country = v->user.country[0] ? v->user.country : country;
    id = v->user.id;
  }
  else if (v->state != ACCOUNT_OFFLINE && v->provided[0]) {
    bool saved = !strcmp(v->provided, g->saved_user);

    name = v->provided;
    country = saved ? g->saved_country : country;
    id = saved ? g->saved_id : id;
  }

  snprintf(l->user, sizeof l->user, "%s", name);
  snprintf(l->country, sizeof l->country, "%s", country);
  l->user_id = id;
}

// what the screens show of who plays.
static void name_player(game *g) {
  account_state state = g->viewed.state;

  who_plays(g);
  g->settings.player = g->library.user[0] ? g->library.user : "Guest";
  g->settings.avatar = g->portrait.texture ? &g->portrait
                       : g->guest.texture  ? &g->guest
                                           : nullptr;
  g->settings.supporter = g->supporter;
  // lazer gives the lights of the skin to those it thanks only.
  g->settings.has_glow = g->supporter && g->skin.has_glow;
  g->settings.connecting = state == ACCOUNT_CONNECTING ||
                           state == ACCOUNT_FAILING ||
                           state == ACCOUNT_VERIFYING;
  g->settings.failing = state == ACCOUNT_FAILING;
  g->settings.verifying = state == ACCOUNT_VERIFYING;
  g->choices.player = g->library.user[0] ? g->library.user : nullptr;
  g->choices.avatar = g->settings.avatar;
}

static void dress(game *g) {
  static const char *const IMAGES[] = {"@2x.png", "@2x.jpg", ".png", ".jpg",
                                       nullptr};
  char source[32];
  char path[2048];

  if (g->stored) {
    skin_load(&g->skin, g->canvas, &g->library, &g->storage);
  }

  dress_cursor(g);
  dress_sounds(g);

  // what is behind the main screen, for a run that has one.
  if (!g->backs && !g->o.play && !g->o.watch && !g->o.bench) {
    g->backs = backgrounds_new(g->o.shot != nullptr);

    // nobody is signed in where a picture is all there is to make.
    if (g->backs && g->o.shot) {
      backgrounds_season(g->backs, nullptr);
      g->seasoned = true;
    }
  }

  if (g->backs) {
    backgrounds_settings behind = {.supporter = g->supporter,
                                   .seasonal = SEASONAL_SOMETIMES,
                                   .own_skin = !g->library.skin_added};

    if (g->stored) {
      if (storage_setting(&g->storage, "game.ini", "MenuBackgroundSource",
                          source, sizeof source) &&
          strncmp(source, "Skin", 4)) {
        behind.source = BACKGROUNDS_BEATMAP;
      }

      if (storage_setting(&g->storage, "game.ini", "SeasonalBackgroundMode",
                          source, sizeof source)) {
        behind.seasonal = !strcmp(source, "Always")  ? SEASONAL_ALWAYS
                          : !strcmp(source, "Never") ? SEASONAL_NEVER
                                                     : SEASONAL_SOMETIMES;
      }

      behind.welcome = storage_setting(&g->storage, "game.ini", "IntroSequence",
                                       source, sizeof source) &&
                       !strcmp(source, "Welcome");

      if (skin_path(&g->library, &g->storage, "menu-background", IMAGES, path,
                    sizeof path)) {
        behind.skin = path;
      }
    }

    backgrounds_set(g->backs, &behind);
    next_background(g, 0);
  }

  if (!g->guest.texture) {
    g->guest =
      canvas_image_built(g->canvas, "Textures/Online/avatar-guest.png");
  }

  g->fallback.name = "Textures/Backgrounds/bg1.jpg";
  g->cover.name = "Textures/Backgrounds/bg2.jpg";

  name_player(g);
  g->settings.fallback = &g->fallback;
  g->settings.glow = g->skin.glow;
  g->settings.volume = g->master;
  g->looks.skin = &g->skin;

  if (g->scene) {
    scene_set(g->scene, &g->looks);
  }

  if (g->menu) {
    menu_set(g->menu, &g->settings);
    player_fallback(menu_player(g->menu), &g->cover);
  }

  if (g->select) {
    select_set(g->select, &g->choices);
  }

  tell_results(g);
}

/* ========================================================================== */
/* the screens.                                                               */
/* ========================================================================== */

static void report(const game *g) {
  printf("%llu points, %.2f%%, %ux, rank %s: %u great, %u ok, %u meh, %u "
         "miss\n",
         (unsigned long long)aoku_play_score(&g->play),
         aoku_play_accuracy(&g->play) * 100, g->play.highest_combo,
         aoku_rank_name(aoku_play_rank(&g->play)),
         g->play.counts[AOKU_RESULT_GREAT], g->play.counts[AOKU_RESULT_OK],
         g->play.counts[AOKU_RESULT_MEH], g->play.counts[AOKU_RESULT_MISS]);
}

/* ========================================================================== */
/* the pictures of the bottom of the main screen.                             */
/* ========================================================================== */

static void *ask_banners(void *ctx) {
  banner_fetch *f = ctx;
  uint32_t running = FETCH_RUNNING;

  f->count = online_banners(f->list);

  if (!atomic_compare_exchange_strong(&f->state, &running, FETCH_DONE)) {
    for (uint32_t i = 0; i < f->count; i++) {
      free(f->list[i].pixels);
    }

    free(f);
  }

  return nullptr;
}

// asks for them, on a thread unless `waiting`.
static void want_banners(game *g, bool waiting) {
  pthread_t thread;

  g->asked = calloc(1, sizeof *g->asked);

  if (!g->asked) {
    return;
  }

  atomic_store(&g->asked->state, FETCH_RUNNING);

  if (waiting) {
    ask_banners(g->asked);
  }
  else if (pthread_create(&thread, nullptr, ask_banners, g->asked)) {
    free(g->asked);
    g->asked = nullptr;
  }
  else {
    pthread_detach(thread);
  }
}

// gives them to the main screen once they are there.
static void take_banners(game *g) {
  banner_fetch *f = g->asked;

  if (!f || g->nbanners || atomic_load(&f->state) != FETCH_DONE || !f->count) {
    return;
  }

  for (uint32_t i = 0; i < f->count; i++) {
    online_banner *b = &f->list[i];

    g->banners[i] = (menu_banner){
      .image = canvas_image_of(g->canvas, b->pixels, b->width, b->height),
      .light = canvas_light_of(g->canvas, b->pixels, b->width, b->height),
      .density = b->density,
      .url = b->url,
      .begins = b->begins,
      .expires = b->expires,
    };
    free(b->pixels);
    b->pixels = nullptr;
  }

  g->nbanners = f->count;
  menu_banners(g->menu, g->banners, g->nbanners);
}

static void drop_banners(game *g) {
  banner_fetch *f = g->asked;
  uint32_t running = FETCH_RUNNING;

  for (uint32_t i = 0; i < g->nbanners; i++) {
    canvas_image_free(g->canvas, &g->banners[i].image);
    canvas_image_free(g->canvas, &g->banners[i].light);
  }

  g->nbanners = 0;
  g->asked = nullptr;

  // a fetch still on its way frees what it has by itself.
  if (!f || atomic_compare_exchange_strong(&f->state, &running, FETCH_LEFT)) {
    return;
  }

  for (uint32_t i = 0; i < f->count; i++) {
    free(f->list[i].pixels);
  }

  free(f);
}

/* ========================================================================== */
/* the song of the main screen, as lazer's MusicController goes through      */
/* those of the library.                                                      */
/* ========================================================================== */

// every set by the name of its first beatmap, for the list of the player.
static void list_songs(game *g) {
  const library *l = &g->library;

  if (!g->roams || g->songs) {
    return;
  }

  g->songs = calloc(l->nsets, sizeof *g->songs);

  if (!g->songs) {
    return;
  }

  // the maps come in the order of their sets.
  for (uint32_t i = 0; i < l->nmaps; i++) {
    const library_map *m = &l->maps[i];

    if (m->set < l->nsets && !g->songs[m->set].title) {
      g->songs[m->set] = (player_song){m->title ? m->title : "", m->artist};
    }
  }

  g->nsongs = l->nsets;
}

// goes to another song of the library once it is ready: `set` of it, one
// at random when under 0.
static void go(game *g, int32_t set, int32_t way, trailing trails) {
  if (!g->roams || atomic_load(&g->fetching) != FETCH_IDLE) {
    return;
  }

  g->wanted = set;
  g->wanted_map = -1;
  g->way = way;
  g->trails = trails;
  screen_plan(g, &g->fetch_plan);
  atomic_store(&g->fetching, FETCH_RUNNING);

  if (pthread_create(&g->fetcher, nullptr, fetch, g)) {
    atomic_store(&g->fetching, FETCH_IDLE);
  }
}

// the beatmap `map` of the library is made ready for the song select, after
// what is fetched now when something is.
static void go_map(game *g, int32_t map) {
  if (!g->library.nsets) {
    return;
  }

  if (atomic_load(&g->fetching) != FETCH_IDLE) {
    g->pending_map = map;
    return;
  }

  g->pending_map = -1;
  g->wanted = -1;
  g->wanted_map = map;
  g->way = 0;
  g->trails = TRAIL_AFTER;
  screen_plan(g, &g->fetch_plan);
  atomic_store(&g->fetching, FETCH_RUNNING);

  if (pthread_create(&g->fetcher, nullptr, fetch, g)) {
    atomic_store(&g->fetching, FETCH_IDLE);
  }
}

static void seek_song(game *g, double to, uint64_t now) {
  if (g->track) {
    ciren_seek(g->audio, g->track, tempo_heard_at(&g->plan, to / 1000));
  }

  g->origin = now;
  g->start = to;
}

// the one after: the next of those heard when the player went back through
// them, another at random, or the next of the library.
static void next_song(game *g) {
  if (atomic_load(&g->fetching) != FETCH_IDLE || !g->roams) {
    return;
  }

  if (!g->shuffle) {
    go(g, (int32_t)((g->set + 1) % g->library.nsets), 1, TRAIL_KEEP);
  }
  else if (g->trail_at + 1 < g->ntrail) {
    go(g, (int32_t)g->trail[++g->trail_at], 1, TRAIL_KEEP);
  }
  else {
    go(g, -1, 1, TRAIL_AFTER);
  }
}

// the one before, or the start of this one when it is well under way.
static void previous_song(game *g, uint64_t now) {
  uint32_t sets = g->library.nsets;

  if (!g->has_map) {
    return;
  }

  if (map_time(g, now) >= RESTART) {
    seek_song(g, 0, now);
    return;
  }

  if (atomic_load(&g->fetching) != FETCH_IDLE || !g->roams) {
    return;
  }

  if (!g->shuffle) {
    go(g, (int32_t)((g->set + sets - 1) % sets), -1, TRAIL_KEEP);
  }
  else if (g->trail_at > 0) {
    go(g, (int32_t)g->trail[--g->trail_at], -1, TRAIL_KEEP);
  }
  else {
    go(g, -1, -1, TRAIL_BEFORE);
  }
}

static void toggle_song(game *g, uint64_t now) {
  if (!g->has_map) {
    return;
  }

  // the clock stops where it is, and starts again from there.
  if (!g->paused) {
    g->start = map_time(g, now);
  }

  g->origin = now;
  g->paused = !g->paused;

  if (g->track) {
    ciren_pause(g->audio, g->track, g->paused);
  }
}

// what the player of the main screen asked of the song.
static void obey(game *g, const player_request *r, uint64_t now) {
  switch (r->ask) {
    case PLAYER_TOGGLE:
      toggle_song(g, now);
      break;

    case PLAYER_NEXT:
      next_song(g);
      break;

    case PLAYER_PREVIOUS:
      previous_song(g, now);
      break;

    case PLAYER_SEEK:
      seek_song(g, r->at, now);
      break;

    case PLAYER_PICK:
      // the one heard starts over, as in lazer.
      if (r->pick == g->set) {
        seek_song(g, 0, now);
      }
      else {
        go(g, (int32_t)r->pick, r->pick < g->set ? -1 : 1, TRAIL_KEEP);
      }

      break;

    case PLAYER_SHUFFLE:
      g->shuffle = !g->shuffle;
      break;

    default:
      break;
  }
}

// what the player of the main screen shows: the song, `position`
// milliseconds into it.
static void tell_player(game *g, double position, bool running) {
  g->now = (player_state){
    .title = g->has_map ? g->title : nullptr,
    .artist = g->has_map ? g->artist : nullptr,
    .running = g->has_map && running,
    .shuffle = g->shuffle,
    .position = fmax(position, 0),
    .length = g->song ? tempo_seconds(g->song) * 1000 : g->end + TRAIL,
    .songs = g->roams ? g->songs : nullptr,
    .nsongs = g->roams ? g->nsongs : 0,
    .current = g->set,
  };

  if (g->has_map && !g->title[0]) {
    g->now.title = "unnamed beatmap";
  }

  player_set(menu_player(g->menu), &g->now);
  menu_paused(g->menu, g->paused);
}

// what of the song the main screen shows, `seconds` into it: nothing when
// the player paused it.
static void hear(game *g, double seconds) {
  float notes[SPECTRUM_NOTES];

  if ((!g->heard && !g->song) || g->paused) {
    menu_hear(g->menu, nullptr, 0);
    return;
  }

  float level = g->song ? spectrum_of_song(g->song, seconds, notes)
                        : spectrum_at(g->heard, seconds, notes);

  menu_hear(g->menu, notes, level);
}

static void open_menu(game *g, uint64_t now, bool back) {
  g->screen = SCREEN_MENU;
  g->selecting = false;
  g->waiting = false;
  apply_rate(g, &g->mods);
  start_clock(g, g->preview, !g->roams);
  menu_open(g->menu, menu_time(g, now), back);
}

// back to the song select from a play it started.
static void open_select(game *g, uint64_t now) {
  double time = menu_time(g, now);

  g->screen = SCREEN_MENU;
  g->selecting = true;
  g->waiting = false;
  apply_rate(g, &g->mods);
  start_clock(g, g->preview, false);
  menu_open_covered(g->menu, time);
  select_resume(g->select, time, playing_index(g));
}

// lazer's gameplay leaderboard has the scores its song select shows, those
// of the map kept here when there is none.
static void give_board(game *g) {
  enum {
    MOST = 50
  };

  const library_play *plays[MOST];
  hud_score scores[MOST];
  uint32_t count = 0;
  int32_t map = playing_index(g);

  if (g->select && !direct(g)) {
    count = select_board(g->select, plays, MOST);
  }
  else {
    for (uint32_t i = 0; map >= 0 && i < g->library.nplays && count < MOST;
         i++) {
      if (g->library.plays[i].map == (uint32_t)map) {
        plays[count++] = &g->library.plays[i];
      }
    }
  }

  for (uint32_t i = 0; i < count; i++) {
    scores[i] = (hud_score){
      .user = plays[i]->user,
      .total = plays[i]->total,
      .accuracy = plays[i]->accuracy,
      .combo = plays[i]->max_combo,
      .date = plays[i]->date,
    };
  }

  // lazer's autoplay plays as a user of its own, from nowhere.
  scene_scores(g->scene, scores, count,
               g->watching          ? "Autoplay"
               : g->library.user[0] ? g->library.user
                                    : "Guest",
               g->watching ? "" : g->library.country);
  scene_details(g->scene, g->playing);
  scene_mod_icons(g->scene, g->select ? select_overlay(g->select) : nullptr);
}

// what a play leaves sounding stops and its overlays go, as lazer's Player
// stops its samples as it exits.
static void leave_play(game *g) {
  if (g->sounds) {
    hitsounds_stop(g->sounds);
  }

  if (g->audio && g->fail_voice) {
    ciren_stop(g->audio, g->fail_voice);
  }

  if (g->audio && g->loop_voice) {
    ciren_stop(g->audio, g->loop_voice);
  }

  g->fail_voice = 0;
  g->loop_voice = 0;
  g->resuming = false;
  g->want_pause = false;
  rest_samples(g, 0, SAMPLE_MENU);

  if (g->pause_menu) {
    play_menu_reset(g->pause_menu);
  }
}

static void open_play(game *g, uint64_t now, bool watching) {
  leave_play(g);
  g->hud.retries =
    g->screen == SCREEN_PLAY || g->again ? g->hud.retries + 1 : 0;
  g->again = false;
  g->left_at = NAN;
  g->nevents = 0;
  g->njudged = 0;
  g->judged_any = false;
  g->passed_at = NAN;
  start_play(g);
  replay_clear(&g->replay);
  g->buttons = 0;
  g->player = (aoku_auto){};
  // lazer's autoplay and cinema are played by its perfect player.
  g->watching = watching || g->mods.on & (AOKU_MOD_BIT(AOKU_MOD_AT) |
                                          AOKU_MOD_BIT(AOKU_MOD_CN));
  g->screen = SCREEN_PLAY;
  g->revealed = now;
  menu_play(g->menu, menu_time(g, now), !g->loaded);
  // the beatmap being made ready was for the menu, this one stays.
  g->dropped = atomic_load(&g->fetching) != FETCH_IDLE;
  scene_load(g->scene, &g->map, &g->used, &g->played);
  give_board(g);

  if (g->sounds) {
    uint32_t count = 0;
    library_file *files = g->stored && g->playing
                            ? library_set_files(&g->storage, g->playing, &count)
                            : nullptr;

    hitsounds_beatmap(g->sounds, &g->storage, &g->played, files, count);
    hitsounds_start(g->sounds);
  }

  nightcore_start(&g->beats);
  // the play starts once its song is made at its rate.
  g->waiting = !apply_rate(g, &g->mods);
  start_clock(g, g->from, false);
  // a window left as the play starts pauses it once its first break ends.
  g->play_focused = g->focused;
  g->rested = true;

  if (g->pause_menu) {
    play_menu_focus(g->pause_menu, g->focused, menu_time(g, now));
  }
}

/* ========================================================================== */
/* lazer's PlayerLoader, between the song select and a play.                  */
/* ========================================================================== */

// a number as osu!framework writes one of its settings, "0.0###".
static void setting_text(char *out, size_t size, double value) {
  snprintf(out, size, "%.4f", value);

  for (size_t end = strlen(out) - 1;
       end > 1 && out[end] == '0' && out[end - 1] != '.'; end--) {
    out[end] = 0;
  }
}

// lazer's PlayerLoader as the player left its settings, over the song
// select of the menu.
// lazer's results, drawing the icons of mods with the mod select of the
// song select and asking with its dialogs.
static void make_results(game *g) {
  menu_set_results(g->menu, nullptr);
  results_free(g->results);
  g->results = g->select ? results_new(g->canvas, select_overlay(g->select),
                                       &g->library, &g->storage)
                         : nullptr;

  if (g->results) {
    results_set_dialogs(g->results, select_collections(g->select),
                        select_dialog(g->select));
    tell_results(g);
  }

  menu_set_results(g->menu, g->results);
}

static void make_loader(game *g) {
  if (!g->select) {
    return;
  }

  make_results(g);
  g->loader = loader_new(g->canvas, select_overlay(g->select));

  if (!g->loader) {
    return;
  }

  g->values[LOADER_HITSOUND_VOLUME] = g->hits;
  g->values[LOADER_NO_CLICKS] = !g->mouse_plays;

  for (uint32_t i = 0; i < LOADER_SETTING_COUNT; i++) {
    if (i != LOADER_OFFSET) {
      loader_set(g->loader, (loader_setting)i, g->values[i]);
    }
  }

  loader_set_automatic(g->loader, g->automatic);
  menu_set_loader(g->menu, g->loader);
}

// the loader before the play of the beatmap there is: over the song select,
// or back from the play when it starts over, at once when `quick`. what was
// being fetched is no longer wanted.
static void open_loader(game *g, uint64_t when, bool restart, bool quick) {
  int32_t index = playing_index(g);

  if (!g->loader) {
    g->loaded = false;
    open_play(g, when, g->start_watching);
    return;
  }

  g->dropped = atomic_load(&g->fetching) != FETCH_IDLE;
  g->entry = (loader_entry){
    .map = g->playing,
    .index = index >= 0 ? (uint32_t)index : UINT32_MAX,
    .stars = index >= 0 ? select_stars(g->select, (uint32_t)index) : NAN,
    .mods = &g->mods,
    .flashes = g->map.flashes,
    .restart = restart,
    .quick = quick,
  };

  if (g->playing) {
    loader_set(g->loader, LOADER_OFFSET, g->playing->offset);
  }

  menu_load_play(g->menu, &g->entry, menu_time(g, when));
}

// a hit of a circle or of the head of a slider, which tells how late the
// player is, as lazer's HitEvents that affect the unstable rate.
static void keep_hit(game *g, const aoku_judgement *j) {
  bool circle = j->part == AOKU_PART_OBJECT &&
                g->played.objects[j->object].kind == AOKU_CIRCLE;
  bool hit = j->result == AOKU_RESULT_GREAT || j->result == AOKU_RESULT_OK ||
             j->result == AOKU_RESULT_MEH;

  if (g->watching || j->shake || !hit ||
      (!circle && j->part != AOKU_PART_HEAD)) {
    return;
  }

  if (g->nevents == g->events_room) {
    uint32_t room = g->events_room ? g->events_room * 2 : 256;
    loader_hit *grown = realloc(g->events, room * sizeof *grown);

    if (!grown) {
      return;
    }

    g->events = grown;
    g->events_room = room;
  }

  g->events[g->nevents++] = (loader_hit){
    .offset = (float)j->offset,
    .rate = (float)tempo_rate(&g->plan, j->time / 1000),
    .result = (uint8_t)j->result,
  };
}

// what lazer's results know of a judgement: the hits of circles and of the
// heads of sliders, and where they were pressed against where the object
// judged before ends, as its StackedEndPosition. a shake judges nothing.
static void keep_judged(game *g, const aoku_judgement *j) {
  const aoku_object *o = &g->played.objects[j->object];
  float stack = aoku_stack_offset(&g->played, o);
  aoku_vec2 at = {o->at.x + stack, o->at.y + stack};
  aoku_vec2 end = j->part != AOKU_PART_OBJECT ? j->at
                  : o->kind == AOKU_SLIDER
                    ? (aoku_vec2){o->end_at.x + stack, o->end_at.y + stack}
                    : at;
  bool circle = j->part == AOKU_PART_HEAD ||
                (j->part == AOKU_PART_OBJECT && o->kind == AOKU_CIRCLE);
  uint8_t result = j->result == AOKU_RESULT_GREAT  ? LIBRARY_HIT_GREAT
                   : j->result == AOKU_RESULT_OK   ? LIBRARY_HIT_OK
                   : j->result == AOKU_RESULT_MEH  ? LIBRARY_HIT_MEH
                   : j->result == AOKU_RESULT_MISS ? LIBRARY_HIT_MISS
                                                   : LIBRARY_HIT_NONE;

  if (j->shake) {
    return;
  }

  if (circle && g->njudged == g->judged_room) {
    uint32_t room = g->judged_room ? g->judged_room * 2 : 256;
    results_hit *grown = realloc(g->judged, room * sizeof *grown);

    if (grown) {
      g->judged = grown;
      g->judged_room = room;
    }
  }

  if (circle && g->njudged < g->judged_room) {
    g->judged[g->njudged++] = (results_hit){
      .offset = (float)j->offset,
      .rate = (float)tempo_rate(&g->plan, j->time / 1000),
      .result = result,
      .positioned = j->has_pressed && g->judged_any,
      .at = at,
      .pressed = {at.x + j->pressed.x, at.y + j->pressed.y},
      .last = g->judged_end,
    };
  }

  g->judged_end = end;
  g->judged_any = true;
}

// the play that ends is lazer's LastLocalUserScore, when the player played
// it. relax says nothing of when they hit.
static void give_hits(game *g) {
  int32_t index = playing_index(g);

  if (g->loader && !g->watching && index >= 0) {
    loader_played(g->loader, (uint32_t)index, g->events, g->nevents,
                  !mod_on(g, AOKU_MOD_RX));
  }
}

// lazer's BreakTracker: a break long enough, until its overlay fades, and
// all of the play but the two seconds before its first object and what is
// left once everything was judged.
static bool in_break(const game *g, double time) {
  const aoku_beatmap *b = &g->played;

  if (!b->nobjects || time < b->objects[0].time - 2000 ||
      aoku_play_over(&g->play)) {
    return true;
  }

  for (uint32_t i = 0; i < b->nbreaks; i++) {
    const aoku_break *br = &b->breaks[i];

    if (br->end - br->start >= 650 && time >= br->start &&
        time <= br->end - 325) {
      return true;
    }
  }

  return false;
}

// the play starts over, as lazer's Player.Restart: through the loader when
// it came through it, at once when `quick`. the song stops meanwhile.
static void restart(game *g, uint64_t when, bool quick) {
  if (!g->loaded || !g->loader) {
    open_play(g, when, g->watching);
    return;
  }

  leave_play(g);
  give_hits(g);
  g->again = true;
  g->start_watching = g->watching;
  // one that is not quick fades out over the loader.
  g->left_at = quick ? NAN : menu_time(g, when);
  g->left_time = map_time(g, when);

  if (g->track) {
    ciren_stop(g->audio, g->track);
    g->track = 0;
  }

  g->start = g->left_time;
  g->paused = true;
  g->screen = SCREEN_MENU;
  open_loader(g, when, true, quick);
}

// the play leaving as it starts over, as lazer's Player fades as it exits.
static void leaving(void *ctx, double time) {
  game *g = ctx;
  double gone = time - g->left_at;

  if (!(gone < 250)) {
    g->left_at = NAN;
    return;
  }

  uint32_t first = g->canvas->list.quads.len;

  scene_draw(g->scene, &g->play, g->left_time, &g->hud);
  scene_sounds(g->scene);
  canvas_fade_since(g->canvas, first, 1 - (float)fmax(gone, 0) / 250);
}

// what lazer names each setting of the loader in its game.ini, and whether
// it is a checkbox. the offset is kept with the beatmap.
static const struct {
  const char *key;
  bool flag;
} LOADER_KEYS[LOADER_SETTING_COUNT] = {
  [LOADER_DIM] = {"DimLevel", false},
  [LOADER_BLUR] = {"BlurLevel", false},
  [LOADER_STORYBOARD] = {"ShowStoryboard", true},
  [LOADER_SKINS] = {"BeatmapSkins", true},
  [LOADER_COLOURS] = {"BeatmapColours", true},
  [LOADER_NORMALISATION] = {"ComboColourNormalisationAmount", false},
  [LOADER_HITSOUNDS] = {"BeatmapHitsounds", true},
  [LOADER_HITSOUND_VOLUME] = {"HitsoundVolume", false},
  [LOADER_OFFSET] = {nullptr, false},
  [LOADER_NO_CLICKS] = {"MouseDisableButtons", true},
};

// what the loader changed is written once it stopped changing, at `now`.
static void save_settings(game *g, double now) {
  char text[32];

  if (now < g->set_at) {
    return;
  }

  for (uint32_t i = 0; g->stored && i < LOADER_SETTING_COUNT; i++) {
    if (!(g->unset & 1u << i)) {
      continue;
    }

    if (i == LOADER_OFFSET) {
      int32_t map = playing_index(g);

      if (map >= 0 && !library_set_offset(&g->library, &g->storage,
                                          (uint32_t)map, g->values[i])) {
        fputs("aoku: the offset could not be kept in the database of lazer\n",
              stderr);
      }

      continue;
    }

    if (LOADER_KEYS[i].flag) {
      snprintf(text, sizeof text, "%s", g->values[i] != 0 ? "True" : "False");
    }
    else {
      setting_text(text, sizeof text, g->values[i]);
    }

    storage_set(&g->storage, "game.ini", LOADER_KEYS[i].key, text);
  }

  g->unset = 0;
  g->set_at = INFINITY;
}

// a setting the loader changed is followed at once.
static void take_setting(game *g, loader_setting which, double now) {
  double value = loader_value(g->loader, which);

  g->values[which] = value;

  switch (which) {
    case LOADER_SKINS:
      g->beatmap_skins = value != 0;
      tune_sounds(g);
      break;

    case LOADER_HITSOUNDS:
      g->beatmap_sounds = value != 0;
      tune_sounds(g);
      break;

    case LOADER_COLOURS:
      g->looks.map_colors = value != 0;
      scene_set(g->scene, &g->looks);
      break;

    case LOADER_NORMALISATION:
      g->looks.normalise = (float)value;
      scene_set(g->scene, &g->looks);
      break;

    case LOADER_HITSOUND_VOLUME:
      g->hits = (float)value;
      volume_set(g->volume, VOLUME_HITSOUND, g->hits);
      break;

    case LOADER_NO_CLICKS:
      g->mouse_plays = value == 0;
      g->keys.mouse_plays = g->mouse_plays;
      break;

    default:
      break;
  }

  g->unset |= 1u << which;
  g->set_at = now + SAVE_DELAY;
}

// what the loader asked, and what it wants heard.
static void obey_loader(game *g, const cirface_frame *f, double now) {
  loader_request r;
  float rate = 1;

  while (g->screen == SCREEN_MENU && loader_asked(g->loader, &r)) {
    switch (r.ask) {
      case LOADER_SET:
        take_setting(g, r.setting, now);
        break;

      case LOADER_PUSH:
        save_settings(g, INFINITY);
        g->loaded = true;
        open_play(g, f->time, g->start_watching);
        break;

      case LOADER_BACK:
        save_settings(g, INFINITY);
        g->start_map = -1;
        menu_unload(g->menu, now);
        select_resume(g->select, now, playing_index(g));

        // the song a restart stopped is heard again.
        if (g->entry.restart) {
          start_clock(g, g->preview, false);
        }

        break;

      default:
        break;
    }
  }

  uint32_t sounds = loader_sounds(g->loader, &rate);

  for (uint32_t i = 0; i < LOADER_SOUND_COUNT && g->effects > 0; i++) {
    uint32_t bit = 1u << i;
    uint32_t at =
      bit == LOADER_SOUND_RESTART ? SAMPLE_RESTART : SAMPLE_LOADER + i;

    if (sounds & bit && sample_at(g, at)) {
      CIREN_PLAY(g->audio, sample_at(g, at), .gain = g->effects,
                 .rate = bit == LOADER_SOUND_NOTCH ? rate : 1);
    }
  }

  save_settings(g, now);
}

// what lazer counts of the play that just ended. `mods` holds the json of
// its mods.
static void count(const game *g, library_score *sc, char *mods, size_t size) {
  const aoku_play *p = &g->play;
  const aoku_beatmap *b = p->map;
  bool classic = b->mods.on & AOKU_MOD_BIT(AOKU_MOD_CL) &&
                 b->mods.values[AOKU_MOD_CL][AOKU_CL_NO_HEAD_ACCURACY];

  // a score keeps no mods as an empty string.
  if (!b->mods.on || aoku_mods_json(&b->mods, mods, size) >= size) {
    mods[0] = 0;
  }

  *sc = (library_score){
    .map = g->playing,
    .total = aoku_play_score(p),
    .total_without_mods = aoku_play_score_without_mods(p),
    .mods = mods,
    .legacy_mods = aoku_mods_legacy(&b->mods),
    .accuracy = aoku_play_accuracy(p),
    .combo = p->combo,
    .max_combo = p->highest_combo,
    .rank = aoku_play_rank(p),
    .date = (int64_t)time(nullptr),
    .great = p->counts[AOKU_RESULT_GREAT],
    .ok = p->counts[AOKU_RESULT_OK],
    .meh = p->counts[AOKU_RESULT_MEH],
    .miss = p->counts[AOKU_RESULT_MISS],
    .tick_hit = p->counts[AOKU_RESULT_TICK_HIT],
    .tick_miss = p->counts[AOKU_RESULT_TICK_MISS],
    .tail_hit = p->counts[AOKU_RESULT_TAIL_HIT],
    .small_tick_hit = p->counts[AOKU_RESULT_SMALL_TICK_HIT],
    .small_tick_miss = p->counts[AOKU_RESULT_SMALL_TICK_MISS],
    .spin = p->counts[AOKU_RESULT_SPIN],
    .spin_bonus = p->counts[AOKU_RESULT_SPIN_BONUS],
    .ignore_hit = p->counts[AOKU_RESULT_IGNORE_HIT],
    .ignore_miss = p->counts[AOKU_RESULT_IGNORE_MISS],
    .max_great = b->nobjects,
  };

  for (uint32_t i = 0; i < b->nobjects; i++) {
    const aoku_object *o = &b->objects[i];

    if (o->kind == AOKU_SLIDER) {
      const aoku_slider *sl = &b->sliders[o->slider];

      for (uint32_t n = 0; n < sl->nnodes; n++) {
        sc->max_tick += b->nodes[sl->nodes + n].kind != AOKU_NODE_TAIL;
      }

      // with classic's sliders the head is a tick and the tail a small one,
      // otherwise the tail is its own and the slider itself is ignored.
      sc->max_tick += classic;
      sc->max_small_tick += classic;
      sc->max_tail += !classic;
      sc->max_ignore += !classic;
    }
    else if (o->kind == AOKU_SPINNER) {
      sc->max_spin += p->states[i].spins_required + SPIN_GAP;
      sc->max_spin_bonus += p->states[i].spins_bonus;
    }
  }

  // a tail let go and a turn not made are what lazer calls ignored misses,
  // the turns of a spinner judged once it ended: a play that failed did not
  // reach the others.
  uint32_t turns = 0;

  for (uint32_t i = 0; i < b->nobjects; i++) {
    const aoku_state *st = &p->states[i];
    uint32_t most = st->spins_required + SPIN_GAP + st->spins_bonus;

    if (b->objects[i].kind == AOKU_SPINNER) {
      turns += st->done ? most : (st->spins < most ? st->spins : most);
    }
  }

  uint32_t spun = sc->spin + sc->spin_bonus;

  sc->ignore_miss +=
    p->counts[AOKU_RESULT_TAIL_MISS] + (turns > spun ? turns - spun : 0);
}

// keeps the play among the scores of lazer, with its replay. one that
// failed only when the player asks for it, ranked F. false when it is not
// kept.
static bool keep_score(game *g, bool failed) {
  library_score sc;
  char mods[4096];
  size_t len;

  // a play that began partway is not one of the whole beatmap.
  if (!g->stored || !g->playing || g->watching || !isnan(g->o.start)) {
    return false;
  }

  if (g->play.failed != failed) {
    return false;
  }

  count(g, &sc, mods, sizeof mods);

  // a play nothing was hit in is one lazer would have ended as failed.
  if (!failed && !sc.total) {
    return false;
  }

  if (failed) {
    sc.rank = AOKU_RANK_F;
  }

  uint8_t *file = replay_encode(&g->replay, &g->library, &sc, &len);
  bool kept = file && storage_store(&g->storage, file, len, sc.replay) &&
              library_save_score(&g->library, &g->storage, &sc);

  free(file);

  if (!kept) {
    fputs("aoku: the score could not be kept in the database of lazer\n",
          stderr);
    return false;
  }

  // the song select shows it among the others.
  library_read_plays(&g->library, &g->storage);

  if (g->select) {
    select_plays_changed(g->select);
  }

  g->kept = sc;
  g->kept.mods = nullptr;
  return true;
}

// the play is over or was left: back to the menu it came from, or out.
static void close_play(game *g, uint64_t now, bool finished) {
  leave_play(g);

  if (finished) {
    keep_score(g, false);
  }

  give_hits(g);
  g->loaded = false;

  if (direct(g)) {
    cirface_close();
    return;
  }

  report(g);

  if (g->selected) {
    g->selected = false;
    open_select(g, now);
  }
  else {
    open_menu(g, now, true);
  }
}

// the scores the leaderboard of the song select shows of beatmap `map`, or
// those the library keeps of it when it shows none.
static uint32_t board_of(const game *g, uint32_t map, const library_play **out,
                         uint32_t max) {
  uint32_t count = g->select ? select_board(g->select, out, max) : 0;

  for (uint32_t i = 0; !count && i < g->library.nplays; i++) {
    if (g->library.plays[i].map == map) {
      out[count++] = &g->library.plays[i];
    }

    if (count == max) {
      break;
    }
  }

  return count;
}

// the play that passed as the library keeps its plays, the one it kept
// when it was. its mods are written to `mods`.
static void score_of(game *g, library_play *out, char *mods, size_t size,
                     bool kept) {
  const char *user = g->watching          ? "Autoplay"
                     : g->library.user[0] ? g->library.user
                                          : "Guest";
  library_score sc;

  count(g, &sc, mods, size);
  *out = (library_play){
    .map = (uint32_t)playing_index(g),
    .total = sc.total,
    .accuracy = sc.accuracy,
    .max_combo = sc.max_combo,
    .rank = sc.rank,
    .date = kept ? g->kept.date : sc.date,
    .misses = sc.miss,
    .user_id = g->watching ? 0 : g->library.user_id,
    .perfect = sc.accuracy >= 1,
    .mods_json = mods[0] ? mods : nullptr,
    .pp = NAN,
    .online_id = -1,
    .legacy_online_id = -1,
  };

  snprintf(out->user, sizeof out->user, "%s", user);
  snprintf(out->country, sizeof out->country, "%s",
           g->watching ? "" : g->library.country);
  library_score_counts(&sc, out->statistics, out->maximum);

  if (kept) {
    memcpy(out->replay, g->kept.replay, sizeof out->replay);
  }

  for (uint32_t i = 0; i < AOKU_MOD_COUNT && out->nmods < countof(out->mods);
       i++) {
    if (g->played.mods.on & AOKU_MOD_BIT(i)) {
      snprintf(out->mods[out->nmods++], sizeof out->mods[0], "%s",
               aoku_mod_infos[i].acronym);
    }
  }
}

// lazer's Player pushing its results once the play passed: its score
// among those of its beatmap, over the play fading out. a play of no
// beatmap of the library has none.
static void finish_play(game *g, uint64_t when) {
  enum {
    BOARD = 50
  };

  double now = menu_time(g, when);
  int32_t index = playing_index(g);
  const library_play *board[BOARD];
  library_play fresh;
  char mods[4096];

  if (direct(g) || !g->results || !g->select || index < 0) {
    close_play(g, when, true);
    return;
  }

  leave_play(g);

  bool kept = keep_score(g, false);

  give_hits(g);
  report(g);
  score_of(g, &fresh, mods, sizeof mods, kept);

  uint32_t count = board_of(g, (uint32_t)index, board, BOARD);

  g->after_play = true;
  g->screen = SCREEN_MENU;
  g->left_at = now;
  g->left_time = map_time(g, when);
  menu_show_results(g->menu,
                    &(results_entry){
                      .map = g->playing,
                      .index = (uint32_t)index,
                      .score = &fresh,
                      .board = board,
                      .nboard = count,
                      .hits = g->judged,
                      .nhits = g->njudged,
                      .played = true,
                      .autoplay = g->watching,
                    },
                    now);
}

// a score the leaderboard of the song select shows, over it: the play
// `play` of the library, or `score` when it is one of the internet, with
// the scores it was among.
static void show_score(game *g, uint32_t map, uint32_t play,
                       const library_play *score, double now) {
  enum {
    BOARD = 50
  };

  const library_play *board[BOARD];

  if (!g->results || map >= g->library.nmaps ||
      (!score && play >= g->library.nplays)) {
    return;
  }

  uint32_t count = score && g->select ? select_board(g->select, board, BOARD)
                                      : board_of(g, map, board, BOARD);

  g->after_play = false;
  menu_show_results(g->menu,
                    &(results_entry){
                      .map = &g->library.maps[map],
                      .index = map,
                      .score = score ? score : &g->library.plays[play],
                      .board = board,
                      .nboard = count,
                    },
                    now);
}

// the results went back to the song select, which lazer resumes: its song
// starts again from where it is best heard once it is over, at the rate
// the mods of the song select give it after a play.
static void leave_results(game *g, double now) {
  bool played = g->after_play;

  g->after_play = false;
  rest_samples(g, SAMPLE_RESULTS, RESULTS_SOUND_COUNT);
  menu_close_results(g->menu, now);

  if (g->select) {
    select_resume(g->select, now, playing_index(g));
  }

  if (played) {
    g->loaded = false;
    g->selected = false;
    apply_rate(g, &g->mods);
  }

  if (!g->paused && (!g->track || !ciren_playing(g->audio, g->track))) {
    start_clock(g, g->preview, false);
  }
}

/* ========================================================================== */
/* a frame.                                                                   */
/* ========================================================================== */

// where lazer keeps each level of the volume, in the order of its meters.
static const struct {
  const char *file, *key;
} LEVELS[VOLUME_COUNT] = {
  {"framework.ini", "VolumeUniversal"},
  {"framework.ini", "VolumeMusic"},
  {"framework.ini", "VolumeEffect"},
  {"game.ini", "HitsoundVolume"},
};

// the levels changed are written once they stopped changing, at `now`.
static void save_volume(game *g, double now) {
  char text[16];

  if (now < g->save_at) {
    return;
  }

  for (uint32_t i = 0; g->stored && i < VOLUME_COUNT; i++) {
    if (g->unsaved & 1u << i) {
      setting_text(text, sizeof text, volume_level(g->volume, i));
      storage_set(&g->storage, LEVELS[i].file, LEVELS[i].key, text);
    }
  }

  g->unsaved = 0;
  g->save_at = INFINITY;
}

// what the volume overlay changed is heard and kept.
static void heed_volume(game *g, double now) {
  float rates[VOLUME_SOUND_COUNT];
  uint32_t changed = volume_changed(g->volume);
  uint32_t sounds = volume_sounds(g->volume, rates);

  if (changed) {
    g->master = volume_level(g->volume, VOLUME_MASTER);
    g->music = volume_level(g->volume, VOLUME_MUSIC);
    g->effects = volume_level(g->volume, VOLUME_EFFECT);
    g->hits = volume_level(g->volume, VOLUME_HITSOUND);
    g->muted = volume_muted(g->volume);

    if (g->loader && changed >> VOLUME_HITSOUND & 1) {
      loader_set(g->loader, LOADER_HITSOUND_VOLUME, g->hits);
    }

    g->settings.volume = g->master;
    apply_volume(g);

    if (g->menu) {
      menu_set(g->menu, &g->settings);
    }

    // the song of a play keeps the level it started at otherwise, muted and
    // a failed play set theirs again each frame.
    if (g->track && g->screen == SCREEN_PLAY) {
      ciren_voice_gain(g->audio, g->track, g->music);
    }

    g->unsaved |= changed & ((1u << VOLUME_COUNT) - 1);

    if (g->unsaved) {
      g->save_at = now + SAVE_DELAY;
    }
  }

  for (uint32_t i = 0; i < VOLUME_SOUND_COUNT && g->effects > 0 && !g->unheard;
       i++) {
    ciren_sound *sample =
      sounds & 1u << i ? sample_at(g, SAMPLE_VOLUME + i) : nullptr;

    if (sample) {
      CIREN_PLAY(g->audio, sample, .gain = g->effects, .rate = rates[i]);
    }
  }

  save_volume(g, now);
}

// what the keys do whatever the screen. false for the others.
static bool common_action(game *g, keys_change change, double now) {
  if (!change.down) {
    return false;
  }

  switch (change.action) {
    case KEYS_LOUDER:
    case KEYS_QUIETER:
      return volume_adjust(
        g->volume, change.action == KEYS_LOUDER ? VOLUME_UP : VOLUME_DOWN, 1,
        false, now);

    // only while the meters are shown.
    case KEYS_NEXT_METER:
    case KEYS_PREVIOUS_METER:
      return volume_adjust(g->volume,
                           change.action == KEYS_NEXT_METER ? VOLUME_NEXT
                                                            : VOLUME_PREVIOUS,
                           1, false, now);

    case KEYS_MUTE:
      return volume_adjust(g->volume, VOLUME_MUTE, 1, false, now);

    case KEYS_FPS:
      g->show_fps = !g->show_fps;

      if (g->stored) {
        storage_set(&g->storage, "game.ini", "ShowFpsDisplay",
                    g->show_fps ? "True" : "False");
      }

      return true;

    default:
      return false;
  }
}

// a moment of the play goes into its replay.
static void record(game *g, double time, bool important) {
  if (!g->watching) {
    // relax's presses are what the replay keeps of the keys.
    uint8_t held =
      aoku_play_presses(&g->play) ? (uint8_t)g->play.keys : g->buttons;

    replay_add(&g->replay, time, g->play.cursor.x, g->play.cursor.y, held,
               important);
  }
}

// the play failed and fell, its overlay is up.
static bool fallen(const game *g, uint64_t when) {
  return !isnan(g->failed_at) && menu_time(g, when) - g->failed_at >= FAIL_FALL;
}

// the player stopped the play: its PauseOverlay is up, or its resume
// overlay waits for the orange cursor.
static bool stopped(const game *g) {
  return g->resuming || play_menu_shown(g->pause_menu);
}

// lazer's HasPassed: everything was judged and the play did not fail.
static bool passed(const game *g) {
  return isnan(g->failed_at) && !g->play.failed && aoku_play_over(&g->play);
}

// where the overlays of a play are drawn.
static play_menu_place menu_place(const game *g) {
  float w = (float)g->canvas->width, h = (float)g->canvas->height;
  float scale = g->looks.ui_scale > 0 ? g->looks.ui_scale : 1;
  scene_box box = scene_box_of(g->scene);

  return (play_menu_place){
    .unit = fminf(w / 1024, h / 768) * scale,
    .x = box.x,
    .y = box.y,
    .k = box.k,
  };
}

// lazer's OsuCursor scale: the size the player set, smaller as the circles
// are when it follows them.
static float cursor_scale(const game *g) {
  float size = g->looks.cursor_size;

  if (g->looks.cursor_follows) {
    size *= 0.9f * (1 - 0.7f * (g->played.cs - 5) / 5);
  }

  return size;
}

// what the overlays tell of the play as they come. lazer's song progress
// goes from the first object to the end of the last.
static play_menu_info menu_info(const game *g, double time) {
  const aoku_beatmap *b = &g->played;
  double first = b->nobjects ? b->objects[0].time : 0;
  double last = first;

  for (uint32_t i = 0; i < b->nobjects; i++) {
    last = fmax(last, b->objects[i].end_time);
  }

  double progress =
    last > first ? fmin(fmax((time - first) / (last - first) * 100, 0), 100)
                 : 0;

  return (play_menu_info){
    .retries = g->hud.retries,
    .progress = (int32_t)progress,
    .accuracy = aoku_play_accuracy(&g->play),
  };
}

// lazer's pausingSupportedByCurrentState: a play of the player that did
// not fail.
static bool can_pause(const game *g) {
  return g->screen == SCREEN_PLAY && !g->watching && isnan(g->failed_at) &&
         !g->waiting && !passed(g);
}

// lazer's ConfineMouseTracker: the pointer is kept in the window in full
// screen when losing it minimises, and as ConfineMouseMode says otherwise,
// its play being one the player plays, neither paused nor in a break.
static bool confines(const game *g, uint64_t when) {
  if (g->exclusive && g->minimises) {
    return true;
  }

  if (g->confine != 1) {
    return g->confine == 2;
  }

  return can_pause(g) && !g->paused && !in_break(g, map_time(g, when));
}

// lazer's PauseCooldownActive: a second of the map after a pause, while the
// play goes on outside a break.
static bool cooling(const game *g, double time) {
  return !g->paused && !in_break(g, time) &&
         time < g->paused_at + PAUSE_COOLDOWN;
}

// lazer's Player.Pause, false when the play cannot pause yet.
static bool pause_play(game *g, uint64_t when) {
  double now = menu_time(g, when);
  double time = map_time(g, when);

  if (!can_pause(g) || (!g->resuming && cooling(g, time))) {
    return false;
  }

  if (g->resuming) {
    g->resuming = false;
    play_menu_resume_end(g->pause_menu, now);
  }

  if (!g->paused) {
    toggle_song(g, when);
  }

  play_menu_info info = menu_info(g, time);

  play_menu_show(g->pause_menu, PLAY_MENU_PAUSE, &info, now);
  g->paused_at = time;
  return true;
}

// lazer's completeResume: the clock goes on from where it stopped.
static void resumed(game *g, uint64_t when) {
  g->resuming = false;

  if (g->paused) {
    toggle_song(g, when);
  }
}

// lazer's Player.Resume: at once in a break or with the pointer of the play
// out of the window, otherwise once the orange cursor is clicked.
static void resume_play(game *g, uint64_t when) {
  double now = menu_time(g, when);

  if (!g->paused || !isnan(g->failed_at) || g->resuming) {
    return;
  }

  g->resuming = true;
  play_menu_hide(g->pause_menu, now);

  aoku_vec2 at = scene_to_screen(g->scene, g->play.cursor);
  bool outside = at.x < 0 || at.y < 0 || at.x >= (float)g->canvas->width ||
                 at.y >= (float)g->canvas->height;

  if (outside || in_break(g, map_time(g, when))) {
    resumed(g, when);
    return;
  }

  scene_box box = scene_box_of(g->scene);

  play_menu_resume(g->pause_menu,
                   (aoku_vec2){(at.x - box.x) / box.k, (at.y - box.y) / box.k},
                   cursor_scale(g), now);
}

// lazer's PerformExitWithConfirmation, from the back key and the middle
// button: a failing play falls at once, one that can pause does, any other
// leaves, for its results once it passed.
static void ask_exit(game *g, uint64_t when) {
  double now = menu_time(g, when);

  if (!isnan(g->failed_at)) {
    g->failed_at = fmin(g->failed_at, now - FAIL_FALL);
    return;
  }

  if (can_pause(g)) {
    pause_play(g, when);
    return;
  }

  // lazer shows the results of a play that passed at once instead.
  if (passed(g)) {
    finish_play(g, when);
    return;
  }

  close_play(g, when, false);
}

// lazer's ExportReplay of the FailOverlay: the replay of the play kept goes
// into the exports, where lazer would notify it was written.
static void export_kept(game *g) {
  char path[2048];

  if (library_export_score(&g->library, &g->storage, &g->kept, path,
                           sizeof path)) {
    printf("the replay was exported to %s\n", path);
  }
  else {
    fputs("aoku: the replay could not be exported\n", stderr);
  }
}

static void obey_ask(game *g, play_menu_ask asked, uint64_t when, double now) {
  switch (asked) {
    case PLAY_MENU_CONTINUE:
      resume_play(g, when);
      break;

    case PLAY_MENU_RESUME:
      resumed(g, when);
      break;

    // a play that passed is kept as it starts over, as lazer imports it.
    case PLAY_MENU_RETRY:
      if (passed(g)) {
        keep_score(g, false);
      }

      restart(g, when, false);
      break;

    case PLAY_MENU_QUIT:
      if (passed(g)) {
        finish_play(g, when);
      }
      else {
        close_play(g, when, false);
      }

      break;

    case PLAY_MENU_SAVE:
      play_menu_saved(g->pause_menu,
                      keep_score(g, true) ? PLAY_MENU_SAVED : PLAY_MENU_UNSAVED,
                      now);
      break;

    case PLAY_MENU_EXPORT:
      export_kept(g);
      break;

    default:
      break;
  }
}

// does what was asked of the overlays.
static void obey_menu(game *g, uint64_t when) {
  double now = menu_time(g, when);
  play_menu_ask asked;

  // keeping a play may ask for its replay to go out next.
  while ((asked = play_menu_asked(g->pause_menu)) != PLAY_MENU_NONE) {
    obey_ask(g, asked, when, now);
  }
}

static void play_action(game *g, keys_change change, uint64_t when) {
  double time = map_time(g, when);
  double now = menu_time(g, when);
  uint8_t button = change.action == KEYS_LEFT    ? BUTTON_LEFT
                   : change.action == KEYS_RIGHT ? BUTTON_RIGHT
                                                 : 0;

  if (button && !g->watching) {
    if (g->resuming) {
      play_menu_resume_button(g->pause_menu, change.down, now);
    }

    // a press over the orange cursor resumes, and goes no further.
    if (change.down && g->resuming &&
        play_menu_resume_press(g->pause_menu, now)) {
      obey_menu(g, when);
      return;
    }

    // relax presses for the player, and a failed play takes no more. a
    // stopped one takes no press, what was held is let go of.
    if (aoku_play_presses(&g->play) || !isnan(g->failed_at) ||
        (change.down && stopped(g)) ||
        (!change.down && !(g->buttons & button))) {
      return;
    }

    // judged at the time the key moved, not at the time of this frame.
    if (change.down) {
      g->buttons |= button;
      aoku_play_press(&g->play, time, button);
    }
    else {
      g->buttons &= (uint8_t)~button;
      aoku_play_release(&g->play, time, button);
    }

    record(g, time, true);
    return;
  }

  if (!change.down) {
    return;
  }

  // the PauseOverlay and the FailOverlay take the keys they know.
  if (play_menu_action(g->pause_menu, change.action, now)) {
    obey_menu(g, when);
    return;
  }

  switch (change.action) {
    case KEYS_BACK:
    case KEYS_PAUSE:
      ask_exit(g, when);
      break;

    case KEYS_RETRY:
      restart(g, when, true);
      break;

    case KEYS_SKIP: {
      double first = g->played.objects[0].time - SKIP_LEAD;

      // nothing was judged yet, the play is only brought closer.
      if (time < first && !g->play.judged && !stopped(g)) {
        start_clock(g, first, false);
      }

      break;
    }

    default:
      break;
  }
}

static void play_event(game *g, const cirface_event *e) {
  keys_change changes[8];
  uint32_t count = keys_event(&g->keys, e, changes, countof(changes));
  double now = menu_time(g, e->time);

  for (uint32_t i = 0; i < count && g->screen == SCREEN_PLAY; i++) {
    if (!common_action(g, changes[i], now)) {
      play_action(g, changes[i], e->time);
    }
  }

  if (g->screen != SCREEN_PLAY) {
    return;
  }

  play_menu_place at = menu_place(g);

  // the overlays take the pointer and the buttons of the mouse, lazer's
  // menu cursor pressed over them.
  if (play_menu_event(g->pause_menu, e, &at, now)) {
    if (e->kind != CIRFACE_EVENT_POINTER) {
      menu_cursor(g->menu, e, now);
    }

    obey_menu(g, e->time);

    if (g->screen != SCREEN_PLAY) {
      return;
    }
  }

  if (e->kind == CIRFACE_EVENT_POINTER) {
    // the menu is told too, for its pointer to be where this one was left.
    menu_event(g->menu, e, now);

    if (!g->watching && isnan(g->failed_at) && !stopped(g)) {
      double time = map_time(g, e->time);

      aoku_play_move(&g->play, time, scene_to_field(g->scene, e->x, e->y));
      record(g, time, false);
    }
  }
}

// the menu has its own keys, the ones lazer binds are made into them.
static void show_settings(game *g, bool open, double now);

// lazer's results take its back, its select and its quick retry, unless its
// now playing is over them. what lets the retry go always does.
static void results_action(game *g, keys_change change, uint64_t when) {
  double now = menu_time(g, when);

  if (change.repeat || (change.down && player_shown(menu_player(g->menu)))) {
    return;
  }

  switch (change.action) {
    // and the song is paused, the beatmap kept.
    case KEYS_PLAY_SONG:
      if (change.down) {
        toggle_song(g, when);
      }

      break;

    case KEYS_BACK:
      if (change.down) {
        results_back(g->results, now);
      }

      break;

    case KEYS_SELECT:
      if (change.down) {
        results_select(g->results, now);
      }

      break;

    case KEYS_RETRY:
      results_retry(g->results, change.down, now);
      break;

    default:
      break;
  }
}

static void menu_key(game *g, const cirface_event *e) {
  keys_change changes[8];
  uint32_t count = keys_event(&g->keys, e, changes, countof(changes));
  double now = menu_time(g, e->time);
  bool bound = false;

  bool covered = menu_covered(g->menu);

  for (uint32_t i = 0; i < count && g->screen == SCREEN_MENU; i++) {
    cirface_event made = {.kind = CIRFACE_EVENT_KEY_DOWN, .time = e->time};

    if (common_action(g, changes[i], now)) {
      bound = true;
      continue;
    }

    // a hold of the back key to exit ends as it is let go.
    if (!changes[i].down && changes[i].action == KEYS_BACK && !covered) {
      made.kind = CIRFACE_EVENT_KEY_UP;
      made.key = CIRFACE_KEY_ESCAPE;
      menu_event(g->menu, &made, now);
    }

    if (menu_results(g->menu) && changes[i].action != KEYS_SETTINGS) {
      results_action(g, changes[i], e->time);
      continue;
    }

    // lazer's overlays and songs are kept as they are once its main screen
    // exits.
    if (!changes[i].down || isfinite(menu_farewell_at(g->menu))) {
      continue;
    }

    if (changes[i].action == KEYS_SETTINGS) {
      show_settings(g, true, now);
      bound = true;
      continue;
    }

    // the loader moves the offset of its beatmap.
    if (menu_loading(g->menu) && (changes[i].action == KEYS_OFFSET_UP ||
                                  changes[i].action == KEYS_OFFSET_DOWN)) {
      loader_nudge(g->loader, changes[i].action == KEYS_OFFSET_UP ? 1 : -1,
                   now);
      continue;
    }

    // the song select has the keys it knows, typed ones go to its search.
    if (covered) {
      continue;
    }

    // the song is the game's, whatever the screen makes of the key.
    switch (changes[i].action) {
      case KEYS_NEXT_SONG:
        next_song(g);
        continue;

      case KEYS_PREVIOUS_SONG:
        previous_song(g, e->time);
        continue;

      case KEYS_PLAY_SONG:
        toggle_song(g, e->time);
        continue;

      default:
        break;
    }

    made.key = changes[i].action == KEYS_BACK          ? CIRFACE_KEY_ESCAPE
               : changes[i].action == KEYS_SELECT      ? CIRFACE_KEY_ENTER
               : changes[i].action == KEYS_NOW_PLAYING ? CIRFACE_KEY_F6
                                                       : 0;

    if (made.key) {
      menu_event(g->menu, &made, now);
      bound = true;
    }
  }

  // the keys the menu would take for the same are lazer's to give.
  bool taken =
    !covered &&
    ((e->kind == CIRFACE_EVENT_KEY_DOWN &&
      (e->key == CIRFACE_KEY_ESCAPE || e->key == CIRFACE_KEY_ENTER ||
       e->key == CIRFACE_KEY_PAD_ENTER || e->key == CIRFACE_KEY_SPACE ||
       e->key == CIRFACE_KEY_F6)) ||
     (e->kind == CIRFACE_EVENT_KEY_UP && e->key == CIRFACE_KEY_ESCAPE));

  if (!bound && !taken && g->screen == SCREEN_MENU) {
    menu_event(g->menu, e, now);
  }
}

// lazer's nightcore plays its beat over the song, as loud as hit sounds.
static void play_beat(game *g, double time) {
  bool running = !g->paused && (!g->track || ciren_playing(g->audio, g->track));
  float gain = g->effects * g->hits;

  if (!g->audio || !(g->mods.on & AOKU_MOD_BIT(AOKU_MOD_NC))) {
    return;
  }

  uint32_t bits = nightcore_at(&g->beats, &g->map, time, running);

  for (uint32_t i = 0; i < 4; i++) {
    ciren_sound *sample =
      bits >> i & 1 ? sample_at(g, SAMPLE_NIGHTCORE + i) : nullptr;

    if (sample && gain > 0) {
      CIREN_PLAY(g->audio, sample, .gain = gain);
    }
  }
}

// brings the play to `time` and tells the scene and the speakers what was
// judged on the way.
static void advance(game *g, double time) {
  if (g->watching) {
    aoku_auto_play(&g->player, &g->play, time);
  }
  else {
    aoku_play_advance(&g->play, time);
  }

  for (uint32_t i = 0; i < g->play.njudgements; i++) {
    const aoku_judgement *j = &g->play.judgements[i];

    if (g->scene) {
      scene_judged(g->scene, &g->play, j);
    }

    if (g->sounds) {
      hitsounds_judged(g->sounds, &g->play, j, hits_gain(g));
    }

    keep_hit(g, j);
    keep_judged(g, j);
  }

  g->play.njudgements = 0;
  g->hud.watching = g->watching;
  g->hud.start = g->from;
  g->hud.rate = tempo_rate(&g->plan, time / 1000);
  g->hud.pointer = (aoku_vec2){g->pointer_x, g->pointer_y};
}

// the play fails as lazer's PerformFail has it: the PauseOverlay goes and
// the fall starts, its sound kept to be stopped.
static void fail(game *g, uint64_t when) {
  double now = menu_time(g, when);
  double time = map_time(g, when);

  g->fail_time = time;
  g->fail_rate = tempo_rate(&g->plan, time / 1000);
  g->failed_at = now;
  g->resuming = false;
  g->want_pause = false;
  play_menu_hide(g->pause_menu, now);
  play_menu_resume_end(g->pause_menu, now);

  if (g->audio && sample_at(g, SAMPLE_FAIL) && g->effects > 0) {
    g->fail_voice =
      CIREN_PLAY(g->audio, sample_at(g, SAMPLE_FAIL), .gain = g->effects);
  }
}

// lazer's FailAnimationContainer: the song slows to a stop through its
// filters, then the clock stops and the FailOverlay comes.
static void fall(game *g, uint64_t when) {
  double now = menu_time(g, when);
  double t = now - g->failed_at;

  if (t < FAIL_FALL) {
    float along = (float)(fmax(t, 0) / FAIL_FALL);

    if (g->track) {
      ciren_voice_rate(g->audio, g->track, fmaxf(1 - along, 0.001f));
      ciren_voice_filter(g->audio, g->track,
                         lerp(22049, 300, eased(EASE_OUT_CUBIC, along)), 300);
    }

    return;
  }

  if (!g->paused) {
    toggle_song(g, when);
  }

  if (!g->fail_shown) {
    play_menu_info info = menu_info(g, map_time(g, when));

    g->fail_shown = true;
    play_menu_show(g->pause_menu, PLAY_MENU_FAIL, &info, now);
  }
}

// lazer pauses a play the window left, once it can, outside breaks, and
// again as a break ends while the window is still left.
static void pause_away(game *g, uint64_t when, double time) {
  bool rest = in_break(g, time);

  if (g->focused != g->play_focused) {
    g->play_focused = g->focused;
    g->want_pause = !g->focused;
    play_menu_focus(g->pause_menu, g->focused, menu_time(g, when));
  }
  else if (g->rested && !rest && !g->focused) {
    g->want_pause = true;
  }

  g->rested = rest;

  if (g->want_pause && (g->focused || !can_pause(g) || rest)) {
    g->want_pause = false;
  }

  if (g->want_pause && pause_play(g, when)) {
    g->want_pause = false;
  }
}

// lazer's pause loop, as loud as the overlays have it, from its start each
// time one comes.
static void pause_loop(game *g, double now) {
  uint32_t round;
  float level = play_menu_loop(g->pause_menu, now, &round);
  float gain = level * g->effects;
  ciren_sound *sample =
    level < 0 ? g->samples[SAMPLE_PAUSE_LOOP] : sample_at(g, SAMPLE_PAUSE_LOOP);

  if (!g->audio || !sample) {
    return;
  }

  if (level < 0 || round != g->loop_round) {
    if (g->loop_voice) {
      ciren_stop(g->audio, g->loop_voice);
    }

    g->loop_voice = 0;
    g->loop_round = round;
  }

  if (level < 0) {
    return;
  }

  if (!g->loop_voice) {
    g->loop_voice = CIREN_PLAY(g->audio, sample, .loop = true, .gain = gain,
                               .silent = gain <= 0);
  }
  else {
    ciren_voice_gain(g->audio, g->loop_voice, gain);
  }
}

// lazer's resume overlay, over the playfield and under the hud.
static void draw_resume(void *ctx) {
  game *g = ctx;
  play_menu_place at = menu_place(g);

  play_menu_draw_resume(g->pause_menu, &at, g->overlay_time);

  scene_cursor local = {.size = cursor_scale(g)};

  if (play_menu_local_cursor(g->pause_menu, g->overlay_time, &local.at,
                             &local.alpha, &local.grown, &local.turn)) {
    scene_local_cursor(g->scene, &local, g->overlay_time);
  }
}

static void play_frame(game *g, const cirface_frame *f) {
  double time = map_time(g, f->time);
  double now = menu_time(g, f->time);

  g->overlay_time = now;

  if (!stopped(g)) {
    record(g, time, false);
  }

  advance(g, time);

  // a failed play starts over when a mod asks it to, otherwise it falls
  // and the overlay asks what next.
  if (g->play.failed && isnan(g->failed_at) && !g->watching) {
    if (g->play.restart) {
      restart(g, f->time, true);
      return;
    }

    fail(g, f->time);
  }

  if (!isnan(g->failed_at)) {
    fall(g, f->time);
  }

  pause_away(g, f->time, time);
  time = map_time(g, f->time);
  mute(g, time);
  metronome(g, time);

  if (g->sounds) {
    hitsounds_frame(g->sounds, &g->play, time, hits_gain(g), g->effects,
                    g->paused || g->waiting);
  }

  play_beat(g, time);
  pause_loop(g, now);
  g->hud.failing = !isnan(g->failed_at);
  g->hud.failed = g->hud.failing ? now - g->failed_at : 0;
  g->hud.fail_time = g->fail_time;
  g->hud.resuming = play_menu_resuming(g->pause_menu);
  g->hud.now = now;
  g->hud.stopped = stopped(g);
  g->hud.above = draw_resume;
  g->hud.above_ctx = g;
  menu_draw_under(g->menu, now, g->lighten && in_break(g, time));

  uint32_t first = g->canvas->list.quads.len;
  play_menu_place at = menu_place(g);

  scene_draw(g->scene, &g->play, time, &g->hud);
  play_menu_draw(g->pause_menu, &at, now);

  // a play the loader led to grows in, and is there a quarter of a second
  // after it came, as lazer's Player comes.
  double shown = ((double)f->time - (double)g->revealed) / 1e6;

  if (g->loaded && shown < 750) {
    float k = lerp(0.7f, 1, eased(EASE_OUT_QUINT, (float)fmax(shown, 0) / 750));

    canvas_scale_since(g->canvas, first,
                       (aoku_vec2){(float)f->width / 2, (float)f->height / 2},
                       k);
    canvas_fade_since(g->canvas, first,
                      clampf((float)(shown - 250) / 250, 0, 1));
  }

  menu_draw_over(g->menu, now);

  // lazer's menu cursor over the overlays, heard as it is pressed.
  float pointer_scale;
  float pointer = play_menu_pointer(g->pause_menu, now, &pointer_scale);
  uint32_t taps = menu_sounds(g->menu) & (MENU_SOUND_TAP | MENU_SOUND_UNTAP);

  if (pointer > 0) {
    menu_draw_pointer(g->menu, now, pointer, pointer_scale);
  }

  for (uint32_t i = 0; i < MENU_SOUND_COUNT && pointer > 0; i++) {
    uint32_t bit = 1u << i;
    bool up = bit == MENU_SOUND_UNTAP;
    ciren_sound *sample =
      taps & bit ? sample_at(g, SAMPLE_MENU + i - (up ? 1 : 0)) : nullptr;
    float aside = (g->pointer_x / (float)g->canvas->width * 2 - 1) * STEREO;

    if (sample && g->effects > 0) {
      CIREN_PLAY(g->audio, sample, .gain = g->effects * (up ? 0.8f : 1),
                 .pan = clampf(aside, -1, 1));
    }
  }

  uint32_t asked = scene_sounds(g->scene);

  for (uint32_t i = 0; i < HUD_SOUND_COUNT && g->effects > 0; i++) {
    ciren_sound *sample =
      asked >> i & 1 ? sample_at(g, SAMPLE_HUD + i) : nullptr;

    if (sample) {
      CIREN_PLAY(g->audio, sample, .gain = g->effects);
    }
  }

  uint32_t heard = play_menu_sounds(g->pause_menu);

  for (uint32_t i = 0; i < PLAY_MENU_SOUND_COUNT && g->effects > 0; i++) {
    ciren_sound *sample =
      heard >> i & 1 ? sample_at(g, SAMPLE_PLAY_MENU + i) : nullptr;

    if (sample) {
      CIREN_PLAY(g->audio, sample, .gain = g->effects);
    }
  }

  // a play the main screen led to comes out of the dark it went into.
  if (!direct(g) && !g->loaded && shown < REVEAL) {
    civue_dl_fill(&g->canvas->list, (civue_rect){0, 0, f->width, f->height}, 0,
                  (civue_color){0, 0, 0, 1 - (float)fmax(shown, 0) / REVEAL});
  }

  // lazer's Player shows its results a second after everything was
  // judged.
  if (passed(g) && !stopped(g)) {
    g->passed_at = isnan(g->passed_at) ? now : g->passed_at;

    if (now >= g->passed_at + RESULTS_DELAY) {
      finish_play(g, f->time);
    }
  }
}

// goes to another beatmap of the library when the song is over or the
// player asks, once it is ready. the song select hears its beatmap again
// from where it is best heard, and plays it once it is there when asked.
static void roam(game *g, const cirface_frame *f, double now) {
  switch (atomic_load(&g->fetching)) {
    case FETCH_IDLE:
      if (song_over(g, f->time)) {
        if (g->selecting) {
          start_clock(g, g->preview, false);
        }
        else {
          next_song(g);
        }
      }

      if (g->pending_map >= 0) {
        go_map(g, g->pending_map);
      }

      break;

    case FETCH_DONE:
      // not while the screen comes or goes, a play is of the song heard.
      if (!g->dropped && menu_presence(g->menu, now) >= 1) {
        bool chosen = g->wanted_map >= 0;

        pthread_join(g->fetcher, nullptr);
        // nothing of the library can be read when even the one there is
        // could not be taken again.
        g->roams = take(g, now) || g->has_map;
        // a song that follows another starts from its beginning, one the
        // song select chose from where it is best heard.
        start_clock(g, chosen ? g->preview : 0, false);
        player_changed(menu_player(g->menu), now, g->way);

        if (g->start_map >= 0 && g->start_map == playing_index(g) &&
            g->pending_map < 0) {
          g->start_map = -1;
          g->selected = true;
          open_loader(g, f->time, false, false);
        }
      }

      break;

    default:
      break;
  }
}

// the song select hears `map` of the library: another beatmap of the song
// and picture there are is read at once, the song going on.
static void preview(game *g, int32_t map, double now) {
  const library_map *m = &g->library.maps[map];
  char path[2048];
  aoku_beatmap read;

  if (map == playing_index(g) && g->pending_map < 0) {
    return;
  }

  bool same = g->playing && g->has_map &&
              !strcmp(g->playing->audio, m->audio) &&
              !strcmp(g->playing->background, m->background);

  if (same && atomic_load(&g->fetching) == FETCH_IDLE &&
      storage_file(&g->storage, m->map, path, sizeof path) &&
      read_map(&read, path, false)) {
    aoku_play_free(&g->play);
    aoku_beatmap_free(&g->map);
    g->map = read;
    g->playing = m;
    adopt(g);
    select_current(g->select, map, &g->map, now);
    return;
  }

  go_map(g, map);
}

// one of the samples, `gain` of how loud the effects are.
static void hear_sample(game *g, uint32_t at, float gain) {
  if (g->effects > 0 && sample_at(g, at)) {
    CIREN_PLAY(g->audio, sample_at(g, at), .gain = g->effects * gain);
  }
}

// the sounds of a dialog, which lazer ticks louder the further its
// dangerous button is held.
static void hear_dialog(game *g, dialog *d) {
  uint32_t asked = dialog_sounds(d);

  for (uint32_t i = 0; i < DIALOG_SOUND_COUNT; i++) {
    uint32_t bit = 1u << i;
    float gain = bit == DIALOG_SOUND_TICK ? 0.1f + dialog_tick(d) / 2 : 1;

    if (asked & bit) {
      hear_sample(g, SAMPLE_DIALOG + i, gain);
    }
  }
}

static void show_login(game *g, bool open, double now);

static bool access_of(void *ctx, char *out, size_t size) {
  game *g = ctx;

  return account_access(g->account, out, size);
}

// who is signed in, as lazer's leaderboards of the internet need them,
// told to the song select when it changed.
static void tell_select(game *g) {
  const account_view *v = &g->viewed;

  // a picture of its leaderboard has an account of its own.
  if (!g->select || !g->account || g->o.board) {
    return;
  }

  bool followed = v->befriended != g->befriended;

  if (followed) {
    g->befriended = v->befriended;
    g->nfriends = account_friends(g->account, g->friends, countof(g->friends));
  }

  select_account who = {
    .signed_in = v->state == ACCOUNT_OFFLINE  ? SELECT_SIGNED_OUT
                 : v->state == ACCOUNT_ONLINE ? SELECT_SIGNED_IN
                                              : SELECT_SIGNING_IN,
    .supporter = v->user.supporter,
    .teamed = v->user.teamed,
    .friends = g->friends,
    .nfriends = g->nfriends,
    .access = access_of,
    .ctx = g,
  };

  if (g->told == g->select && !followed &&
      who.signed_in == g->told_of.signed_in &&
      who.supporter == g->told_of.supporter &&
      who.teamed == g->told_of.teamed) {
    return;
  }

  g->told = g->select;
  g->told_of = who;
  select_set_account(g->select, &who);
}

// what the song select asked, and what it wants heard.
static void obey_select(game *g, const cirface_frame *f, double now) {
  select_request r;

  tell_select(g);

  while (select_asked(g->select, &r)) {
    switch (r.ask) {
      case SELECT_PREVIEW:
        preview(g, (int32_t)r.map, now);
        break;

      case SELECT_START:
        if ((int32_t)r.map == playing_index(g) && g->pending_map < 0 &&
            atomic_load(&g->fetching) == FETCH_IDLE) {
          g->selected = true;
          g->start_watching = r.autoplay;
          open_loader(g, f->time, false, false);
          return;
        }

        g->start_map = (int32_t)r.map;
        g->start_watching = r.autoplay;
        preview(g, (int32_t)r.map, now);
        break;

      case SELECT_BACK:
        g->start_map = -1;
        menu_uncover(g->menu, now);
        break;

      case SELECT_SCORE:
        show_score(g, r.map, r.play, r.score, now);
        break;

      case SELECT_LOGIN:
        show_login(g, true, now);
        break;

      default:
        break;
    }
  }

  uint32_t sounds = select_sounds(g->select);

  for (uint32_t i = 0; i < SELECT_SOUND_COUNT && g->effects > 0; i++) {
    uint32_t bit = 1u << i;
    uint32_t at = SAMPLE_SELECT + i;

    if (!(sounds & bit)) {
      continue;
    }

    // lazer types with one of four keys, at random.
    if (bit == SELECT_SOUND_TYPE) {
      uint32_t key = arc4random_uniform(4);

      at = key ? SAMPLE_KEYS + key - 1 : at;
    }

    if (sample_at(g, at)) {
      bool score = bit == SELECT_SOUND_SCORE;
      // lazer's score swishes a little higher or lower, at random.
      float rate =
        score ? 0.98f + 0.04f * (float)arc4random_uniform(1001) / 1000 : 0;

      CIREN_PLAY(g->audio, sample_at(g, at), .gain = g->effects,
                 .pan = score ? -0.3f : 0, .rate = rate);
    }
  }

  // the dialogs over it.
  uint32_t managed = collections_sounds(select_collections(g->select));

  hear_dialog(g, select_dialog(g->select));

  for (uint32_t i = 0; i < COLLECTIONS_SOUND_COUNT; i++) {
    uint32_t bit = 1u << i;
    uint32_t at = SAMPLE_COLLECTIONS + i;

    if (!(managed & bit)) {
      continue;
    }

    // one of the four keys here too.
    if (bit == COLLECTIONS_SOUND_TYPE) {
      uint32_t key = arc4random_uniform(4);

      at = key ? SAMPLE_KEYS + key - 1 : at;
    }

    hear_sample(g, at, 1);
  }

  // its mod select, and the mods it sets: the song goes as fast as they
  // make it.
  mod_select *mods = select_overlay(g->select);
  uint32_t chosen = mod_select_sounds(mods);

  for (uint32_t i = 0; i < MOD_SELECT_SOUND_COUNT && g->effects > 0; i++) {
    uint32_t bit = 1u << i;
    uint32_t at = SAMPLE_MODS + i;
    float volume = 1, balance = 0;

    if (!(chosen & bit)) {
      continue;
    }

    if (bit == MOD_SELECT_SOUND_TYPE) {
      uint32_t key = arc4random_uniform(4);

      at = key ? SAMPLE_KEYS + key - 1 : at;
    }

    // lazer's columns come in from the left to the right.
    if (bit == MOD_SELECT_SOUND_COLUMN) {
      mod_select_pop(mods, &volume, &balance);
    }

    if (sample_at(g, at) && volume > 0) {
      CIREN_PLAY(g->audio, sample_at(g, at), .gain = g->effects * volume,
                 .pan = balance);
    }
  }

  if (select_mods_changed(g->select)) {
    apply_rate(g, select_mods(g->select));
  }
}

/* ========================================================================== */
/* lazer's settings.                                                          */
/* ========================================================================== */

// where the settings are: scaled as lazer's screens are, and by its UIScale,
// under the toolbar.
static settings_place settings_at(const game *g, double time) {
  float unit =
    fminf((float)g->canvas->width / 1024, (float)g->canvas->height / 768);

  return (settings_place){.unit = unit * g->looks.ui_scale,
                          .top = menu_toolbar(g->menu, time)};
}

static void show_settings(game *g, bool open, double now) {
  if (!g->panel || g->screen != SCREEN_MENU ||
      open == settings_shown(g->panel)) {
    return;
  }

  // what the game was to write a moment later is read as it is.
  if (open) {
    save_settings(g, INFINITY);
    save_volume(g, INFINITY);
  }

  settings_show(g->panel, open, now);
}

// an event the settings take, over the menu, its pointer still moving. a
// key let go is everyone's, for no key to stay held.
static bool configured(game *g, const cirface_event *e) {
  double now = menu_time(g, e->time);

  if (!g->panel || g->screen != SCREEN_MENU ||
      (!settings_shown(g->panel) && !dialog_shown(settings_dialog(g->panel)))) {
    return false;
  }

  settings_place at = settings_at(g, now);
  bool taken = settings_event(g->panel, e, &at, now);

  if (!taken || e->kind == CIRFACE_EVENT_KEY_UP) {
    return false;
  }

  menu_cursor(g->menu, e, now);
  menu_touch(g->menu, now);
  return true;
}

// lazer's FrameSync, as cirface paces its frames.
static void frame_pace(uint32_t pace, bool *vsync, uint32_t *max_fps) {
  double rate = gpu_refresh_rate();

  // the low latency sync of lazer is synced and capped just under the
  // refresh rate, so no frame ever waits for the display behind another.
  // a display of a fixed rate would drop a frame for every one the cap is
  // short of, as lazer warns, so it is only synced there.
  *vsync = pace <= 1;
  *max_fps = pace == 1 && gpu_variable_refresh()
               ? (uint32_t)fmin(rate * 0.985, fmax(rate - 2, 0))
             : pace <= 4 && pace >= 2
               ? (uint32_t)fmin(rate * (double)(1 << (pace - 1)), 1000)
               : 0;
}

static bool named(const settings_request *r, const char *key) {
  return r->key && !strcmp(r->key, key);
}

static bool owned(const settings_request *r, const char *owner,
                  const char *key) {
  return r->owner && !strcmp(r->owner, owner) && named(r, key);
}

// a value of the loader changed by the settings.
static void loader_follows(game *g, loader_setting which, double value) {
  g->values[which] = value;

  if (g->loader) {
    loader_set(g->loader, which, value);
  }
}

// the skin chosen is put on at once.
static void redress(game *g) {
  settings_save(g->panel);
  library_use_skin(&g->library, &g->storage);
  g->canvas->cursor = g->canvas->cursor_middle = nullptr;
  skin_free(&g->skin, g->canvas);
  dress(g);
}

// a setting changed in the settings is followed at once, where aoku has it.
static void follow_setting(game *g, const settings_request *r, double now) {
  static const char *const PACES[] = {"VSync",   "VSyncVRR", "Limit2x",
                                      "Limit4x", "Limit8x",  "Unlimited"};
  double v = r->number;
  bool on = v != 0;
  const char *text = r->text ? r->text : "";

  if (r->store == SETTINGS_RULESET) {
    if (owned(r, "osu", "ShowCursorTrail")) {
      g->looks.trail = on;
    }
    else if (owned(r, "osu", "SnakingInSliders")) {
      g->looks.snake_in = on;
    }
    else if (owned(r, "osu", "SnakingOutSliders")) {
      g->looks.snake_out = on;
    }
    else if (owned(r, "osu", "HitAnimations")) {
      g->looks.hit_animations = on;
    }

    scene_set(g->scene, &g->looks);
    return;
  }

  if (named(r, "VolumeUniversal") || named(r, "VolumeMusic") ||
      named(r, "VolumeEffect") || named(r, "HitsoundVolume")) {
    volume_meter which = named(r, "VolumeUniversal") ? VOLUME_MASTER
                         : named(r, "VolumeMusic")   ? VOLUME_MUSIC
                         : named(r, "VolumeEffect")  ? VOLUME_EFFECT
                                                     : VOLUME_HITSOUND;

    volume_set(g->volume, which, (float)v);
    g->master = volume_level(g->volume, VOLUME_MASTER);
    g->music = volume_level(g->volume, VOLUME_MUSIC);
    g->effects = volume_level(g->volume, VOLUME_EFFECT);
    g->hits = volume_level(g->volume, VOLUME_HITSOUND);
    g->values[LOADER_HITSOUND_VOLUME] = g->hits;
    g->settings.volume = g->master;
    apply_volume(g);
    menu_set(g->menu, &g->settings);
  }
  else if (named(r, "VolumeInactive")) {
    g->away = (float)v;
    apply_volume(g);
  }
  else if (named(r, "PositionalHitsoundsLevel")) {
    g->positional = (float)v;
  }
  else if (named(r, "AudioOffset")) {
    g->offset = v;
  }
  else if (named(r, "MenuMusic")) {
    g->menu_music = on;
  }
  else if (named(r, "MenuVoice")) {
    g->menu_voice = on;
    menu_set_farewell(g->menu, farewell_of(g));
  }
  else if (named(r, "MouseDisableButtons")) {
    g->mouse_plays = !on;
    g->keys.mouse_plays = g->mouse_plays;
    loader_follows(g, LOADER_NO_CLICKS, on);
  }
  else if (named(r, "MouseDisableWheel")) {
    g->wheel_off = on;
  }
  else if (named(r, "ShowFpsDisplay")) {
    g->show_fps = on;
  }
  else if (named(r, "DiscordRichPresence")) {
    g->rich = !strcmp(text, "Off")       ? PRESENCE_OFF
              : !strcmp(text, "Limited") ? PRESENCE_LIMITED
                                         : PRESENCE_FULL;
  }
  else if (named(r, "MenuParallaxScale")) {
    g->settings.parallax_scale = (float)v;
    g->settings.parallax = v > 0;
    menu_set(g->menu, &g->settings);
  }
  else if (named(r, "MenuTips")) {
    g->settings.tips = on;
    menu_set(g->menu, &g->settings);
  }
  else if (named(r, "SongSelectBackgroundBlur")) {
    g->settings.select_blur = on;
    menu_set(g->menu, &g->settings);
  }
  else if (named(r, "UIHoldActivationDelay")) {
    g->settings.hold_delay = (float)v;
    menu_set(g->menu, &g->settings);
    tell_results(g);
  }
  else if (named(r, "Prefer24HourTime")) {
    g->clock24 = on;
    tell_results(g);
  }
  else if (named(r, "MenuCursorSize")) {
    g->settings.cursor_size = (float)v;
    menu_set(g->menu, &g->settings);
  }
  else if (named(r, "DimLevel")) {
    loader_follows(g, LOADER_DIM, v);
  }
  else if (named(r, "BlurLevel")) {
    loader_follows(g, LOADER_BLUR, v);
  }
  else if (named(r, "ShowStoryboard")) {
    loader_follows(g, LOADER_STORYBOARD, on);
  }
  else if (named(r, "BeatmapSkins")) {
    g->beatmap_skins = on;
    loader_follows(g, LOADER_SKINS, on);
    tune_sounds(g);
  }
  else if (named(r, "BeatmapHitsounds")) {
    g->beatmap_sounds = on;
    loader_follows(g, LOADER_HITSOUNDS, on);
    tune_sounds(g);
  }
  else if (named(r, "BeatmapColours")) {
    g->looks.map_colors = on;
    loader_follows(g, LOADER_COLOURS, on);
  }
  else if (named(r, "ComboColourNormalisationAmount")) {
    g->looks.normalise = (float)v;
    loader_follows(g, LOADER_NORMALISATION, v);
  }
  else if (named(r, "AutomaticallyAdjustBeatmapOffset")) {
    g->automatic = on;

    if (g->loader) {
      loader_set_automatic(g->loader, on);
    }
  }
  else if (named(r, "LightenDuringBreaks")) {
    g->lighten = on;
  }
  else if (named(r, "GameplayCursorSize")) {
    g->looks.cursor_size = (float)v;
  }
  else if (named(r, "AutoCursorSize")) {
    g->looks.cursor_follows = on;
  }
  else if (named(r, "UIScale")) {
    g->looks.ui_scale = (float)v;
  }
  else if (named(r, "KeyOverlay")) {
    g->hud.keys = on;
  }
  else if (named(r, "HUDVisibilityMode")) {
    g->looks.hud = strcmp(text, "Never") != 0;
  }
  else if (named(r, "ScoreDisplayMode")) {
    g->looks.classic = !strcmp(text, "Classic");
    g->choices.classic = g->looks.classic;
    select_set(g->select, &g->choices);
    tell_results(g);
  }
  else if (named(r, "GameplayLeaderboard")) {
    g->looks.leaderboard = on;
  }
  else if (named(r, "HideCountryFlags")) {
    g->looks.flagless = on;
    g->choices.flagless = on;
    select_set(g->select, &g->choices);
  }
  else if (named(r, "FadePlayfieldWhenHealthLow")) {
    g->looks.fade_low = on;
  }
  else if (named(r, "IncreaseFirstObjectVisibility")) {
    g->first_visible = on;
    g->play.first_visible = on;
  }
  else if (named(r, "ShowConvertedBeatmaps")) {
    g->choices.converts = on;
    select_set(g->select, &g->choices);
  }
  else if (named(r, "ModSelectTextSearchStartsActive")) {
    g->choices.mods.search_starts_active = on;
    select_set(g->select, &g->choices);
  }
  else if (named(r, "RandomSelectAlgorithm") ||
           named(r, "ModSelectHotkeyStyle")) {
    char *into = named(r, "RandomSelectAlgorithm") ? g->random : g->hotkeys;

    snprintf(into, sizeof g->random, "%s", text);
    g->choices.random = g->random[0] ? g->random : nullptr;
    g->choices.mods.hotkeys = g->hotkeys[0] ? g->hotkeys : nullptr;
    select_set(g->select, &g->choices);
  }
  else if (named(r, "Skin") || named(r, "MenuBackgroundSource") ||
           named(r, "SeasonalBackgroundMode") || named(r, "IntroSequence")) {
    redress(g);
  }
  else if (named(r, "Locale")) {
    online_language(text);
  }
  else if (named(r, "FrameSync") && !g->o.paced) {
    uint32_t pace = 2;
    bool vsync;
    uint32_t most;

    for (uint32_t i = 0; i < countof(PACES); i++) {
      pace = !strcmp(text, PACES[i]) ? i : pace;
    }

    frame_pace(pace, &vsync, &most);
    cirface_set_vsync(vsync);
    cirface_set_max_fps(most);
  }
  else if (named(r, "WindowMode")) {
    g->exclusive = !strcmp(text, "Fullscreen");
    cirface_set_fullscreen(strcmp(text, "Windowed") != 0);
  }
  else if (named(r, "MinimiseOnFocusLossInFullscreen")) {
    g->minimises = strcmp(text, "False") != 0;
  }
  else if (named(r, "ConfineMouseMode")) {
    g->confine = !strcmp(text, "Never") ? 0 : !strcmp(text, "Always") ? 2 : 1;
  }
  else if (owned(r, "Mouse", "Sensitivity")) {
    cirface_set_pointer_speed((float)v);
  }

  scene_set(g->scene, &g->looks);
  (void)now;
}

// the database changed under the song select, which is made again over
// what it is now.
static void renew_select(game *g, double now) {
  if (!g->select) {
    return;
  }

  // the results draw with what the song select had, and go with it.
  if (menu_results(g->menu)) {
    leave_results(g, now);
  }

  menu_set_results(g->menu, nullptr);
  results_free(g->results);
  g->results = nullptr;
  select_free(g->select);
  g->told = nullptr;
  g->select = select_new(g->canvas, &g->library, &g->storage);
  menu_set_cover(g->menu, g->select);

  if (!g->select) {
    return;
  }

  make_results(g);
  select_set_mods(g->select, &g->mods, now);
  select_mods_changed(g->select);
  select_set(g->select, &g->choices);

  if (g->selecting) {
    select_open(g->select, now, playing_index(g));
  }
}

// lazer's undelete reads every beatmap again: the one playing is found
// again by its id, and what was heard is forgotten.
static void undelete_sets(game *g, double now) {
  uint8_t id[16];
  bool had = g->playing != nullptr;

  if (had) {
    memcpy(id, g->playing->id, sizeof id);
  }

  library_undelete_all_sets(&g->library, &g->storage);
  g->playing = nullptr;

  for (uint32_t i = 0; had && i < g->library.nmaps; i++) {
    if (!memcmp(g->library.maps[i].id, id, sizeof id)) {
      g->playing = &g->library.maps[i];
      g->set = g->playing->set;
    }
  }

  g->ntrail = 0;
  g->trail_at = 0;
  free(g->songs);
  g->songs = nullptr;
  g->nsongs = 0;
  list_songs(g);
  renew_select(g, now);
}

// what a button of the settings asked that is the game's to do.
static void settings_pressed(game *g, const settings_request *r, double now) {
  char path[2048];

  switch (r->action) {
    // lazer shows the file exported in its folder.
    case SETTINGS_ACTION_SKIN_EXPORT:
      if (r->text) {
        snprintf(path, sizeof path, "file://%s", r->text);
        *strrchr(path, '/') = 0;
        online_open(path);
      }

      break;

    case SETTINGS_ACTION_REPORT:
      online_open("https://code.vexcited.com/aoku/aoku/issues");
      break;

    case SETTINGS_ACTION_UNDELETE_BEATMAPS:
      undelete_sets(g, now);
      break;

    case SETTINGS_ACTION_DELETE_BEATMAPS:
    case SETTINGS_ACTION_RESET_OFFSETS:
    case SETTINGS_ACTION_RESTORE_HIDDEN:
      // what plays is still there, its offset as lazer has it now.
      if (g->playing) {
        g->values[LOADER_OFFSET] = g->playing->offset;
      }

      break;

    case SETTINGS_ACTION_LINK:
      if (r->text) {
        online_open(r->text);
      }

      break;

    default:
      break;
  }
}

/* ========================================================================== */
/* lazer's account: who is signed in, and its login overlay.                  */
/* ========================================================================== */

// where the login overlay is: scaled as the settings are, against the right
// of the screen and under the toolbar.
static login_place login_at(const game *g, double time) {
  float unit =
    fminf((float)g->canvas->width / 1024, (float)g->canvas->height / 768);

  return (login_place){.unit = unit * g->looks.ui_scale,
                       .right = (float)g->canvas->width,
                       .top = menu_toolbar(g->menu, time)};
}

// an event the login overlay takes, over the menu and the settings, the
// pointer still moving under it. a key let go is everyone's.
static bool logging_in(game *g, const cirface_event *e) {
  double now = menu_time(g, e->time);

  if (!g->login || g->screen != SCREEN_MENU || !login_shown(g->login)) {
    return false;
  }

  login_place at = login_at(g, now);

  if (!login_event(g->login, e, &at, now)) {
    return false;
  }

  menu_cursor(g->menu, e, now);
  menu_touch(g->menu, now);
  return true;
}

// lazer's AccountCreationOverlay is in the middle of the screen, scaled as
// the login overlay is.
static creation_place creation_at(const game *g) {
  float unit =
    fminf((float)g->canvas->width / 1024, (float)g->canvas->height / 768);

  return (creation_place){.unit = unit * g->looks.ui_scale,
                          .width = (float)g->canvas->width,
                          .height = (float)g->canvas->height};
}

// an event it takes, over everything but the question to exit.
static bool creating(game *g, const cirface_event *e) {
  double now = menu_time(g, e->time);

  if (!g->creation || g->screen != SCREEN_MENU) {
    return false;
  }

  creation_place at = creation_at(g);

  if (!creation_event(g->creation, e, &at, now)) {
    return false;
  }

  menu_cursor(g->menu, e, now);
  menu_touch(g->menu, now);
  return true;
}

// what lazer keeps of who signs in, in its game.ini.
static void keep(game *g, const char *key, const char *value) {
  if (g->stored) {
    storage_set(&g->storage, "game.ini", key, value);
  }
}

static void keep_flag(game *g, const char *key, bool on) {
  keep(g, key, on ? "True" : "False");
}

// lazer's UserStatus as it writes it, and what follows it.
static void set_status(game *g, login_status status) {
  static const char *const NAMES[] = {"Online", "DoNotDisturb", "Offline"};

  if (status == g->status) {
    return;
  }

  g->status = status;
  g->offline = status == LOGIN_APPEAR_OFFLINE;
  keep(g, "UserOnlineStatus", NAMES[status]);
}

static void set_supporter(game *g, bool supporter) {
  if (supporter == g->supporter) {
    return;
  }

  g->supporter = supporter;
  keep_flag(g, "WasSupporter", supporter);
}

// what the overlay is told of who plays, every frame it may be shown at.
static void tell_login(game *g, double now) {
  login_set(g->login,
            &(login_state){
              .account = &g->viewed,
              .avatar = g->settings.avatar,
              .cover = g->user_cover.texture ? &g->user_cover : nullptr,
              .team = g->team_flag.texture ? &g->team_flag : nullptr,
              .save_name = g->save_name,
              .save_login = g->save_login,
              .status = g->status,
              // a picture of the warning has it on.
              .caps = g->o.login ? !strcmp(g->o.login, "caps")
                                 : login_shown(g->login) && gpu_caps_lock(),
            },
            now);
}

static void creation_logo(void *ctx, aoku_vec2 at, float radius, float alpha,
                          float light, double time) {
  game *g = ctx;

  menu_logo(g->menu, at, radius, alpha, light, time);
}

static void tell_creation(game *g, double now) {
  const char *as = g->o.registering;

  creation_set(g->creation,
               &(creation_state){
                 .account = &g->viewed,
                 .caps = as ? !strcmp(as, "caps")
                            : creation_shown(g->creation) && gpu_caps_lock(),
                 .logo = creation_logo,
                 .logo_ctx = g,
               },
               now);
}

// what the screens are told of who plays, once it changed.
static void tell_account(game *g) {
  name_player(g);

  if (g->menu) {
    menu_set(g->menu, &g->settings);
  }

  if (g->select) {
    select_set(g->select, &g->choices);
  }
}

// lazer's OsuConfigManager: staying signed in keeps the name, and a name
// not kept keeps nobody signed in.
static void keep_signed(game *g, bool login, bool on) {
  if (login) {
    g->save_login = on;
    keep_flag(g, "SavePassword", on);

    if (on && !g->save_name) {
      g->save_name = true;
      keep_flag(g, "SaveUsername", true);
    }
  }
  else {
    g->save_name = on;
    keep_flag(g, "SaveUsername", on);

    if (!on) {
      keep(g, "Username", "");

      if (g->save_login) {
        g->save_login = false;
        keep_flag(g, "SavePassword", false);
      }
    }
  }

  if (!g->save_login) {
    keep(g, "Token", "");
  }
}

// the account as its thread left it: lazer's token and name written as it
// keeps them, the pictures that came, and what the site told of the
// player. true when something of it changed.
static bool look_at_account(game *g) {
  account_view *v = &g->viewed;
  bool changed = account_look(g->account, v);
  // an access token, when it expires and a refresh token.
  char token[sizeof(online_token) + 32];
  uint8_t *rgba = nullptr;
  uint32_t width = 0, height = 0;

  if (account_token(g->account, token, sizeof token)) {
    // lazer keeps its token only for who stays signed in.
    keep(g, "Token", g->save_login ? token : "");

    if (token[0]) {
      keep(g, "Username", g->save_name ? v->provided : "");
    }

    memset_s(token, sizeof token, 0, sizeof token);
  }

  if (account_take(g->account, ACCOUNT_AVATAR, &rgba, &width, &height)) {
    canvas_image_free(g->canvas, &g->portrait);
    g->portrait = canvas_image_of(g->canvas, rgba, width, height);
    free(rgba);
    changed = true;
  }

  if (account_take(g->account, ACCOUNT_COVER, &rgba, &width, &height)) {
    canvas_image_free(g->canvas, &g->user_cover);
    g->user_cover = canvas_image_of(g->canvas, rgba, width, height);
    free(rgba);
    changed = true;
  }

  if (account_take(g->account, ACCOUNT_TEAM, &rgba, &width, &height)) {
    canvas_image_free(g->canvas, &g->team_flag);
    g->team_flag = canvas_image_of(g->canvas, rgba, width, height);
    free(rgba);
    changed = true;
  }

  if (!changed) {
    return false;
  }

  // who is no longer signed in leaves no picture.
  if (!v->known) {
    canvas_image_free(g->canvas, &g->portrait);
    canvas_image_free(g->canvas, &g->user_cover);
    canvas_image_free(g->canvas, &g->team_flag);
    g->greeted = false;
  }

  // lazer follows what its site says once of who signed in: whether they
  // support it, and one whose visits are hidden appears offline.
  if (v->known && !g->greeted) {
    g->greeted = true;
    set_supporter(g, v->user.supporter);

    if (v->user.hidden) {
      set_status(g, LOGIN_APPEAR_OFFLINE);
    }
  }

  // its Logout.
  if (v->state == ACCOUNT_OFFLINE && g->was != ACCOUNT_OFFLINE) {
    set_status(g, LOGIN_ONLINE);
    set_supporter(g, false);
  }

  g->was = v->state;
  return true;
}

static void show_login(game *g, bool open, double now) {
  if (!g->login || g->screen != SCREEN_MENU || open == login_shown(g->login)) {
    return;
  }

  login_show(g->login, open, now);
}

// the LOGIN_SOUND bits of `sounds` are heard, an overlay coming and going
// from `pan`.
static void hear_account(game *g, uint32_t sounds, float pan) {
  // where each of them is among the samples, in the order of its bits:
  // lazer's overlay coming, those the settings have too, with those of a
  // context menu, which the mod select has, before those of a text box.
  static const uint32_t AS[LOGIN_SOUND_COUNT] = {
    SAMPLE_MENU + 14,     SAMPLE_SETTINGS + 1,  SAMPLE_SETTINGS + 4,
    SAMPLE_SETTINGS + 5,  SAMPLE_SETTINGS + 6,  SAMPLE_SETTINGS + 7,
    SAMPLE_SETTINGS + 8,  SAMPLE_SETTINGS + 9,  SAMPLE_MODS + 10,
    SAMPLE_MODS + 11,     SAMPLE_MODS + 12,     SAMPLE_SETTINGS + 11,
    SAMPLE_SETTINGS + 12, SAMPLE_SETTINGS + 13, SAMPLE_SETTINGS + 14,
    SAMPLE_SETTINGS + 15, SAMPLE_SETTINGS + 16, SAMPLE_SETTINGS + 17,
    SAMPLE_SETTINGS + 18, SAMPLE_SETTINGS + 19, SAMPLE_SETTINGS + 20,
    SAMPLE_SETTINGS + 21, SAMPLE_SETTINGS + 22,
  };

  for (uint32_t i = 0; i < LOGIN_SOUND_COUNT && g->effects > 0; i++) {
    uint32_t bit = 1u << i;
    uint32_t at = AS[i];

    if (!(sounds & bit)) {
      continue;
    }

    // lazer types with one of four keys, at random.
    if (bit == LOGIN_SOUND_TYPE) {
      uint32_t key = arc4random_uniform(4);

      at = key ? SAMPLE_KEYS + key - 1 : at;
    }

    bool pop = bit == LOGIN_SOUND_POP_IN || bit == LOGIN_SOUND_POP_OUT;

    if (sample_at(g, at)) {
      CIREN_PLAY(g->audio, sample_at(g, at), .gain = g->effects,
                 .pan = pop ? pan : 0);
    }
  }
}

// what lazer's AccountCreationOverlay asked, and what it wants heard.
static void heed_creation(game *g, double now) {
  creation_request r;

  if (!g->creation) {
    return;
  }

  // no play is under it.
  if (g->screen != SCREEN_MENU) {
    creation_show(g->creation, false, now);
  }

  while (creation_asked(g->creation, &r)) {
    switch (r.ask) {
      case CREATION_REGISTER:
        account_register(g->account, r.email, r.name, r.secret);
        break;

      case CREATION_VERIFY:
        account_verify(g->account, r.secret);
        break;

      case CREATION_REISSUE:
        account_reissue(g->account);
        break;

      case CREATION_SIGN_OUT:
        account_sign_out(g->account);
        break;

      case CREATION_OPEN:
        online_open(r.url);
        break;

      default:
        break;
    }

    // no password is left behind.
    memset_s(&r, sizeof r, 0, sizeof r);
  }

  tell_creation(g, now);

  bool shown = creation_shown(g->creation);

  if (shown != g->creating) {
    g->creating = shown;
    menu_blocked(g->menu, shown, now);
  }

  // lazer's overlay is heard from the middle, where it is.
  hear_account(g, creation_sounds(g->creation), 0);
}

static void left(void *ctx, uint32_t button) {
  game *g = ctx;

  if (button == 0) {
    online_open(g->leaving);
  }
  else if (button == 1) {
    clipboard_set(g->leaving);
  }
}

// lazer's ExternalLinkDialog, for the links it always asks about.
static void ask_to_leave(game *g, const char *url, double now) {
  static const dialog_button BUTTONS[] = {
    {"Open in browser", DIALOG_OK},
    {"Copy link", DIALOG_CANCEL},
    {"Cancel", DIALOG_CANCEL},
  };
  char body[sizeof g->leaving + 80];

  snprintf(g->leaving, sizeof g->leaving, "%s", url);
  snprintf(body, sizeof body,
           "Are you sure you want to open the following link in a web "
           "browser?\n\n%s",
           g->leaving);
  dialog_push(menu_dialog(g->menu),
              &(dialog_spec){.icon = ICON_EXCLAMATION,
                             .header = "Caution",
                             .body = body,
                             .buttons = BUTTONS,
                             .nbuttons = countof(BUTTONS),
                             .done = left,
                             .ctx = g},
              now);
}

// what became of the account, what its overlay asked, and what it wants
// heard.
static void heed_account(game *g, double now) {
  login_request r;

  if (!g->account || !g->login) {
    return;
  }

  bool changed = look_at_account(g);

  if (menu_wants_login(g->menu)) {
    show_login(g, !login_shown(g->login), now);
  }

  // no play is under it.
  if (g->screen != SCREEN_MENU) {
    login_show(g->login, false, now);
  }

  while (login_asked(g->login, &r)) {
    changed = true;

    switch (r.ask) {
      case LOGIN_SIGN_IN:
        account_sign_in(g->account, r.name, r.secret);
        break;

      case LOGIN_VERIFY:
        account_verify(g->account, r.secret);
        break;

      case LOGIN_SIGN_OUT:
        account_sign_out(g->account);
        break;

      case LOGIN_REISSUE:
        account_reissue(g->account);
        break;

      case LOGIN_FALL_BACK:
        account_fall_back(g->account);
        break;

      case LOGIN_STATUS:
        set_status(g, r.status);
        break;

      case LOGIN_SAVE_NAME:
      case LOGIN_SAVE_LOGIN:
        keep_signed(g, r.ask == LOGIN_SAVE_LOGIN, r.on);
        break;

      case LOGIN_OPEN:
        online_open(r.url);
        break;

      case LOGIN_REGISTER:
        if (g->creation) {
          creation_show(g->creation, true, now);
        }

        break;

      case LOGIN_OPEN_ASKED:
        ask_to_leave(g, r.url, now);
        break;

      case LOGIN_PROFILE:
        menu_say(g->menu, "profiles are not in aoku yet", now);
        break;

      case LOGIN_RANKINGS:
        menu_say(g->menu, "rankings are not in aoku yet", now);
        break;

      default:
        break;
    }

    // no password is left behind.
    memset_s(&r, sizeof r, 0, sizeof r);
  }

  if (changed) {
    tell_account(g);
  }

  tell_login(g, now);

  bool shown = login_shown(g->login);

  if (shown != g->logging) {
    g->logging = shown;
    menu_login_shown(g->menu, shown, now);
  }

  // the overlay is heard from the right, where it comes from.
  hear_account(g, login_sounds(g->login), 0.45f);
  heed_creation(g, now);
}

// what the settings asked, and what they want heard.
static void heed_settings(game *g, double now) {
  settings_request r;

  if (!g->panel) {
    return;
  }

  if (menu_wants_settings(g->menu)) {
    show_settings(g, !settings_shown(g->panel), now);
  }

  // no play is under the settings.
  if (g->screen != SCREEN_MENU) {
    settings_show(g->panel, false, now);
  }

  while (settings_asked(g->panel, &r)) {
    switch (r.ask) {
      case SETTINGS_CHANGED:
        follow_setting(g, &r, now);
        break;

      case SETTINGS_PRESSED:
        settings_pressed(g, &r, now);
        break;

      case SETTINGS_LIBRARY:
        renew_select(g, now);
        break;

      // the keys bound again are those the game follows.
      case SETTINGS_KEYS:
        keys_init(&g->keys, g->stored ? &g->library : nullptr);
        g->keys.mouse_plays = g->mouse_plays;
        break;
    }
  }

  bool shown = settings_shown(g->panel);

  if (shown != g->configuring) {
    g->configuring = shown;
    menu_settings_shown(g->menu, shown, now);
  }

  float rate = 1;
  uint32_t sounds = settings_sounds(g->panel, &rate);

  for (uint32_t i = 0; i < SETTINGS_SOUND_COUNT && g->effects > 0; i++) {
    uint32_t bit = 1u << i;
    uint32_t at = SAMPLE_SETTINGS + i;

    if (!(sounds & bit)) {
      continue;
    }

    // lazer types with one of four keys, at random.
    if (bit == SETTINGS_SOUND_TYPE) {
      uint32_t key = arc4random_uniform(4);

      at = key ? SAMPLE_KEYS + key - 1 : at;
    }

    // the panel is heard from the left, where it comes from.
    bool panel = bit == SETTINGS_SOUND_POP_IN || bit == SETTINGS_SOUND_POP_OUT;

    if (sample_at(g, at)) {
      CIREN_PLAY(g->audio, sample_at(g, at), .gain = g->effects,
                 .pan = panel ? -0.45f : 0,
                 .rate = bit == SETTINGS_SOUND_NOTCH ? rate : 1);
    }
  }

  hear_dialog(g, settings_dialog(g->panel));
}

// the sounds lazer's intro says, by their place among the voices.
enum {
  VOICE_WELCOME,
  VOICE_PIANO,
  VOICE_SEEYA,
};

// lazer's intro sees the player off as the main screen leaves: its voice,
// the song fading under it, or the song alone fading quickly.
static void see_off(game *g, double now) {
  float share = share_at(g, now);

  g->seen_off = true;

  // lazer's overlays close as its main screen exits.
  if (g->panel && settings_shown(g->panel)) {
    show_settings(g, false, now);
  }

  if (g->login) {
    login_show(g->login, false, now);
  }

  if (!g->menu_voice) {
    g->share[0] = (tween){share, 0, now, 500, EASE_OUT};
    g->share[1] = (tween){.start = INFINITY};
    return;
  }

  if (g->voices[VOICE_SEEYA] && g->effects > 0) {
    CIREN_PLAY(g->audio, g->voices[VOICE_SEEYA], .gain = g->effects);
  }

  g->share[0] = (tween){share, 0.03f, now, 200, EASE_NONE};
  g->share[1] = (tween){0.03f, 0, now + 200, farewell_of(g) - 200, EASE_IN};
}

// what the results asked, and what they want heard.
static void obey_results(game *g, const cirface_frame *f, double now) {
  results_request r;
  results_sound heard[32];

  while (results_asked(g->results, &r)) {
    switch (r.ask) {
      // nothing is left of the play to fade out over the loader.
      case RESULTS_RETRY:
        g->after_play = false;
        restart(g, f->time, r.quick);
        g->left_at = NAN;
        break;

      case RESULTS_BACK:
        leave_results(g, now);
        break;

      case RESULTS_WATCH:
        fputs("aoku: watching a replay is not done yet\n", stderr);
        break;

      case RESULTS_QUIET:
        if (g->audio && g->applause) {
          ciren_stop(g->audio, g->applause);
        }

        g->applause = 0;
        rest_samples(g, SAMPLE_RESULTS, RESULTS_SOUND_COUNT);
        break;

      case RESULTS_COLLECTIONS:
        if (g->select) {
          select_collections_changed(g->select, now);
        }

        break;

      default:
        break;
    }
  }

  uint32_t count = results_sounds(g->results, heard, countof(heard));

  for (uint32_t i = 0; i < count && g->audio && g->effects > 0; i++) {
    const results_sound *h = &heard[i];
    ciren_sound *sample = sample_at(g, SAMPLE_RESULTS + h->sound);

    if (!sample) {
      sample = sample_at(g, SAMPLE_RESULTS + h->instead);
    }

    if (!sample) {
      continue;
    }

    ciren_voice voice =
      CIREN_PLAY(g->audio, sample, .gain = g->effects * h->gain,
                 .rate = h->rate, .pan = clampf(h->pan, -1, 1));

    if (h->sound >= RESULTS_SOUND_APPLAUSE_D) {
      g->applause = voice;
    }
  }
}

static void menu_frame(game *g, const cirface_frame *f) {
  double now = menu_time(g, f->time);
  bool covered = menu_covered(g->menu);

  // the song select came over the menu, or went.
  if (covered && !g->selecting && g->select) {
    select_open(g->select, now, playing_index(g));
  }

  bool moved = covered != g->selecting;

  g->selecting = covered;

  // the song select hears the mods, the main menu not.
  if (moved && g->screen == SCREEN_MENU) {
    apply_rate(g, &g->mods);
  }

  // lazer asks for the next picture when its main menu comes back.
  if (moved && !covered) {
    next_background(g, now);
  }

  take_background(g, now);

  // lazer keeps the song as it is once its main screen exits.
  // lazer's results keep the song as it is, to its end.
  if ((g->roams || g->selecting) && !g->seen_off && !menu_results(g->menu)) {
    roam(g, f, now);
  }

  if (g->screen != SCREEN_MENU) {
    return;
  }

  player_request asked;

  while (player_asked(menu_player(g->menu), &asked)) {
    // lazer's results hold the beatmap: its song is only paused or moved.
    bool held = asked.ask == PLAYER_NEXT || asked.ask == PLAYER_PREVIOUS ||
                asked.ask == PLAYER_PICK;

    if (!held || !menu_results(g->menu)) {
      obey(g, &asked, f->time);
    }
  }

  double seconds =
    g->track
      ? tempo_song_at(&g->plan, ciren_position_at(g->audio, g->track, f->time))
      : map_time(g, f->time) / 1000;

  take_banners(g);
  take_background(g, now);
  tell_player(g, seconds * 1000,
              !g->paused && (!g->track || ciren_playing(g->audio, g->track)));
  hear(g, seconds);

  // the stars of the loader come once the song select knows them.
  if (menu_loading(g->menu) && g->entry.index != UINT32_MAX) {
    loader_stars(g->loader, select_stars(g->select, g->entry.index), now);
  }

  menu_draw(g->menu, now, map_time(g, f->time));
  hear_dialog(g, menu_dialog(g->menu));

  // lazer's hold to exit quietens everything, and the one to retry of its
  // results.
  float hold = menu_hold_volume(g->menu, now) *
               (g->results ? results_volume(g->results, now) : 1);

  if (hold != g->hold_volume) {
    g->hold_volume = hold;
    apply_volume(g);
  }

  // lazer's loader filters the song while it is there.
  if (g->loader && g->track) {
    float low, high;

    loader_filters(g->loader, now, &low, &high);
    ciren_voice_filter(g->audio, g->track, low, high);
  }

  if (g->select) {
    obey_select(g, f, now);

    if (g->screen != SCREEN_MENU) {
      return;
    }
  }

  if (g->loader) {
    obey_loader(g, f, now);

    if (g->screen != SCREEN_MENU) {
      return;
    }
  }

  if (g->results) {
    obey_results(g, f, now);

    if (g->screen != SCREEN_MENU) {
      return;
    }
  }

  const char *link = menu_link(g->menu, now);

  if (link) {
    online_open(link);
  }

  // lazer's intro sees the player off.
  if (!g->seen_off && isfinite(menu_farewell_at(g->menu))) {
    see_off(g, now);
  }

  // the song comes and goes with the screen.
  if (g->track) {
    ciren_voice_gain(g->audio, g->track,
                     g->music * menu_presence(g->menu, now) * share_at(g, now));
  }

  uint32_t sounds = menu_sounds(g->menu);
  // a click is heard where the pointer is.
  float aside = (g->pointer_x / (float)g->canvas->width * 2 - 1) * STEREO;

  for (uint32_t i = 0; i < MENU_SOUND_COUNT; i++) {
    uint32_t bit = 1u << i;
    // a button let go of sounds as one pressed, quieter.
    bool up = bit == MENU_SOUND_UNTAP;
    ciren_sound *sample =
      sounds & bit ? sample_at(g, SAMPLE_MENU + i - (up ? 1 : 0)) : nullptr;
    float pan = bit & (MENU_SOUND_TAP | MENU_SOUND_UNTAP)        ? aside
                : bit & (MENU_SOUND_POP_IN | MENU_SOUND_POP_OUT) ? PLAYER_PAN
                                                                 : 0;

    if (sample && g->effects > 0) {
      CIREN_PLAY(g->audio, sample, .gain = g->effects * (up ? 0.8f : 1),
                 .pan = clampf(pan, -1, 1));
    }
  }

  switch (menu_chosen(g->menu, now)) {
    case MENU_PLAY:
      open_play(g, f->time, false);
      break;

    case MENU_WATCH:
      open_play(g, f->time, true);
      break;

    case MENU_EXIT:
      cirface_close();
      break;

    default:
      break;
  }
}

// the keys held are let go of, a play is told of its own.
static void lose_keys(game *g, uint64_t when) {
  static const keys_action BUTTONS[] = {KEYS_LEFT, KEYS_RIGHT};

  for (uint32_t i = 0; i < countof(BUTTONS); i++) {
    if (g->screen == SCREEN_PLAY && g->keys.held[BUTTONS[i]]) {
      play_action(g, (keys_change){.action = BUTTONS[i]}, when);
    }
  }

  // the hold to retry of the results.
  if (g->results && g->keys.held[KEYS_RETRY]) {
    results_retry(g->results, false, menu_time(g, when));
  }

  // and a hold of the back key to exit.
  if (g->screen == SCREEN_MENU && g->keys.held[KEYS_BACK]) {
    cirface_event up = {
      .kind = CIRFACE_EVENT_KEY_UP, .key = CIRFACE_KEY_ESCAPE, .time = when};

    menu_event(g->menu, &up, menu_time(g, when));
  }

  keys_release(&g->keys);
}

// lazer's ScrollAdjustsVolume: alt and the wheel are the volume anywhere,
// the wheel alone wherever nothing else takes it.
static void wheel(game *g, const cirface_event *e, float scale) {
  static constexpr uint32_t OTHERS =
    CIRFACE_MOD_CONTROL | CIRFACE_MOD_SHIFT | CIRFACE_MOD_SUPER;
  double now = menu_time(g, e->time);
  // what osu!framework makes of the lines of a wheel and of the pixels of a
  // trackpad.
  float amount = e->precise ? e->dy / scale * 0.0125f : e->dy / (scale * 10);
  // nothing takes it while the game starts.
  bool louder = g->starting;
  bool menu = g->screen == SCREEN_MENU && !g->starting;

  if (menu) {
    menu_touch(g->menu, now);
  }

  if (e->mods & CIRFACE_MOD_ALT && !(e->mods & OTHERS) && amount != 0) {
    volume_adjust(g->volume, VOLUME_UP, amount, e->precise, now);
    return;
  }

  if (volume_scroll(g->volume, amount, e->precise, now)) {
    return;
  }

  if (menu) {
    switch (menu_scroll(g->menu, e, now)) {
      // the music of the toolbar is the volume of everything, even
      // sideways.
      case MENU_WHEEL_MASTER:
        volume_focus(g->volume, now);
        volume_adjust(g->volume, VOLUME_UP, amount, e->precise, now);
        return;

      case MENU_WHEEL_VOLUME:
        louder = true;
        break;

      default:
        break;
    }
  }
  // lazer's GameplayScrollWheelHandling: a paused play always, the overlay
  // of a failed one never.
  else if (g->screen == SCREEN_PLAY) {
    louder = !fallen(g, e->time) && (g->paused || !g->wheel_off);
  }

  if (louder && amount != 0) {
    volume_adjust(g->volume, VOLUME_UP, amount, e->precise, now);
  }
}

// lazer's floating overlays, over the screens and under the toolbar.
static void overlays(void *ctx, double time) {
  game *g = ctx;

  if (g->panel) {
    settings_place at = settings_at(g, time);

    settings_draw(g->panel, &at, time);
  }

  if (g->login) {
    login_place at = login_at(g, time);

    login_draw(g->login, &at, time);
  }

  volume_draw(g->volume, time);
  g->overlaid = true;
}

// lazer's topmost overlays, over the toolbar too.
static void topmost(void *ctx, double time) {
  game *g = ctx;

  if (g->creation) {
    creation_place at = creation_at(g);

    creation_draw(g->creation, &at, time);
  }
}

/* ========================================================================== */
/* lazer's startup: its Loader while the intro is made ready, then the       */
/* intro, the rest of the game made a step a frame meanwhile.                 */
/* ========================================================================== */

// lazer's Loader waits that long before it shows its spinner, which takes
// that long to go.
static constexpr double SPINNER_DELAY = 200;
static constexpr double SPINNER_GONE = 500;
// its intro hands the main screen over by then whatever happens.
static constexpr double INTRO_MOST = 8000;
// a song of the player's comes in over that long, before where it is best
// heard.
static constexpr double SONG_IN = 2600;
// the intro is kept that long after it ends, for the light of the
// triangles.
static constexpr double INTRO_KEPT = 1000;

typedef enum : uint8_t {
  MAKE_SCENE,
  MAKE_MENU,
  MAKE_SELECT,
  MAKE_SETTINGS,
  MAKE_LOADER,
  MAKE_DRESS,
  MAKE_SOUNDS,
  MAKE_SONG,
  MAKE_SONGS,
  MAKE_BANNERS,
  MAKE_COUNT,
} making;

static bool make_step(game *g, making step, double now) {
  switch (step) {
    case MAKE_SCENE:
      g->scene = scene_new(g->canvas);
      g->pause_menu = play_menu_new(g->canvas);
      return g->scene && g->pause_menu;

    case MAKE_MENU:
      g->menu = menu_new(g->canvas);

      if (!g->menu) {
        return false;
      }

      menu_set_overlay(g->menu, overlays, g);
      menu_set_topmost(g->menu, topmost, g);
      menu_set_leaving(g->menu, leaving, g);
      menu_set_farewell(g->menu, direct(g) ? 0 : farewell_of(g));
      return true;

    case MAKE_SELECT:
      g->select = select_new(g->canvas, &g->library, &g->storage);

      if (g->select) {
        menu_set_cover(g->menu, g->select);
        // the mods asked for are those its mod select starts with.
        select_set_mods(g->select, &g->mods, 0);
        select_mods_changed(g->select);
      }

      return true;

    case MAKE_SETTINGS:
      g->panel = settings_new(g->canvas, &g->library, &g->storage);
      g->login = login_new(g->canvas);
      g->creation = creation_new(g->canvas);
      return true;

    case MAKE_LOADER:
      make_loader(g);
      return true;

    // read on the thread of the device when it was opened there.
    case MAKE_SOUNDS:
      if (!g->sounds_loaded) {
        load_sounds(g);
        skin_sounds(g);
      }

      return true;

    case MAKE_DRESS:
      dress(g);
      return true;

    // the beatmap given, whose song the device read with an intro, or one
    // of the library at once without. an intro takes its own as it starts.
    case MAKE_SONG:
      if (g->has_map) {
        canvas_load_backdrop(g->canvas,
                             g->image_path[0] ? g->image_path : nullptr);
      }

      if (g->has_map && !g->intro) {
        find_preview(g);

        if (!direct(g) && g->song_path[0] && !g->song) {
          g->heard = spectrum_load(g->song_path, g->preview / 1000);
        }
      }
      else if (!g->has_map && g->roams && !g->intro) {
        screen_plan(g, &g->fetch_plan);
        fetch(g);
        g->roams = take(g, now);
        return true;
      }

      if (g->has_map) {
        menu_load(g->menu, &g->map, now);

        if (g->select) {
          select_current(g->select, playing_index(g), &g->map, now);
        }
      }

      return true;

    case MAKE_SONGS:
      list_songs(g);
      return true;

    case MAKE_BANNERS:
      if (!direct(g)) {
        want_banners(g, false);
      }

      return true;

    default:
      return true;
  }
}

// the next step of making the game at `now`, false when it could not be.
static bool make(game *g, double now) {
  if (!make_step(g, (making)g->made, now)) {
    return false;
  }

  g->made++;
  return true;
}

// a sound of the intro, `name` as osu-resources has it: the skin's for
// those lazer thanks when `skinned`, by its name alone as stable names it.
static ciren_sound *intro_sound(game *g, const char *name, bool skinned) {
  static const char *const SOUNDS[] = {".wav", ".mp3", ".ogg", nullptr};
  char base[256];
  char path[2048];

  if (!name || !g->audio) {
    return nullptr;
  }

  if (skinned && g->supporter && g->stored) {
    const char *slash = strrchr(name, '/');

    snprintf(base, sizeof base, "%s", slash ? slash + 1 : name);
    *strrchr(base, '.') = 0;

    ciren_sound *own =
      skin_path(&g->library, &g->storage, base, SOUNDS, path, sizeof path)
        ? ciren_load(g->audio, path)
        : nullptr;

    if (own) {
      return own;
    }
  }

  return sound_built(g->audio, name);
}

// the device opens, what the intro says is read with the sounds of the
// game, and the song of the beatmap given.
static void *hear_all(void *ctx) {
  game *g = ctx;
  intro_kind kind = intro_kind_of(g->intro);
  intro_plan plan = intro_plan_of(kind, false);

  open_device(g);

  if (g->menu_voice) {
    g->voices[VOICE_WELCOME] =
      intro_sound(g, plan.voice, kind == INTRO_WELCOME);
  }

  g->voices[VOICE_PIANO] = intro_sound(g, plan.piano, false);
  g->voices[VOICE_SEEYA] = intro_sound(g, plan.seeya, true);

  if (g->has_map) {
    load_given(g, SONG_IN);
    find_preview(g);

    if (g->song_path[0] && !g->song) {
      g->heard =
        spectrum_load(g->song_path, fmax(g->preview - SONG_IN, 0) / 1000);
    }
  }

  load_sounds(g);
  skin_sounds(g);
  atomic_store(&g->opened, true);
  return nullptr;
}

// the device is open: it is as loud as it is set, and a song of the
// library is read for the intro when the player wants no theme.
static void opened(game *g) {
  apply_volume(g);

  if (!g->has_map && g->roams && !g->menu_music) {
    g->fetch_lead = SONG_IN;
    go(g, -1, 1, TRAIL_AFTER);
  }
}

// the Loader came: the device opens apart, or at once without a thread.
static void begin(game *g) {
  g->unheard = !pthread_create(&g->opener, nullptr, hear_all, g);

  if (!g->unheard) {
    hear_all(g);
    opened(g);
  }
}

static void heard(game *g) {
  if (g->unheard && atomic_load(&g->opened)) {
    pthread_join(g->opener, nullptr);
    g->unheard = false;
    opened(g);
  }
}

// the beatmap of the intro and its theme are the ones there are, none of
// the library's. false when they could not be read.
static bool take_theme(game *g, double now) {
  aoku_beatmap map;
  uint8_t *file;
  size_t size;
  uint32_t rate = 0;
  size_t frames = 0;
  tempo_plan plan;

  if (!intro_take(g->intro, &map, &file, &size)) {
    return false;
  }

  tempo_plan_constant(&plan, 1, 1);
  aoku_play_free(&g->play);
  aoku_beatmap_free(&g->map);
  g->map = map;
  g->song_file = file;

  sound_job *job =
    g->audio ? sound_open_bytes(file, size, &rate, &frames) : nullptr;

  g->song = job ? read_song(g->audio, job, rate, frames, &plan, 0, 0) : nullptr;

  if (g->song) {
    g->plan = plan;
  }

  g->heard = g->song ? nullptr : spectrum_load_bytes(file, size, 0);
  g->playing = nullptr;
  g->set = UINT32_MAX;
  adopt(g);
  canvas_set_backdrop(g->canvas, (canvas_image){});
  menu_load(g->menu, &g->map, now);

  if (g->select) {
    select_current(g->select, -1, &g->map, now);
  }

  return true;
}

// the main screen is drawn once unseen with the song there is: what it
// makes the first time is made as the intro starts in black, rather than
// as it hands the screen over.
static void warm_menu(game *g, double now) {
  menu_open_intro(g->menu, now, now, 0, EASE_NONE, 0);
  tell_player(g, 0, true);
  hear(g, 0);
  menu_draw(g->menu, now, 0);
  menu_sounds(g->menu);
  canvas_clear(g->canvas);
  g->overlaid = false;
}

// the intro starts with its song: one of the player's when there is one,
// its theme otherwise. lazer's voice says welcome.
static void start_intro(game *g, double now) {
  if (atomic_load(&g->fetching) == FETCH_DONE) {
    pthread_join(g->fetcher, nullptr);
    g->roams = take(g, now) || g->has_map;
  }

  g->fetch_lead = 0;
  g->themed = !g->has_map && take_theme(g, now);
  g->opening = intro_plan_of(intro_kind_of(g->intro), g->themed);
  g->intro_at = now;

  for (uint32_t i = VOICE_WELCOME; i <= VOICE_PIANO; i++) {
    bool said = i == VOICE_PIANO || g->opening.voice != nullptr;

    if (g->voices[i] && said && g->effects > 0) {
      CIREN_PLAY(g->audio, g->voices[i], .gain = g->effects);
    }
  }

  warm_menu(g, now);
}

// how far into the intro it is at `nanos`: where the theme of the
// triangles is while they play, which they follow, the time since it
// started otherwise.
static double intro_time(const game *g, uint64_t nanos) {
  // the main screen came, it goes on with the time of the menu.
  if (!g->starting) {
    return menu_time(g, nanos) + g->intro_shift;
  }

  if (g->themed && g->track && intro_kind_of(g->intro) == INTRO_TRIANGLES) {
    return tempo_song_at(&g->plan,
                         ciren_position_at(g->audio, g->track, nanos)) *
           1000;
  }

  return menu_time(g, nanos) - g->intro_at;
}

// the song of the intro starts at `now`: the theme from its start, a song of
// the player's a moment before where it is best heard, coming in.
static void start_song(game *g, double now) {
  g->song_started = true;

  if (!g->has_map) {
    return;
  }

  if (g->themed) {
    start_clock(g, 0, g->opening.loops || !g->roams);
    return;
  }

  // lazer's InCubic.
  g->share[0] = (tween){0, 1, now, SONG_IN, EASE_IN_CUBIC};
  g->share[1] = (tween){.start = INFINITY};
  start_clock(g, fmax(g->preview - SONG_IN, 0), !g->roams);
}

// the circles go on under the logo of the main screen until they end.
static void beneath(void *ctx, double time, aoku_vec2 at, float unit) {
  game *g = ctx;

  if (g->intro) {
    intro_draw(g->intro, time + g->intro_shift, at, unit);
  }
}

// the intro hands the main screen over at `now`, `at` into it: what is not
// made yet is made at once. false when it could not be.
static bool arrive(game *g, double now, double at) {
  while (g->made < MAKE_COUNT) {
    if (!make(g, now)) {
      return false;
    }
  }

  if (!g->song_started) {
    start_song(g, now);
  }

  g->starting = false;
  g->intro_shift = at - now;
  g->screen = SCREEN_MENU;
  g->selecting = false;
  g->waiting = false;
  apply_rate(g, &g->mods);
  menu_open_intro(g->menu, now, now + g->opening.logo - at,
                  g->opening.logo_fade, g->opening.logo_ease,
                  g->opening.behind_fade);

  if (intro_kind_of(g->intro) == INTRO_CIRCLES) {
    menu_set_beneath(g->menu, beneath, g);
  }

  return true;
}

// lazer's Loader: black, its spinner shown once it waited a moment, until
// the game is made and the intro ready. the spinner goes before the intro
// starts. false when the game could not be made.
static bool loader_frame(game *g, double now) {
  heard(g);

  // a step a frame, those after the sounds once the device is open.
  if (g->made < MAKE_COUNT && (g->made < MAKE_SOUNDS || !g->unheard) &&
      !make(g, now)) {
    return false;
  }

  // what the intro read is put on the gpu as soon as it is there.
  bool read = intro_ready(g->intro);
  bool ready = read && !g->unheard && g->made == MAKE_COUNT &&
               atomic_load(&g->fetching) != FETCH_RUNNING;

  if (ready && isinf(g->loaded_at)) {
    g->loaded_at = now + (g->spinning ? SPINNER_GONE : 0);

    if (g->spinning) {
      intro_spinner(g->intro, false, now);
    }
  }
  else if (!ready && !g->spinning && now >= g->loader_at + SPINNER_DELAY) {
    intro_spinner(g->intro, true, now);
    g->spinning = true;
  }

  if (now >= g->loaded_at) {
    start_intro(g, now);
    return true;
  }

  intro_draw_loader(g->intro, now);
  return true;
}

// the intro `at` into it, over black, about the middle of the screen.
static void draw_intro(game *g, double at) {
  float w = (float)g->canvas->width;
  float h = (float)g->canvas->height;

  civue_dl_fill(&g->canvas->list, (civue_rect){0, 0, w, h}, 0,
                (civue_color){0, 0, 0, 1});
  intro_draw(g->intro, at, (aoku_vec2){w / 2, h / 2}, fminf(w / 1024, h / 768));
}

// a frame of the startup. false when the game could not be made.
static bool startup(game *g, const cirface_frame *f) {
  double now = menu_time(g, f->time);

  if (isnan(g->loader_at)) {
    g->loader_at = now;
    begin(g);
  }

  // what is behind the main screen is put on the gpu once it is read, the
  // menu has it when it comes.
  take_background(g, now);

  if (isnan(g->intro_at)) {
    if (!loader_frame(g, now)) {
      return false;
    }

    if (isnan(g->intro_at)) {
      return true;
    }
  }

  double at = intro_time(g, f->time);

  if (!g->song_started && now - g->intro_at >= g->opening.song) {
    start_song(g, now);
  }

  if (g->track) {
    ciren_voice_gain(g->audio, g->track, g->music * share_at(g, now));
  }

  if (at >= g->opening.menu || now - g->intro_at >= INTRO_MOST) {
    return arrive(g, now, at);
  }

  draw_intro(g, at);
  return true;
}

// the events while the game starts: there is nothing yet to give them to
// but the volume, and what the keys do whatever the screen.
static void starting_events(game *g, const cirface_frame *f) {
  for (uint32_t i = 0; i < f->nevents; i++) {
    const cirface_event *e = &f->events[i];
    double now = menu_time(g, e->time);
    keys_change changes[8];

    switch (e->kind) {
      case CIRFACE_EVENT_FOCUS:
      case CIRFACE_EVENT_BLUR:
        g->focused = e->kind == CIRFACE_EVENT_FOCUS;
        apply_volume(g);

        if (g->menu) {
          menu_focus(g->menu, g->focused);
        }

        if (!g->focused) {
          keys_release(&g->keys);
        }

        break;

      case CIRFACE_EVENT_SCROLL:
        wheel(g, e, f->scale);
        break;

      case CIRFACE_EVENT_POINTER:
        g->pointer_x = e->x;
        g->pointer_y = e->y;
        volume_event(g->volume, e, now);
        break;

      case CIRFACE_EVENT_BUTTON_DOWN:
      case CIRFACE_EVENT_BUTTON_UP:
        if (!volume_event(g->volume, e, now)) {
          keys_event(&g->keys, e, changes, countof(changes));
        }

        break;

      // lazer's Loader and intro let the window close at once.
      case CIRFACE_EVENT_CLOSE:
        cirface_close();
        break;

      default:
        for (uint32_t n = keys_event(&g->keys, e, changes, countof(changes)),
                      k = 0;
             k < n; k++) {
          common_action(g, changes[k], now);
        }

        break;
    }
  }
}

// lazer's OsuGame OnExiting, the window being asked to close: a play alone
// and the farewell let it close at once. anything else goes back to the
// main screen, which says goodbye or asks first.
static void ask_to_close(game *g) {
  if (direct(g) || isfinite(menu_farewell_at(g->menu))) {
    cirface_close();
    return;
  }

  g->closing = true;
}

// its MakeCurrent on the intro: the screens over the main one exit, one a
// frame as each asks the next, then the main one is asked to.
static void unwind(game *g, uint64_t when) {
  double now = menu_time(g, when);

  if (g->screen == SCREEN_PLAY) {
    close_play(g, when, false);
  }
  else if (g->loader && menu_loading(g->menu)) {
    loader_back(g->loader, now);
  }
  else if (menu_results(g->menu)) {
    results_back(g->results, now);
  }
  else if (menu_covered(g->menu)) {
    select_back(g->select, now);
  }
  else if (menu_exit(g->menu, now)) {
    g->closing = false;
  }
}

static bool init(void *ctx, void *device, void *queue) {
  game *g = ctx;

  g->presence = presence_new();
  g->canvas = canvas_new(device, queue);
  g->volume = g->canvas ? volume_new(g->canvas) : nullptr;

  if (!g->volume) {
    return false;
  }

  volume_set(g->volume, VOLUME_MASTER, g->master);
  volume_set(g->volume, VOLUME_MUSIC, g->music);
  volume_set(g->volume, VOLUME_EFFECT, g->effects);
  volume_set(g->volume, VOLUME_HITSOUND, g->hits);

  // lazer's Loader comes first, the game is made while its intro plays.
  g->intro = direct(g) ? nullptr : intro_new(g->canvas, g->intro_kind);

  if (g->intro) {
    g->ahead = bitmaps_read_ahead(g->canvas->bitmaps);
    g->starting = true;
    g->loader_at = NAN;
    g->loaded_at = INFINITY;
    g->intro_at = NAN;
    g->epoch = ciren_now();
    g->since = g->epoch;
    return true;
  }

  open_device(g);
  load_given(g, 0);

  while (g->made < MAKE_COUNT) {
    if (!make(g, 0)) {
      return false;
    }
  }

  g->epoch = ciren_now();
  g->since = g->epoch;

  if (direct(g)) {
    open_play(g, g->epoch, g->o.watch);
  }
  else {
    open_menu(g, g->epoch, false);
  }

  return true;
}

static aoku_str str_of(const char *s) {
  return (aoku_str){s ? s : "", s ? (uint32_t)strlen(s) : 0};
}

// lazer asks for the pictures of the season as whoever is signed in: once
// their token is known, or at once when nobody is.
static void ask_season(game *g) {
  char access[sizeof((online_token *)nullptr)->access] = "";

  if (g->seasoned || !g->backs ||
      (g->account && !account_access(g->account, access, sizeof access))) {
    return;
  }

  backgrounds_season(g->backs, access);
  memset_s(access, sizeof access, 0, sizeof access);
  g->seasoned = true;
}

// lazer's UserOnlineStatus and the same activity, for its metadata hub.
static void tell_site(game *g, const presence_state *s) {
  static const online_status SEEN[] = {
    [LOGIN_ONLINE] = ONLINE_SEEN_ONLINE,
    [LOGIN_DO_NOT_DISTURB] = ONLINE_SEEN_BUSY,
    [LOGIN_APPEAR_OFFLINE] = ONLINE_SEEN_OFFLINE,
  };
  online_activity doing = {
    // lazer's OnlineID of a beatmap the site does not have.
    .beatmap = s->beatmap > 0 ? s->beatmap : -1,
  };

  // lazer's autoplay is a replay of its perfect player.
  if (s->doing == PRESENCE_PLAYING) {
    doing.doing = g->watching ? ONLINE_WATCHING : ONLINE_PLAYING;
    snprintf(doing.title, sizeof doing.title, "%s", s->title);
    snprintf(doing.player, sizeof doing.player, "%s",
             g->watching ? "Autoplay" : "");
  }
  else if (s->doing == PRESENCE_CHOOSING) {
    doing.doing = ONLINE_CHOOSING;
  }

  account_show(g->account, SEEN[g->status], &doing);
}

// lazer's UserActivity of the screen there is, for discord and for the
// site.
static void tell_doing(game *g, uint64_t now) {
  presence_state s = {.mode = g->rich, .offline = g->offline};
  const library_map *m = g->playing;

  if (g->screen == SCREEN_PLAY && m) {
    s.doing = PRESENCE_PLAYING;
    s.beatmap = m->online_id;
    presence_title(s.title, sizeof s.title, str_of(m->artist), str_of(m->title),
                   str_of(m->mapper), str_of(m->difficulty));
  }
  else if (g->screen == SCREEN_PLAY) {
    s.doing = PRESENCE_PLAYING;
    s.beatmap = g->map.id;
    presence_title(s.title, sizeof s.title, g->map.artist, g->map.title,
                   g->map.creator, g->map.difficulty_name);
  }
  // lazer's PlayerLoader has no activity of its own.
  else if (g->selecting &&
           !(g->loader && loader_shown(g->loader, menu_time(g, now)))) {
    s.doing = PRESENCE_CHOOSING;
  }

  if (g->account) {
    tell_site(g, &s);
  }

  if (g->presence) {
    presence_update(g->presence, &s, now);
  }
}

// a run that closes by itself goes on to the song select when told to:
// the buttons, play, then solo, keyed a second apart once the main screen
// has been there for two.
static const cirface_frame *keyed(game *g, const cirface_frame *f,
                                  cirface_frame *made, cirface_event *key) {
  if (!g->o.frames || !g->o.select || g->starting || g->keyed >= 3) {
    return f;
  }

  if (!g->keyed_since) {
    g->keyed_since = f->time;
  }

  if (f->time - g->keyed_since < (g->keyed + 2) * 1000000000u || f->nevents) {
    return f;
  }

  *key = (cirface_event){.kind = CIRFACE_EVENT_KEY_DOWN,
                         .time = f->time,
                         .key = CIRFACE_KEY_P,
                         .text = {'p'}};
  *made = *f;
  made->events = key;
  made->nevents = 1;
  g->keyed++;
  return made;
}

static void frame(void *ctx, const cirface_frame *given) {
  game *g = ctx;
  uint64_t began = ciren_now();
  cirface_frame made;
  cirface_event key;
  const cirface_frame *f = keyed(g, given, &made, &key);

  follow_rate(g, f->time);
  canvas_resize(g->canvas, f->width, f->height);
  g->canvas->density = f->scale;

  if (g->ahead && bitmaps_take_ahead(g->canvas->bitmaps, g->ahead)) {
    g->ahead = nullptr;
  }

  if (g->scene) {
    scene_resize(g->scene, f->width, f->height);
  }

  canvas_clear(g->canvas);
  // lazer's overlays are scaled as its screens are, and by its UIScale.
  volume_unit(g->volume, fminf((float)f->width / 1024, (float)f->height / 768) *
                           g->looks.ui_scale);
  g->overlaid = false;

  bool starting = g->starting;

  if (starting) {
    starting_events(g, f);

    if (!startup(g, f)) {
      fputs("aoku: the game cannot be made\n", stderr);
      cirface_close();
    }
  }

  if (!starting && confines(g, f->time) != g->confined) {
    g->confined = !g->confined;
    cirface_set_confined(g->confined);
  }

  // an event goes to the screen there is when its turn comes: one may have
  // changed it.
  for (uint32_t i = 0; !starting && i < f->nevents; i++) {
    const cirface_event *e = &f->events[i];

    switch (e->kind) {
      case CIRFACE_EVENT_FOCUS:
      case CIRFACE_EVENT_BLUR:
        g->focused = e->kind == CIRFACE_EVENT_FOCUS;
        menu_focus(g->menu, g->focused);
        apply_volume(g);

        // keys let go while away are never heard of.
        if (!g->focused) {
          lose_keys(g, e->time);
        }

        continue;

      case CIRFACE_EVENT_SCROLL:
        if (!creating(g, e) && !logging_in(g, e) && !configured(g, e)) {
          wheel(g, e, f->scale);
        }

        continue;

      case CIRFACE_EVENT_CLOSE:
        ask_to_close(g);
        continue;

      case CIRFACE_EVENT_POINTER:
        g->pointer_x = e->x;
        g->pointer_y = e->y;
        volume_event(g->volume, e, menu_time(g, e->time));
        break;

      // the meters of the volume are over the screens.
      case CIRFACE_EVENT_BUTTON_DOWN:
      case CIRFACE_EVENT_BUTTON_UP:
        if (!volume_event(g->volume, e, menu_time(g, e->time))) {
          break;
        }

        // the settings let go of what they held.
        if (e->kind == CIRFACE_EVENT_BUTTON_UP) {
          configured(g, e);
        }

        if (g->screen == SCREEN_MENU) {
          menu_touch(g->menu, menu_time(g, e->time));
        }

        continue;

      default:
        break;
    }

    // the question to exit is over everything, a key let go is still
    // everyone's.
    if (g->screen == SCREEN_MENU && menu_asking(g->menu)) {
      menu_touch(g->menu, menu_time(g, e->time));
      menu_event(g->menu, e, menu_time(g, e->time));

      if (e->kind != CIRFACE_EVENT_KEY_UP) {
        continue;
      }
    }

    if (creating(g, e) || logging_in(g, e) || configured(g, e)) {
      continue;
    }

    if (g->screen == SCREEN_MENU) {
      // whatever it does, the player is there.
      menu_touch(g->menu, menu_time(g, e->time));
      menu_key(g, e);
    }
    else {
      play_event(g, e);
    }
  }

  if (!g->starting && g->closing) {
    unwind(g, f->time);
  }

  // the intro may have handed the main screen over at this frame.
  if (!g->starting && g->screen == SCREEN_MENU) {
    menu_frame(g, f);
  }
  else if (!g->starting) {
    play_frame(g, f);
  }

  if (g->dropped && atomic_load(&g->fetching) == FETCH_DONE) {
    pthread_join(g->fetcher, nullptr);
    drop(g);
  }

  if (!g->overlaid) {
    volume_draw(g->volume, menu_time(g, f->time));
  }

  // the light the triangles end with is over everything, and the intro goes
  // once it is over.
  if (g->intro && !g->starting) {
    double at = intro_time(g, f->time);

    intro_flash(g->intro, at);

    if (at > g->opening.ends + INTRO_KEPT) {
      menu_set_beneath(g->menu, nullptr, nullptr);
      intro_free(g->intro);
      g->intro = nullptr;
    }
  }

  heed_volume(g, menu_time(g, f->time));

  if (!g->starting) {
    heed_settings(g, menu_time(g, f->time));
    heed_account(g, menu_time(g, f->time));
  }

  if (g->presence || g->account) {
    tell_doing(g, f->time);
  }

  ask_season(g);

  canvas_encode(g->canvas, f->commands, f->target);

  g->frames++;
  g->counted++;
  g->spent += (double)(ciren_now() - began) / 1e6;

  if (!g->show_fps) {
    g->hud.fps = 0;
  }

  if (f->time - g->since >= 500000000u) {
    g->hud.fps =
      g->show_fps ? g->counted / ((double)(f->time - g->since) / 1e9) : 0;
    g->hud.frame_ms = g->spent / g->counted;
    g->since = f->time;
    g->counted = 0;
    g->spent = 0;
  }

  if (g->o.frames && g->frames >= g->o.frames) {
    cirface_close();
  }
}

static void quit(void *ctx) {
  game *g = ctx;

  if (g->unheard) {
    pthread_join(g->opener, nullptr);
    g->unheard = false;
  }

  if (atomic_load(&g->fetching) != FETCH_IDLE) {
    pthread_join(g->fetcher, nullptr);
    drop(g);
  }

  if (g->volume) {
    save_volume(g, INFINITY);
  }

  save_settings(g, INFINITY);
  settings_free(g->panel);
  login_free(g->login);
  creation_free(g->creation);
  account_free(g->account);
  canvas_image_free(g->canvas, &g->portrait);
  canvas_image_free(g->canvas, &g->user_cover);
  canvas_image_free(g->canvas, &g->team_flag);
  presence_free(g->presence);

  // the sounds go before the screens, nothing plays over a closed window.
  if (g->audio) {
    hitsounds_free(g->sounds);
    tempo_free(g->song);

    rest_samples(g, 0, SAMPLE_COUNT);

    for (uint32_t i = 0; i < SAMPLE_COUNT; i++) {
      ciren_sound_free(g->audio, g->samples[i]);
      free(g->late[i]);
    }

    for (uint32_t i = 0; i < countof(g->voices); i++) {
      ciren_sound_free(g->audio, g->voices[i]);
    }

    ciren_close(g->audio);
  }

  menu_free(g->menu);
  loader_free(g->loader);
  free(g->events);
  results_free(g->results);
  free(g->judged);
  volume_free(g->volume);
  select_free(g->select);
  scene_free(g->scene);
  play_menu_free(g->pause_menu);
  skin_free(&g->skin, g->canvas);
  spectrum_free(g->heard);
  free(g->song_file);
  intro_free(g->intro);
  bitmaps_ahead_free(g->ahead);
  drop_banners(g);
  backgrounds_free(g->backs);
  canvas_image_free(g->canvas, &g->guest);
  canvas_image_free(g->canvas, &g->fallback.image);
  canvas_image_free(g->canvas, &g->cover.image);
  canvas_free(g->canvas);
}

/* ========================================================================== */
/* without a window.                                                          */
/* ========================================================================== */

// the play as the perfect player leaves it at `time`.
static void watch_to(game *g, double time) {
  for (double t = g->from; t < time; t += 4) {
    advance(g, t);
  }

  advance(g, time);
}

// a play of the beatmap there is watched to its end out of sight, and the
// results it shows at `at`, as a play of the song select has them.
static void shot_results(game *g, double at) {
  make_results(g);
  start_play(g);
  g->watching = true;
  g->player = (aoku_auto){};
  g->njudged = 0;
  g->judged_any = false;
  watch_to(g, g->end + 1);
  select_suspend(g->select, at);
  menu_play(g->menu, at, true);
  g->loaded = true;
  finish_play(g, (uint64_t)(at * 1e6));
}

// the settings over the menu of a shot.
// the frame of a play a shot takes at --at, paused, continued or failed
// as long before as asked, its overlays counting from there too.
static void shot_play(game *g) {
  double time = g->o.at;
  double now = time;
  double since = 0;
  play_menu_place at = menu_place(g);
  cirface_event e = {
    .kind = CIRFACE_EVENT_POINTER,
    .x = g->o.pointer_set ? g->o.pointer_x : 0,
    .y = g->o.pointer_set ? g->o.pointer_y : 0,
  };

  if (!isnan(g->o.fail_for)) {
    double t = fmin(g->o.fail_for, FAIL_FALL);

    g->fail_time = g->o.at;
    g->fail_rate = tempo_rate(&g->plan, g->o.at / 1000);
    time = g->fail_time + g->fail_rate * (t - t * t / (2 * FAIL_FALL));

    for (double next = g->o.at; next < time; next += 4) {
      advance(g, next);
    }

    advance(g, time);
    g->hud.failing = true;
    g->hud.failed = g->o.fail_for;
    g->hud.fail_time = g->fail_time;
    since = g->o.fail_for - FAIL_FALL;

    if (since >= 0) {
      play_menu_info info = menu_info(g, time);

      play_menu_show(g->pause_menu, PLAY_MENU_FAIL, &info, now - since);
    }
  }
  else if (!isnan(g->o.pause_for)) {
    play_menu_info info = menu_info(g, time);

    since = g->o.pause_for;
    play_menu_show(g->pause_menu, PLAY_MENU_PAUSE, &info, now - since);
  }
  else if (!isnan(g->o.resume_for)) {
    aoku_vec2 cursor = scene_to_screen(g->scene, g->play.cursor);
    scene_box box = scene_box_of(g->scene);

    since = g->o.resume_for;
    play_menu_resume(
      g->pause_menu,
      (aoku_vec2){(cursor.x - box.x) / box.k, (cursor.y - box.y) / box.k},
      cursor_scale(g), now - since);
    g->hud.resuming = true;
  }

  menu_event(g->menu, &e, now - since);
  play_menu_event(g->pause_menu, &e, &at, now - since);

  g->overlay_time = now;
  g->hud.now = now;
  g->hud.stopped = stopped(g);
  g->hud.above = draw_resume;
  g->hud.above_ctx = g;
  menu_draw_under(g->menu, time, g->lighten && in_break(g, time));
  scene_draw(g->scene, &g->play, time, &g->hud);
  play_menu_draw(g->pause_menu, &at, now);

  float scale;
  float pointer = play_menu_pointer(g->pause_menu, now, &scale);

  if (pointer > 0) {
    menu_draw_pointer(g->menu, now, pointer, scale);
  }
}

static void shot_overlay(void *ctx, double time) {
  game *g = ctx;

  if (g->panel) {
    settings_place at = settings_at(g, time);

    settings_draw(g->panel, &at, time);
  }

  if (g->login) {
    login_place at = login_at(g, time);

    login_draw(g->login, &at, time);
  }
}

// an event of a shot, for the overlay an account is made in first, then
// for the login overlay when it is open, then for the settings.
static void shot_event(game *g, const cirface_event *e, double time) {
  settings_place at = settings_at(g, time);
  login_place where = login_at(g, time);

  creation_place middle = creation_at(g);

  if ((g->creation && creation_event(g->creation, e, &middle, time)) ||
      (g->login && login_event(g->login, e, &where, time)) ||
      (g->panel && settings_event(g->panel, e, &at, time))) {
    menu_cursor(g->menu, e, time);
  }
  else {
    menu_event(g->menu, e, time);
  }
}

// what a picture of lazer's leaderboard is of.
static const char *board_shot;

static bool shot_access(void *, char *out, size_t size) {
  snprintf(out, size, "shot");
  return true;
}

static void shot_score(online_score *out, uint32_t i, const char *user,
                       const char *country, const char *mods, int64_t team) {
  char judged[96], most[64];

  snprintf(judged, sizeof judged, "{\"great\":%u,\"ok\":%u,\"miss\":%u}",
           900 - 4 * i, 3 * i, i / 3);
  snprintf(most, sizeof most, "{\"great\":%u}", 900 - i / 3);
  *out = (online_score){
    .id = 1000 + i,
    .legacy_id = -1,
    // the second is of who the player follows, and nobody has an avatar
    // to ask the site for.
    .user_id = i == 1,
    .team_id = team,
    .total = 1000000 - 23456 * (uint64_t)i,
    .accuracy = 1 - 0.0073 * i,
    .max_combo = i < 30 ? 1200 - 37 * i : 90,
    .rank = i < 7 ? 7 - (int32_t)i : 0,
    .date = (int64_t)time(nullptr) - 86400 * 3 * (int64_t)i - 600,
    .pp = 400 - 21.5 * i,
    .mods = mods ? strdup(mods) : nullptr,
    .statistics = strdup(judged),
    .maximum = strdup(most),
  };
  snprintf(out->user, sizeof out->user, "%s", user);
  snprintf(out->country, sizeof out->country, "%s", country);

  if (team) {
    snprintf(out->team_name, sizeof out->team_name, "Team %lld",
             (long long)team);
  }
}

// lazer's GetScoresRequest answered here, for a picture: no site is asked.
static online_reply shot_scores(const char *, int64_t, online_scope,
                                const char *const *, uint32_t,
                                online_board *out) {
  static const struct {
    const char *user, *country, *mods;
    int64_t team;
  } MADE[] = {
    {"aoi", "JP", "[{\"acronym\":\"HD\"},{\"acronym\":\"DT\"}]", 7},
    {"midori", "FR", "[{\"acronym\":\"HR\"}]", 0},
    {"kuro", "US", nullptr, 12},
    {"shiro", "KR", "[{\"acronym\":\"HD\"}]", 0},
    {"akane", "DE", nullptr, 0},
    {"sora", "PL", "[{\"acronym\":\"CL\"}]", 7},
    {"hoshi", "BR", nullptr, 0},
    {"yuki", "CA", "[{\"acronym\":\"NF\"}]", 0},
    {"umi", "GB", nullptr, 3},
    {"kaze", "SE", nullptr, 0},
    {"tsuki", "FI", "[{\"acronym\":\"EZ\"}]", 0},
    {"hana", "CL", nullptr, 0},
  };

  bool far = !strcmp(board_shot, "far");

  *out = (online_board){};

  if (!strcmp(board_shot, "failed")) {
    return (online_reply){.outcome = ONLINE_UNREACHED};
  }

  if (!strcmp(board_shot, "empty")) {
    return (online_reply){};
  }

  out->scores = calloc(countof(MADE), sizeof *out->scores);

  for (uint32_t i = 0; out->scores && i < countof(MADE); i++) {
    shot_score(&out->scores[out->count++], i, MADE[i].user, MADE[i].country,
               MADE[i].mods, MADE[i].team);
  }

  // the best of the player: the third of them, or one far under them.
  out->own = out->count == countof(MADE);
  out->total = far ? 56789 : 1234;
  out->position = far ? 1234 : 3;

  if (out->own) {
    shot_score(&out->mine, far ? 40 : 2, far ? "you" : MADE[2].user,
               far ? "FR" : MADE[2].country, far ? nullptr : MADE[2].mods,
               far ? 0 : MADE[2].team);
  }

  return (online_reply){};
}

// lazer's leaderboard of the internet as it is in the state named, with a
// site and an account of its own.
static void shot_board(game *g) {
  static const int64_t FOLLOWED[] = {1};
  const char *as = g->o.board;
  bool country = !strcmp(as, "supporter");
  bool team = !strcmp(as, "team");

  board_shot = as;
  g->choices.tab = country ? "Country" : team ? "Team" : "Global";
  select_set(g->select, &g->choices);
  select_set_account(
    g->select, &(select_account){
                 .signed_in = !strcmp(as, "signed-out") ? SELECT_SIGNED_OUT
                              : !strcmp(as, "loading")  ? SELECT_SIGNING_IN
                                                        : SELECT_SIGNED_IN,
                 .supporter = !country,
                 .teamed = !team,
                 .friends = FOLLOWED,
                 .nfriends = countof(FOLLOWED),
                 .access = shot_access,
                 .fetch = shot_scores,
               });
}

// lazer's login overlay as it is in the state named, without its site.
static void shot_login(game *g, double time) {
  const char *as = g->o.login;
  account_view *v = &g->viewed;

  *v = (account_view){.state = ACCOUNT_OFFLINE};

  if (strcmp(as, "form")) {
    snprintf(v->provided, sizeof v->provided, "peppy");
  }

  if (!strcmp(as, "error")) {
    snprintf(v->error, sizeof v->error, "Incorrect sign in");
  }
  else if (!strcmp(as, "connecting")) {
    v->state = ACCOUNT_CONNECTING;
  }
  else if (!strcmp(as, "failing")) {
    v->state = ACCOUNT_FAILING;
  }
  else if (!strcmp(as, "mail") || !strcmp(as, "totp")) {
    v->state = ACCOUNT_VERIFYING;
    v->method = as[0] == 'm' ? ACCOUNT_BY_MAIL : ACCOUNT_BY_TOTP;
  }
  else if (!strcmp(as, "online") || !strcmp(as, "team") ||
           !strcmp(as, "ranking")) {
    v->state = ACCOUNT_ONLINE;
    v->known = true;
    v->user = (online_user){.id = 2,
                            .name = "peppy",
                            .country = "AU",
                            .supporter = true,
                            .support_level = 3};
    g->supporter = true;
    // the ranks are waited for, or there.
    v->ranked = as[0] != 'r';
    v->ranks = (online_ranks){
      .global_rank = 1234, .country_rank = 56, .global_percent = 0.0003f};
  }

  // a flag of no team, twice as wide as high as they are.
  if (!strcmp(as, "team")) {
    static constexpr uint32_t WIDE = 240, HIGH = 120;
    uint8_t *flag = malloc(WIDE * HIGH * 4);

    v->user.teamed = true;
    v->user.team_id = 1;
    snprintf(v->user.team_name, sizeof v->user.team_name, "Triangles");

    for (uint32_t i = 0; flag && i < WIDE * HIGH; i++) {
      bool over = i % WIDE * HIGH > i / WIDE * WIDE;

      memcpy(flag + i * 4,
             over ? (uint8_t[]){0xff, 0x66, 0xaa, 0xff}
                  : (uint8_t[]){0x22, 0x22, 0x44, 0xff},
             4);
    }

    if (flag) {
      g->team_flag = canvas_image_of(g->canvas, flag, WIDE, HIGH);
      free(flag);
    }
  }

  g->login = login_new(g->canvas);
  menu_set_overlay(g->menu, shot_overlay, g);
  tell_account(g);
  tell_login(g, time);
  login_show(g->login, true, time);
  menu_login_shown(g->menu, true, time);
}

// lazer's AccountCreationOverlay on the screen named, without its site.
static void shot_register(game *g, double time) {
  static const char *const NAMES[] = {"welcome", "warning", "form", "code",
                                      "faults",  "waiting", "caps"};
  const char *as = g->o.registering;
  account_view *v = &g->viewed;
  uint32_t screen = 0;

  for (uint32_t i = 0; i < countof(NAMES); i++) {
    screen = strcmp(as, NAMES[i]) ? screen : i;
  }

  *v = (account_view){.state = ACCOUNT_OFFLINE};

  // lazer warns who signed in here before.
  if (screen == 1 || screen == 4) {
    snprintf(v->provided, sizeof v->provided, "peppy");
  }

  if (screen == 3) {
    v->state = ACCOUNT_VERIFYING;
    v->method = ACCOUNT_BY_MAIL;
  }
  else if (screen == 4) {
    v->faults = (online_faults){
      .said = true,
      .name = {"Username is already in use!"},
      .email = {"Email address already used."},
      .password = {"Password is too short.",
                   "Password is a blacklisted password."},
    };
  }

  g->creation = creation_new(g->canvas);
  menu_set_topmost(g->menu, topmost, g);
  tell_creation(g, time);
  creation_pose(g->creation, screen, time);
  menu_blocked(g->menu, true, time - 10000);
}

// lazer's startup `at` milliseconds into its intro, or into its Loader
// when under 0, the frames before drawn too for what builds up over them.
// the main screen is there once the intro handed it over.
static void shot_intro(game *g) {
  static const char *const NAMES[] = {"circles", "welcome", "triangles",
                                      "random"};
  static constexpr double STEP = 1000.0 / 60;
  double last = g->o.at;
  intro_kind kind = g->intro_kind;

  for (uint32_t i = 0; i < countof(NAMES); i++) {
    if (!strcmp(g->o.intro, NAMES[i])) {
      kind = (intro_kind)i;
    }
  }

  g->intro = intro_new(g->canvas, kind);

  if (!g->intro) {
    return;
  }

  // the Loader, which never is ready.
  if (last < 0) {
    intro_spinner(g->intro, true, SPINNER_DELAY);

    for (double t = 0; t < -last; t += STEP) {
      intro_draw_loader(g->intro, t);
      canvas_clear(g->canvas);
    }

    intro_draw_loader(g->intro, -last);
    return;
  }

  while (!intro_ready(g->intro)) {
    nanosleep(&(struct timespec){.tv_nsec = 1000000}, nullptr);
  }

  g->menu = menu_new(g->canvas);
  g->select = select_new(g->canvas, &g->library, &g->storage);
  menu_set_cover(g->menu, g->select);
  g->themed = !g->has_map && take_theme(g, 0);
  g->opening = intro_plan_of(intro_kind_of(g->intro), g->themed);
  g->intro_at = 0;

  if (!g->themed && g->has_map) {
    menu_load(g->menu, &g->map, 0);
  }

  spectrum_wait(g->heard);

  double arrives = g->opening.menu;

  for (double t = 0; t < fmin(last, arrives); t += STEP) {
    draw_intro(g, t);
    canvas_clear(g->canvas);
  }

  if (last < arrives) {
    draw_intro(g, last);
    return;
  }

  dress(g);
  list_songs(g);
  menu_open_intro(g->menu, arrives, g->opening.logo, g->opening.logo_fade,
                  g->opening.logo_ease, g->opening.behind_fade);

  if (intro_kind_of(g->intro) == INTRO_CIRCLES) {
    menu_set_beneath(g->menu, beneath, g);
  }

  take_background(g, arrives);

  // where the song is, from where the intro started it.
  double from = g->themed ? 0 : fmax(g->preview - SONG_IN, 0);

  for (double t = arrives;; t = fmin(t + STEP, last)) {
    double song = from + fmax(t - g->opening.song, 0);

    tell_player(g, song, true);
    hear(g, song / 1000);
    menu_draw(g->menu, t, song);
    intro_flash(g->intro, t);

    if (t >= last) {
      break;
    }

    canvas_clear(g->canvas);
  }
}

static int shot(game *g) {
  void *device = gpu_device();

  if (!device) {
    fputs("aoku: no gpu\n", stderr);
    return 1;
  }

  g->canvas = canvas_new(device, nullptr);
  canvas_resize(g->canvas, g->o.width, g->o.height);
  canvas_clear(g->canvas);

  if (g->o.intro) {
    shot_intro(g);
  }
  else if (g->o.menu) {
    // the screen has been there three seconds when its logo is pressed.
    static constexpr double PRESS = 3000;
    cirface_event press = {.kind = CIRFACE_EVENT_KEY_DOWN,
                           .key = CIRFACE_KEY_ENTER};

    g->menu = menu_new(g->canvas);
    g->select = select_new(g->canvas, &g->library, &g->storage);
    menu_set_cover(g->menu, g->select);
    menu_set_farewell(g->menu, farewell_of(g));
    select_set_mods(g->select, &g->mods, 0);
    select_mods_changed(g->select);
    make_results(g);
    dress(g);

    if (g->has_map) {
      canvas_load_backdrop(g->canvas,
                           g->image_path[0] ? g->image_path : nullptr);
      menu_load(g->menu, &g->map, 0);
    }
    else if (g->roams) {
      fetch(g);
      take(g, 0);
    }

    spectrum_wait(g->heard);
    list_songs(g);
    menu_open(g->menu, 0, false);

    // what was last done to the screen, and when.
    double done = 0;

    want_banners(g, true);
    take_banners(g);
    take_background(g, 0);

    // escape is held over the logo alone, which the press would open.
    if (g->o.quit) {
      press.key = CIRFACE_KEY_ESCAPE;
    }

    if (g->o.at >= 0) {
      menu_event(g->menu, &press, PRESS);
      done = PRESS;
    }

    // the window is asked to close a moment after, again a moment later.
    for (uint32_t i = 0; i < g->o.closes; i++) {
      double at = PRESS + 400 + i * 300;

      for (double t = done; t < at; t += 1000.0 / 60) {
        menu_draw(g->menu, t, g->preview + t);
        canvas_clear(g->canvas);
      }

      menu_exit(g->menu, at);
      done = at;
    }

    if (g->o.stage) {
      cirface_event play = {.kind = CIRFACE_EVENT_KEY_DOWN,
                            .time = PRESS,
                            .key = CIRFACE_KEY_ENTER};

      play.text[0] = 'p';
      menu_event(g->menu, &play, PRESS + 300);
      done = PRESS + 300;

      if (g->o.select) {
        menu_event(g->menu, &play, PRESS + 600);

        if (g->o.board) {
          shot_board(g);
        }

        select_open(g->select, PRESS + 600, playing_index(g));
        select_current(g->select, playing_index(g), &g->map, PRESS + 600);
        done = PRESS + 600;
      }

      // the select is in a second after, then its beatmap is chosen.
      if (g->o.loader) {
        for (double at = done; at < PRESS + 1600; at += 1000.0 / 60) {
          menu_draw(g->menu, at, g->preview + at);
          canvas_clear(g->canvas);
        }

        make_loader(g);
        open_loader(g, (uint64_t)((PRESS + 1600) * 1e6), false, false);
        done = PRESS + 1600;
      }

      if (g->o.results) {
        for (double at = done; at < PRESS + 1600; at += 1000.0 / 60) {
          menu_draw(g->menu, at, g->preview + at);
          canvas_clear(g->canvas);
        }

        shot_results(g, PRESS + 1600);
        done = PRESS + 1600;
      }
    }

    if (g->o.player) {
      cirface_event open = {.kind = CIRFACE_EVENT_KEY_DOWN,
                            .key = CIRFACE_KEY_F6};

      menu_event(g->menu, &open, PRESS + 300);
      done = PRESS + 300;
    }

    if (g->o.settings) {
      g->panel = settings_new(g->canvas, &g->library, &g->storage);
      menu_set_overlay(g->menu, shot_overlay, g);
      settings_show(g->panel, true, PRESS + 300);

      for (const char *c = g->o.search; c && *c; c++) {
        cirface_event typed = {.kind = CIRFACE_EVENT_KEY_DOWN, .text = {*c}};
        settings_place at = settings_at(g, PRESS + 300);

        settings_event(g->panel, &typed, &at, PRESS + 300);
      }

      done = PRESS + 300;
    }

    if (g->o.login) {
      shot_login(g, PRESS + 300);

      for (const char *c = g->o.typed; c && *c; c++) {
        cirface_event typed = {.kind = CIRFACE_EVENT_KEY_DOWN, .text = {*c}};
        login_place at = login_at(g, PRESS + 300);

        login_event(g->login, &typed, &at, PRESS + 300);
      }

      done = PRESS + 300;
    }

    if (g->o.registering) {
      shot_register(g, PRESS + 300);

      for (const char *c = g->o.typed; c && *c; c++) {
        cirface_event typed = {.kind = CIRFACE_EVENT_KEY_DOWN, .text = {*c}};
        creation_place at = creation_at(g);

        creation_event(g->creation, &typed, &at, PRESS + 300);
      }

      done = PRESS + 300;
    }

    // a click is a move there, then a press and a release, once the song
    // select is in when it is opened, or the settings of the loader. the
    // pointer alone is there as the loader comes.
    double click_at = g->o.results       ? PRESS + 4600
                      : g->o.loader      ? PRESS + 2800
                      : g->o.select      ? PRESS + 2000
                      : g->o.settings    ? PRESS + 1200
                      : g->o.login       ? PRESS + 1200
                      : g->o.registering ? PRESS + 1200
                                         : PRESS + 400;
    double point_at =
      g->o.loader && !g->o.click_set ? PRESS + 1600 : click_at + 100;

    if (g->o.click_set) {
      cirface_event click = {.kind = CIRFACE_EVENT_POINTER,
                             .x = g->o.click_x,
                             .y = g->o.click_y,
                             .button = g->o.click_right ? 1 : 0};

      for (double at = fmax(click_at - 500, done); at <= click_at;
           at += 1000.0 / 60) {
        tell_player(g, g->preview + at, true);
        menu_draw(g->menu, at, g->preview + at);
        canvas_clear(g->canvas);
      }

      shot_event(g, &click, click_at);
      click.kind = CIRFACE_EVENT_BUTTON_DOWN;
      shot_event(g, &click, click_at);
      done = click_at;

      if (!g->o.click_held) {
        click.kind = CIRFACE_EVENT_BUTTON_UP;
        shot_event(g, &click, click_at + 50);
        done = click_at + 50;
      }

      select_request asked;

      while (g->select && select_asked(g->select, &asked)) {
        if (asked.ask == SELECT_SCORE) {
          show_score(g, asked.map, asked.play, asked.score, done);
        }
      }

      results_request left;

      while (g->results && results_asked(g->results, &left)) {
        if (left.ask == RESULTS_BACK) {
          leave_results(g, done);
        }
      }
    }

    if (g->o.pointer_set) {
      cirface_event move = {.kind = CIRFACE_EVENT_POINTER,
                            .time = PRESS,
                            .x = g->o.pointer_x,
                            .y = g->o.pointer_y};

      shot_event(g, &move, point_at);
      done = fmax(done, point_at);
    }

    // the frames of the half second before are drawn too, for what builds
    // up over them: the bars around the logo.
    double last = PRESS + g->o.at;

    for (double at = fmax(last - 500, done); at < last; at += 1000.0 / 60) {
      tell_player(g, g->preview + at, true);
      hear(g, (g->preview + at) / 1000);
      menu_draw(g->menu, at, g->preview + at);
      canvas_clear(g->canvas);
    }

    tell_player(g, g->preview + last, true);
    hear(g, (g->preview + last) / 1000);
    menu_draw(g->menu, last, g->preview + last);
  }
  else {
    canvas_load_backdrop(g->canvas, g->image_path[0] ? g->image_path : nullptr);
    g->scene = scene_new(g->canvas);
    g->pause_menu = play_menu_new(g->canvas);
    // its mod select draws the icons of the mods of the hud, and the menu
    // what is behind the play.
    g->select = select_new(g->canvas, &g->library, &g->storage);
    g->menu = menu_new(g->canvas);
    make_loader(g);
    menu_play(g->menu, 0, true);
    dress(g);
    scene_load(g->scene, &g->map, &g->used, &g->played);
    g->watching = true;
    give_board(g);
    scene_resize(g->scene, g->o.width, g->o.height);

    // what moves is where watching would have it: the frames of the five
    // seconds before are drawn too.
    double step = 1000.0 / 60;
    double t = fmax(g->from, g->o.at - 5000);

    watch_to(g, t);

    for (; t < g->o.at; t += step) {
      g->hud.now = t;
      menu_draw_under(g->menu, t, g->lighten && in_break(g, t));
      scene_draw(g->scene, &g->play, t, &g->hud);
      canvas_clear(g->canvas);

      for (double next = t; next < fmin(t + step, g->o.at); next += 4) {
        advance(g, next);
      }
    }

    advance(g, g->o.at);
    shot_play(g);
  }

  bool written = canvas_shot(g->canvas, g->o.shot);

  intro_free(g->intro);
  menu_free(g->menu);
  loader_free(g->loader);
  results_free(g->results);
  free(g->judged);
  select_free(g->select);
  scene_free(g->scene);
  play_menu_free(g->pause_menu);
  skin_free(&g->skin, g->canvas);
  spectrum_free(g->heard);
  free(g->song_file);
  drop_banners(g);
  backgrounds_free(g->backs);
  canvas_image_free(g->canvas, &g->guest);
  canvas_image_free(g->canvas, &g->fallback.image);
  canvas_image_free(g->canvas, &g->cover.image);
  canvas_free(g->canvas);
  gpu_release(device);

  if (!written) {
    fprintf(stderr, "aoku: cannot write %s\n", g->o.shot);
    return 1;
  }

  return 0;
}

// draws frames of the map as fast as they come into a surface nobody sees,
// and says what a frame costs.
static int bench(game *g) {
  void *device = gpu_device();

  if (!device) {
    fputs("aoku: no gpu\n", stderr);
    return 1;
  }

  void *queue = gpu_queue(device);
  void *target = gpu_target(device, g->o.width, g->o.height);
  double span = g->end - g->from;
  double worst = 0;
  double total = 0;
  double first = 0;
  uint32_t counted = 0;
  // from the end of the first frame to the gpu done with the last.
  uint64_t warm = 0;

  g->canvas = canvas_new(device, queue);
  g->scene = scene_new(g->canvas);
  g->pause_menu = play_menu_new(g->canvas);
  g->select = select_new(g->canvas, &g->library, &g->storage);
  g->menu = menu_new(g->canvas);
  make_loader(g);
  menu_play(g->menu, 0, true);
  dress(g);
  canvas_resize(g->canvas, g->o.width, g->o.height);
  scene_load(g->scene, &g->map, &g->used, &g->played);
  g->watching = true;
  give_board(g);
  scene_resize(g->scene, g->o.width, g->o.height);

  for (uint32_t i = 0; i < g->o.bench; i++) {
    double time = g->from + span * i / g->o.bench;
    uint64_t began = ciren_now();

    advance(g, time);

    void *commands = gpu_begin(queue);

    canvas_clear(g->canvas);
    g->hud.now = time;
    menu_draw_under(g->menu, time, g->lighten && in_break(g, time));
    scene_draw(g->scene, &g->play, time, &g->hud);
    canvas_encode(g->canvas, commands, target);
    gpu_commit(commands, i % 64 == 63 || i + 1 == g->o.bench);

    double took = (double)(ciren_now() - began) / 1e6;

    // the frames that wait for the gpu say nothing of the cost of one, nor
    // does the first, which loads the fonts and compiles the shaders.
    if (i && i % 64 != 63 && i + 1 != g->o.bench) {
      worst = took > worst ? took : worst;
      total += took;
      counted++;
    }
    else if (!i) {
      first = took;
      warm = ciren_now();
    }
  }

  double whole = (double)(ciren_now() - warm) / 1e3 / (g->o.bench - 1);

  printf("%u frames at %u by %u: %.1f us a frame on the cpu, %.1f us the "
         "worst, %.1f ms the first, %.0f frames a second of one core, %.1f "
         "us a frame with the gpu\n",
         g->o.bench, g->o.width, g->o.height, total / counted * 1000,
         worst * 1000, first, 1000 / (total / counted), whole);
  menu_free(g->menu);
  loader_free(g->loader);
  select_free(g->select);
  scene_free(g->scene);
  play_menu_free(g->pause_menu);
  skin_free(&g->skin, g->canvas);
  canvas_free(g->canvas);
  gpu_release(target);
  gpu_release(queue);
  gpu_release(device);
  return 0;
}

/* ========================================================================== */
/* the program.                                                               */
/* ========================================================================== */

static void usage(const char *name) {
  fprintf(
    stderr,
    "Aoku, an unofficial osu! client. Not affiliated with ppy.\n\n"
    "usage: %s [map.osu] [options]\n\n"
    "without a beatmap, the main screen goes through those osu!lazer has.\n"
    "the keys, the volumes, the skin and the window are the ones set in\n"
    "osu!lazer, and a play that ends is kept among its scores.\n\n"
    "  --data <folder>  where osu!lazer keeps its data, when not found\n"
    "  --play           start playing at once, without the main screen\n"
    "  --watch          let the perfect player play, at once too\n"
    "  --mute           open no audio device, play on the system clock\n"
    "  --rate <x>       the song x times as fast, as double or half time\n"
    "                   make it, keeping its pitch\n"
    "  --pitch          with --rate, the pitch goes with the speed\n"
    "  --vsync          wait for the display, whatever osu!lazer is set to\n"
    "  --fps <n>        at most n frames a second, the same\n"
    "  --scale <x>      draw x of the pixels of the window each way, up\n"
    "                   to 1. without it, as many as the panel has when\n"
    "                   the display is set to show more\n"
    "  --start <ms>     start at a time of the map\n"
    "  --mods <mods>    play with lazer's mods, as HDDT, or as the json\n"
    "                   lazer keeps them in, settings and all\n"
    "  --size <w>x<h>   the size of a window, or of what follows\n"
    "  --shot <png>     write one frame of the perfect play, no window\n"
    "  --menu           with --shot, the main screen instead\n"
    "  --at <ms>        the time of that frame: of the map, or since the\n"
    "                   logo of the main screen was pressed\n"
    "  --stage          with --menu, open the play buttons too\n"
    "  --player         with --menu, open the player of the song too\n"
    "  --settings       with --menu, open the settings too\n"
    "  --search TEXT    with --menu, open the settings searched for TEXT\n"
    "  --select         with --menu, open the song select from solo\n"
    "  --click <x,y>    with --menu, what is clicked before the frame\n"
    "  --right <x,y>    the same, with the right button\n"
    "  --hold <x,y>     the same, still held at the frame\n"
    "  --pointer <x,y>  with --menu or over the overlays of a play, where\n"
    "                   the pointer is\n"
    "  --quit           with --menu, escape held over the logo alone\n"
    "  --close          with --menu, the window asked to close, again\n"
    "                   for each time it is given\n"
    "  --pause <ms>     with --shot, the play paused that long before\n"
    "  --resume <ms>    the same, continued that long before, the orange\n"
    "                   cursor waiting\n"
    "  --fail <ms>      the same, failed that long before\n"
    "  --intro <name>   with --shot, lazer's startup instead: circles,\n"
    "                   welcome or triangles, --at into the intro, or\n"
    "                   into the loader before it when under 0\n"
    "  --bench <n>      draw n frames unseen and time them\n"
    "  --frames <n>     close after n frames\n\n"
    "without osu!lazer, z and x or the mouse buttons hit, escape leaves.\n",
    name);
}

// mods given as acronyms run together, as HDDT, or as lazer's json. those
// that cannot be on together are not.
static bool read_mods(aoku_mods *m, const char *text) {
  size_t len = strlen(text);

  if (text[0] == '[' || text[0] == '{') {
    return aoku_mods_parse(m, text, len) && aoku_mods_compatible(m->on);
  }

  for (size_t at = 0; at < len;) {
    // acronyms may be apart, as in HD,DT or HD+DT.
    if (!isalnum((unsigned char)text[at])) {
      at++;
      continue;
    }

    // the longest acronym that is one, SV2 among the two letter ones.
    size_t size =
      at + 3 <= len && aoku_mod_of(text + at, 3) != AOKU_MOD_COUNT ? 3 : 2;
    aoku_mod mod =
      at + size <= len ? aoku_mod_of(text + at, size) : AOKU_MOD_COUNT;

    if (mod == AOKU_MOD_COUNT) {
      return false;
    }

    m->on |= AOKU_MOD_BIT(mod);
    at += size;
  }

  return aoku_mods_compatible(m->on);
}

static bool parse(options *o, int argc, char **argv) {
  *o = (options){
    .start = NAN, .pause_for = NAN, .resume_for = NAN, .fail_for = NAN};

  for (int i = 1; i < argc; i++) {
    const char *arg = argv[i];
    const char *value = i + 1 < argc ? argv[i + 1] : nullptr;

    if (!strcmp(arg, "--play")) {
      o->play = true;
    }
    else if (!strcmp(arg, "--watch")) {
      o->watch = true;
    }
    else if (!strcmp(arg, "--menu")) {
      o->menu = true;
    }
    else if (!strcmp(arg, "--stage")) {
      o->stage = true;
    }
    else if (!strcmp(arg, "--player")) {
      o->player = true;
    }
    else if (!strcmp(arg, "--settings")) {
      o->settings = true;
    }
    else if (!strcmp(arg, "--search") && value) {
      o->settings = true;
      o->search = value;
      i++;
    }
    else if (!strcmp(arg, "--login") && value) {
      o->login = value;
      i++;
    }
    else if (!strcmp(arg, "--register") && value) {
      o->registering = value;
      i++;
    }
    else if (!strcmp(arg, "--board") && value) {
      o->board = value;
      i++;
    }
    else if (!strcmp(arg, "--type") && value) {
      o->typed = value;
      i++;
    }
    else if (!strcmp(arg, "--select")) {
      o->stage = true;
      o->select = true;
    }
    else if (!strcmp(arg, "--loader")) {
      o->stage = true;
      o->select = true;
      o->loader = true;
    }
    else if (!strcmp(arg, "--results")) {
      o->stage = true;
      o->select = true;
      o->results = true;
    }
    else if (!strcmp(arg, "--mute")) {
      o->mute = true;
    }
    else if (!strcmp(arg, "--pitch")) {
      o->pitch = true;
    }
    else if (!strcmp(arg, "--quit")) {
      o->quit = true;
    }
    else if (!strcmp(arg, "--close")) {
      o->closes++;
    }
    else if (!strcmp(arg, "--vsync")) {
      o->vsync = true;
      o->paced = true;
    }
    else if (arg[0] != '-') {
      o->map_path = arg;
    }
    else if (!value) {
      return false;
    }
    else if (!strcmp(arg, "--data")) {
      o->data = argv[++i];
    }
    else if (!strcmp(arg, "--scale")) {
      o->scale = (float)atof(argv[++i]);

      if (!(o->scale > 0 && o->scale <= 1)) {
        return false;
      }
    }
    else if (!strcmp(arg, "--fps")) {
      o->max_fps = (uint32_t)atoi(argv[++i]);
      o->paced = true;
    }
    else if (!strcmp(arg, "--start")) {
      o->start = atof(argv[++i]);
    }
    else if (!strcmp(arg, "--rate")) {
      o->rate = atof(argv[++i]);

      if (!(o->rate > 0)) {
        return false;
      }
    }
    else if (!strcmp(arg, "--at")) {
      o->at = atof(argv[++i]);
    }
    else if (!strcmp(arg, "--pause")) {
      o->pause_for = atof(argv[++i]);
    }
    else if (!strcmp(arg, "--resume")) {
      o->resume_for = atof(argv[++i]);
    }
    else if (!strcmp(arg, "--fail")) {
      o->fail_for = atof(argv[++i]);
    }
    else if (!strcmp(arg, "--pointer")) {
      if (sscanf(argv[++i], "%f,%f", &o->pointer_x, &o->pointer_y) != 2) {
        return false;
      }

      o->pointer_set = true;
    }
    else if (!strcmp(arg, "--click") || !strcmp(arg, "--right") ||
             !strcmp(arg, "--hold")) {
      o->click_right = !strcmp(arg, "--right");
      o->click_held = !strcmp(arg, "--hold");

      if (sscanf(argv[++i], "%f,%f", &o->click_x, &o->click_y) != 2) {
        return false;
      }

      o->click_set = true;
    }
    else if (!strcmp(arg, "--shot")) {
      o->shot = argv[++i];
    }
    else if (!strcmp(arg, "--mods")) {
      o->mods = argv[++i];
    }
    else if (!strcmp(arg, "--intro")) {
      o->intro = argv[++i];
    }
    else if (!strcmp(arg, "--bench")) {
      o->bench = (uint32_t)atoi(argv[++i]);
    }
    else if (!strcmp(arg, "--frames")) {
      o->frames = (uint32_t)atoi(argv[++i]);
    }
    else if (!strcmp(arg, "--size")) {
      if (sscanf(argv[++i], "%ux%u", &o->width, &o->height) != 2 || !o->width ||
          !o->height) {
        return false;
      }

      o->sized = true;
    }
    else {
      return false;
    }
  }

  // only the main screen opens without a beatmap.
  return o->map_path || (!o->play && !o->watch && !o->bench &&
                         (!o->shot || o->menu || o->intro));
}

static bool load(game *g) {
  char copy[1024];
  const char *folder;

  if (!read_map(&g->map, g->o.map_path, true)) {
    return false;
  }

  snprintf(copy, sizeof copy, "%s", g->o.map_path);
  folder = dirname(copy);
  join(g->song_path, sizeof g->song_path, folder, g->map.audio);
  join(g->image_path, sizeof g->image_path, folder, g->map.background);
  adopt(g);
  return true;
}

// what a setting of game.ini names, among `names`. `otherwise` when it is
// not set or names none of them.
static uint32_t choice_of(const storage *s, const char *file, const char *key,
                          const char *const *names, uint32_t count,
                          uint32_t otherwise) {
  char value[32];

  if (!storage_setting(s, file, key, value, sizeof value)) {
    return otherwise;
  }

  for (uint32_t i = 0; i < count; i++) {
    if (!strcmp(value, names[i])) {
      return i;
    }
  }

  return otherwise;
}

static uint32_t choice(const storage *s, const char *key,
                       const char *const *names, uint32_t count,
                       uint32_t otherwise) {
  return choice_of(s, "game.ini", key, names, count, otherwise);
}

static bool fopen_ok(const char *path) {
  FILE *f = path[0] ? fopen(path, "rb") : nullptr;

  if (f) {
    fclose(f);
  }

  return f != nullptr;
}

// the beatmap given by its path, when the library has the same file.
static void recognise(game *g) {
  uint8_t *bytes = nullptr;
  size_t len = 0;
  char hash[65];
  FILE *f = fopen(g->o.map_path, "rb");

  if (!f) {
    return;
  }

  for (size_t room = 1 << 16;; room *= 2) {
    uint8_t *grown = realloc(bytes, room);

    if (!grown) {
      break;
    }

    bytes = grown;
    len += fread(bytes + len, 1, room - len, f);

    if (len < room) {
      break;
    }
  }

  fclose(f);
  storage_hash(bytes, len, hash);
  free(bytes);

  for (uint32_t i = 0; i < g->library.nmaps && !g->playing; i++) {
    if (!strcmp(g->library.maps[i].map, hash)) {
      g->playing = &g->library.maps[i];
    }
  }

  // one read out of the store has its song and its image there too, under
  // other names than the ones it gives them.
  if (g->playing && !fopen_ok(g->song_path)) {
    if (!storage_file(&g->storage, g->playing->audio, g->song_path,
                      sizeof g->song_path)) {
      g->song_path[0] = 0;
    }

    if (!storage_file(&g->storage, g->playing->background, g->image_path,
                      sizeof g->image_path)) {
      g->image_path[0] = 0;
    }
  }
}

// how the player set lazer, and what it keeps for them.
// lazer's APIAccess starts with the name and the token its game.ini keeps,
// and signs in at once when there is one.
static void start_account(game *g) {
  size_t room = sizeof(online_token) + 32;
  char name[ACCOUNT_FIELD] = "";
  char *token = calloc(1, room);

  if (!token) {
    return;
  }

  storage_setting(&g->storage, "game.ini", "Username", name, sizeof name);
  storage_setting(&g->storage, "game.ini", "Token", token, room);
  g->account = account_new(&(account_config){
    .username = name, .token = token, .supporter = g->supporter});
  memset_s(token, room, 0, room);
  free(token);

  if (g->account) {
    account_look(g->account, &g->viewed);
    g->was = g->viewed.state;
  }
}

static void configure(game *g) {
  static const char *const HUDS[] = {"Never", "HideDuringGameplay", "Always"};
  static const char *const SCORES[] = {"Standardised", "Classic"};
  static const char *const PACES[] = {"VSync",   "VSyncVRR", "Limit2x",
                                      "Limit4x", "Limit8x",  "Unlimited"};
  static const char *const WINDOWS[] = {"Windowed", "Borderless", "Fullscreen"};
  static const char *const CONFINES[] = {"Never", "DuringGameplay", "Always"};
  static const char *const PRESENCES[] = {"Off", "Limited", "Full"};
  // lazer's UserStatus, which only its login overlay changes.
  static const char *const STATUSES[] = {"Offline", "DoNotDisturb", "Online"};
  static const login_status SEEN[] = {LOGIN_APPEAR_OFFLINE,
                                      LOGIN_DO_NOT_DISTURB, LOGIN_ONLINE};
  static const char *const INTROS[] = {
    [INTRO_CIRCLES] = "Circles",
    [INTRO_WELCOME] = "Welcome",
    [INTRO_TRIANGLES] = "Triangles",
    [INTRO_RANDOM] = "Random",
  };
  const storage *s = &g->storage;
  options *o = &g->o;
  char value[64];
  // a run that draws without being played keeps the window it was given.
  bool played = !o->shot && !o->bench && !o->frames;

  // lazer keeps both until told otherwise.
  g->save_name = true;
  g->save_login = true;

  g->master = 1;
  g->hold_volume = 1;
  g->music = SONG_GAIN;
  g->effects = SOUND_GAIN;
  g->hits = 0.6f;
  g->away = 1;
  g->confine = 1;
  g->minimises = true;
  g->focused = true;
  g->positional = 0.2f;
  g->menu_music = true;
  g->menu_voice = true;
  g->intro_kind = INTRO_TRIANGLES;
  tween_set(&g->share[0], 1);
  g->share[1].start = INFINITY;
  g->mouse_plays = true;
  g->beatmap_sounds = true;
  g->beatmap_skins = true;
  g->lighten = true;
  g->set_at = INFINITY;
  g->left_at = NAN;
  // lazer's own, for a folder that has none.
  g->values[LOADER_DIM] = 0.7;
  g->values[LOADER_STORYBOARD] = 1;
  g->values[LOADER_SKINS] = 1;
  g->values[LOADER_COLOURS] = 1;
  g->values[LOADER_NORMALISATION] = 0.2;
  g->values[LOADER_HITSOUNDS] = 1;
  g->values[LOADER_HITSOUND_VOLUME] = 0.6;
  g->automatic = true;
  g->show_fps = true;
  g->save_at = INFINITY;
  g->shuffle = true;
  g->rich = PRESENCE_FULL;
  g->wanted = -1;
  g->wanted_map = -1;
  g->pending_map = -1;
  g->start_map = -1;
  g->trails = TRAIL_AFTER;
  tempo_plan_constant(&g->plan, 1, 1);
  tempo_plan_constant(&g->fetch_plan, 1, 1);

  // a speed tried without the song select is that of double or half time,
  // which keep their settings in the same places.
  if (o->rate > 0 && o->rate != 1) {
    aoku_mod mod = o->rate > 1 ? AOKU_MOD_DT : AOKU_MOD_HT;

    g->mods.on |= AOKU_MOD_BIT(mod);
    g->mods.values[mod][AOKU_DT_SPEED] = o->rate;
    g->mods.values[mod][AOKU_DT_PITCH] = o->pitch;
  }

  g->choices = (select_settings){
    .stars_max = 10.1, .converts = true, .mods.search_starts_active = true};
  g->settings = (menu_settings){.parallax = true,
                                .parallax_scale = 1,
                                .tips = true,
                                .cursor_size = 1,
                                .player = "Guest",
                                .hold_delay = 200};
  g->looks = (scene_settings){.cursor_size = 1,
                              .normalise = 0.2f,
                              .hud = true,
                              .map_colors = true,
                              .snake_in = true,
                              .snake_out = true,
                              .hit_animations = true,
                              .fade_low = true};
  g->stored = storage_find(&g->storage, o->data);
  g->clock24 = g->stored ? storage_flag(s, "game.ini", "Prefer24HourTime",
                                        settings_clock24())
                         : settings_clock24();

  if (!g->stored && o->data) {
    fprintf(stderr, "aoku: %s is no folder\n", o->data);
  }

  char locale[32] = "";

  if (g->stored) {
    storage_setting(s, "framework.ini", "Locale", locale, sizeof locale);
  }

  online_language(locale);

  if (g->stored) {
    g->master = (float)storage_number(s, "framework.ini", "VolumeUniversal", 1);
    g->music = (float)storage_number(s, "framework.ini", "VolumeMusic", 1);
    g->effects = (float)storage_number(s, "framework.ini", "VolumeEffect", 1);
    g->hits = (float)storage_number(s, "game.ini", "HitsoundVolume", 0.6);
    g->away = (float)storage_number(s, "game.ini", "VolumeInactive", 1);
    g->confine = choice(s, "ConfineMouseMode", CONFINES, countof(CONFINES), 1);
    g->minimises =
      storage_flag(s, "framework.ini", "MinimiseOnFocusLossInFullscreen", true);
    cirface_set_pointer_speed((float)fmin(
      fmax(settings_input_number(s, "Mouse", "Sensitivity", 1), 0.1), 10));
    g->positional =
      (float)storage_number(s, "game.ini", "PositionalHitsoundsLevel", 0.2);
    g->offset = storage_number(s, "game.ini", "AudioOffset", 0);
    g->menu_music = storage_flag(s, "game.ini", "MenuMusic", true);
    g->menu_voice = storage_flag(s, "game.ini", "MenuVoice", true);
    g->intro_kind = (intro_kind)choice(s, "IntroSequence", INTROS,
                                       countof(INTROS), INTRO_TRIANGLES);
    g->mouse_plays = !storage_flag(s, "game.ini", "MouseDisableButtons", false);
    g->wheel_off = storage_flag(s, "game.ini", "MouseDisableWheel", false);
    g->show_fps = storage_flag(s, "game.ini", "ShowFpsDisplay", false);
    g->rich = (presence_mode)choice(s, "DiscordRichPresence", PRESENCES,
                                    countof(PRESENCES), PRESENCE_FULL);
    g->status =
      SEEN[choice(s, "UserOnlineStatus", STATUSES, countof(STATUSES), 2)];
    g->offline = g->status == LOGIN_APPEAR_OFFLINE;
    g->save_name = storage_flag(s, "game.ini", "SaveUsername", true);
    g->save_login = storage_flag(s, "game.ini", "SavePassword", true);
    g->settings.parallax = storage_flag(s, "game.ini", "MenuParallax", true);
    g->settings.parallax_scale =
      (float)storage_number(s, "game.ini", "MenuParallaxScale", 1);
    g->settings.tips = storage_flag(s, "game.ini", "MenuTips", true);
    g->settings.select_blur =
      storage_flag(s, "game.ini", "SongSelectBackgroundBlur", false);
    g->settings.hold_delay =
      (float)storage_number(s, "game.ini", "UIHoldActivationDelay", 200);
    g->settings.cursor_size =
      (float)storage_number(s, "game.ini", "MenuCursorSize", 1);
    g->supporter = storage_flag(s, "game.ini", "WasSupporter", false);
    g->values[LOADER_DIM] = storage_number(s, "game.ini", "DimLevel", 0.7);
    g->values[LOADER_BLUR] = storage_number(s, "game.ini", "BlurLevel", 0);
    g->values[LOADER_STORYBOARD] =
      storage_flag(s, "game.ini", "ShowStoryboard", true);
    g->beatmap_skins = storage_flag(s, "game.ini", "BeatmapSkins", true);
    g->beatmap_sounds = storage_flag(s, "game.ini", "BeatmapHitsounds", true);
    g->values[LOADER_SKINS] = g->beatmap_skins;
    g->values[LOADER_HITSOUNDS] = g->beatmap_sounds;
    g->values[LOADER_NORMALISATION] =
      storage_number(s, "game.ini", "ComboColourNormalisationAmount", 0.2);
    g->looks.normalise = (float)g->values[LOADER_NORMALISATION];
    g->automatic =
      storage_flag(s, "game.ini", "AutomaticallyAdjustBeatmapOffset", true);
    g->lighten = storage_flag(s, "game.ini", "LightenDuringBreaks", true);
    g->looks.cursor_size =
      (float)storage_number(s, "game.ini", "GameplayCursorSize", 1);
    g->looks.cursor_follows =
      storage_flag(s, "game.ini", "AutoCursorSize", false);
    g->looks.map_colors = storage_flag(s, "game.ini", "BeatmapColours", true);
    g->values[LOADER_COLOURS] = g->looks.map_colors;
    g->looks.ui_scale = (float)storage_number(s, "game.ini", "UIScale", 1);
    g->hud.keys = storage_flag(s, "game.ini", "KeyOverlay", false);
    g->looks.hud = choice(s, "HUDVisibilityMode", HUDS, countof(HUDS), 2) != 0;
    g->looks.classic =
      choice(s, "ScoreDisplayMode", SCORES, countof(SCORES), 1) == 1;
    g->looks.leaderboard =
      storage_flag(s, "game.ini", "GameplayLeaderboard", true);
    g->looks.flagless = storage_flag(s, "game.ini", "HideCountryFlags", false);
    g->looks.fade_low =
      storage_flag(s, "game.ini", "FadePlayfieldWhenHealthLow", true);
    g->first_visible =
      storage_flag(s, "game.ini", "IncreaseFirstObjectVisibility", true);
    g->play.first_visible = g->first_visible;

    // how the player left lazer's song select.
    select_settings *c = &g->choices;

    c->sort = storage_setting(s, "game.ini", "SongSelectSortingMode", g->sort,
                              sizeof g->sort)
                ? g->sort
                : nullptr;
    c->group = storage_setting(s, "game.ini", "SongSelectGroupMode", g->group,
                               sizeof g->group)
                 ? g->group
                 : nullptr;
    c->collection = storage_setting(s, "game.ini", "SongSelectCollectionFilter",
                                    g->collection, sizeof g->collection)
                      ? g->collection
                      : nullptr;
    c->random = storage_setting(s, "game.ini", "RandomSelectAlgorithm",
                                g->random, sizeof g->random)
                  ? g->random
                  : nullptr;
    c->tab =
      storage_setting(s, "game.ini", "BeatmapDetailTab", g->tab, sizeof g->tab)
        ? g->tab
        : nullptr;
    c->order = storage_setting(s, "game.ini", "BeatmapLeaderboardSortMode",
                               g->order, sizeof g->order)
                 ? g->order
                 : nullptr;
    c->stars_min = storage_number(s, "game.ini", "DisplayStarsMinimum", 0);
    c->stars_max = storage_number(s, "game.ini", "DisplayStarsMaximum", 10.1);
    c->converts = storage_flag(s, "game.ini", "ShowConvertedBeatmaps", true);
    c->mod_filter =
      storage_flag(s, "game.ini", "BeatmapDetailModsFilter", false);
    c->classic = g->looks.classic;
    c->flagless = g->looks.flagless;
    c->mods.hotkeys = storage_setting(s, "game.ini", "ModSelectHotkeyStyle",
                                      g->hotkeys, sizeof g->hotkeys)
                        ? g->hotkeys
                        : nullptr;
    c->mods.search_starts_active =
      storage_flag(s, "game.ini", "ModSelectTextSearchStartsActive", true);

    if (library_load(&g->library, s)) {
      const char *trail = library_setting_of(&g->library, "ShowCursorTrail");

      g->looks.trail = !trail || !strcmp(trail, "True");

      static const struct {
        const char *name;
        size_t at;
      } OSU[] = {
        {"SnakingInSliders", offsetof(scene_settings, snake_in)},
        {"SnakingOutSliders", offsetof(scene_settings, snake_out)},
        {"HitAnimations", offsetof(scene_settings, hit_animations)},
      };

      for (size_t n = 0; n < countof(OSU); n++) {
        const char *set = library_setting_of(&g->library, OSU[n].name);

        *((bool *)&g->looks + OSU[n].at) = !set || !strcmp(set, "True");
      }
      g->roams = !o->map_path && !o->play && !o->watch && !o->bench &&
                 g->library.nsets > 0;

      if (o->map_path) {
        recognise(g);
      }
    }
    else {
      fputs("aoku: the database of lazer cannot be opened, its beatmaps, its "
            "keys and its skin are left out\n",
            stderr);
    }
  }

  keys_init(&g->keys, g->stored ? &g->library : nullptr);
  g->keys.mouse_plays = g->mouse_plays;
  snprintf(g->saved_user, sizeof g->saved_user, "%s", g->library.user);
  snprintf(g->saved_country, sizeof g->saved_country, "%s", g->library.country);
  g->saved_id = g->library.user_id;
  g->kept_login =
    !g->stored ||
    (storage_setting(s, "game.ini", "Token", value, sizeof value) && value[0]);

  // lazer's account, for a run that has its main screen and its site.
  if (g->stored && !o->shot && !o->bench && !direct(g)) {
    start_account(g);
  }

  // the window: lazer's when the player is to play in it and gave none.
  if (g->stored && played && !o->sized) {
    if (storage_setting(s, "framework.ini", "WindowedSize", value,
                        sizeof value)) {
      sscanf(value, "%ux%u", &o->width, &o->height);
    }

    uint32_t mode =
      choice_of(s, "framework.ini", "WindowMode", WINDOWS, countof(WINDOWS), 0);

    o->fullscreen = mode != 0;
    g->exclusive = mode == 2;
  }

  if (!o->width || !o->height) {
    o->width = 1280;
    o->height = 720;
  }

  // how fast frames come: with the display, or so many times as fast.
  if (g->stored && played && !o->paced) {
    uint32_t pace =
      choice_of(s, "framework.ini", "FrameSync", PACES, countof(PACES), 2);

    frame_pace(pace, &o->vsync, &o->max_fps);
  }
}

int main(int argc, char **argv) {
  static game g;

  gpu_spare_memory(argv);
  aoku_mods_init(&g.mods);
  g.first_visible = true;

  if (!parse(&g.o, argc, argv) || (g.o.mods && !read_mods(&g.mods, g.o.mods))) {
    usage(argv[0]);
    return 2;
  }

  // the keys, the buttons and the mouse are read from the devices, which
  // macos leaves to the player to allow. a run that closes itself is a test
  // and asks nobody.
  if (!g.o.shot && !g.o.bench && !g.o.frames &&
      !cirface_raw_ask("Aoku",
                       "It times a hit when the key moved and moves its "
                       "cursor by what the mouse itself reports. Through "
                       "macOS both come a millisecond or two late.")) {
    return 0;
  }

  if (g.o.map_path && !load(&g)) {
    return 1;
  }

  configure(&g);

  int code;

  if (g.o.shot) {
    code = shot(&g);
  }
  else if (g.o.bench) {
    code = bench(&g);
  }
  else {
    char title[512] = "aoku!";

    if (g.has_map) {
      snprintf(title, sizeof title, "aoku!: %.*s - %.*s [%.*s]",
               (int)g.map.artist.len, g.map.artist.at, (int)g.map.title.len,
               g.map.title.at, (int)g.map.difficulty_name.len,
               g.map.difficulty_name.at);
    }

    cirface_app app = {.ctx = &g, .init = init, .frame = frame, .quit = quit};

    code = CIRFACE_RUN(&app, .title = title, .width = g.o.width,
                       .height = g.o.height, .fullscreen = g.o.fullscreen,
                       .vsync = g.o.vsync, .max_fps = g.o.max_fps,
                       .surface = g.o.scale > 0 ? g.o.scale : CIRFACE_PANEL,
                       .hide_cursor = true, .raw_input = true,
                       // a run that closes itself is a test, it stays behind.
                       .inactive = g.o.frames != 0,
                       // the game says goodbye, or asks first.
                       .keep_open = true);

    if (direct(&g)) {
      report(&g);
    }
  }

  aoku_play_free(&g.play);
  aoku_beatmap_free(&g.played);
  aoku_beatmap_free(&g.map);
  replay_free(&g.replay);
  keys_free(&g.keys);
  free(g.songs);
  library_free(&g.library);
  return code;
}

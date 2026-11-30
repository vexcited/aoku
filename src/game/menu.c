#include "menu.h"

#include "shapes.h"
#include "tween.h"

#include <math.h>
#include <stdcountof.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// sizes are in the units of lazer, which draws a screen 768 of them high,
// or 1024 wide when it is narrower than that.
static constexpr float SCREEN_WIDTH = 1024;
static constexpr float SCREEN_HEIGHT = 768;
static constexpr float TOOLBAR = 40;
// how wide the bar of the volume beside the music is, and while the wheel
// turns on it.
static constexpr float LOUD_NARROW = 3;
static constexpr float LOUD_WIDE = 6;
static constexpr float BAND = 100;
static constexpr float WEDGE = 20;
// the white ring of lazer's logo ends 242.5 from the middle of a picture
// 512 wide, and starts 218 from it.
static constexpr float LOGO_RADIUS = 242.5f;
static constexpr float LOGO_HOLE = 218 / 242.5f;
// what is under the ring and around it is 0.94 of the picture wide.
static constexpr float LOGO_FIELD = 512 * 0.94f / 2;
// the room the logo takes in the row of its buttons, at its full size.
static constexpr float LOGO_ROOM = 512 * 0.74f;
// how far left of the middle it sits there: a button and a quarter of its
// picture, less two wedges.
static constexpr float LOGO_LEFT = 140 + 128 - 2 * WEDGE;
// the largest its name is laid out at, for the atlas to hold it.

// where the song select keeps the logo: its middle 76 left of the right of
// the screen and 36 over its bottom, 0.4 of its size, as lazer has it.
static constexpr float CORNER_RIGHT = 76;
static constexpr float CORNER_BOTTOM = 36;
static constexpr float CORNER_SIZE = 0.4f;
// how long the logo takes to leave, then to come back elsewhere.
static constexpr double LOGO_AWAY = 300;
static constexpr double LOGO_CORNER = 240;
static constexpr double LOGO_BACK = 120;
// how long the screen takes to leave for what was chosen.
static constexpr double LEAVE = 400;
// how long after it was pressed the logo is beside its buttons.
static constexpr double ARRIVE = 200;
// how long before a beat the logo starts to dip for it.
static constexpr double DIP = 60;
// how loud lazer takes a beat to be, from 0.4 to 1. aoku does not hear the
// song and takes every beat for a loud one.
static constexpr float LOUD = 0.9f;
// how long nothing is done before lazer goes back to its logo.
static constexpr double IDLE = 6000;
// lazer's ButtonSystem takes its logo back this long after its buttons go,
// by the alpha of their area, which is never changed.
static constexpr double LOGO_WAIT = 150;
// lazer's MainMenu as it exits: all of it fades over this long, its bottom
// and its thanks quicker.
static constexpr double MENU_FADE = 3000;
static constexpr double BOTTOM_FADE = 500;
// how dark lazer's HoldToExitGameOverlay gets, and how much quieter.
static constexpr float HOLD_DARK = 0.7f;
// the shadow in the picture of lazer's logo, against the radius of its
// ring: how dark it is, how soft, and how far under what casts it.
static constexpr float SHADOW = 0.246f;
static constexpr float SHADOW_SOFT = 8.75f / 485;
static constexpr float SHADOW_DOWN = 10.8f / 485;
// how far its picture goes, in radii of the ring.
static constexpr float SHADOW_REACH = 1.08f;
// the radius of the ring in the picture of lazer's logo.
static constexpr float LOGO_RING = 485;
// its letters are Torus Alternate SemiBold, with the o of Torus that has no
// dot. measured in that picture: an o is 202 pixels high where it covers
// half of one, 43 in the face, the letters are 0.975 as wide as the face
// draws them, 2 pixels of the face closer than it sets them, and the ! 4
// closer to the u.
static constexpr float NAME_TALL = 202.0f / 43;
static constexpr float NAME_WIDE = 0.975f;
static constexpr char NAME[] = "aoku!";
static constexpr bitmap_face NAME_FACES[] = {
  FACE_ALT_SEMIBOLD, FACE_SEMIBOLD, FACE_ALT_SEMIBOLD, FACE_ALT_SEMIBOLD,
  FACE_ALT_SEMIBOLD};
static constexpr float NAME_SPACING[] = {0, -2, -2, -2, -4};

static_assert(countof(NAME_FACES) == countof(NAME) - 1);
static_assert(countof(NAME_SPACING) == countof(NAME) - 1);
// its four letters cover 664 pixels across, with the middle of an o 13.4
// pixels under the middle of the logo. a name of five is made to fit the
// same.
static constexpr float NAME_ROOM = 664;
static constexpr float NAME_DOWN = 13.4f;
// it is written this much larger than the logo at rest shows it, for it to
// grow under the pointer, and kept down to an eighth of that.
static constexpr float NAME_ROOMY = 1.25f;
static constexpr uint32_t NAME_LEVELS = 4;

static constexpr civue_color WHITE = CANVAS_WHITE;
// lazer's blue, the one of the lights of its sides.
static constexpr uint32_t SKY = 0x66ccff;
static constexpr uint32_t PINK = 0xee3399;
static constexpr uint32_t BAND_COLOR = 0x323232;
static constexpr uint32_t BAR = 0x1a1a1a;
static constexpr uint32_t CARMINE = 0xff0542;

// in the order lazer lays them out and draws them: two left of the logo,
// then the ways to play, then what the logo opens.
enum {
  BTN_SETTINGS,
  BTN_BACK,
  BTN_SOLO,
  BTN_MULTI,
  BTN_PLAYLISTS,
  BTN_DAILY,
  BTN_PLAY,
  BTN_EDIT,
  BTN_BROWSE,
  BTN_EXIT,
  BTN_COUNT,
};

static constexpr int32_t BEFORE = 2;

enum {
  OP_NONE,
  OP_SETTINGS,
  OP_BACK,
  OP_PLAY,
  OP_EDIT,
  OP_BROWSE,
  OP_EXIT,
  OP_SOLO,
  OP_MULTI,
  OP_PLAYLISTS,
  OP_DAILY,
};

enum {
  TOOL_SETTINGS,
  TOOL_HOME,
  TOOL_OSU,
  TOOL_TAIKO,
  TOOL_CATCH,
  TOOL_MANIA,
  TOOL_NEWS,
  TOOL_CODE,
  TOOL_BOOK,
  TOOL_PODIUM,
  TOOL_MAPLIST,
  TOOL_CHAT,
  TOOL_SOCIAL,
  TOOL_MUSIC,
  TOOL_USER,
  TOOL_CLOCK,
  TOOL_BELL,
  TOOL_COUNT,
};

// what the pointer is over, a button or one of these.
enum {
  OVER_NONE = -1,
  OVER_LOGO = BTN_COUNT,
};

typedef enum : uint8_t {
  // the logo alone, in the middle.
  STATE_LOGO,
  // the logo beside the settings, play, edit, browse and exit buttons.
  STATE_TOP,
  // the logo beside the ways to play.
  STATE_PLAY,
  // something was chosen and the screen goes.
  STATE_LEAVING,
  // the song select is over it, the logo in its corner.
  STATE_COVERED,
  // lazer's PlayerLoader is over the song select, the logo over it.
  STATE_LOADING,
  // the play it led to is over everything.
  STATE_PLAYING,
  // lazer's results, over the play that ended or the song select.
  STATE_RESULTS,
} state;

// how a button is, as lazer's ButtonState.
enum : uint8_t {
  SHOWN_FOLDED,
  SHOWN_OUT,
  SHOWN_THROWN,
};

typedef struct {
  const char *name;
  uint32_t color;
  canvas_icon_kind icon;
  uint8_t op;
  // the letters that press it.
  const char *keys;
  // the states it is out in, from one to another.
  state from, to;
  // how wide it is, and how far from its middle what it says is: the one
  // next to the logo has a wedge more, under it.
  float width, lean;
  // the MENU_SOUND heard when it is pressed.
  uint32_t sound;
} button_kind;

// a triangle of the logo, from the top of its field. `y` is its apex.
typedef struct {
  float x, y, speed;
} triangle;

typedef struct {
  uint8_t shown;
  // how many times its width it is: 0 folded away, 1 out, 2 thrown wide
  // as it goes, 1.5 under the pointer.
  tween width;
  // what it is drawn with.
  tween alpha;
  // the light a press leaves, and the one of a button held down.
  tween flash, held;
  // its icon under the pointer: how far it is turned in degrees, how far
  // up it is, and how wide and tall it is. it goes up then down, and tall
  // then squat, in two moves.
  tween turn, rise[2], wide, tall[2];
  bool rightward;
} button;

static const button_kind KINDS[BTN_COUNT] = {
  [BTN_SETTINGS] = {"settings", 0x555555, ICON_GEAR, OP_SETTINGS, "os",
                    STATE_TOP, STATE_TOP, 160, -10, MENU_SOUND_BUTTON},
  [BTN_BACK] = {"back", 0x333a5e, ICON_BACK, OP_BACK, "", STATE_PLAY,
                STATE_PLAY, 160, -10, MENU_SOUND_TOP},
  [BTN_SOLO] = {"solo", 0x6644cc, ICON_PLAYER, OP_SOLO, "p", STATE_PLAY,
                STATE_PLAY, 160, 10, MENU_SOUND_DEFAULT},
  [BTN_MULTI] = {"multi", 0x5e3fba, ICON_PEOPLE, OP_MULTI, "m", STATE_PLAY,
                 STATE_PLAY, 140, 0, MENU_SOUND_DEFAULT},
  [BTN_PLAYLISTS] = {"playlists", 0x5e3fba, ICON_TROPHY, OP_PLAYLISTS, "l",
                     STATE_PLAY, STATE_PLAY, 140, 0, MENU_SOUND_DEFAULT},
  [BTN_DAILY] = {"daily challenge", 0x5e3fba, ICON_DAILY, OP_DAILY, "d",
                 STATE_PLAY, STATE_PLAY, 182, 0, MENU_SOUND_DAILY},
  [BTN_PLAY] = {"play", 0x6644cc, ICON_LOGO, OP_PLAY, "pml", STATE_TOP,
                STATE_TOP, 160, 10, MENU_SOUND_SELECT},
  [BTN_EDIT] = {"edit", 0xeeaa00, ICON_PENCIL, OP_EDIT, "e", STATE_TOP,
                STATE_TOP, 140, 0, MENU_SOUND_SELECT},
  [BTN_BROWSE] = {"browse", 0xa5cc00, ICON_MAPLIST, OP_BROWSE, "bd", STATE_TOP,
                  STATE_TOP, 140, 0, MENU_SOUND_DEFAULT},
  [BTN_EXIT] = {"exit", PINK, ICON_X, OP_EXIT, "q", STATE_TOP, STATE_TOP, 140,
                0, MENU_SOUND_BUTTON},
};

static const canvas_icon_kind TOOL_ICONS[TOOL_COUNT] = {
  ICON_GEAR,   ICON_HOME,  ICON_OSU,   ICON_TAIKO,  ICON_CATCH,   ICON_MANIA,
  ICON_NEWS,   ICON_CODE,  ICON_BOOK,  ICON_PODIUM, ICON_MAPLIST, ICON_CHAT,
  ICON_SOCIAL, ICON_MUSIC, ICON_COUNT, ICON_COUNT,  ICON_BELL,
};

// what lazer writes under each while the pointer is on it.
static const char *const TOOL_NAMES[TOOL_COUNT] = {
  "settings",        "home",          "osu!",      "osu!taiko",   "osu!catch",
  "osu!mania",       "news",          "changelog", "wiki",        "ranking",
  "beatmap listing", "chat",          "dashboard", "now playing", nullptr,
  nullptr,           "notifications",
};

static const char *const TOOL_HINTS[TOOL_COUNT] = {
  "change the way osu! behaves",
  "return to the main menu",
  "play some osu!",
  "play some osu!taiko",
  "play some osu!catch",
  "play some osu!mania",
  "get up-to-date on community happenings",
  "track recent dev updates in the osu! ecosystem",
  "knowledge base",
  "find out who's the best right now",
  "browse for new beatmaps",
  "join the real-time discussion",
  "view your friends and other information",
  "manage the currently playing track",
  nullptr,
  nullptr,
  "waiting for 'ya",
};

static time_t now_seconds(void) {
  return time(nullptr);
}

static const char *const TIPS[] = {
  "Press Z or X to hit, and the mouse buttons too.",
  "P plays, Q leaves, and W watches once play is open.",
  "Escape comes back to the logo.",
  "F5 moves on to another song.",
  "Start with --vsync to wait for the display.",
  "A hit is judged when the key went down, not when a frame saw it.",
  "B browses and E edits, as on the keyboard of lazer.",
};

// lazer moves what is behind by a fiftieth of the way to the pointer, and
// grows it by as much for its edges never to show.
static constexpr float PARALLAX = 0.01f;
// milliseconds an image takes to fade in over the one before, as in lazer.
// lazer's backgrounds: the one of the main screen fades out over the next,
// the one of a beatmap comes in under the one before, which goes faster.
static constexpr double SWAP = 800;
static constexpr double SWAP_IN = 500;
static constexpr double SWAP_OUT = 250;
// what is behind a screen comes and goes from this far aside, in units, and
// is as much larger on each side. between screens it takes this long.
static constexpr float ASIDE = 50;
static constexpr double BEHIND = 500;
// lazer dims what is behind its song select by a tenth, and blurs it by this
// many pixels when the player wants it to.
static constexpr float SELECT_LIGHT = 0.9f;
static constexpr float SELECT_SIGMA = 20;
// lazer's PlayerLoader: its logo is this large and takes this long to come
// to the middle. what is behind it is blurred by this many pixels and this
// gray, unless the player looks at how it is in a play.
static constexpr float LOADER_LOGO = 0.15f;
static constexpr double LOADER_MOVE = 300;
static constexpr float LOADER_SIGMA = 15;
static constexpr float LOADER_GRAY = 0.8f;
// lazer's BackgroundScreenBeatmap blurs by this many pixels at the most the
// player sets, and its dim is this much lighter in a break.
static constexpr float USER_BLUR = 25;
static constexpr float BREAK_LIGHTEN = 0.3f;
// what is behind a play follows the pointer by a tenth of what it does.
static constexpr float PLAY_PARALLAX = 0.1f;
// lazer's ResultsScreen blurs what is behind by this many pixels more.
static constexpr float RESULTS_SIGMA = 10;

// where the song is among its beats.
typedef struct {
  // under 0 before the first beat of the map.
  int32_t index;
  // milliseconds since it, and from one to the next.
  double since, length;
  int32_t meter;
  bool kiai;
} beat;

struct menu {
  canvas *c;
  const aoku_beatmap *map;
  menu_settings set;
  // when the beatmap was loaded.
  double named;
  // when the screen was last drawn, and where what is behind was then.
  double drawn;
  aoku_vec2 drift;
  // when the player last did anything, and nothing since for too long.
  double touched;
  bool idle;
  // the song is paused.
  bool paused;

  state state;
  menu_action chosen;
  double opened;
  double left;
  double arrived;
  // when it was first opened, the thanks of lazer are counted from it.
  double thanked;

  aoku_vec2 pointer;
  int32_t over, pressed;
  int32_t tool;
  uint32_t sounds;
  int32_t tool_pressed;

  // 0 the logo in the middle, 1 beside its buttons.
  tween open;
  // the logo: under the pointer, held down, how much of it is there and
  // the light a press leaves on it.
  tween grow, press, alive, flash;
  // how far it is pulled from where it sits, in pixels: by the pointer
  // while `pulling` from `grabbed`, on its way back after.
  bool pulling;
  aoku_vec2 grabbed, pull;
  tween back_x, back_y;
  // the buttons and their band: how much of them there is, and how high
  // the band is.
  tween area, band;
  tween dim, present, shift;
  // how much of the image of the beatmap is over the one before.
  tween swap, gone;
  // what is behind the main screen and the one before it, which fades out.
  canvas_image wall, wall_gone;
  tween wall_fade;
  // how much of what is behind the song select is there, and how far aside
  // it and the one of the main screen are, in units.
  tween behind, behind_x, wall_x;
  button buttons[BTN_COUNT];
  // the beat as it was last drawn, and the one the icons last hopped on.
  beat beat;
  int32_t hopped;

  // the toolbar: 0 away above the screen, 1 down. the shade under it
  // while the pointer is on it, and where the line of the mode chosen is.
  tween bar, shade, line;
  bool on_bar;
  // how loud the bar beside the music says it is, and how wide it is: the
  // wheel on it widens it for a second.
  tween loud, loud_wide;
  float loud_to;
  double narrow_at;
  // lazer's banner grows under the pointer and shrinks under a press. it
  // is there with the buttons only.
  tween banner, banner_alpha;
  bool on_banner, banner_held, banner_shown;
  // the pictures it shows in turn. the one there and the one it took the
  // place of, under 0 for none, when each came and went, when the next
  // comes, and when the one there was last clicked.
  const menu_banner *banners;
  uint32_t nbanners, banner_first;
  int32_t banner_on, banner_off;
  double banner_since, banner_gone, banner_turn, banner_clicked;
  // what a click asked to be opened, and when it is.
  const char *link;
  double link_at;
  // the hover and the light of the toolbar, by the index of its items.
  tween tool_hover[TOOL_COUNT], tool_flash[TOOL_COUNT];
  int32_t ruleset;

  // the pointer: how large it is, how far it is turned in degrees, and
  // where the turn is counted from since a button went down. how much of
  // it is there, and of the light a press puts on it.
  tween point, point_turn, point_alpha, point_light;
  uint8_t turning;
  aoku_vec2 point_from;
  // the song select hides it while its background is shown alone.
  bool unpointed;

  // the tip of the bottom, when it comes and goes.
  double tip_from, tip_until;
  uint32_t tip;
  // what was last pressed but is not here yet.
  double toast_until;
  char toast[96];

  // the triangles of the logo and the bars around it.
  triangle triangles[14];
  float bars[200];
  uint32_t bars_turn;
  // what is heard of the song: its notes and how loud it is.
  float notes[SPECTRUM_NOTES];
  float level;
  bool hears;
  // how loud the last beat of the logo was, how small the song makes the
  // logo, and how bright the last light of the sides is.
  int32_t beaten, lit;
  float adjust, squeeze, lit_by;
  float elapsed;
  // the lights, each of the color it is of.
  canvas_image light_bars, light_sides, light_daily, light_state;
  // the shadow of the ring of the logo and of its name.
  canvas_image logo_shadow;
  // where the logo writes its name, and the name written a little larger
  // than the logo at rest shows it, then each time half as large: how many
  // pixels of the largest stand for one of the face.
  menu_name name;
  canvas_image names[NAME_LEVELS];
  float names_scale;
  // what is drawn under the toolbar, and the play leaving over the loader.
  menu_overlay *overlay, *leaving, *topmost;
  void *overlay_ctx, *leaving_ctx, *topmost_ctx;
  // the song select over the screen: whether it is, and when the logo is
  // in its corner from or until. how far it came there.
  song_select *cover;
  bool covered;
  double cornered;
  tween corner;
  // lazer's PlayerLoader and what it is about. the window is the one used.
  loader *loader;
  const loader_entry *entry;
  bool focused;
  // lazer's results, and whether a play led to them.
  results *results;
  bool after_play;
  // its logo: `logo_move` of the way from `logo_from` to the middle, or to
  // the corner once `unloaded` back to the song select. it follows the
  // facade from `track_at` for `track_for`, and stays at `frozen` from
  // `frozen_at`. how large it is, as lazer scales it, and how much of it
  // is there.
  bool unloaded;
  aoku_vec2 logo_from, frozen;
  double track_at, track_for, frozen_at;
  tween logo_move, logo_size, logo_alpha;
  // what is behind as lazer's BackgroundScreenBeatmap has it: the light its
  // dim keeps, the gray of the screen over it, and its blur in pixels. how
  // much of the way to the pointer it goes, and the play is in a break.
  tween keep, gray, sigma, follow;
  bool lighten;
  // lazer's "now playing": how dark the screen is under it, the light of
  // its button of the toolbar, and a press beside it that closes it.
  player *player;
  tween dimmed, playing;
  // lazer's LoginOverlay, which the game shows: it was asked for, it is
  // there, and how lit its button is.
  bool login_asked, logged;
  // an overlay of lazer that takes the whole screen is over it.
  bool blocked;
  tween logging;
  // the spinner over the picture of who plays, and what is wrong over it.
  tween user_busy, user_wrong;
  bool user_key;
  bool closing;
  // lazer's settings were asked for, and the light of their button.
  bool configure;
  tween configuring;
  uint32_t bars_color, sides_color;
  // the picture behind the daily challenge: how large it is and where,
  // from one place to the next since `cover_at`.
  float cover_from[3], cover_to[3];
  double cover_at;
  float tri_velocity;
  uint32_t tri_seed;
  int32_t tri_beat;
  double bars_drawn, bars_heard, tri_drawn;
  // what an intro hands over: how much of the logo is there, of its colors
  // and triangles, of its ripple, and of the light of what is behind. what
  // is drawn beneath the logo meanwhile.
  tween shown, colour, ripple, dawn;
  menu_beneath *beneath;
  void *beneath_ctx;
  // lazer's farewell: how long it lasts, when it began, NAN before, and
  // how far the logo turned away in degrees. when the logo heads for the
  // middle once more, and how much of the screen is left as it fades.
  double farewell, farewell_at;
  tween spin;
  double settle_at;
  float remains;
  // lazer's HoldToExitGameOverlay: how far the back key was held, whether
  // it is held, and whether that asked to exit already.
  tween hold;
  bool holding, fired;
  // lazer's ConfirmExitDialog. a click or a hold made the player sure, or
  // they answered it. what it answers happens at `now`.
  dialog *dialog;
  bool sure, answered;
  double now;
};

/* ========================================================================== */
/* the beat. counted from the point of the map that set the tempo, as         */
/* lazer's BeatSyncedContainer counts it.                                     */
/* ========================================================================== */

static beat beat_at(const aoku_beatmap *b, double time) {
  double origin = 0;
  beat out = {.length = 1000, .meter = 4};

  if (b && b->ntimings) {
    const aoku_timing *t = aoku_timing_at(b, time);
    uint32_t i = t == &b->lead ? 0 : (uint32_t)(t - b->timings);

    // back to the point that set the tempo, or on to the first that does
    // when the time is before it.
    while (i > 0 && !b->timings[i].uninherited) {
      i--;
    }

    while (i + 1 < b->ntimings && !b->timings[i].uninherited) {
      i++;
    }

    origin = b->timings[i].time;
    out.kiai = t != &b->lead && t->kiai;
    out.meter = b->timings[i].meter ? (int32_t)b->timings[i].meter : 4;

    if (isfinite(b->timings[i].beat_length) && b->timings[i].beat_length > 0) {
      out.length = b->timings[i].beat_length;
    }
  }

  // beats too short to follow are taken two, four or more at a time.
  while (out.length < 50) {
    out.length *= 2;
  }

  double beats = floor((time - origin) / out.length);

  out.index = (int32_t)fmax(fmin(beats, INT32_MAX), INT32_MIN);
  out.since = time - origin - beats * out.length;
  return out;
}

static bool downbeat(const beat *b) {
  return b->index >= 0 && b->index % b->meter == 0;
}

/* ========================================================================== */
/* where things are.                                                          */
/* ========================================================================== */

typedef struct {
  // pixels to a unit of the toolbar, and to one of the screen under it:
  // lazer fits its screens in what the toolbar leaves.
  float bar, unit;
  // where the toolbar ends.
  float top;
  // the middle of the screen under it.
  aoku_vec2 middle;
  // how wide the bar beside the music is, in units of the toolbar.
  float loud_wide;
  // pixels to a unit of the buttons, a hundredth more, and where the logo
  // sits among them.
  float row;
  aoku_vec2 hub;
  aoku_vec2 logo;
  float radius, logo_alpha;
  // the backgrounds of the buttons at half their height, empty for one
  // that is not there.
  civue_rect buttons[BTN_COUNT];
} layout;

// the beatmap there is can be played: the songs of lazer's intros have
// nothing to play, the song select chooses another.
static bool playable(const menu *m) {
  return m->map && m->map->nobjects > 0;
}

static bool enabled(const menu *m, int32_t button) {
  switch (KINDS[button].op) {
    case OP_PLAY:
    case OP_SOLO:
      return m->map != nullptr && (m->cover || playable(m));

    default:
      return true;
  }
}

// how far the logo is pulled from where it sits.
static aoku_vec2 pulled(const menu *m, double time) {
  if (m->pulling) {
    return m->pull;
  }

  return (aoku_vec2){tween_at(&m->back_x, time), tween_at(&m->back_y, time)};
}

// the logo is in the corner of the song select: from a moment after it
// came, until a moment after it went.
static bool in_corner(const menu *m, double time) {
  return m->covered ? time >= m->cornered : time < m->cornered;
}

static aoku_vec2 between(aoku_vec2 a, aoku_vec2 b, float k) {
  return (aoku_vec2){lerp(a.x, b.x, k), lerp(a.y, b.y, k)};
}

// where the logo of the loader is, in pixels: on its way to the middle,
// then following the facade, as lazer's LogoTrackingContainer, until it
// stops. back to the song select, on its way to the corner.
static aoku_vec2 loaded_logo(const menu *m, aoku_vec2 middle, float unit,
                             double time) {
  float moved = tween_at(&m->logo_move, time);

  if (m->state == STATE_COVERED) {
    float down = m->cover ? select_footer_down(m->cover, time) : 0;
    aoku_vec2 corner = {(float)m->c->width - CORNER_RIGHT * unit,
                        (float)m->c->height - (CORNER_BOTTOM - down) * unit};

    return between(m->logo_from, corner, moved);
  }

  if (time >= m->frozen_at) {
    return m->frozen;
  }

  if (time < m->track_at || !m->loader) {
    return between(m->logo_from, middle, moved);
  }

  aoku_vec2 from =
    between(m->logo_from, middle, tween_at(&m->logo_move, m->track_at));
  float along =
    m->track_for > 0
      ? eased(EASE_IN_OUT_EXPO,
              clampf((float)((time - m->track_at) / m->track_for), 0, 1))
      : 1;

  return between(from, loader_facade(m->loader), along);
}

static layout lay(const menu *m, double time) {
  float w = (float)m->c->width;
  float h = (float)m->c->height;
  float amount = m->set.parallax ? PARALLAX * m->set.parallax_scale : 0;
  layout l = {};

  l.bar = fminf(w / SCREEN_WIDTH, h / SCREEN_HEIGHT);
  l.top = TOOLBAR * l.bar * tween_at(&m->bar, time);
  l.loud_wide = tween_at(&m->loud_wide, time);
  l.unit = fminf(w / SCREEN_WIDTH, (h - l.top) / SCREEN_HEIGHT);
  l.middle = (aoku_vec2){w / 2, (h + l.top) / 2};
  l.row = l.unit * (1 + fabsf(amount));
  l.hub = (aoku_vec2){l.middle.x + m->drift.x + tween_at(&m->shift, time) -
                        LOGO_LEFT * l.row,
                      l.middle.y + m->drift.y};

  float open = tween_at(&m->open, time);
  float size =
    lerp(1, 0.5f, open) * tween_at(&m->grow, time) * tween_at(&m->press, time);
  aoku_vec2 pull = pulled(m, time);

  l.logo.x = lerp(l.middle.x, l.hub.x, open) + pull.x;
  l.logo.y = lerp(l.middle.y, l.hub.y, open) + pull.y;
  l.radius =
    LOGO_RADIUS * l.unit * size * (0.2f + 0.8f * tween_at(&m->alive, time));
  l.logo_alpha = tween_at(&m->alive, time);

  if (m->state >= STATE_LOADING || (m->unloaded && m->covered)) {
    aoku_vec2 at = loaded_logo(m, l.middle, l.unit, time);

    l.logo = (aoku_vec2){at.x + pull.x, at.y + pull.y};
    l.radius = LOGO_RADIUS * l.unit * tween_at(&m->logo_size, time) *
               tween_at(&m->grow, time) * tween_at(&m->press, time);
    l.logo_alpha = tween_at(&m->logo_alpha, time);

    if (m->state == STATE_COVERED) {
      l.logo_alpha *= select_logo_alpha(m->cover, time);
    }
  }
  else if (in_corner(m, time)) {
    float came = tween_at(&m->corner, time);

    // lazer's footer carries the facade the logo follows.
    float down = m->cover ? select_footer_down(m->cover, time) : 0;

    l.logo = (aoku_vec2){w - CORNER_RIGHT * l.unit + pull.x,
                         h - (CORNER_BOTTOM - down) * l.unit + pull.y};
    l.radius = LOGO_RADIUS * l.unit * lerp(0.2f, CORNER_SIZE, came) *
               tween_at(&m->grow, time) * tween_at(&m->press, time);
    l.logo_alpha = came * select_logo_alpha(m->cover, time);
  }

  // lazer's flow: the buttons side by side from the room the logo takes,
  // as wide as they are right now. a button gone leaves no room.
  float half = LOGO_ROOM * size / 2 - WEDGE / 2;
  float x = -half;

  for (int32_t i = BEFORE - 1; i >= 0; i--) {
    const button *b = &m->buttons[i];

    if (b->shown != SHOWN_OUT && tween_at(&b->alpha, time) <= 0) {
      continue;
    }

    float width = fmaxf(KINDS[i].width * tween_at(&b->width, time), 0);

    l.buttons[i] =
      (civue_rect){l.hub.x + (x - width) * l.row, l.hub.y - BAND / 2 * l.row,
                   l.hub.x + x * l.row, l.hub.y + BAND / 2 * l.row};
    x -= width;
  }

  x = half;

  for (int32_t i = BEFORE; i < BTN_COUNT; i++) {
    const button *b = &m->buttons[i];

    if (b->shown != SHOWN_OUT && tween_at(&b->alpha, time) <= 0) {
      continue;
    }

    float width = fmaxf(KINDS[i].width * tween_at(&b->width, time), 0);

    l.buttons[i] =
      (civue_rect){l.hub.x + x * l.row, l.hub.y - BAND / 2 * l.row,
                   l.hub.x + (x + width) * l.row, l.hub.y + BAND / 2 * l.row};
    x += width;
  }

  return l;
}

// where the banner there is, before it grows or shrinks: at the bottom of
// the screen, nowhere without one.
static civue_rect banner_rect(const menu *m, const layout *l) {
  float w = (float)m->c->width;
  float h = (float)m->c->height;

  if (m->banner_on < 0) {
    return (civue_rect){w / 2, h, w / 2, h};
  }

  const menu_banner *b = &m->banners[m->banner_on];
  float half = (float)b->image.width / b->density * l->unit / 2;

  return (civue_rect){w / 2 - half,
                      h - (float)b->image.height / b->density * l->unit,
                      w / 2 + half, h};
}

// what the banner takes of the bottom, in units: nothing once it is gone.
static float banner_room(const menu *m, double time) {
  if (m->banner_on < 0) {
    return 0;
  }

  return (float)m->banners[m->banner_on].image.height /
         m->banners[m->banner_on].density * tween_at(&m->banner_alpha, time);
}

static bool on_banner(const menu *m, const layout *l) {
  civue_rect r = banner_rect(m, l);

  return m->banner_shown && m->state != STATE_LEAVING &&
         !player_shown(m->player) && !m->logged && !m->blocked &&
         m->pointer.y >= l->top && m->pointer.x >= r.x0 &&
         m->pointer.x < r.x1 && m->pointer.y >= r.y0 && m->pointer.y < r.y1;
}

// whether `p` is on the button of `r`, sheared as it is drawn.
static bool on_button(civue_rect r, float lean, aoku_vec2 p) {
  if (p.y < r.y0 || p.y >= r.y1) {
    return false;
  }

  float x = p.x - lean * ((r.y0 + r.y1) / 2 - p.y) / (r.y1 - r.y0);

  return x >= r.x0 && x < r.x1;
}

static int32_t target(const menu *m, double time) {
  // lazer's player keeps the pointer from the screen under it, as its login
  // overlay does.
  if (m->state == STATE_LEAVING || m->state >= STATE_PLAYING ||
      player_shown(m->player) || m->logged || m->blocked) {
    return OVER_NONE;
  }

  layout l = lay(m, time);

  // the toolbar takes the pointer first.
  if (m->pointer.y >= 0 && m->pointer.y < l.top) {
    return OVER_NONE;
  }

  // the logo in the corner is gone while the mod select is there, and
  // osu!framework's takes nothing under a fifth of it.
  bool there = m->state == STATE_LOADING   ? l.logo_alpha > 0.2f
               : m->state == STATE_COVERED ? l.logo_alpha > 0
                                           : true;

  if (hypotf(m->pointer.x - l.logo.x, m->pointer.y - l.logo.y) <= l.radius &&
      there) {
    return OVER_LOGO;
  }

  if (m->state >= STATE_COVERED) {
    return OVER_NONE;
  }

  // lazer draws the first of them last: it is the one on top.
  for (int32_t i = 0; i < BTN_COUNT; i++) {
    const button *b = &m->buttons[i];

    // a button still unfolding is not one to press yet.
    if (b->shown != SHOWN_THROWN && tween_at(&b->width, time) >= 0.8f &&
        on_button(l.buttons[i], WEDGE * l.row, m->pointer)) {
      return i;
    }
  }

  return OVER_NONE;
}

static int32_t tool_at(const menu *m, double time);

// what of the toolbar and of the bottom is under the pointer.
static void feel(menu *m, double time) {
  layout l = lay(m, time);
  int32_t tool = tool_at(m, time);
  bool on_bar = m->pointer.y >= 0 && m->pointer.y < l.top;
  bool banner = on_banner(m, &l);

  if (tool != m->tool) {
    if (m->tool >= 0) {
      tween_to(&m->tool_hover[m->tool], time, 0, 0, 200, EASE_OUT);
    }

    if (tool >= 0) {
      tween_to(&m->tool_hover[tool], time, 1, 0, 300, EASE_OUT_QUINT);
      m->sounds |= MENU_SOUND_TOOL_HOVER;
    }

    m->tool = tool;
  }

  if (on_bar != m->on_bar) {
    m->on_bar = on_bar;
    tween_to(&m->shade, time, on_bar ? 1 : 0, 0, on_bar ? 2500 : 200,
             EASE_OUT_QUINT);
  }

  if (banner != m->on_banner) {
    m->on_banner = banner;

    if (!m->banner_held) {
      tween_to(&m->banner, time, banner ? 1.05f : 1, 0, banner ? 2000 : 500,
               EASE_OUT_QUINT);
    }
  }
}

// what is under the pointer grows, what no longer is goes back. the icon
// of a button leans until the next beat, then hops on every one.
// what was under the pointer no longer is.
static void unhover(menu *m, double time) {
  // lazer's logo grows only where it does something.
  bool acts = m->state != STATE_LOADING;

  if (m->over == OVER_LOGO) {
    if (acts) {
      tween_to(&m->grow, time, 1, 0, 500, EASE_OUT_ELASTIC);
    }
  }
  else if (m->over >= 0) {
    button *b = &m->buttons[m->over];

    tween_to(&b->turn, time, 0, 0, 500, EASE_OUT);
    chain_end(b->rise, time, 0, 500, EASE_OUT);
    tween_to(&b->wide, time, 1, 0, 200, EASE_OUT);
    chain_end(b->tall, time, 1, 200, EASE_OUT);

    if (b->shown == SHOWN_OUT) {
      tween_to(&b->width, time, 1, 0, 500, EASE_OUT_ELASTIC);
    }
  }
}

static void hover(menu *m, double time) {
  int32_t over = target(m, time);

  if (over == m->over) {
    return;
  }

  bool acts = m->state != STATE_LOADING;

  unhover(m, time);

  if (over == OVER_LOGO) {
    if (acts) {
      tween_to(&m->grow, time, 1.1f, 0, 500, EASE_OUT_ELASTIC);
    }
  }
  else if (over >= 0 && enabled(m, over) &&
           m->buttons[over].shown == SHOWN_OUT) {
    button *b = &m->buttons[over];
    double until = fmax(m->beat.length - m->beat.since, 1);

    tween_to(&b->turn, time, b->rightward ? -8 : 8, 0, until, EASE_IN_OUT_SINE);
    chain_end(b->rise, time, chain_at(b->rise, time), 1, EASE_NONE);
    tween_to(&b->wide, time, 1.2f, 0, until, EASE_OUT);
    chain_end(b->tall, time, 1.2f * 0.9f, until, EASE_OUT);
    tween_to(&b->width, time, 1.5f, 0, 500, EASE_OUT_ELASTIC);
    m->sounds |= MENU_SOUND_HOVER;
  }

  m->over = over;
}

// the icon of the button under the pointer hops on a beat: up and wide in
// the first half, down and squat in the second, leaning to a side then
// the other.
static void hop(menu *m, double time) {
  if (m->over < 0 || m->over >= BTN_COUNT || !enabled(m, m->over)) {
    return;
  }

  button *b = &m->buttons[m->over];
  double half = m->beat.length / 2;

  tween_to(&b->turn, time, b->rightward ? 8 : -8, 0, half * 2,
           EASE_IN_OUT_SINE);
  chain_to(b->rise, time, -10, 0, half, EASE_OUT, EASE_IN);
  tween_to(&b->wide, time, 1.2f, 0, half, EASE_OUT);
  chain_to(b->tall, time, 1.2f, 1.2f * 0.9f, half, EASE_OUT, EASE_IN);
  b->rightward = !b->rightward;
}

/* ========================================================================== */
/* what the player does.                                                      */
/* ========================================================================== */

typedef struct {
  civue_rect at[TOOL_COUNT];
  char clock[32];
} tools;

static void tool_click(menu *m, int32_t tool, double time);

static void toast(menu *m, double time, const char *text) {
  snprintf(m->toast, sizeof m->toast, "%s", text);
  m->toast_until = time + 2400;
}

// a button goes the way lazer's goes to a ButtonState, unless it is there.
static void show(menu *m, int32_t i, uint8_t shown, bool leaving, double time,
                 double delay) {
  button *b = &m->buttons[i];

  if (b->shown == shown) {
    return;
  }

  b->shown = shown;

  switch (shown) {
    case SHOWN_OUT:
      tween_to(&b->width, time, 1, delay, 500, EASE_OUT_EXPO);
      tween_to(&b->alpha, time, 1, delay, 500.0 / 6, EASE_NONE);
      break;

    case SHOWN_THROWN:
      tween_to(&b->width, time, 2, delay, 200, EASE_OUT_EXPO);
      tween_to(&b->alpha, time, 0, delay, 150, EASE_NONE);
      break;

    default:
      tween_to(&b->width, time, 0, delay, leaving ? 400 : 500,
               leaving ? EASE_IN_SINE : EASE_OUT_EXPO);
      tween_to(&b->alpha, time, 0, delay, leaving ? 800 : 500, EASE_NONE);
      break;
  }
}

static void abort_hold(menu *m, double time);

// lazer's ButtonSystem going to a state: every button is out in the states
// it is for, folded before them and thrown wide after.
static void turn_to(menu *m, state next, double time) {
  // lazer waits this long for the logo when it was alone.
  double delay = m->state == STATE_LOGO ? 150 : 0;
  bool out = next == STATE_TOP || next == STATE_PLAY;

  // and ends what was moving before it moves anything again.
  for (uint32_t i = 0; i < BTN_COUNT; i++) {
    tween_set(&m->buttons[i].width, m->buttons[i].width.to);
    tween_set(&m->buttons[i].alpha, m->buttons[i].alpha.to);
  }

  tween_set(&m->area, m->area.to);
  tween_set(&m->band, m->band.to);
  m->state = next;

  bool exiting = m->chosen == MENU_EXIT;

  if (next == STATE_LEAVING && !exiting) {
    abort_hold(m, time);
  }

  // lazer's banner is there with the buttons, and stays as a play opens.
  bool banner = next != STATE_LOGO && !(next == STATE_LEAVING && exiting);

  if (banner != m->banner_shown) {
    m->banner_shown = banner;

    if (banner) {
      tween_set(&m->banner_alpha, 0);
    }

    tween_to(&m->banner_alpha, time, banner ? 1 : 0, 0, 500, EASE_OUT_QUINT);
  }

  for (int32_t i = 0; i < BTN_COUNT; i++) {
    uint8_t shown = !out || next < KINDS[i].from ? SHOWN_FOLDED
                    : next > KINDS[i].to         ? SHOWN_THROWN
                                                 : SHOWN_OUT;

    show(m, i, shown, next == STATE_LEAVING && !exiting, time, delay);
  }

  tween_to(&m->area, time, out ? 1 : 0, delay, 300, EASE_NONE);

  if (out) {
    tween_to(&m->band, time, 1, delay, 400, EASE_OUT_QUINT);
  }
  else {
    tween_to(&m->band, time, 0, delay, 300, EASE_IN_SINE);
  }
}

static void to_buttons(menu *m, double time) {
  // the logo throws a ring as it lands, unless it was nearly there.
  bool lands = lerp(1, 0.5f, tween_at(&m->open, time)) > 0.6f;

  turn_to(m, STATE_TOP, time);
  m->arrived = lands ? time + ARRIVE : -INFINITY;
  m->sounds |= MENU_SOUND_LOGO;
  tween_to(&m->open, time, 1, 0, ARRIVE, EASE_IN);
  tween_to(&m->bar, time, 1, ARRIVE, 500, EASE_OUT_QUINT);
  tween_to(&m->dim, time, 1, 0, 500, EASE_OUT_SINE);
}

// `quiet` when nobody asked for it: lazer goes back by itself too.
static void to_logo(menu *m, double time, bool quiet) {
  // lazer's swoosh is for the buttons the logo opened only.
  m->sounds |= (quiet ? 0 : MENU_SOUND_BACK) |
               (m->state == STATE_TOP ? MENU_SOUND_SWOOSH : 0);
  turn_to(m, STATE_LOGO, time);
  tween_to(&m->open, time, 0, LOGO_WAIT, 800, EASE_OUT_EXPO);
  tween_to(&m->bar, time, 0, LOGO_WAIT, 500, EASE_OUT_QUINT);
  tween_to(&m->dim, time, 0, 0, 500, EASE_OUT_SINE);
}

static void show_player(menu *m, bool open, double time);

// lazer's IntroScreen coming back as the player leaves: what is behind goes
// black and the logo comes to the middle without its colors as everything
// fades.
static void farewell(menu *m, double time) {
  bool seen = lay(m, time).logo_alpha * tween_at(&m->shown, time) > 0.2f;

  // lazer's buttons swoosh as they go, and no longer take the pointer. the
  // logo keeps it, see lose_logo.
  m->sounds |= m->state == STATE_TOP ? MENU_SOUND_SWOOSH : 0;

  if (m->over >= 0 && m->over < BTN_COUNT) {
    unhover(m, time);
    m->over = OVER_NONE;
  }

  m->chosen = MENU_EXIT;
  turn_to(m, STATE_LEAVING, time);
  show_player(m, false, time);
  m->left = time;
  m->farewell_at = time;
  // the intro takes the logo to the middle, then its buttons do again.
  m->settle_at = time + LOGO_WAIT;
  tween_to(&m->bar, time, 0, LOGO_WAIT, 500, EASE_OUT_QUINT);
  tween_to(&m->dim, time, 0, 0, 500, EASE_OUT_SINE);
  tween_to(&m->dawn, time, 0, 0, 100, EASE_NONE);
  tween_to(&m->colour, time, 0, 0, 300, EASE_OUT_QUINT);
  tween_to(&m->ripple, time, 0, 0, 300, EASE_OUT_QUINT);

  // the intro then turns the logo away and fades it, after a move of 350 ms
  // when it is in sight. the buttons take the logo over 150 ms in, which
  // aborts that move and, as osu-framework does, the rest of its sequence.
  if (seen) {
    tween_to(&m->open, time, 0, 0, 350, EASE_OUT_QUINT);
    tween_to(&m->press, time, 1, 0, 350, EASE_OUT_QUINT);
    return;
  }

  tween_set(&m->open, 0);
  tween_set(&m->press, 1);
  tween_to(&m->shown, time, 0, 350, 3000, EASE_NONE);
  tween_to(&m->spin, time, 20, 350, 4500, EASE_NONE);
}

static void leave(menu *m, double time, menu_action action) {
  if (action == MENU_EXIT && m->farewell > 0) {
    farewell(m, time);
    return;
  }

  m->chosen = action;
  turn_to(m, STATE_LEAVING, time);
  show_player(m, false, time);
  m->left = time;
  tween_to(&m->alive, time, 0, 0, 300, EASE_IN_SINE);
  tween_to(&m->present, time, 0, 0, LEAVE, EASE_IN_SINE);
  tween_to(&m->shift, time, -800 * m->c->height / SCREEN_HEIGHT, 0, LEAVE,
           EASE_IN_SINE);
}

static void hide_banner(menu *m, double time) {
  if (m->banner_shown) {
    m->banner_shown = false;
    tween_to(&m->banner_alpha, time, 0, 0, 500, EASE_OUT_QUINT);
  }
}

// the song select comes over the screen: the buttons fold, the logo goes,
// and comes back in its corner.
static void cover(menu *m, double time) {
  m->chosen = MENU_NONE;
  turn_to(m, STATE_LEAVING, time);
  m->state = STATE_COVERED;
  m->covered = true;
  m->unloaded = false;
  m->cornered = time + LOGO_AWAY;
  m->over = OVER_NONE;
  hide_banner(m, time);
  tween_to(&m->alive, time, 0, 0, LOGO_AWAY, EASE_IN_SINE);
  tween_set(&m->corner, 0);
  tween_to(&m->corner, time, 1, LOGO_AWAY, LOGO_CORNER, EASE_OUT_QUINT);
  // what is behind the song select comes in from aside, over the one of the
  // main screen, which goes the other way.
  tween_to(&m->behind, time, 1, 0, BEHIND, EASE_IN_OUT_QUART);
  tween_set(&m->behind_x, ASIDE);
  tween_to(&m->behind_x, time, 0, 0, BEHIND, EASE_IN_OUT_QUART);
  tween_to(&m->wall_x, time, -ASIDE, 0, BEHIND, EASE_IN_OUT_QUART);
}

/* ========================================================================== */
/* exiting, as lazer's MainMenu does.                                         */
/* ========================================================================== */

static void answered(void *ctx, uint32_t button);

// its OnExiting: a hold or a click made the player sure, or they answered
// the question. it is asked otherwise, or answered when it was already.
static void exit_menu(menu *m, double time) {
  static const dialog_button BUTTONS[] = {
    {"Let me out!", DIALOG_OK},
    {"Just a little more...", DIALOG_CANCEL},
  };

  if (m->state > STATE_PLAY) {
    return;
  }

  if (m->sure || m->answered) {
    leave(m, time, MENU_EXIT);
    return;
  }

  m->now = time;

  if (dialog_shown(m->dialog)) {
    dialog_press(m->dialog, 0, time);
    return;
  }

  dialog_push(m->dialog,
              &(dialog_spec){.icon = ICON_EXCLAMATION,
                             .header = "Are you sure you want to exit aoku!?",
                             .body = "Last chance to turn back",
                             .buttons = BUTTONS,
                             .nbuttons = countof(BUTTONS),
                             .done = answered,
                             .ctx = m},
              time);
}

// its exit button and its hold: a click, or a hold of some length, is sure.
static void ask_exit(menu *m, double time, bool sure) {
  m->sure = sure;
  exit_menu(m, time);
}

static void answered(void *ctx, uint32_t button) {
  menu *m = ctx;

  if (button == 0) {
    m->answered = true;
    exit_menu(m, m->now);
  }
  else {
    abort_hold(m, m->now);
  }
}

// lazer's HoldToExitGameOverlay Confirm, once the hold reached its end.
static void settle_hold(menu *m, double time) {
  double end = m->hold.start + m->hold.length;

  if (!m->holding || m->fired || time < end) {
    return;
  }

  m->fired = true;
  ask_exit(m, end, m->set.hold_delay > 0);
}

// its BeginConfirm: the back key held over the logo alone darkens and
// quietens everything on its way to exiting.
static void hold_back(menu *m, double time) {
  if (m->holding) {
    return;
  }

  m->holding = true;
  tween_to(&m->hold, time, 1, 0,
           m->set.hold_delay * (1 - tween_at(&m->hold, time)), EASE_OUT);
  settle_hold(m, time);
}

// its AbortConfirm: the hold stays a moment, then goes.
static void abort_hold(menu *m, double time) {
  if (!m->holding) {
    return;
  }

  m->holding = false;
  m->fired = false;
  tween_to(&m->hold, time, 0, 200, 200, EASE_IN_SINE);
}

// lazer's logo, the main screen's no more as it exits, does nothing: it
// only loses the pointer, once off it or nearly gone.
static void lose_logo(menu *m, double time) {
  if (m->over != OVER_LOGO) {
    return;
  }

  layout l = lay(m, time);
  float alpha = l.logo_alpha * tween_at(&m->shown, time);

  if (alpha > 0.2f &&
      hypotf(m->pointer.x - l.logo.x, m->pointer.y - l.logo.y) <= l.radius) {
    return;
  }

  m->over = OVER_NONE;
  tween_to(&m->grow, time, 1, 0, 500, EASE_OUT_ELASTIC);
}

// how much is left at `time` of what fades `length` long as it exits.
static float exiting(const menu *m, double time, double length, ease kind) {
  if (!isfinite(m->farewell_at)) {
    return 1;
  }

  float along = clampf((float)((time - m->farewell_at) / length), 0, 1);

  return 1 - eased(kind, along);
}

// `clicked` when the mouse pressed it, not a key.
static void trigger(menu *m, int32_t button, double time, bool clicked) {
  if (!enabled(m, button)) {
    return;
  }

  tween_set(&m->buttons[button].flash, 0.9f);
  tween_to(&m->buttons[button].flash, time, 0, 0, 800, EASE_OUT_EXPO);
  m->sounds |= KINDS[button].sound;

  switch (KINDS[button].op) {
    case OP_SETTINGS:
      m->configure = true;
      break;

    case OP_EDIT:
      toast(m, time, "the editor is not in aoku yet");
      break;

    case OP_BROWSE:
      toast(m, time, "browsing is not in aoku yet");
      break;

    case OP_MULTI:
    case OP_PLAYLISTS:
    case OP_DAILY:
      toast(m, time, "this needs lazer online, which aoku has not");
      break;

    case OP_BACK:
      turn_to(m, STATE_TOP, time);
      break;

    case OP_PLAY:
      turn_to(m, STATE_PLAY, time);
      break;

    case OP_SOLO:
      if (m->cover) {
        cover(m, time);
      }
      else {
        leave(m, time, MENU_PLAY);
      }

      break;

    case OP_EXIT:
      ask_exit(m, time, clicked);
      break;

    default:
      break;
  }
}

static void click(menu *m, int32_t on, double time, bool clicked) {
  if (on != OVER_LOGO) {
    trigger(m, on, time, clicked);
    return;
  }

  tween_set(&m->flash, 0.4f);
  tween_to(&m->flash, time, 0, 0, 1500, EASE_OUT_EXPO);

  // the logo opens the buttons, then is the first of them. the loader's
  // does nothing.
  if (m->state == STATE_LOADING) {
    return;
  }

  if (m->state == STATE_COVERED) {
    select_logo(m->cover);
  }
  else if (m->state == STATE_LOGO) {
    to_buttons(m, time);
  }
  else if (m->state == STATE_TOP) {
    trigger(m, BTN_PLAY, time, clicked);
  }
  else {
    trigger(m, BTN_SOLO, time, clicked);
  }
}

static void key(menu *m, const cirface_event *e, double time) {
  if (e->repeat ||
      e->mods & (CIRFACE_MOD_CONTROL | CIRFACE_MOD_ALT | CIRFACE_MOD_SUPER)) {
    return;
  }

  if (e->key == CIRFACE_KEY_F6) {
    show_player(m, !player_shown(m->player), time);
    return;
  }

  // lazer's player keeps the keys from the screen under it, and closes
  // with the one that goes back.
  if (player_shown(m->player)) {
    if (e->key == CIRFACE_KEY_ESCAPE) {
      show_player(m, false, time);
    }

    return;
  }

  if (e->key == CIRFACE_KEY_ESCAPE) {
    if (m->state == STATE_PLAY) {
      m->sounds |= MENU_SOUND_TOP;
      turn_to(m, STATE_TOP, time);
    }
    else if (m->state == STATE_TOP) {
      to_logo(m, time, false);
    }
    else {
      hold_back(m, time);
    }

    return;
  }

  // any key opens the buttons from the logo.
  if (m->state == STATE_LOGO) {
    to_buttons(m, time);
    return;
  }

  if (e->key == CIRFACE_KEY_ENTER || e->key == CIRFACE_KEY_PAD_ENTER ||
      e->key == CIRFACE_KEY_SPACE) {
    click(m, OVER_LOGO, time, false);
    return;
  }

  // the keys of the buttons are the letters typed, wherever the layout
  // puts them. only a button that is out hears them.
  if (!e->text[0] || e->text[1]) {
    return;
  }

  for (int32_t i = 0; i < BTN_COUNT; i++) {
    if (m->buttons[i].shown == SHOWN_OUT &&
        strchr(KINDS[i].keys, e->text[0] | 0x20)) {
      trigger(m, i, time, false);
      return;
    }
  }

  // watching the perfect player has no button, lazer has none for it.
  if (m->state == STATE_PLAY && playable(m) && (e->text[0] | 0x20) == 'w') {
    m->sounds |= MENU_SOUND_DEFAULT;
    leave(m, time, MENU_WATCH);
  }
}

// the pointer of lazer turns to where it is dragged from, once far enough.
static void point(menu *m, double time) {
  if (!m->turning) {
    return;
  }

  float unit = fminf((float)m->c->width / SCREEN_WIDTH,
                     (float)m->c->height / SCREEN_HEIGHT);
  float dx = (m->pointer.x - m->point_from.x) / unit;
  float dy = (m->pointer.y - m->point_from.y) / unit;
  float far = hypotf(dx, dy);

  if (m->turning == 1 && far > 80) {
    m->turning = 2;
  }

  if (m->turning == 2 && far > 0) {
    float now = tween_at(&m->point_turn, time);
    float diff = fmodf(atan2f(-dx, dy) * 180 / (float)M_PI + 24.3f - now, 360);

    if (diff < -180) {
      diff += 360;
    }

    if (diff > 180) {
      diff -= 360;
    }

    tween_to(&m->point_turn, time, now + diff, 0, 120, EASE_OUT_QUINT);
  }
}

// lazer's rubber band: the logo follows the pointer less the further it
// is pulled.
static void pull(menu *m, double time) {
  layout l = lay(m, time);
  float unit = l.radius / LOGO_RADIUS;
  float dx = (m->pointer.x - m->grabbed.x) / unit;
  float dy = (m->pointer.y - m->grabbed.y) / unit;
  float far = hypotf(dx, dy);
  float kept = far > 0 ? powf(far, 0.6f) / far : 0;

  m->pulling = true;
  m->pull = (aoku_vec2){dx * kept * unit, dy * kept * unit};
}

static player_place place_of(const menu *m, const layout *l) {
  return (player_place){.unit = l->bar,
                        .right = (float)m->c->width,
                        .top = l->top,
                        .bottom = (float)m->c->height};
}

// the screen is darker under an overlay of the right.
static void dim_under(menu *m, double time) {
  float to = player_shown(m->player) || m->logged || m->blocked ? 1 : 0;

  if (m->dimmed.to != to) {
    tween_to(&m->dimmed, time, to, 0, 500, EASE_OUT_QUINT);
  }
}

// lazer's "now playing" comes and goes: its button of the toolbar is lit
// and the screen under it is darker while it is there.
static void show_player(menu *m, bool open, double time) {
  if (open == player_shown(m->player)) {
    return;
  }

  player_show(m->player, open, time);
  m->sounds |= open ? MENU_SOUND_POP_IN : MENU_SOUND_POP_OUT;
  m->closing = false;
  tween_to(&m->playing, time, open ? 1 : 0, 0, 200, EASE_OUT_QUINT);
  dim_under(m, time);
}

// the player did something: the pointer comes back.
static void wake(menu *m, double time) {
  m->touched = time;

  if (m->idle) {
    m->idle = false;
    tween_to(&m->point_alpha, time, 1, 0, 250, EASE_OUT_QUINT);
    tween_to(&m->point, time, 1, 0, 400, EASE_OUT_QUINT);
  }
}

// lazer's player is over the screen and under the toolbar: while it is
// there it takes what the toolbar does not, and a click beside it closes
// it. true when the event went no further.
static bool over_screen(menu *m, const cirface_event *e, double time) {
  layout l = lay(m, time);
  player_place place = place_of(m, &l);
  bool open = player_shown(m->player);

  switch (e->kind) {
    case CIRFACE_EVENT_POINTER:
      player_event(m->player, e, &place, time);

      if (open) {
        // what was under the pointer no longer is.
        hover(m, time);
      }

      return open;

    case CIRFACE_EVENT_BUTTON_DOWN:
      if (e->button != 0 || !open || tool_at(m, time) >= 0) {
        return false;
      }

      m->closing = !player_event(m->player, e, &place, time);
      return true;

    case CIRFACE_EVENT_BUTTON_UP: {
      bool closing = m->closing;

      // what was held before it opened is let go of under it.
      if (e->button != 0 || m->tool_pressed >= 0 || m->pressed != OVER_NONE ||
          m->banner_held || (!open && !closing)) {
        return false;
      }

      m->closing = false;
      player_event(m->player, e, &place, time);

      if (closing && !player_over(m->player, &place, time) &&
          tool_at(m, time) < 0) {
        show_player(m, false, time);
      }

      return true;
    }

    case CIRFACE_EVENT_SCROLL:
      return open && player_event(m->player, e, &place, time);

    default:
      return false;
  }
}

// lets go of the logo or of the toolbar, a click when the pointer is still
// on what was pressed. false when neither was.
static bool let_go(menu *m, double time) {
  int32_t tool_pressed = m->tool_pressed;
  int32_t pressed = m->pressed;

  if (tool_pressed < 0 && pressed != OVER_LOGO) {
    return false;
  }

  m->tool_pressed = OVER_NONE;
  m->pressed = OVER_NONE;

  if (tool_pressed >= 0) {
    if (tool_pressed == tool_at(m, time)) {
      tool_click(m, tool_pressed, time);
    }

    return true;
  }

  tween_to(&m->press, time, 1, 0, 500, EASE_OUT_ELASTIC);

  if (m->pulling) {
    m->pulling = false;
    tween_set(&m->back_x, m->pull.x);
    tween_set(&m->back_y, m->pull.y);
    tween_to(&m->back_x, time, 0, 0, 800, EASE_OUT_ELASTIC);
    tween_to(&m->back_y, time, 0, 0, 800, EASE_OUT_ELASTIC);
  }

  if (target(m, time) == OVER_LOGO) {
    click(m, OVER_LOGO, time, true);
  }

  return true;
}

// what the toolbar and the logo leave goes to the song select over the
// screen.
static void covered_event(menu *m, const cirface_event *e, double time) {
  switch (e->kind) {
    case CIRFACE_EVENT_POINTER:
      if (m->pressed == OVER_LOGO) {
        pull(m, time);
      }

      hover(m, time);
      break;

    case CIRFACE_EVENT_BUTTON_DOWN:
      if (e->button != 0) {
        break;
      }

      m->tool_pressed = tool_at(m, time);

      if (m->tool_pressed >= 0) {
        return;
      }

      if (target(m, time) == OVER_LOGO) {
        m->pressed = OVER_LOGO;
        m->grabbed = m->pointer;
        tween_to(&m->press, time, 0.9f, 0, 1000, EASE_OUT);
        return;
      }

      break;

    case CIRFACE_EVENT_BUTTON_UP:
      if (e->button == 0 && let_go(m, time)) {
        return;
      }

      break;

    case CIRFACE_EVENT_KEY_DOWN:
      if (e->key == CIRFACE_KEY_F6 && !e->repeat) {
        show_player(m, !player_shown(m->player), time);
        return;
      }

      if (player_shown(m->player)) {
        if (e->key == CIRFACE_KEY_ESCAPE) {
          show_player(m, false, time);
        }

        return;
      }

      if (m->state == STATE_LOADING && e->key == CIRFACE_KEY_ESCAPE) {
        if (!e->repeat) {
          loader_back(m->loader, time);
        }

        return;
      }

      break;

    default:
      break;
  }

  if (m->state == STATE_RESULTS) {
    results_event(m->results, e, time);
  }
  else if (m->state == STATE_LOADING) {
    loader_event(m->loader, e, time);
  }
  else {
    select_event(m->cover, e, time);
  }
}

void menu_touch(menu *m, double time) {
  wake(m, time);
}

menu_wheel menu_scroll(menu *m, const cirface_event *e, double time) {
  layout l = lay(m, time);

  wake(m, time);

  if (m->state == STATE_LEAVING || m->state == STATE_PLAYING) {
    return MENU_WHEEL_VOLUME;
  }

  // the screens are under the toolbar: of it only the music takes the
  // wheel, and widens the bar of the volume for a second.
  if (m->pointer.y < l.top) {
    if (tool_at(m, time) != TOOL_MUSIC) {
      return MENU_WHEEL_TAKEN;
    }

    if (m->loud_wide.to != LOUD_WIDE) {
      tween_to(&m->loud_wide, time, LOUD_WIDE, 0, 500, EASE_OUT_QUINT);
    }

    m->narrow_at = time + 1000;
    return MENU_WHEEL_MASTER;
  }

  if (over_screen(m, e, time)) {
    return MENU_WHEEL_TAKEN;
  }

  // lazer's song select takes it wherever it is, the loader on its
  // settings only.
  if (m->state == STATE_COVERED) {
    select_event(m->cover, e, time);
    return MENU_WHEEL_TAKEN;
  }

  if (m->state == STATE_LOADING) {
    return loader_event(m->loader, e, time) ? MENU_WHEEL_TAKEN
                                            : MENU_WHEEL_VOLUME;
  }

  // the results on their list of scores and their statistics only.
  if (m->state == STATE_RESULTS) {
    return results_event(m->results, e, time) ? MENU_WHEEL_TAKEN
                                              : MENU_WHEEL_VOLUME;
  }

  return MENU_WHEEL_VOLUME;
}

void menu_set_overlay(menu *m, menu_overlay *draw, void *ctx) {
  m->overlay = draw;
  m->overlay_ctx = ctx;
}

void menu_set_topmost(menu *m, menu_overlay *draw, void *ctx) {
  m->topmost = draw;
  m->topmost_ctx = ctx;
}

void menu_set_leaving(menu *m, menu_overlay *draw, void *ctx) {
  m->leaving = draw;
  m->leaving_ctx = ctx;
}

void menu_cursor(menu *m, const cirface_event *e, double time) {
  wake(m, time);

  if (e->kind == CIRFACE_EVENT_POINTER) {
    m->pointer = (aoku_vec2){e->x, e->y};
    point(m, time);
    feel(m, time);
  }

  if (e->button == 0 && e->kind == CIRFACE_EVENT_BUTTON_DOWN) {
    tween_set(&m->point, 1);
    tween_to(&m->point, time, 0.9f, 0, 800, EASE_OUT_QUINT);
    tween_set(&m->point_light, 0);
    tween_to(&m->point_light, time, 1, 0, 800, EASE_OUT_QUINT);
    m->sounds |= MENU_SOUND_TAP;

    if (m->turning != 2) {
      m->turning = 1;
      m->point_from = m->pointer;
    }
  }

  if (e->button == 0 && e->kind == CIRFACE_EVENT_BUTTON_UP) {
    tween_to(&m->point, time, 1, 0, 500, EASE_OUT_ELASTIC);
    tween_set(&m->point_light, 1);
    tween_to(&m->point_light, time, 0, 0, 500, EASE_OUT_QUINT);
    m->sounds |= MENU_SOUND_UNTAP;

    if (m->turning) {
      float turned = tween_at(&m->point_turn, time);

      tween_to(&m->point_turn, time, 0, 0, 400 * (0.5 + fabsf(turned / 960)),
               EASE_OUT_ELASTIC_QUARTER);
      m->turning = 0;
    }
  }
}

void menu_event(menu *m, const cirface_event *e, double time) {
  menu_cursor(m, e, time);

  // the back key let go ends a hold that did not ask to exit yet.
  if (e->kind == CIRFACE_EVENT_KEY_UP && e->key == CIRFACE_KEY_ESCAPE &&
      !m->fired) {
    abort_hold(m, time);
  }

  // the loader keeps where the pointer is for when it comes.
  if (m->loader && m->state != STATE_LOADING &&
      e->kind == CIRFACE_EVENT_POINTER) {
    loader_event(m->loader, e, time);
  }

  // the question to exit is over everything.
  if (dialog_shown(m->dialog)) {
    layout l = lay(m, time);

    m->now = time;
    dialog_event(m->dialog, e, &(dialog_place){.unit = l.unit, .top = l.top},
                 time);
    return;
  }

  if (m->state == STATE_LEAVING || m->state == STATE_PLAYING ||
      over_screen(m, e, time)) {
    return;
  }

  if (m->state == STATE_COVERED || m->state == STATE_LOADING ||
      m->state == STATE_RESULTS) {
    covered_event(m, e, time);
    return;
  }

  switch (e->kind) {
    case CIRFACE_EVENT_POINTER:
      if (m->pressed == OVER_LOGO) {
        pull(m, time);
      }

      hover(m, time);
      break;

    case CIRFACE_EVENT_BUTTON_DOWN:
      if (e->button != 0) {
        break;
      }

      m->tool_pressed = tool_at(m, time);

      if (m->tool_pressed >= 0) {
        break;
      }

      m->pressed = target(m, time);

      if (m->pressed == OVER_NONE) {
        layout l = lay(m, time);

        if (on_banner(m, &l)) {
          m->banner_held = true;
          tween_to(&m->banner, time, 0.95f, 0, 500, EASE_OUT_QUINT);
        }
      }

      if (m->pressed == OVER_LOGO) {
        m->grabbed = m->pointer;
        tween_to(&m->press, time, 0.9f, 0, 1000, EASE_OUT);
      }
      else if (m->pressed >= 0) {
        tween_to(&m->buttons[m->pressed].held, time, 0.1f, 0, 1000,
                 EASE_OUT_QUINT);
      }

      break;

    case CIRFACE_EVENT_BUTTON_UP: {
      if (e->button != 0) {
        break;
      }

      int32_t tool_pressed = m->tool_pressed;
      int32_t pressed = m->pressed;

      m->tool_pressed = OVER_NONE;
      m->pressed = OVER_NONE;

      if (m->banner_held) {
        m->banner_held = false;

        // a click lights it, and opens what it is about a moment after.
        if (m->on_banner && m->banner_on >= 0) {
          m->banner_clicked = time;
          m->link = m->banners[m->banner_on].url;
          m->link_at = time + 250;
        }

        tween_set(&m->banner, 0.95f);
        tween_to(&m->banner, time, m->on_banner ? 1.05f : 1, 0, 500,
                 EASE_OUT_ELASTIC);
      }

      if (tool_pressed >= 0 && tool_pressed == tool_at(m, time)) {
        tool_click(m, tool_pressed, time);
        break;
      }

      if (pressed == OVER_LOGO) {
        tween_to(&m->press, time, 1, 0, 500, EASE_OUT_ELASTIC);

        if (m->pulling) {
          m->pulling = false;
          tween_set(&m->back_x, m->pull.x);
          tween_set(&m->back_y, m->pull.y);
          tween_to(&m->back_x, time, 0, 0, 800, EASE_OUT_ELASTIC);
          tween_to(&m->back_y, time, 0, 0, 800, EASE_OUT_ELASTIC);
        }
      }
      else if (pressed >= 0) {
        tween_to(&m->buttons[pressed].held, time, 0, 0, 1000, EASE_OUT_QUINT);
      }

      // a click is a press and a release over the same thing.
      if (pressed != OVER_NONE && pressed == target(m, time)) {
        click(m, pressed, time, true);
      }

      break;
    }

    case CIRFACE_EVENT_KEY_DOWN:
      key(m, e, time);
      break;

    default:
      break;
  }
}

/* ========================================================================== */
/* the toolbar.                                                               */
/* ========================================================================== */

// what the clock says, as lazer writes it.
static void clock_of(char *out, size_t size) {
  time_t now = now_seconds();
  struct tm local = {};

  localtime_r(&now, &local);
  strftime(out, size, "%I:%M:%S %p", &local);

  if (out[0] == '0') {
    memmove(out, out + 1, strlen(out));
  }
}

static float clock_width(const menu *m, const char *clock, float unit) {
  return canvas_label_fixed(m->c, clock, (aoku_vec2){}, 16 * unit, 400,
                            (civue_color){}, 0, -1.5f * unit);
}

// where its buttons are: lazer flows them from the left, and from the
// right as wide as what they hold.
static tools tools_of(const menu *m, const layout *l) {
  tools t = {};
  float unit = l->bar;
  float y0 = l->top - TOOLBAR * unit;
  float w = (float)m->c->width;
  const char *player = m->set.player ? m->set.player : "Guest";
  float x = 0;

  clock_of(t.clock, sizeof t.clock);

  for (int32_t i = TOOL_SETTINGS; i <= TOOL_MANIA; i++) {
    float width = (i <= TOOL_HOME ? TOOLBAR * 1.4f : TOOLBAR) * unit;

    t.at[i] = (civue_rect){x, y0, x + width, l->top};
    x += width;
  }

  x = w;

  for (int32_t i = TOOL_BELL; i >= TOOL_NEWS; i--) {
    float width = TOOLBAR * unit;

    switch (i) {
      case TOOL_CLOCK:
        width = clock_width(m, t.clock, unit) + 26 * unit;
        break;

      case TOOL_USER:
        width = canvas_measure(m->c, player, 16 * unit, 400) + 83 * unit;
        break;

      case TOOL_MUSIC:
        width = (56 + l->loud_wide) * unit;
        break;

      default:
        break;
    }

    t.at[i] = (civue_rect){x - width, y0, x, l->top};
    x -= width;
  }

  return t;
}

static int32_t tool_at(const menu *m, double time) {
  layout l = lay(m, time);

  if (m->pointer.y < 0 || m->pointer.y >= l.top) {
    return OVER_NONE;
  }

  tools t = tools_of(m, &l);

  for (int32_t i = 0; i < TOOL_COUNT; i++) {
    if (civue_rect_contains(t.at[i],
                            (civue_vec2){m->pointer.x, m->pointer.y})) {
      return i;
    }
  }

  return OVER_NONE;
}

static void tool_click(menu *m, int32_t tool, double time) {
  m->sounds |= MENU_SOUND_TOOL;
  tween_set(&m->tool_flash[tool], 1);
  tween_to(&m->tool_flash[tool], time, 0, 0, 800, EASE_OUT_QUINT);

  switch (tool) {
    case TOOL_SETTINGS:
      m->configure = true;
      break;

    case TOOL_HOME:
      if (m->state != STATE_LOGO && m->state != STATE_RESULTS) {
        to_logo(m, time, false);
      }

      break;

    case TOOL_OSU:
    case TOOL_TAIKO:
    case TOOL_CATCH:
    case TOOL_MANIA:
      m->ruleset = tool - TOOL_OSU;
      tween_to(&m->line, time, (float)m->ruleset, 0, 500,
               EASE_OUT_ELASTIC_QUARTER);
      break;

    case TOOL_MUSIC:
      show_player(m, !player_shown(m->player), time);
      break;

    case TOOL_USER:
      m->login_asked = true;
      break;

    case TOOL_CLOCK:
      break;

    default:
      toast(m, time, TOOL_NAMES[tool]);
      break;
  }
}

/* ========================================================================== */
/* drawing.                                                                   */
/* ========================================================================== */

// lazer's shadow of a text: under it by 0.06 of its size, a fifth as dark.
static void shadow_label(canvas *c, const char *text, aoku_vec2 at, float size,
                         float weight, float alpha, float anchor) {
  canvas_label(c, text, (aoku_vec2){at.x, at.y + size * 0.06f}, size, weight,
               rgb(0x000000, 0.2f * alpha), anchor);
  canvas_label(c, text, at, size, weight, fade(WHITE, alpha), anchor);
}

static void shadow_icon(canvas *c, canvas_icon_kind icon, civue_rect r,
                        float alpha) {
  float under = (float)(r.y1 - r.y0) * 0.06f;

  canvas_icon_in(c, icon, (civue_rect){r.x0, r.y0 + under, r.x1, r.y1 + under},
                 rgb(0x000000, 0.2f * alpha));
  canvas_icon_in(c, icon, r, fade(WHITE, alpha));
}

static void strips_v(civue_draw_list *d, civue_rect r, civue_color from,
                     civue_color to, uint32_t count) {
  float step = (r.y1 - r.y0) / (float)count;

  for (uint32_t i = 0; i < count; i++) {
    float t = (float)i / (float)(count - 1);
    civue_color c = {lerp(from.r, to.r, t), lerp(from.g, to.g, t),
                     lerp(from.b, to.b, t), lerp(from.a, to.a, t)};

    civue_dl_fill(d,
                  (civue_rect){r.x0, roundf(r.y0 + step * i), r.x1,
                               roundf(r.y0 + step * (i + 1))},
                  0, c);
  }
}

// an image covering `r`, cut to its rounded corners.
static void cover_rect(canvas *c, const canvas_image *image, civue_rect r,
                       float alpha) {
  if (!image || !image->texture || alpha <= 0) {
    return;
  }

  float w = (float)image->width;
  float h = (float)image->height;
  float scale = fmaxf((r.x1 - r.x0) / w, (r.y1 - r.y0) / h);
  // the part of the picture seen, around its middle.
  float u = (float)(r.x1 - r.x0) / (w * scale) / 2;
  float v = (float)(r.y1 - r.y0) / (h * scale) / 2;

  civue_dl_image(&c->list, image->texture, r,
                 (float[4]){0.5f - u, 0.5f - v, 0.5f + u, 0.5f + v}, alpha, 0,
                 false);
}

// light along the left and the right of the screen: both on the first beat
// of a bar, one then the other on every beat of a kiai.
// how loud the song is, as loud as most are when it is not heard.
static float level_of(const menu *m) {
  return m->hears ? m->level : m->paused ? 0 : LOUD - 0.4f;
}

// lazer's MenuSideFlashes: a light from each side on a beat, as bright as
// the song is loud.
static void sides(menu *m, const beat *b, const layout *l) {
  // lazer lights them this long before the beat.
  static constexpr double EARLY = 65;
  civue_draw_list *d = &m->c->list;

  if (b->index != m->lit) {
    float over = b->kiai ? (1 - 0.25f * 0.95f) / 0.8f : (1 - 0.25f) / 0.55f;

    m->lit = b->index;
    m->lit_by = clampf(0.1f + (level_of(m) - 0.25f) / over, 0.1f, 1);
  }

  if (b->index < 0 || !m->light_sides.texture) {
    return;
  }

  bool left = b->kiai ? b->index % 2 == 0 : downbeat(b);
  bool right = b->kiai ? b->index % 2 == 1 : downbeat(b);
  float w = (float)m->c->width;
  float h = (float)m->c->height;
  float t = clampf((float)((b->since - EARLY) / b->length), 0, 1);
  float alpha = fminf((float)(b->since / EARLY), 1) * (1 - t * t) * m->lit_by *
                0.6f * m->remains;
  // half of each is off the screen, for its edge never to show.
  float reach = 200 * l->unit;

  if (alpha <= 0) {
    return;
  }

  if (left) {
    civue_dl_image(d, m->light_sides.texture,
                   (civue_rect){-reach, l->top, reach, h}, CANVAS_LIGHT_RIGHT,
                   alpha, 0, false);
  }

  if (right) {
    civue_dl_image(d, m->light_sides.texture,
                   (civue_rect){w - reach, l->top, w + reach, h},
                   CANVAS_LIGHT_LEFT, alpha, 0, false);
  }
}

static uint32_t noise(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7feb352d;
  x ^= x >> 15;
  x *= 0x846ca68b;
  x ^= x >> 16;
  return x;
}

// lazer's LogoVisualisation: a bar for each of 200 notes of the song, five
// times around, every bar going down by itself and the notes going round.
static void bars(menu *m, aoku_vec2 at, float radius, const beat *b,
                 double time, float alpha, float spin) {
  static constexpr double EVERY = 50;
  static constexpr uint32_t ROUNDS = 5;
  static constexpr float LENGTH = 600;
  civue_draw_list *d = &m->c->list;
  float elapsed =
    isfinite(m->bars_drawn) ? clampf((float)(time - m->bars_drawn), 0, 100) : 0;

  m->bars_drawn = time;

  if (time - m->bars_heard >= EVERY) {
    m->bars_heard = time;

    for (uint32_t i = 0; i < countof(m->bars); i++) {
      uint32_t note = (i + m->bars_turn) % countof(m->bars);
      float to = m->hears ? m->notes[note] * (b->kiai ? 1 : 0.5f) : 0;

      m->bars[i] = fmaxf(m->bars[i], to);
    }

    m->bars_turn = (m->bars_turn + 5) % countof(m->bars);
  }

  for (uint32_t i = 0; i < countof(m->bars); i++) {
    m->bars[i] =
      fmaxf(m->bars[i] - elapsed * 0.0024f * (m->bars[i] + 0.03f), 0);
  }

  if (alpha <= 0 || !m->light_bars.texture) {
    return;
  }

  // a unit of the logo, whose picture the bars start at the edge of.
  float unit = radius / LOGO_RADIUS;
  float from = LOGO_FIELD * unit;
  float half = from * sinf((float)M_PI / countof(m->bars));

  for (uint32_t round = 0; round < ROUNDS; round++) {
    for (uint32_t i = 0; i < countof(m->bars); i++) {
      if (m->bars[i] < 1 / LENGTH) {
        continue;
      }

      float angle = ((float)i / countof(m->bars) + (float)round / ROUNDS) *
                      (float)M_PI * 2 +
                    spin;

      // each is laid to the right of the logo, then turned to its place.
      civue_dl_set_turn(d, angle, (civue_vec2){at.x, at.y});
      civue_dl_image(d, m->light_bars.texture,
                     (civue_rect){at.x + from, at.y - half,
                                  at.x + from + LENGTH * m->bars[i] * unit,
                                  at.y + half},
                     CANVAS_LIGHT_FLAT, 0.2f * alpha, 0, false);
    }
  }

  civue_dl_set_turn(d, 0, (civue_vec2){});
}

// lazer's triangles are 300 wide in a field of 512, and equilateral.
constexpr float TRI_WIDTH = 300.0f / 512;
constexpr float TRI_HEIGHT = TRI_WIDTH * 0.866f;

static float tri_random(menu *m) {
  return (noise(m->tri_seed++ * 2654435761u) >> 8) / 16777216.0f;
}

static void tri_spawn(menu *m, triangle *t, bool anywhere) {
  float u1 = 1 - tri_random(m);
  float u2 = 1 - tri_random(m);
  float normal = sqrtf(-2 * logf(u1)) * sinf(2 * (float)M_PI * u2);

  t->speed = fmaxf(0.5f + 0.16f * normal, 0.1f);
  t->y = anywhere ? lerp(-TRI_HEIGHT, 1, tri_random(m)) : 1;
  t->x = tri_random(m);
}

static void move_triangles(menu *m, const beat *b, double time) {
  float elapsed = clampf((float)(time - m->tri_drawn), 0, 100);

  m->tri_drawn = time;

  // kicked on every beat, then brought back to 1, or 2 in a kiai.
  if (b->index >= 0 && b->index != m->tri_beat) {
    m->tri_velocity += b->kiai ? 6 : 3;
  }

  m->tri_beat = b->index;
  m->tri_velocity =
    lerp(m->tri_velocity, b->kiai ? 2 : 1, 1 - powf(0.995f, elapsed));

  float moved = elapsed / 1000 * m->tri_velocity * 50 / 512;

  for (uint32_t i = 0; i < countof(m->triangles); i++) {
    triangle *t = &m->triangles[i];

    t->y -= fmaxf(0.5f, t->speed) * moved;

    if (t->y + TRI_HEIGHT < 0) {
      tri_spawn(m, t, false);
    }
  }
}

// an edge in pieces, for the gradient of the field to run along it.
static void tri_edge(civue_draw_list *d, civue_vec2 a, civue_vec2 b,
                     float width, float top, float field, float alpha) {
  static constexpr int32_t PIECES = 4;
  civue_color from = rgb(0x66abff, alpha);
  civue_color to = rgb(0x346fb6, alpha);

  for (int32_t i = 0; i < PIECES; i++) {
    float t0 = (float)i / PIECES;
    float t1 = (float)(i + 1) / PIECES;
    civue_vec2 p = {lerp(a.x, b.x, t0), lerp(a.y, b.y, t0)};
    civue_vec2 q = {lerp(a.x, b.x, t1), lerp(a.y, b.y, t1)};
    float along = clampf(((p.y + q.y) / 2 - top) / field, 0, 1);
    civue_color c = {lerp(from.r, to.r, along), lerp(from.g, to.g, along),
                     lerp(from.b, to.b, along), alpha};

    civue_dl_line(d, p, q, width, c, false);
  }
}

// `radius` is the one of the white ring, at 242.5 of lazer's logo, whose
// triangles take all of it scaled by 0.94.
static void draw_triangles(menu *m, aoku_vec2 at, float radius, const beat *b,
                           double time, float alpha) {
  float field = radius * 512 * 0.94f / 242.5f;
  float top = at.y - field / 2;
  float width = field * TRI_WIDTH;
  float height = field * TRI_HEIGHT;
  float thick = fmaxf(width * 0.009f * 0.93f, 1);
  // the border is drawn inside the edges.
  float in = thick / 2;

  move_triangles(m, b, time);

  for (uint32_t i = 0; i < countof(m->triangles); i++) {
    const triangle *t = &m->triangles[i];
    float x = at.x - field / 2 + t->x * field;
    float y = top + t->y * field;
    civue_vec2 apex = {x, y + in * 2};
    civue_vec2 left = {x - width / 2 + in * 1.732f, y + height - in};
    civue_vec2 right = {x + width / 2 - in * 1.732f, y + height - in};

    tri_edge(&m->c->list, apex, right, thick, top, field, alpha);
    tri_edge(&m->c->list, right, left, thick, top, field, alpha);
    tri_edge(&m->c->list, left, apex, thick, top, field, alpha);
  }
}

static void name_for(menu *m, float unit);

// how a logo is drawn: about `at`, its ring `radius` pixels out before
// the song moves it. `colour` is how much of its colours it has, `ripple`
// how much of what a beat leaves under it, `light` what a press left on it.
typedef struct {
  aoku_vec2 at;
  float radius, alpha, colour, ripple, spin, light;
  // lazer's Triangles.
  bool triangles;
} logo_look;

static void logo_body(menu *m, const logo_look *k, const beat *b, double time) {
  civue_draw_list *d = &m->c->list;
  aoku_vec2 at = k->at;
  float alpha = k->alpha;
  bool beats = b->index >= 0;
  float along = (float)(b->since / b->length);
  // dips for the beat and takes two beats to come back, as lazer's does.
  float dip =
    !beats
      ? 0
      : eased(EASE_OUT, fminf((float)(b->since / DIP), 1)) *
          (1 -
           eased(EASE_OUT_QUINT,
                 clampf((float)((b->since - DIP) / (b->length * 2)), 0, 1)));
  float whole = k->radius * m->squeeze;
  float radius = whole * (1 - 0.02f * m->adjust * dip);
  float gone = eased(EASE_OUT_QUINT, along);

  // the ghost of it a beat leaves, growing out from under it.
  if (beats && gone < 1) {
    disc(d, at, whole * (1 + 0.04f * m->adjust * gone),
         fade(WHITE, 0.15f * m->adjust * (1 - gone) * alpha * k->ripple),
         (civue_color){}, 0);
  }

  // the bars are half there, and more on a beat of a kiai.
  float glow = 0.5f;

  if (beats && b->kiai) {
    glow *= lerp(1.8f * m->adjust, 1, along);
  }

  bars(m, at, radius, b, time, glow * alpha, k->spin);
  civue_dl_set_turn(d, k->spin, (civue_vec2){at.x, at.y});

  float field = radius * LOGO_FIELD / LOGO_RADIUS;
  civue_rect bounds = {at.x - field, at.y - field, at.x + field, at.y + field};
  // the light a press leaves, and the one of every beat of a kiai.
  float light = k->light;

  if (beats && b->kiai) {
    light = fmaxf(light, 0.2f * m->adjust * (1 - along));
  }

  civue_dl_push_round(d, bounds, (float[4]){field, field, field, field});
  strips_v(d, bounds, rgb(0x66abff, k->colour), rgb(0x5289cc, k->colour), 24);

  if (k->triangles) {
    draw_triangles(m, at, radius, b, time, k->colour);
  }

  if (light > 0) {
    civue_dl_fill(d, bounds, 0, fade(WHITE, light * alpha));
  }

  civue_dl_pop_round(d);

  // the shadow of the ring and of the name falls a little under them.
  if (m->logo_shadow.texture) {
    float reach = radius * SHADOW_REACH;
    float down = radius * SHADOW_DOWN;

    civue_dl_image(d, m->logo_shadow.texture,
                   (civue_rect){at.x - reach, at.y - reach + down, at.x + reach,
                                at.y + reach + down},
                   (float[4]){0, 0, 1, 1}, alpha, 0, false);
  }

  ring(d, at, radius, fade(WHITE, alpha), radius * (1 - LOGO_HOLE));

  if (m->names[0].texture) {
    // pixels of the surface for one of the face, and of the name drawn.
    float face = radius * m->name.scale;
    float scale = m->names_scale;
    uint32_t level = 0;

    // the smallest of the names still as large as it is drawn.
    while (level + 1 < NAME_LEVELS && m->names[level + 1].texture &&
           face * 2 <= scale) {
      scale /= 2;
      level++;
    }

    const canvas_image *name = &m->names[level];
    float left = at.x + m->name.at.x * radius;
    float top = at.y + m->name.at.y * radius;
    float right = left + (float)name->width / scale * face * NAME_WIDE;
    float bottom = top + (float)name->height / scale * face;

    civue_dl_image(d, name->texture, (civue_rect){left, top, right, bottom},
                   (float[4]){0, 0, 1, 1}, alpha, 0, false);
  }

  civue_dl_set_turn(d, 0, (civue_vec2){at.x, at.y});
}

static void draw_logo(menu *m, const layout *l, const beat *b, double time) {
  float alpha = l->logo_alpha * tween_at(&m->shown, time);

  if (alpha <= 0) {
    return;
  }

  // how loud the song was as the beat came sets how far it goes.
  if (b->index != m->beaten) {
    m->beaten = b->index;
    m->adjust = fminf(1, 0.4f + level_of(m));
  }

  // a loud song keeps it a little smaller.
  float loud = b->index >= 0 && m->hears ? fmaxf(m->level - 0.4f, 0) : 0;
  float squeezed = 1 - loud * 0.04f;

  m->squeeze = squeezed + (m->squeeze - squeezed) * powf(0.9f, m->elapsed);
  name_for(m, l->unit);
  // its colors and triangles, which an intro and a farewell take away.
  logo_body(m,
            &(logo_look){.at = l->logo,
                         .radius = l->radius,
                         .alpha = alpha,
                         .colour = tween_at(&m->colour, time) * alpha,
                         .ripple = tween_at(&m->ripple, time),
                         .spin = tween_at(&m->spin, time) * (float)M_PI / 180,
                         .light = tween_at(&m->flash, time),
                         .triangles = true},
            b, time);

  // the ring thrown as the logo lands beside its buttons: lazer's border
  // of 10 around its picture, growing from 0.94 of it to 1.12.
  float thrown = (float)((time - m->arrived) / 250);

  if (thrown >= 0 && thrown < 1) {
    float out = l->radius / LOGO_RADIUS * 256 * lerp(0.94f, 1.12f, thrown);

    ring(&m->c->list, l->logo, out, fade(WHITE, (1 - thrown * thrown) * alpha),
         out * 10 / 256);
  }
}

// a parallelogram filling the height of `r`, its top `lean` to the right of
// its bottom, as lazer shears its buttons. civue has no shear: a square
// ended segment running past `r` is cut by a clip, which is tested on the
// screen for segments.
static void slanted(civue_draw_list *d, civue_rect r, float lean,
                    civue_color color) {
  float h = r.y1 - r.y0;
  float run = lean / h;
  float cx = (r.x0 + r.x1) / 2;
  float width = (r.x1 - r.x0) * h / hypotf(h, lean);

  civue_dl_push_clip(
    d, (civue_rect){r.x0 - lean - width, r.y0, r.x1 + lean + width, r.y1});
  civue_dl_line(d, (civue_vec2){cx - lean / 2 - run * h, r.y1 + h},
                (civue_vec2){cx + lean / 2 + run * h, r.y0 - h}, width, color,
                true);
  civue_dl_pop_clip(d);
}

// lazer's shadow of a button: all around it, darkest against it and gone 8
// units away. it falls on what is behind and on the button after, which
// lazer draws first.
static void shadowed(canvas *c, civue_rect r, float lean, float unit,
                     float alpha) {
  shape_shadow(c, (civue_rect){r.x0 + lean / 2, r.y0, r.x1 + lean / 2, r.y1},
               lean / (float)(r.y1 - r.y0), 5 * unit, 8 * unit, false,
               rgb(0x000000, 0.2f * alpha));
}

// lazer's daily challenge has the picture of its beatmap behind it, moving
// slowly under the color of the button. it comes from an account, which
// aoku has not: the picture is the one of the song playing.
static void daily_back(menu *m, civue_rect r, float lean, float alpha,
                       double time) {
  static constexpr double EVERY = 3000;
  // how wide lazer's covers are for their height.
  static constexpr float WIDE = 900.0f / 250;
  civue_draw_list *d = &m->c->list;
  const canvas_image *art = &m->c->backdrop;

  if (!art->texture) {
    art =
      m->wall.texture ? &m->wall : canvas_spare_image(m->c, m->set.fallback);
  }

  if (!isfinite(m->cover_at) || time >= m->cover_at + EVERY) {
    float scale = 1 + tri_random(m);

    memcpy(m->cover_from, m->cover_to, sizeof m->cover_from);
    m->cover_to[0] = scale;
    m->cover_to[1] = (tri_random(m) - 0.5f) * (scale - 1);
    m->cover_to[2] = (tri_random(m) - 0.5f) * (scale - 1);
    m->cover_at = time;
  }

  float along = (float)((time - m->cover_at) / EVERY);
  float t = eased(EASE_IN_OUT_SINE, along);
  float w = (float)(r.x1 - r.x0);
  float h = (float)(r.y1 - r.y0);
  float scale = lerp(m->cover_from[0], m->cover_to[0], t);
  float tall = h * scale;
  float wide = tall * WIDE;
  float x0 = (float)(r.x0 + r.x1) / 2 +
             lerp(m->cover_from[1], m->cover_to[1], t) * w - wide / 2;
  float y0 = (float)(r.y0 + r.y1) / 2 +
             lerp(m->cover_from[2], m->cover_to[2], t) * h - tall / 2;
  // the part of the picture a cover is cut from, around its middle.
  float u = 0.5f, v = 0.5f;
  // a light of its color comes over it and goes, with each move.
  float pulse = 1 - fabsf(2 * along - 1);

  if (art && art->texture) {
    float ratio = (float)art->width / (float)art->height;

    u = fminf(WIDE / ratio, 1) / 2;
    v = fminf(ratio / WIDE, 1) / 2;
  }

  // a row at a time, each as far aside as the button leans there.
  for (float y = (float)r.y0; y < r.y1; y += 1) {
    float bottom = fminf(y + 1, (float)r.y1);
    float down = ((y + bottom) / 2 - (float)r.y0) / h;
    float aside = lean * (0.5f - down);
    float left = fmaxf((float)r.x0 + aside, x0);
    float right = fminf((float)r.x1 + aside, x0 + wide);

    if (art && art->texture && left < right && y >= y0 && bottom <= y0 + tall) {
      civue_dl_image(d, art->texture, (civue_rect){left, y, right, bottom},
                     (float[4]){0.5f - u + (left - x0) / wide * 2 * u,
                                0.5f - v + (y - y0) / tall * 2 * v,
                                0.5f - u + (right - x0) / wide * 2 * u,
                                0.5f - v + (bottom - y0) / tall * 2 * v},
                     alpha, 0, false);
    }

    if (m->light_daily.texture) {
      civue_dl_image(d, m->light_daily.texture,
                     (civue_rect){r.x0 + aside, y, r.x1 + aside, bottom},
                     CANVAS_LIGHT_FLAT, lerp(0.2f, 1, down) * pulse * alpha, 0,
                     false);
    }
  }
}

static void draw_button(menu *m, int32_t i, const layout *l, double time) {
  civue_draw_list *d = &m->c->list;
  const button_kind *kind = &KINDS[i];
  const button *b = &m->buttons[i];
  civue_rect r = l->buttons[i];
  float unit = l->row;
  float alpha =
    tween_at(&b->alpha, time) * tween_at(&m->area, time) * m->remains;

  if (r.x1 - r.x0 < 0.5 || alpha <= 0) {
    return;
  }

  bool on = enabled(m, i);
  float lean = WEDGE * unit;
  civue_color color =
    on ? rgb(kind->color, alpha)
       : fade(darken(rgb(kind->color, 1), 0.45f), alpha * 0.6f);

  shadowed(m->c, r, lean, unit, alpha);
  slanted(d, r, lean, color);

  if (i == BTN_DAILY) {
    daily_back(m, r, lean, alpha, time);
    slanted(d, r, lean, fade(color, color.a * 0.7f));
  }

  float light = fminf(tween_at(&b->flash, time) + tween_at(&b->held, time), 1);

  if (on && light > 0) {
    slanted(d, r, lean, fade(WHITE, light * alpha));
  }

  // what a button says shows once it is wide enough to hold it.
  float wide = (float)(r.x1 - r.x0) / (kind->width * unit);
  float inside = alpha * clampf((wide - 0.5f) / 0.3f, 0, 1) * (on ? 1 : 0.5f);

  if (inside <= 0) {
    return;
  }

  aoku_vec2 middle = {(float)(r.x0 + r.x1) / 2 + kind->lean * unit,
                      (float)(r.y0 + r.y1) / 2};
  aoku_vec2 icon = {middle.x, middle.y + (chain_at(b->rise, time) - 2) * unit};
  float half_x = 16 * unit * tween_at(&b->wide, time);
  float half_y = 16 * unit * chain_at(b->tall, time);

  civue_dl_set_turn(d, tween_at(&b->turn, time) * (float)M_PI / 180,
                    (civue_vec2){icon.x, icon.y});
  shadow_icon(m->c, kind->icon,
              (civue_rect){icon.x - half_x, icon.y - half_y, icon.x + half_x,
                           icon.y + half_y},
              inside);
  civue_dl_set_turn(d, 0, (civue_vec2){});
  shadow_label(m->c, kind->name,
               (aoku_vec2){middle.x - 1.5f * unit, middle.y + 35 * unit},
               16 * unit, 400, inside, 0.5f);

  // what is left of the day of the challenge, which ends with the one of
  // the world.
  if (i == BTN_DAILY) {
    int64_t left = 86400 - (int64_t)now_seconds() % 86400;
    char text[16];

    snprintf(text, sizeof text, "%02d:%02d:%02d", (int)(left / 3600),
             (int)(left / 60 % 60), (int)(left % 60));
    shadow_label(m->c, text,
                 (aoku_vec2){middle.x - 1.5f * unit, middle.y + 22 * unit},
                 12 * unit, 400, inside, 0.5f);
  }
}

static void draw_band(menu *m, const layout *l, double time) {
  float band = tween_at(&m->band, time);
  float alpha = tween_at(&m->area, time) * m->remains;

  if (band <= 0.001f || alpha <= 0) {
    return;
  }

  float w = (float)m->c->width;
  float half = BAND * 0.5f * l->row * band;

  civue_dl_fill(&m->c->list,
                (civue_rect){0, l->hub.y - half, w, l->hub.y + half}, 0,
                rgb(BAND_COLOR, alpha));
}

// the song, in the top right: shown as the screen opens and as the song
// changes, for four seconds.
static void ticker(menu *m, const layout *l, double time) {
  const aoku_beatmap *b = m->map;

  // lazer hides it at once as it exits.
  if (!b || isfinite(m->farewell_at)) {
    return;
  }

  double since = time - m->named;
  float alpha = since < 400 ? (float)(since / 400)
                            : 1 - clampf((float)((since - 4400) / 800), 0, 1);

  if (alpha <= 0) {
    return;
  }

  float unit = l->unit;
  float right = (float)m->c->width - 15 * unit;
  aoku_str title = b->title.len ? b->title : b->title_unicode;
  aoku_str artist = b->artist.len ? b->artist : b->artist_unicode;
  char name[512], by[512];

  if (!title.len) {
    title = (aoku_str){"unnamed beatmap", 15};
  }

  snprintf(name, sizeof name, "%.*s", (int)title.len, title.at);
  snprintf(by, sizeof by, "%.*s", (int)artist.len, artist.at);

  float wide = fmaxf(canvas_measure(m->c, name, 24 * unit, 400),
                     canvas_measure(m->c, by, 16 * unit, 400));

  // the dark lazer puts behind them, to be read over anything.
  civue_dl_shadow(&m->c->list,
                  (civue_rect){right - wide - 5 * unit, l->top,
                               right + 5 * unit, l->top + 53 * unit},
                  26 * unit, 37 * unit, rgb(0x0a0a0a, 0.3f * alpha));
  canvas_label_italic(m->c, name, (aoku_vec2){right, l->top + 17 * unit},
                      24 * unit, 300, fade(WHITE, alpha), 1);

  if (artist.len) {
    canvas_label(m->c, by, (aoku_vec2){right, l->top + 40 * unit}, 16 * unit,
                 400, fade(WHITE, alpha), 1);
  }
}

// a tip comes in over 800 milliseconds, growing, and goes in two seconds.
static void draw_tip(menu *m, const layout *l, double time) {
  static const char TITLE[] = "a tip for you:";
  double since = time - m->tip_from;
  double hold = m->tip_until - m->tip_from;
  const char *text = m->map ? TIPS[m->tip % countof(TIPS)] : nullptr;
  float alpha = 0;
  float scale = 1;

  if (m->set.tips && m->tip_until > 0 && since >= 0) {
    float in = clampf((float)(since / 800), 0, 1);

    alpha = since < hold
              ? eased(EASE_OUT_QUINT, in)
              : 1 - eased(EASE_OUT_QUINT,
                          clampf((float)((since - hold) / 2000), 0, 1));
    scale = lerp(0.9f, 1, eased(EASE_OUT_ELASTIC_HALF, in));
  }

  // a map missing says so in place of the tips.
  if (!m->map) {
    text = "No beatmap. Import some in osu!lazer, or start Aoku with one.";
    alpha = 1;
    scale = 1;
  }

  alpha *= m->remains * exiting(m, time, BOTTOM_FADE, EASE_OUT_QUINT);

  if (alpha <= 0 || !text) {
    return;
  }

  float unit = l->unit * scale;
  float cx = (float)m->c->width / 2;
  float cy = (float)m->c->height - (banner_room(m, time) + 15 + 27) * l->unit;
  civue_rect r = {cx - 310 * unit, cy - 27 * unit, cx + 310 * unit,
                  cy + 27 * unit};
  civue_color pink = rgb(0xff99c7, alpha);
  float gap = canvas_measure(m->c, " ", 16 * unit, 400);
  float wide = 16 * unit + gap + canvas_measure(m->c, TITLE, 16 * unit, 600);

  civue_dl_fill(&m->c->list, r, 10 * unit, rgb(0x171a1c, 0.75f * alpha));

  if (!m->map) {
    canvas_label(m->c, text, (aoku_vec2){cx, cy}, 16 * unit, 400,
                 fade(WHITE, alpha), 0.5f);
    return;
  }

  canvas_icon(m->c, ICON_BULB,
              (aoku_vec2){cx - wide / 2 + 8 * unit, cy - 9 * unit}, 16 * unit,
              pink);
  canvas_label(m->c, TITLE,
               (aoku_vec2){cx - wide / 2 + 16 * unit + gap, cy - 9 * unit},
               16 * unit, 600, pink, 0);
  canvas_label(m->c, text, (aoku_vec2){cx, cy + 9 * unit}, 16 * unit, 400,
               fade(WHITE, alpha), 0.5f);
}

static void draw_toast(menu *m, const layout *l, double time) {
  float left = (float)(m->toast_until - time);

  if (left <= 0) {
    return;
  }

  float alpha = clampf(left / 500, 0, 1) * m->remains *
                exiting(m, time, BOTTOM_FADE, EASE_OUT_QUINT);
  float unit = l->unit;
  float w = 360 * unit;
  float h = 36 * unit;
  float bottom = (float)m->c->height - (banner_room(m, time) + 79) * unit;
  civue_rect r = {(float)m->c->width / 2 - w / 2, bottom - h,
                  (float)m->c->width / 2 + w / 2, bottom};

  civue_dl_fill(&m->c->list, r, 9 * unit, rgb(0x171a1c, 0.85f * alpha));
  shadow_label(m->c, m->toast, (aoku_vec2){r.x0 + w / 2, (r.y0 + r.y1) / 2},
               16 * unit, 600, alpha, 0.5f);
}

static bool current(const menu_banner *b) {
  double now = (double)now_seconds();

  return (b->begins <= 0 || b->begins < now) &&
         (b->expires <= 0 || b->expires > now);
}

// the next picture takes the place of the one there, every seven seconds
// and a half, unless the pointer is on it.
static void turn_banners(menu *m, double time) {
  static constexpr double EVERY = 7500;

  if (!m->nbanners || time < m->banner_turn) {
    return;
  }

  // counted from when it was due, unless that was long ago.
  double due = time - m->banner_turn < EVERY ? m->banner_turn : time;

  m->banner_turn = due + EVERY;

  if (m->on_banner || m->banner_held) {
    return;
  }

  int32_t before = m->banner_on;
  int32_t from = before >= 0 ? before : (int32_t)m->banner_first - 1;
  int32_t next = -1;

  for (uint32_t k = 1; k <= m->nbanners; k++) {
    int32_t i = (int32_t)(((uint32_t)(from + 1) + k - 1) % m->nbanners);

    if (current(&m->banners[i])) {
      next = i;
      break;
    }
  }

  if (next == before) {
    return;
  }

  m->banner_off = before;
  m->banner_gone = due;
  m->banner_on = next;
  m->banner_since = due + (before >= 0 ? 300 : 0);
}

static void draw_picture(menu *m, const layout *l, const menu_banner *b,
                         float alpha, float light, float scale) {
  civue_draw_list *d = &m->c->list;
  float w = (float)m->c->width;
  float h = (float)m->c->height;
  float half = (float)b->image.width / b->density * l->unit * scale / 2;
  civue_rect r = {w / 2 - half,
                  h - (float)b->image.height / b->density * l->unit * scale,
                  w / 2 + half, h};

  if (alpha <= 0 || !b->image.texture) {
    return;
  }

  civue_dl_image(d, b->image.texture, r, (float[4]){0, 0, 1, 1}, alpha, 0,
                 false);

  if (light > 0 && b->light.texture) {
    civue_dl_image(d, b->light.texture, r, (float[4]){0, 0, 1, 1},
                   light * alpha, 0, false);
  }
}

// lazer's OnlineMenuBanner: the pictures its site gives it, one at a time
// from the bottom of the screen.
static void draw_banner(menu *m, const layout *l, double time) {
  float scale = tween_at(&m->banner, time);
  float there = tween_at(&m->banner_alpha, time) * m->remains *
                exiting(m, time, BOTTOM_FADE, EASE_OUT_QUINT);

  turn_banners(m, time);

  if (there <= 0) {
    return;
  }

  if (m->banner_off >= 0) {
    float gone = clampf((float)((time - m->banner_gone) / 400), 0, 1);

    draw_picture(m, l, &m->banners[m->banner_off],
                 there * (1 - eased(EASE_OUT_QUINT, gone)), 0, scale);
  }

  if (m->banner_on >= 0) {
    double since = time - m->banner_since;
    double clicked = time - m->banner_clicked;
    // lit as it comes, and for a moment by a click.
    float light =
      1 - eased(EASE_OUT_QUINT, clampf((float)(since / 4000), 0, 1));

    if (clicked >= 0 && clicked < 550) {
      light =
        fmaxf(light, clicked < 50 ? (float)(clicked / 50)
                                  : 1 - eased(EASE_OUT_QUINT,
                                              (float)((clicked - 50) / 500)));
    }

    draw_picture(m, l, &m->banners[m->banner_on],
                 there *
                   eased(EASE_OUT_QUINT, clampf((float)(since / 500), 0, 1)),
                 light, scale);
  }
}

// lazer's thanks: there a moment after its first screen, gone eight
// seconds in.
static void draw_supporter(menu *m, const layout *l, double time) {
  double since = time - m->thanked;
  float alpha =
    eased(EASE_OUT_QUINT, clampf((float)((since - 2000) / 800), 0, 1)) *
    (1 - eased(EASE_OUT, clampf((float)((since - 8200) / 750), 0, 1))) *
    m->remains * exiting(m, time, BOTTOM_FADE, EASE_OUT_QUINT);

  if (alpha <= 0) {
    return;
  }

  float unit = l->unit;
  const char *text = m->set.supporter
                       ? "Eternal thanks to you for supporting osu!"
                       : "Consider becoming a supporter!";
  float wide = canvas_measure(m->c, text, 14 * unit, 600);
  civue_rect r = {5 * unit, l->top + 5 * unit, (5 + 39) * unit + wide,
                  l->top + 45 * unit};
  float cy = (float)(r.y0 + r.y1) / 2;
  // the heart flashes white, again and again.
  float flash = eased(EASE_OUT_QUINT, (float)(fmod(fmax(since, 0), 750) / 750));
  civue_color pink = rgb(0xff66aa, alpha);
  civue_color heart = {lerp(1, pink.r, flash), lerp(1, pink.g, flash),
                       lerp(1, pink.b, flash), alpha};

  civue_dl_fill(&m->c->list, r, 15 * unit,
                rgb(m->set.supporter ? 0xff66aa : 0x6b2e49, 0.6f * alpha));
  canvas_label(m->c, text, (aoku_vec2){r.x0 + 10 * unit, cy}, 14 * unit, 600,
               fade(WHITE, alpha), 0);
  canvas_icon(m->c, ICON_HEART, (aoku_vec2){r.x1 - 17 * unit, cy + 1 * unit},
              14 * unit, heart);
}

// lazer's ToolbarUserButton while the player is not signed in for good:
// their picture is dimmed under a spinner, and what is in the way is over
// it, a warning or a key.
static void draw_user_state(menu *m, civue_rect avatar, float unit,
                            double time) {
  civue_draw_list *d = &m->c->list;
  float busy_to = m->set.connecting ? 1 : 0;
  float wrong_to = m->set.failing || m->set.verifying ? 1 : 0;
  aoku_vec2 at = {(float)(avatar.x0 + avatar.x1) / 2,
                  (float)(avatar.y0 + avatar.y1) / 2};

  if (m->user_busy.to != busy_to) {
    tween_to(&m->user_busy, time, busy_to, 0, 250, EASE_OUT_QUINT);
  }

  if (m->user_wrong.to != wrong_to) {
    tween_to(&m->user_wrong, time, wrong_to, 0, 200, EASE_OUT_QUINT);
  }

  if (wrong_to > 0) {
    m->user_key = m->set.verifying;
  }

  float busy = tween_at(&m->user_busy, time);
  float wrong = tween_at(&m->user_wrong, time);

  if (busy > 0) {
    // a beat every second without a song, a third of it early.
    double beats = (time + 1000.0 / 3) / 1000;
    float turn = (float)M_PI / 2 *
                 ((float)fmod(floor(beats), 4) +
                  eased(EASE_IN_OUT_QUART, (float)(beats - floor(beats))));
    float spun = (float)fmod(time / 3150, 1) * 2 * (float)M_PI;

    civue_dl_fill(d, avatar, 0, rgb(0x000000, 0.5f * busy));
    civue_dl_set_turn(d, turn + spun, (civue_vec2){at.x, at.y});
    canvas_icon(m->c, ICON_NOTCH, at, 12 * unit, fade(WHITE, busy));
    civue_dl_set_turn(d, 0, (civue_vec2){});
  }

  if (wrong > 0) {
    canvas_icon(m->c, m->user_key ? ICON_KEY : ICON_EXCLAMATION, at,
                9.6f * unit, rgb(0xffdd55, wrong));
  }
}

// lazer's toolbar: sliding down from above the screen, which makes room
// for it.
static void draw_toolbar(menu *m, const layout *l, const tools *t,
                         double time) {
  civue_draw_list *d = &m->c->list;
  float unit = l->bar;
  float w = (float)m->c->width;
  float y0 = l->top - TOOLBAR * unit;
  float cy = y0 + TOOLBAR * unit / 2;

  if (l->top <= 0) {
    return;
  }

  // what is written under a button is read over a shade.
  float shade = tween_at(&m->shade, time);

  if (shade > 0) {
    strips_v(d, (civue_rect){0, l->top, w, l->top + 80 * unit},
             rgb(0x000000, 0.7f * shade), rgb(0x000000, 0), 40);
  }

  civue_dl_fill(d, (civue_rect){0, y0, w, l->top}, 0, rgb(BAR, 1));
  // the modes sit on a panel a shade lighter.
  civue_dl_fill(
    d, (civue_rect){t->at[TOOL_OSU].x0, y0, t->at[TOOL_MANIA].x1, l->top}, 0,
    rgb(0x1e1e1e, 1));

  for (int32_t i = 0; i < TOOL_COUNT; i++) {
    civue_rect r = t->at[i];
    float hover = tween_at(&m->tool_hover[i], time);
    float flash = tween_at(&m->tool_flash[i], time);
    bool mode = i >= TOOL_OSU && i <= TOOL_MANIA;
    civue_rect inside = {r.x0 + 3 * unit, y0 + 3 * unit, r.x1 - 3 * unit,
                         l->top - (mode ? 5 : 3) * unit};

    // the music is lit while its player is open.
    float playing = i == TOOL_MUSIC      ? tween_at(&m->playing, time)
                    : i == TOOL_SETTINGS ? tween_at(&m->configuring, time)
                    : i == TOOL_USER     ? tween_at(&m->logging, time)
                                         : 0;

    if (playing > 0 && m->light_state.texture) {
      civue_dl_image(d, m->light_state.texture, inside, CANVAS_LIGHT_FLAT,
                     180.0f / 255 * playing, 6 * unit, false);
    }

    // lazer adds these lights to what is under them.
    if (hover > 0) {
      civue_dl_fill(d, inside, 6 * unit, rgb(0x6a6a6a, 0.7f * hover));
    }

    if (flash > 0) {
      civue_dl_fill(d, inside, 6 * unit, fade(WHITE, 0.44f * flash));
    }

    if (TOOL_ICONS[i] == ICON_COUNT) {
      continue;
    }

    aoku_vec2 at = {(float)(r.x0 + r.x1) / 2,
                    (float)(inside.y0 + inside.y1) / 2};
    civue_color color = WHITE;

    if (mode && i - TOOL_OSU == m->ruleset) {
      color = rgb(0x00ffaa, 1);
    }

    // the music has how loud it is beside it.
    if (i == TOOL_MUSIC) {
      float loud = tween_at(&m->loud, time);
      float round = l->loud_wide / 2 * unit;
      civue_rect bar = {r.x0 + 40.5f * unit, cy - 10 * unit,
                        r.x0 + (40.5f + l->loud_wide) * unit, cy + 10 * unit};

      at.x = (float)r.x0 + 23 * unit;
      civue_dl_fill(d, bar, round, fade(WHITE, 0.25f));
      civue_dl_push_round(d, bar, (float[4]){round, round, round, round});
      civue_dl_fill(
        d, (civue_rect){bar.x0, bar.y1 - 20 * unit * loud, bar.x1, bar.y1}, 0,
        WHITE);
      civue_dl_pop_round(d);
    }

    canvas_icon(m->c, TOOL_ICONS[i], at, 20 * unit, color);
  }

  // the line under the mode chosen.
  float line = (float)t->at[TOOL_OSU].x0 +
               (tween_at(&m->line, time) * TOOLBAR + 11) * unit;

  civue_dl_fill(
    d,
    (civue_rect){line, l->top - 4 * unit, line + 18 * unit, l->top - 1 * unit},
    1.5f * unit, WHITE);

  // who plays and their picture, then the time it is.
  civue_rect user = t->at[TOOL_USER];
  float name = canvas_label(m->c, m->set.player ? m->set.player : "Guest",
                            (aoku_vec2){user.x0 + 23 * unit, cy}, 16 * unit,
                            400, WHITE, 0);
  float left = (float)user.x0 + 28 * unit + name;
  civue_rect avatar = {left, cy - 16 * unit, left + 32 * unit, cy + 16 * unit};

  civue_dl_shadow(d, avatar, 4 * unit, 2 * unit, rgb(0x000000, 0.1f));
  civue_dl_push_round(d, avatar,
                      (float[4]){4 * unit, 4 * unit, 4 * unit, 4 * unit});

  if (m->set.avatar && m->set.avatar->texture) {
    cover_rect(m->c, m->set.avatar, avatar, 1);
  }
  else {
    civue_dl_fill(d, avatar, 4 * unit, rgb(0x444444, 1));
    shadow_label(
      m->c, "?",
      (aoku_vec2){(avatar.x0 + avatar.x1) / 2, (avatar.y0 + avatar.y1) / 2},
      18 * unit, 700, 0.8f, 0.5f);
  }

  draw_user_state(m, avatar, unit, time);
  civue_dl_pop_round(d);
  canvas_label_fixed(m->c, t->clock,
                     (aoku_vec2){t->at[TOOL_CLOCK].x0 + 13 * unit, cy},
                     16 * unit, 400, WHITE, 0, -1.5f * unit);

  // what the button under the pointer is, and what it does.
  for (int32_t i = 0; i < TOOL_COUNT; i++) {
    float hover = tween_at(&m->tool_hover[i], time);

    if (hover <= 0 || !TOOL_NAMES[i]) {
      continue;
    }

    bool right = i >= TOOL_NEWS;
    aoku_vec2 at = {right ? (float)t->at[i].x1 - 5 * unit
                          : (float)t->at[i].x0 + 5 * unit,
                    l->top + 16 * unit};

    shadow_label(m->c, TOOL_NAMES[i], at, 22 * unit, 700, hover, right);
    shadow_label(m->c, TOOL_HINTS[i], (aoku_vec2){at.x, at.y + 19 * unit},
                 16 * unit, 400, hover, right);
  }

  // what keeps the player from being signed in, under their button.
  float told = tween_at(&m->tool_hover[TOOL_USER], time);

  if (told > 0 && m->set.connecting) {
    shadow_label(m->c,
                 m->set.failing
                   ? "Connection interrupted, will try to reconnect..."
                 : m->set.verifying ? "Verification required"
                                    : "Connecting...",
                 (aoku_vec2){(float)user.x1 - 5 * unit, l->top + 14 * unit},
                 16 * unit, 400, told, 1);
  }
}

// where what is behind is: lazer's ParallaxContainer, which goes less far the
// further the pointer is and takes a tenth of a second to follow it.
static aoku_vec2 parallax(menu *m, double time, float amount) {
  float w = (float)m->c->width;
  float h = (float)m->c->height;
  aoku_vec2 to = {};

  if (m->pointer.x > -999) {
    aoku_vec2 from = {clampf(m->pointer.x, 0, w) - w / 2,
                      clampf(m->pointer.y, 0, h) - h / 2};
    // lazer counts on a surface 768 high.
    float units = 768 / h;

    to.x = copysignf(1 - powf(0.999f, fabsf(from.x) * units), from.x) * w / 2 *
           amount;
    to.y = copysignf(1 - powf(0.999f, fabsf(from.y) * units), from.y) * h / 2 *
           amount;
  }

  float left = 1 - clampf((float)(time - m->drawn) / 100, 0, 1);
  float along = 1 - left * left * left * left * left;

  m->drift.x += (to.x - m->drift.x) * along;
  m->drift.y += (to.y - m->drift.y) * along;
  m->drawn = time;
  return m->drift;
}

// the lights are of the color the skin gives them, lazer's without one.
static void relight(menu *m) {
  uint32_t around = m->set.has_glow ? m->set.glow : 0xffffff;
  uint32_t aside = m->set.has_glow ? m->set.glow : SKY;

  if (!m->light_bars.texture || around != m->bars_color) {
    canvas_image_free(m->c, &m->light_bars);
    m->light_bars = canvas_light(m->c, around);
    m->bars_color = around;
  }

  if (!m->light_sides.texture || aside != m->sides_color) {
    canvas_image_free(m->c, &m->light_sides);
    m->light_sides = canvas_light(m->c, aside);
    m->sides_color = aside;
  }

  if (!m->light_daily.texture) {
    m->light_daily = canvas_light(m->c, KINDS[BTN_DAILY].color);
  }

  if (!m->light_state.texture) {
    m->light_state = canvas_light(m->c, CARMINE);
  }
}

// blurs `w` by `h` values by a gaussian of `sigma` pixels, one way then the
// other.
static void blur(float *v, uint32_t w, uint32_t h, float sigma) {
  int32_t reach = (int32_t)ceilf(sigma * 3);
  float *kernel = malloc(((size_t)reach * 2 + 1) * sizeof *kernel);
  float *line = malloc((size_t)(w > h ? w : h) * sizeof *line);
  float sum = 0;

  if (!kernel || !line) {
    free(kernel);
    free(line);
    return;
  }

  for (int32_t i = -reach; i <= reach; i++) {
    kernel[i + reach] = expf(-(float)(i * i) / (2 * sigma * sigma));
    sum += kernel[i + reach];
  }

  for (uint32_t pass = 0; pass < 2; pass++) {
    uint32_t lines = pass ? w : h;
    uint32_t length = pass ? h : w;
    size_t step = pass ? w : 1;

    for (uint32_t k = 0; k < lines; k++) {
      float *from = v + (pass ? k : (size_t)k * w);

      for (uint32_t i = 0; i < length; i++) {
        float total = 0;

        for (int32_t j = -reach; j <= reach; j++) {
          int32_t at = (int32_t)i + j;

          if (at >= 0 && at < (int32_t)length) {
            total += from[(size_t)at * step] * kernel[j + reach];
          }
        }

        line[i] = total / sum;
      }

      for (uint32_t i = 0; i < length; i++) {
        from[(size_t)i * step] = line[i];
      }
    }
  }

  free(kernel);
  free(line);
}

// the name of the logo and the shadow lazer has in the picture of its own:
// of its ring and of its name, as dark as SHADOW, blurred and a little
// lower. the name is in the face of the letters of that logo, as high and
// as wide as they are, covering `width` pixels of the face across.
static float name_grain(float width) {
  return fminf(1, NAME_ROOM / (width * NAME_TALL * NAME_WIDE));
}

// the middle of an o is 22 pixels of the face over the line it stands on,
// and the picture has one more under that line.
static float name_bottom(float grain) {
  return NAME_DOWN + 23 * NAME_TALL * grain;
}

uint8_t *menu_name_render(bitmaps *b, float scale, uint32_t *width,
                          uint32_t *height) {
  return bitmaps_render(b, NAME, NAME_FACES, NAME_SPACING, scale, width,
                        height);
}

menu_name menu_name_of(bitmaps *b) {
  uint32_t w = 0, h = 0;
  uint8_t *face = menu_name_render(b, 1, &w, &h);
  uint32_t left = w, right = 0;

  // the columns it covers half of a pixel of.
  for (uint32_t x = 0; face && x < w; x++) {
    for (uint32_t y = 0; y < h; y++) {
      if (face[(size_t)y * w + x] >= 128) {
        left = x < left ? x : left;
        right = x + 1;
        break;
      }
    }
  }

  free(face);

  if (right <= left) {
    return (menu_name){};
  }

  float grain = name_grain((float)(right - left));
  float tall = NAME_TALL * grain;

  return (menu_name){
    .scale = tall / LOGO_RING,
    .wide = NAME_WIDE,
    .at = {-(float)(left + right) / 2 * NAME_WIDE * tall / LOGO_RING,
           (name_bottom(grain) - (float)h * tall) / LOGO_RING},
  };
}

// the name written `scale` pixels for one of its face, then each time half
// as large.
static void name_pictures(menu *m, float scale) {
  canvas *c = m->c;
  uint32_t w = 0, h = 0;
  uint8_t *cover = menu_name_render(c->bitmaps, scale, &w, &h);
  uint8_t *white = cover ? malloc((size_t)w * h * 4) : nullptr;

  if (!white) {
    free(cover);
    return;
  }

  for (uint32_t level = 0; level < NAME_LEVELS; level++) {
    if (level > 0) {
      uint32_t half_w = (w + 1) / 2, half_h = (h + 1) / 2;

      // each pixel is read before one is written over it.
      for (uint32_t y = 0; y < half_h; y++) {
        for (uint32_t x = 0; x < half_w; x++) {
          uint32_t sum = 2;

          for (uint32_t k = 0; k < 4; k++) {
            uint32_t from_x = x * 2 + k % 2, from_y = y * 2 + k / 2;

            if (from_x < w && from_y < h) {
              sum += cover[(size_t)from_y * w + from_x];
            }
          }

          cover[(size_t)y * half_w + x] = (uint8_t)(sum / 4);
        }
      }

      w = half_w;
      h = half_h;
    }

    for (size_t i = 0; i < (size_t)w * h; i++) {
      memset(&white[i * 4], cover[i], 4);
    }

    canvas_image_free(c, &m->names[level]);
    m->names[level] = canvas_image_of(c, white, w, h);
  }

  m->names_scale = scale;
  free(white);
  free(cover);
}

// the name is written again once the logo at rest shows it larger than it
// is, a unit of the screen being `unit` pixels.
static void name_for(menu *m, float unit) {
  float wanted = LOGO_RADIUS * unit * m->name.scale;

  if (wanted > m->names_scale) {
    name_pictures(m, wanted * NAME_ROOMY);
  }
}

static void logo_pictures(menu *m) {
  static constexpr uint32_t SIDE = 512;
  canvas *c = m->c;
  uint32_t w = 0, h = 0;
  uint8_t *name = menu_name_render(c->bitmaps, NAME_TALL, &w, &h);
  float *dark = calloc((size_t)SIDE * SIDE, sizeof *dark);
  uint8_t *pixels = calloc((size_t)SIDE * SIDE, 4);

  m->name = menu_name_of(c->bitmaps);

  if (!dark || !pixels) {
    free(name);
    free(dark);
    free(pixels);
    return;
  }

  // a pixel of the shadow and one of the name, in pixels of lazer's logo,
  // and where the name starts.
  float grain = LOGO_RING * SHADOW_REACH * 2 / SIDE;
  float tall = m->name.scale * LOGO_RING / NAME_TALL;
  float left = m->name.at.x * LOGO_RING, top = m->name.at.y * LOGO_RING;

  for (uint32_t y = 0; y < SIDE; y++) {
    for (uint32_t x = 0; x < SIDE; x++) {
      // from the middle of the logo, in pixels of lazer's.
      float px = ((float)x + 0.5f - (float)SIDE / 2) * grain;
      float py = ((float)y + 0.5f - (float)SIDE / 2) * grain;
      float far = hypotf(px, py) / LOGO_RING;
      float cover = clampf((1 - far) * LOGO_RING / grain + 0.5f, 0, 1) -
                    clampf((LOGO_HOLE - far) * LOGO_RING / grain + 0.5f, 0, 1);
      float named = 0;

      // the name is finer than the shadow: nine of its pixels are taken.
      for (int32_t sy = -1; name && sy <= 1; sy++) {
        for (int32_t sx = -1; sx <= 1; sx++) {
          float nx = (px + (float)sx * grain / 3 - left) / (tall * NAME_WIDE);
          float ny = (py + (float)sy * grain / 3 - top) / tall;

          if (nx >= 0 && nx < (float)w && ny >= 0 && ny < (float)h) {
            named += (float)name[(size_t)ny * w + (size_t)nx] / 255 / 9;
          }
        }
      }

      dark[(size_t)y * SIDE + x] = fmaxf(cover, named);
    }
  }

  blur(dark, SIDE, SIDE, SHADOW_SOFT * LOGO_RING / grain);

  for (size_t i = 0; i < (size_t)SIDE * SIDE; i++) {
    pixels[i * 4 + 3] = (uint8_t)lroundf(clampf(dark[i], 0, 1) * SHADOW * 255);
  }

  m->logo_shadow = canvas_image_of(c, pixels, SIDE, SIDE);
  free(name);
  free(dark);
  free(pixels);
}

void menu_paused(menu *m, bool paused) {
  m->paused = paused;
}

player *menu_player(const menu *m) {
  return m->player;
}

void menu_hear(menu *m, const float *notes, float level) {
  m->hears = notes != nullptr;
  m->level = notes ? level : 0;

  if (notes) {
    memcpy(m->notes, notes, sizeof m->notes);
  }
}

void menu_banners(menu *m, const menu_banner *banners, uint32_t count) {
  m->banners = banners;
  m->nbanners = count;
  m->banner_first = count ? noise((uint32_t)time(nullptr)) % count : 0;
  m->banner_on = -1;
  m->banner_off = -1;
  m->banner_turn = 0;
  m->on_banner = false;
  m->link = nullptr;
}

const char *menu_link(menu *m, double time) {
  const char *link = m->link;

  if (!link || time < m->link_at) {
    return nullptr;
  }

  m->link = nullptr;
  return link[0] ? link : nullptr;
}

// what is behind everything: the picture of the main screen, and over it
// the one of the beatmap while the song select is there, blurred as lazer
// blurs it. `zoom` and `drift` are what following the pointer makes of
// them.
static void draw_behind(menu *m, float zoom, aoku_vec2 drift, double time) {
  typedef struct {
    const canvas_image *image;
    float alpha, x;
    bool blurred;
  } layer;

  canvas *c = m->c;
  float w = (float)c->width;
  float h = (float)c->height;
  float unit = fminf(w / SCREEN_WIDTH, h / SCREEN_HEIGHT);
  float behind = tween_at(&m->behind, time);
  float in = tween_at(&m->swap, time);
  float out = 1 - tween_at(&m->gone, time);
  float fade = tween_at(&m->wall_fade, time);
  float wall_x = tween_at(&m->wall_x, time) * unit;
  float behind_x = tween_at(&m->behind_x, time) * unit;
  float sigma = tween_at(&m->sigma, time);
  const canvas_image *now = c->backdrop.texture ? &c->backdrop : nullptr;
  const canvas_image *was = c->previous.texture ? &c->previous : nullptr;
  // from the lowest up. one that hides those under it starts over.
  layer layers[4];
  uint32_t count = 0;

  // a picture that went is let go of once nothing shows it anymore.
  if (m->wall_gone.texture && fade <= 0) {
    canvas_image_free(c, &m->wall_gone);
  }

  if (c->previous.texture && out <= 0 && player_settled(m->player, time)) {
    canvas_image_free(c, &c->previous);
  }

  if (m->wall.texture) {
    layers[count++] = (layer){&m->wall, 1, wall_x, false};
  }

  if (m->wall_gone.texture && fade > 0) {
    layers[count++] = (layer){&m->wall_gone, fade, wall_x, false};
  }

  // a beatmap without a picture has lazer's own behind the song select.
  if (behind > 0 && !now) {
    now = canvas_spare_image(c, m->set.fallback);
  }

  if (behind > 0 && out > 0 && !was) {
    was = canvas_spare_image(c, m->set.fallback);
  }

  if (behind > 0 && now && now->texture) {
    if (behind * in >= 1) {
      count = 0;
    }

    layers[count++] = (layer){now, behind * in, behind_x, true};
  }

  if (behind > 0 && was && was->texture && out > 0) {
    if (behind * out >= 1) {
      count = 0;
    }

    layers[count++] = (layer){was, behind * out, behind_x, true};
  }

  // lazer has what is behind a screen larger by what it moves aside.
  zoom *= 1 + 2 * ASIDE * unit / w;

  float dawn = tween_at(&m->dawn, time);
  float light = lerp(lerp(1, 0.8f, tween_at(&m->dim, time)),
                     tween_at(&m->keep, time), behind) *
                tween_at(&m->gray, time) * dawn;

  // it comes out of black after an intro, and goes back to it as the
  // player leaves.
  if (dawn < 1) {
    civue_dl_fill(&c->list, (civue_rect){0, 0, w, h}, 0, rgb(0x000000, 1));
  }

  // one picture alone is dimmed by how much of it is drawn over the black
  // under it.
  if (count == 1 && layers[0].alpha >= 1) {
    canvas_cover_blurred(c, layers[0].image, light, zoom, drift.x + layers[0].x,
                         drift.y, layers[0].blurred ? sigma : 0);
    return;
  }

  for (uint32_t i = 0; i < count; i++) {
    canvas_cover_blurred(c, layers[i].image, layers[i].alpha, zoom,
                         drift.x + layers[i].x, drift.y,
                         layers[i].blurred ? sigma : 0);
  }

  if (count && light < 1) {
    civue_dl_fill(&c->list, (civue_rect){0, 0, w, h}, 0,
                  rgb(0x000000, 1 - light));
  }
}

// what is behind goes to how lazer shows it on the screen there is: as its
// song select does, as its loader does, or as the player set it for a
// play. what changes in the meantime is followed.
static void follow_look(menu *m, double time) {
  float dim = m->loader ? (float)loader_value(m->loader, LOADER_DIM) : 0.7f;
  float blur = m->loader ? (float)loader_value(m->loader, LOADER_BLUR) : 0;
  float keep = SELECT_LIGHT;
  float sigma = m->state == STATE_COVERED && m->set.select_blur &&
                    !(m->cover && select_revealed(m->cover))
                  ? SELECT_SIGMA
                  : 0;
  float gray = 1;
  float share = 1;
  double turn = 250;
  ease way = EASE_NONE;

  if (m->state == STATE_LOADING && m->loader) {
    bool user = loader_previews(m->loader);

    keep = user ? 1 - dim : SELECT_LIGHT;
    sigma = user ? blur * USER_BLUR : LOADER_SIGMA;
    gray = user ? 1 : LOADER_GRAY;
    share = m->entry && m->entry->restart && m->entry->quick ? 0 : 1;
    turn = 200;
  }
  else if (m->state == STATE_PLAYING) {
    keep = 1 - fmaxf(dim - (m->lighten ? BREAK_LIGHTEN : 0), 0);
    sigma = blur * USER_BLUR;
    share = PLAY_PARALLAX;
  }
  // after a play what is behind keeps how the player set it, as lazer's
  // Player leaves it to its results.
  else if (m->state == STATE_RESULTS && m->results) {
    results_look(m->results, &gray, &turn, &way);
    keep = m->after_play ? 1 - fmaxf(dim - (m->lighten ? BREAK_LIGHTEN : 0), 0)
                         : SELECT_LIGHT;
    sigma = RESULTS_SIGMA + (m->after_play ? blur * USER_BLUR : 0);
  }

  if (keep != m->keep.to) {
    tween_to(&m->keep, time, keep, 0, 800, EASE_OUT_QUINT);
  }

  if (sigma != m->sigma.to) {
    tween_to(&m->sigma, time, sigma, 0, 800, EASE_OUT_QUINT);
  }

  if (gray != m->gray.to) {
    tween_to(&m->gray, time, gray, 0, turn, way);
  }

  if (share != m->follow.to) {
    tween_to(&m->follow, time, share, 0, 1000, EASE_OUT_QUINT);
  }
}

// how far what is behind follows the pointer.
static float parallax_amount(const menu *m, double time) {
  float amount = m->set.parallax ? PARALLAX * m->set.parallax_scale : 0;

  return amount * tween_at(&m->follow, time);
}

// what the loader is told of what is around it.
static loader_place loader_place_of(const menu *m, const layout *l) {
  return (loader_place){
    .top = l->top,
    .logo_over = m->over == OVER_LOGO,
    .logo_held = m->pressed == OVER_LOGO,
    .focused = m->focused,
    .beat = m->beat.index,
    .since = m->beat.since,
    .length = m->beat.length,
    .level = level_of(m),
  };
}

// the logo of the loader stays where it is once the loader stops tracking
// it.
static void freeze_logo(menu *m, const layout *l, double time) {
  if (m->state < STATE_LOADING || !m->loader || loader_tracks(m->loader) ||
      isfinite(m->frozen_at)) {
    return;
  }

  m->frozen = loaded_logo(m, l->middle, l->unit, time);
  m->frozen_at = time;
}

void menu_draw(menu *m, double time, double song) {
  canvas *c = m->c;
  float w = (float)c->width;
  float h = (float)c->height;
  float elapsed = clampf((float)(time - m->drawn), 0, 100);

  m->elapsed = elapsed;
  m->remains = exiting(m, time, MENU_FADE, EASE_NONE);
  relight(m);
  settle_hold(m, time);

  // lazer's ButtonSystem takes the logo to the middle once more as it
  // exits, after the intro started to.
  if (time >= m->settle_at) {
    tween_to(&m->open, m->settle_at, 0, 0, 800, EASE_OUT_EXPO);
    m->settle_at = INFINITY;
  }

  // lazer goes back to its logo when nothing is done for a while, and its
  // pointer goes away.
  if (!m->idle && time - m->touched > IDLE) {
    m->idle = true;
    tween_to(&m->point_alpha, time, 0, 0, 250, EASE_OUT_QUINT);
    tween_to(&m->point, time, 0.6f, 0, 250, EASE_IN);

    if (m->state == STATE_TOP || m->state == STATE_PLAY) {
      to_logo(m, time, true);
    }
  }

  // lazer's MenuCursorContainer PopOut and PopIn, as the song select stops
  // providing a cursor and starts again.
  bool unpointed =
    m->cover && m->state == STATE_COVERED && select_revealed(m->cover);

  if (unpointed != m->unpointed) {
    m->unpointed = unpointed;

    if (unpointed) {
      tween_to(&m->point_alpha, time, 0, 0, 250, EASE_OUT_QUINT);
      tween_to(&m->point, time, 0.6f, 0, 250, EASE_IN);
    }
    else if (!m->idle) {
      tween_to(&m->point_alpha, time, 1, 0, 250, EASE_OUT_QUINT);
      tween_to(&m->point, time, 1, 0, 400, EASE_OUT_QUINT);
    }
  }

  // without a song, or with one that is paused, the logo beats once a
  // second, on the time of the screen.
  const aoku_beatmap *timed = m->paused ? nullptr : m->map;
  double heard = timed ? song : time;
  beat b = beat_at(timed, heard);

  m->beat = b;

  if (b.index != m->hopped) {
    m->hopped = b.index;

    if (b.index >= 0) {
      hop(m, time);

      // the logo is heard beating while the pointer is on it, where it
      // does something.
      if (m->over == OVER_LOGO && m->state != STATE_LEAVING &&
          m->state != STATE_LOADING) {
        m->sounds |= downbeat(&b) ? MENU_SOUND_DOWNBEAT : MENU_SOUND_BEAT;
      }
    }
  }

  follow_look(m, time);

  float amount = parallax_amount(m, time);
  aoku_vec2 drift = parallax(m, time, amount);

  // what the pointer turns from follows it, slowly, once it is far.
  if (m->turning && elapsed > 0) {
    float unit = fminf(w / SCREEN_WIDTH, h / SCREEN_HEIGHT);

    if (hypotf(m->pointer.x - m->point_from.x, m->pointer.y - m->point_from.y) >
        60 * unit) {
      float by = fminf(0.04f / elapsed, 1);

      m->point_from.x += (m->pointer.x - m->point_from.x) * by;
      m->point_from.y += (m->pointer.y - m->point_from.y) * by;
    }
  }

  // what moved under a still pointer is hovered too.
  feel(m, time);

  if (m->state != STATE_LEAVING) {
    hover(m, time);
  }
  else if (isfinite(m->farewell_at)) {
    lose_logo(m, time);
  }

  layout l = lay(m, time);

  freeze_logo(m, &l, time);

  tools t = tools_of(m, &l);

  if (m->set.volume != m->loud_to) {
    m->loud_to = m->set.volume;
    tween_to(&m->loud, time, clampf(m->loud_to, 0, 1), 0, 200, EASE_OUT_QUINT);
  }

  if (time >= m->narrow_at) {
    tween_to(&m->loud_wide, m->narrow_at, LOUD_NARROW, 0, 500, EASE_OUT_QUINT);
    m->narrow_at = INFINITY;
  }

  draw_behind(m, 1 + fabsf(amount), drift, time);

  beat lit = beat_at(timed, heard + 65);
  // lazer's logo starts for a beat before it is there.
  beat early = beat_at(timed, heard + DIP);

  bool covered = m->state >= STATE_COVERED;

  if (!covered) {
    sides(m, &lit, &l);
  }

  draw_band(m, &l, time);

  // the last of them first, each under the one before it.
  for (int32_t i = BTN_COUNT - 1; i >= 0; i--) {
    draw_button(m, i, &l, time);
  }

  // the song select, while it is over the screen or leaves it.
  if (m->cover &&
      (m->state == STATE_COVERED || select_presence(m->cover, time) > 0)) {
    select_draw(m->cover, time, l.top,
                (select_beat){b.index, b.since, b.length, b.meter});
  }

  // the loader over it, and the logo where its facade is now.
  if (m->loader && loader_shown(m->loader, time)) {
    loader_place p = loader_place_of(m, &l);

    loader_draw(m->loader, time, &p);
    l = lay(m, time);
  }

  if (m->leaving) {
    m->leaving(m->leaving_ctx, time);
  }

  // the results over them, until they are done leaving.
  if (m->results && results_shown(m->results, time)) {
    results_draw(m->results, time,
                 &(results_place){.top = l.top,
                                  .beat = m->beat.index,
                                  .since = m->beat.since,
                                  .length = m->beat.length,
                                  .level = level_of(m)});
  }

  if (m->beneath) {
    m->beneath(m->beneath_ctx, time, l.logo, l.radius / LOGO_RADIUS);
  }

  // lazer's logo leaves the main screen as it exits, for what is over it.
  bool farewell = isfinite(m->farewell_at);

  if (!farewell) {
    draw_logo(m, &l, &early, time);
  }

  if (!covered) {
    ticker(m, &l, time);
    draw_tip(m, &l, time);
    draw_supporter(m, &l, time);
  }

  draw_banner(m, &l, time);
  draw_toast(m, &l, time);

  // lazer's HoldToExitGameOverlay, the last of its main screen.
  float dark = tween_at(&m->hold, time) * HOLD_DARK * m->remains;

  if (dark > 0) {
    civue_dl_fill(&c->list, (civue_rect){0, 0, w, h}, 0, rgb(0x000000, dark));
  }

  if (farewell) {
    draw_logo(m, &l, &early, time);
  }

  // lazer's player is over a screen half as bright, and under the toolbar.
  float dimmed = tween_at(&m->dimmed, time);
  player_place place = place_of(m, &l);

  if (dimmed > 0) {
    civue_dl_fill(&c->list, (civue_rect){0, 0, w, h}, 0,
                  rgb(0x000000, 0.5f * dimmed));
  }

  player_draw(m->player, &place, time);

  if (m->overlay) {
    m->overlay(m->overlay_ctx, time);
  }

  draw_toolbar(m, &l, &t, time);

  if (m->topmost) {
    m->topmost(m->topmost_ctx, time);
  }

  dialog_draw(m->dialog, &(dialog_place){.unit = l.unit, .top = l.top}, time);

  float present = tween_at(&m->present, time);

  if (present < 1) {
    civue_dl_fill(&c->list, (civue_rect){0, 0, w, h}, 0,
                  (civue_color){0, 0, 0, 1 - present});
  }

  canvas_pointer(
    c, m->pointer, l.bar * m->set.cursor_size, tween_at(&m->point, time),
    tween_at(&m->point_turn, time) * (float)M_PI / 180,
    tween_at(&m->point_alpha, time), tween_at(&m->point_light, time));

  // the whole game fades as the player leaves, nearly to black, as lazer
  // keeps it there to go on updating.
  if (isfinite(m->farewell_at)) {
    float gone = clampf((float)((time - m->farewell_at) / m->farewell), 0, 1);

    civue_dl_fill(&c->list, (civue_rect){0, 0, w, h}, 0,
                  rgb(0x000000, 0.99f * gone));
  }
}

void menu_draw_pointer(menu *m, double time, float alpha, float scale) {
  layout l = lay(m, time);

  canvas_pointer(m->c, m->pointer, l.bar * m->set.cursor_size,
                 tween_at(&m->point, time) * scale,
                 tween_at(&m->point_turn, time) * (float)M_PI / 180,
                 tween_at(&m->point_alpha, time) * alpha,
                 tween_at(&m->point_light, time));
}

void menu_draw_under(menu *m, double time, bool lighten) {
  m->lighten = lighten;
  follow_look(m, time);

  float amount = parallax_amount(m, time);
  aoku_vec2 drift = parallax(m, time, amount);
  layout l = lay(m, time);

  draw_behind(m, 1 + fabsf(amount), drift, time);

  if (m->loader && loader_shown(m->loader, time)) {
    loader_place p = loader_place_of(m, &l);

    loader_draw(m->loader, time, &p);
  }
}

void menu_draw_over(menu *m, double time) {
  layout l = lay(m, time);

  if (l.logo_alpha > 0) {
    draw_logo(m, &l, &m->beat, time);
  }

  if (l.top > 0) {
    tools t = tools_of(m, &l);

    draw_toolbar(m, &l, &t, time);
  }
}

/* ========================================================================== */
/* the screen.                                                                */
/* ========================================================================== */

void menu_open(menu *m, double time, bool back) {
  if (!isfinite(m->thanked)) {
    m->thanked = time;
  }

  m->state = back ? STATE_TOP : STATE_LOGO;
  m->chosen = MENU_NONE;
  m->covered = false;
  m->unloaded = false;
  m->cornered = -INFINITY;
  tween_set(&m->corner, 0);
  m->opened = time;
  m->arrived = -INFINITY;
  m->over = OVER_NONE;
  m->pressed = OVER_NONE;
  m->tool = OVER_NONE;
  m->tool_pressed = OVER_NONE;
  m->sounds = 0;
  m->toast_until = 0;
  m->pulling = false;
  m->turning = 0;
  m->on_bar = false;
  m->touched = time;
  m->idle = false;
  m->closing = false;
  m->banner_shown = back;
  player_show(m->player, false, time);

  tween_set(&m->open, back ? 1 : 0);
  tween_set(&m->grow, 1);
  tween_set(&m->press, 1);
  tween_set(&m->flash, 0);
  tween_set(&m->back_x, 0);
  tween_set(&m->back_y, 0);
  tween_set(&m->area, back ? 1 : 0);
  tween_set(&m->band, back ? 1 : 0);
  tween_set(&m->bar, back ? 1 : 0);
  tween_set(&m->shade, 0);
  tween_set(&m->line, (float)m->ruleset);
  tween_set(&m->point, 1);
  tween_set(&m->point_turn, 0);
  tween_set(&m->point_alpha, 1);
  tween_set(&m->point_light, 0);
  tween_set(&m->banner, 1);
  tween_set(&m->banner_alpha, back ? 1 : 0);
  tween_set(&m->dimmed, 0);
  tween_set(&m->playing, 0);
  tween_set(&m->loud, clampf(m->set.volume, 0, 1));
  m->loud_to = m->set.volume;
  m->on_banner = false;
  m->banner_held = false;
  tween_set(&m->dim, back ? 1 : 0);
  tween_set(&m->behind, 0);
  tween_set(&m->behind_x, ASIDE);
  tween_set(&m->wall_x, 0);
  tween_set(&m->alive, 0);
  tween_set(&m->present, 0);
  tween_set(&m->shift, back ? -800 * m->c->height / SCREEN_HEIGHT : 0);
  tween_to(&m->alive, time, 1, 0, 500, EASE_OUT_QUINT);
  tween_to(&m->present, time, 1, 0, back ? 300 : 500, EASE_OUT_SINE);
  tween_to(&m->shift, time, 0, 0, back ? 300 : 1, EASE_OUT_QUINT);
  tween_set(&m->shown, 1);
  tween_set(&m->colour, 1);
  tween_set(&m->ripple, 1);
  tween_set(&m->dawn, 1);
  tween_set(&m->spin, 0);
  m->farewell_at = NAN;
  m->settle_at = INFINITY;
  tween_set(&m->hold, 0);
  m->holding = false;
  m->fired = false;
  m->remains = 1;

  for (uint32_t i = 0; i < BTN_COUNT; i++) {
    button *b = &m->buttons[i];
    bool out = back && KINDS[i].from <= STATE_TOP && KINDS[i].to >= STATE_TOP;

    *b = (button){.shown = out ? SHOWN_OUT : SHOWN_FOLDED};
    tween_set(&b->width, out ? 1 : 0);
    tween_set(&b->alpha, out ? 1 : 0);
    tween_set(&b->wide, 1);
    tween_set(&b->tall[0], 1);
  }

  for (uint32_t i = 0; i < TOOL_COUNT; i++) {
    tween_set(&m->tool_hover[i], 0);
    tween_set(&m->tool_flash[i], 0);
  }

  // a tip comes a moment after the screen, and goes by itself.
  m->tip = (uint32_t)time;
  m->tip_from = time + 600;
  m->tip_until = m->tip_from + 1000 + 80 * strlen(TIPS[m->tip % countof(TIPS)]);

  m->named = time;
}

void menu_open_intro(menu *m, double time, double logo, double logo_fade,
                     ease logo_ease, double behind_fade) {
  menu_open(m, time, false);
  // the screen and its logo are there already, the colors of the logo
  // come after it as lazer's OsuScreen gives them back.
  tween_set(&m->present, 1);
  tween_set(&m->alive, 1);
  tween_set(&m->shown, 0);
  tween_to(&m->shown, time, 1, fmax(logo - time, 0), logo_fade, logo_ease);
  tween_set(&m->colour, 0);
  tween_to(&m->colour, time, 1, 0, 300, EASE_OUT_QUINT);
  tween_set(&m->ripple, 0);
  tween_to(&m->ripple, time, 1, 0, 300, EASE_OUT_QUINT);
  tween_set(&m->dawn, 0);
  tween_to(&m->dawn, time, 1, 0, behind_fade, EASE_NONE);
  // lazer's MenuCursorContainer showing the pointer the intro hid.
  tween_set(&m->point_alpha, 0);
  tween_to(&m->point_alpha, time, 1, 0, 250, EASE_OUT_QUINT);
  tween_set(&m->point, 0.6f);
  tween_to(&m->point, time, 1, 0, 400, EASE_OUT_QUINT);
}

void menu_set_beneath(menu *m, menu_beneath *draw, void *ctx) {
  m->beneath = draw;
  m->beneath_ctx = ctx;
}

void menu_set_farewell(menu *m, double length) {
  m->farewell = length;
}

double menu_farewell_at(const menu *m) {
  return m->farewell_at;
}

bool menu_exit(menu *m, double time) {
  if (isfinite(m->farewell_at)) {
    return true;
  }

  if (m->state > STATE_PLAY) {
    return false;
  }

  exit_menu(m, time);
  return true;
}

float menu_hold_volume(const menu *m, double time) {
  return 1 - tween_at(&m->hold, time) * HOLD_DARK;
}

dialog *menu_dialog(const menu *m) {
  return m->dialog;
}

bool menu_asking(const menu *m) {
  return dialog_shown(m->dialog);
}

void menu_set_cover(menu *m, song_select *s) {
  m->cover = s;
}

bool menu_covered(const menu *m) {
  return m->state >= STATE_COVERED;
}

void menu_set_loader(menu *m, loader *l) {
  m->loader = l;
}

void menu_focus(menu *m, bool focused) {
  m->focused = focused;
}

bool menu_loading(const menu *m) {
  return m->state == STATE_LOADING;
}

// how large the logo is now, as lazer scales it.
static float logo_scale(const menu *m, const layout *l, double time) {
  float held = tween_at(&m->grow, time) * tween_at(&m->press, time);

  return l->radius / (LOGO_RADIUS * l->unit * fmaxf(held, 0.01f));
}

// what holds the logo lets go of it.
static void let_logo_go(menu *m, double time) {
  m->over = OVER_NONE;
  m->pressed = OVER_NONE;
  m->pulling = false;
  tween_set(&m->back_x, 0);
  tween_set(&m->back_y, 0);
  tween_to(&m->grow, time, 1, 0, 500, EASE_OUT_ELASTIC);
  tween_to(&m->press, time, 1, 0, 500, EASE_OUT_ELASTIC);
}

void menu_load_play(menu *m, const loader_entry *e, double time) {
  layout l = lay(m, time);
  // lazer's LogoArriving, resuming when back from the play.
  bool resuming = m->state == STATE_PLAYING || m->state == STATE_RESULTS;
  float size = logo_scale(m, &l, time);

  if (!m->loader) {
    return;
  }

  if (m->state == STATE_COVERED) {
    select_suspend(m->cover, time);
  }

  // lazer's loader starting a play over hides the overlays, the toolbar
  // the results showed with them.
  if (m->state == STATE_RESULTS) {
    tween_to(&m->bar, time, 0, 0, 500, EASE_OUT_QUINT);
  }

  if (resuming && !isfinite(m->frozen_at)) {
    m->frozen = loaded_logo(m, l.middle, l.unit, time);
  }

  m->entry = e;
  m->state = STATE_LOADING;
  m->unloaded = false;
  m->logo_from = resuming ? m->frozen : l.logo;
  m->frozen_at = INFINITY;
  m->track_at = time + (resuming ? 0 : 250);
  m->track_for = resuming ? 0 : 500;
  let_logo_go(m, time);
  tween_set(&m->logo_move, 0);

  if (!resuming) {
    tween_to(&m->logo_move, time, 1, 0, LOADER_MOVE, EASE_OUT_QUINT);
  }

  tween_set(&m->logo_size, size);
  tween_to(&m->logo_size, time, LOADER_LOGO, 0, LOADER_MOVE, EASE_OUT_QUINT);
  tween_set(&m->logo_alpha, l.logo_alpha);
  tween_to(&m->logo_alpha, time, 1, 0, 350, EASE_NONE);
  loader_open(m->loader, e, time);
  follow_look(m, time);
}

// back to the song select from what was over it: lazer's song select moves
// a logo that is there to its corner, and brings one that is not in it.
static void to_select(menu *m, double time) {
  layout l = lay(m, time);
  float size = logo_scale(m, &l, time);
  float alpha = l.logo_alpha;

  m->state = STATE_COVERED;
  m->unloaded = true;
  m->logo_from = l.logo;
  let_logo_go(m, time);
  tween_set(&m->logo_move, alpha > 0.8f ? 0 : 1);
  tween_to(&m->logo_move, time, 1, 0, 400, EASE_OUT_QUINT);
  tween_set(&m->logo_size, alpha > 0.8f ? size : 0.2f);
  tween_to(&m->logo_size, time, CORNER_SIZE, 0, 240, EASE_OUT_QUINT);
  tween_set(&m->logo_alpha, alpha > 0.8f ? alpha : 0);
  tween_to(&m->logo_alpha, time, 1, 0, 240, EASE_OUT_QUINT);
  tween_to(&m->bar, time, 1, 0, 500, EASE_OUT_QUINT);
  follow_look(m, time);
}

void menu_unload(menu *m, double time) {
  if (m->state == STATE_LOADING) {
    to_select(m, time);
  }
}

void menu_set_results(menu *m, results *r) {
  m->results = r;
}

void menu_show_results(menu *m, const results_entry *e, double time) {
  if (!m->results) {
    return;
  }

  m->after_play = m->state != STATE_COVERED;
  let_logo_go(m, time);

  // lazer's song select lets go of its logo, which any other screen fades
  // where it is.
  if (m->state == STATE_COVERED) {
    layout l = lay(m, time);

    select_suspend(m->cover, time);
    m->frozen = l.logo;
    m->frozen_at = -INFINITY;
    tween_set(&m->logo_size, logo_scale(m, &l, time));
    tween_set(&m->logo_alpha, l.logo_alpha);
    tween_to(&m->logo_alpha, time, 0, 0, 300, EASE_OUT_QUINT);
  }

  // they are no screen to hide the toolbar for.
  m->state = STATE_RESULTS;
  m->unloaded = false;
  tween_to(&m->bar, time, 1, 0, 500, EASE_OUT_QUINT);
  results_open(m->results, e, time);
  follow_look(m, time);
}

void menu_close_results(menu *m, double time) {
  if (m->state == STATE_RESULTS) {
    to_select(m, time);
  }
}

bool menu_results(const menu *m) {
  return m->state == STATE_RESULTS;
}

void menu_play(menu *m, double time, bool alone) {
  layout l = lay(m, time);
  float size = logo_scale(m, &l, time);

  let_logo_go(m, time);

  // a play without the loader has what is behind it as it is in a play
  // already.
  if (alone || m->state != STATE_LOADING) {
    m->state = STATE_PLAYING;
    m->covered = true;
    m->cornered = -INFINITY;
    m->frozen_at = -INFINITY;
    m->lighten = false;
    tween_set(&m->logo_alpha, 0);
    tween_set(&m->bar, 0);
    tween_set(&m->behind, 1);
    tween_set(&m->behind_x, 0);
    tween_set(&m->dim, 1);
    follow_look(m, time);
    tween_set(&m->keep, m->keep.to);
    tween_set(&m->sigma, m->sigma.to);
    tween_set(&m->gray, m->gray.to);
    tween_set(&m->follow, m->follow.to);
    return;
  }

  freeze_logo(m, &l, time);
  m->state = STATE_PLAYING;
  // lazer's LogoSuspending, and the toolbar goes for the play.
  tween_to(&m->logo_alpha, time, 0, 0, 150, EASE_OUT_QUINT);
  tween_to(&m->logo_size, time, size * 0.8f, 0, 600, EASE_OUT_QUINT);
  tween_to(&m->bar, time, 0, 0, 500, EASE_OUT_QUINT);
  follow_look(m, time);
}

void menu_open_covered(menu *m, double time) {
  menu_open(m, time, true);

  for (uint32_t i = 0; i < BTN_COUNT; i++) {
    button *b = &m->buttons[i];

    b->shown = SHOWN_FOLDED;
    tween_set(&b->width, 0);
    tween_set(&b->alpha, 0);
  }

  m->state = STATE_COVERED;
  m->covered = true;
  m->cornered = time;
  m->banner_shown = false;
  tween_set(&m->banner_alpha, 0);
  tween_set(&m->area, 0);
  tween_set(&m->band, 0);
  tween_set(&m->dim, 1);
  tween_set(&m->behind, 1);
  tween_set(&m->follow, 1);
  tween_set(&m->behind_x, 0);
  tween_set(&m->wall_x, -ASIDE);
  tween_set(&m->alive, 0);
  tween_set(&m->corner, 0);
  tween_to(&m->corner, time, 1, 0, LOGO_CORNER, EASE_OUT_QUINT);
}

void menu_uncover(menu *m, double time) {
  if (m->state != STATE_COVERED) {
    return;
  }

  m->covered = false;
  m->cornered = time + LOGO_BACK;
  m->touched = time;
  m->over = OVER_NONE;
  m->pressed = OVER_NONE;
  m->pulling = false;
  tween_to(&m->corner, time, 0, 0, LOGO_BACK, EASE_OUT);
  tween_set(&m->alive, 0);
  tween_to(&m->alive, time, 1, LOGO_BACK, 300, EASE_OUT_QUINT);
  tween_set(&m->open, 1);
  tween_set(&m->back_x, 0);
  tween_set(&m->back_y, 0);
  tween_to(&m->dim, time, 1, 0, 500, EASE_OUT_SINE);
  tween_to(&m->behind, time, 0, 0, BEHIND, EASE_OUT_EXPO);
  tween_to(&m->behind_x, time, ASIDE, 0, BEHIND, EASE_OUT_EXPO);
  tween_to(&m->wall_x, time, 0, 0, BEHIND, EASE_OUT_EXPO);
  turn_to(m, STATE_PLAY, time);
}

menu_action menu_chosen(const menu *m, double time) {
  double wait = isfinite(m->farewell_at) ? m->farewell : LEAVE;

  return m->state == STATE_LEAVING && time >= m->left + wait ? m->chosen
                                                             : MENU_NONE;
}

float menu_presence(const menu *m, double time) {
  return tween_at(&m->present, time);
}

uint32_t menu_sounds(menu *m) {
  uint32_t sounds = m->sounds;
  uint32_t played = player_sounds(m->player);

  // the buttons of the player sound as any button of lazer.
  if (played & PLAYER_SOUND_HOVER) {
    sounds |= MENU_SOUND_BUTTON_HOVER;
  }

  if (played & PLAYER_SOUND_SELECT) {
    sounds |= MENU_SOUND_BUTTON;
  }

  m->sounds = 0;
  return sounds;
}

void menu_set(menu *m, const menu_settings *s) {
  m->set = *s;
}

void menu_load(menu *m, const aoku_beatmap *b, double time) {
  m->map = b;
  m->named = time;
  tween_set(&m->swap, 0);
  tween_to(&m->swap, time, 1, 0, SWAP_IN, EASE_OUT_QUINT);
  tween_set(&m->gone, 0);
  tween_to(&m->gone, time, 1, 0, SWAP_OUT, EASE_NONE);
}

void menu_background(menu *m, canvas_image image, double time) {
  bool was = m->wall.texture != 0;

  canvas_image_free(m->c, &m->wall_gone);
  m->wall_gone = m->wall;
  m->wall = image;
  tween_set(&m->wall_fade, was ? 1 : 0);
  tween_to(&m->wall_fade, time, 0, 0, SWAP, EASE_OUT_QUINT);
}

menu *menu_new(canvas *c) {
  menu *m = calloc(1, sizeof *m);

  if (!m) {
    return nullptr;
  }

  m->c = c;
  m->player = player_new(c);
  m->dialog = dialog_new(c);

  if (!m->player || !m->dialog) {
    player_free(m->player);
    dialog_free(m->dialog);
    free(m);
    return nullptr;
  }

  logo_pictures(m);

  if (c->width && c->height) {
    name_for(m, fminf((float)c->width / SCREEN_WIDTH,
                      (float)c->height / SCREEN_HEIGHT));
  }

  // off the surface until the pointer is known to be on it.
  m->pointer = (aoku_vec2){-1000, -1000};
  m->over = OVER_NONE;
  m->tool = OVER_NONE;
  m->tool_pressed = OVER_NONE;
  m->set = (menu_settings){.parallax = true,
                           .parallax_scale = 1,
                           .tips = true,
                           .cursor_size = 1,
                           .volume = 1,
                           .player = "Guest",
                           .hold_delay = 200};
  m->named = -INFINITY;
  m->drawn = -INFINITY;
  m->bars_drawn = -INFINITY;
  m->bars_heard = -INFINITY;
  m->tri_drawn = -INFINITY;
  m->thanked = -INFINITY;
  m->hopped = INT32_MIN;
  m->beaten = INT32_MIN;
  m->lit = INT32_MIN;
  m->adjust = LOUD;
  m->squeeze = 1;
  m->cover_at = -INFINITY;
  m->cover_from[0] = 1;
  m->cover_to[0] = 1;
  m->banner_on = -1;
  m->banner_off = -1;
  m->banner_clicked = -INFINITY;
  m->beat = (beat){.length = 1000, .meter = 4};
  m->tri_beat = INT32_MIN;
  m->tri_velocity = 1;
  m->tri_seed = (uint32_t)time(nullptr);

  for (uint32_t i = 0; i < countof(m->triangles); i++) {
    tri_spawn(m, &m->triangles[i], true);
  }

  tween_set(&m->swap, 1);
  tween_set(&m->gone, 1);
  tween_set(&m->keep, SELECT_LIGHT);
  tween_set(&m->gray, 1);
  tween_set(&m->follow, 1);
  m->focused = true;
  m->frozen_at = INFINITY;
  tween_set(&m->loud_wide, LOUD_NARROW);
  m->narrow_at = INFINITY;
  m->farewell_at = NAN;
  m->settle_at = INFINITY;
  m->remains = 1;
  menu_open(m, 0, false);
  return m;
}

void menu_free(menu *m) {
  if (!m) {
    return;
  }

  canvas_image_free(m->c, &m->wall);
  canvas_image_free(m->c, &m->wall_gone);
  canvas_image_free(m->c, &m->light_bars);
  canvas_image_free(m->c, &m->light_sides);
  canvas_image_free(m->c, &m->light_daily);
  canvas_image_free(m->c, &m->light_state);
  canvas_image_free(m->c, &m->logo_shadow);

  for (uint32_t i = 0; i < NAME_LEVELS; i++) {
    canvas_image_free(m->c, &m->names[i]);
  }

  player_free(m->player);
  dialog_free(m->dialog);
  free(m);
}

bool menu_wants_settings(menu *m) {
  bool asked = m->configure;

  m->configure = false;
  return asked;
}

void menu_settings_shown(menu *m, bool open, double time) {
  tween_to(&m->configuring, time, open ? 1 : 0, 0, 200, EASE_OUT_QUINT);
}

void menu_say(menu *m, const char *text, double time) {
  toast(m, time, text);
}

bool menu_wants_login(menu *m) {
  bool asked = m->login_asked;

  m->login_asked = false;
  return asked;
}

void menu_login_shown(menu *m, bool open, double time) {
  m->logged = open;
  tween_to(&m->logging, time, open ? 1 : 0, 0, 200, EASE_OUT_QUINT);
  dim_under(m, time);
}

void menu_blocked(menu *m, bool blocked, double time) {
  m->blocked = blocked;
  dim_under(m, time);
}

void menu_logo(menu *m, aoku_vec2 at, float radius, float alpha, float light,
               double time) {
  logo_body(m,
            &(logo_look){.at = at,
                         .radius = radius,
                         .alpha = alpha,
                         .colour = alpha,
                         .ripple = 1,
                         .light = light},
            &m->beat, time);
}

float menu_toolbar(const menu *m, double time) {
  return lay(m, time).top;
}

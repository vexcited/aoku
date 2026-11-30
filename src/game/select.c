#include "select.h"

#include "clipboard.h"
#include "countries.h"
#include "gpu.h"
#include "online.h"
#include "ranks.h"
#include "scroll.h"
#include "shapes.h"
#include "spinner.h"
#include "stars.h"
#include "tween.h"

#include <CoreFoundation/CoreFoundation.h>
#include <aoku/difficulty.h>
#include <aoku/performance.h>
#include <ctype.h>
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdcountof.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

// lazer's screens are 1024 by 768 units at least, under the toolbar.
static constexpr float SCREEN_WIDTH = 1024;
static constexpr float SCREEN_HEIGHT = 768;
static constexpr float FOOTER = 50;
// the columns of the screen: the wedges on the left, the list on the right.
// how far below the top the list starts, and its middle.
static constexpr float LIST_TOP = 136;
// how high the list is between the filter and the footer.
static constexpr float LIST_HEIGHT = SCREEN_HEIGHT - FOOTER - LIST_TOP - 5;
static constexpr float HALF = 384;
static constexpr float SET_HEIGHT = 72;
static constexpr float MAP_HEIGHT = 45;
static constexpr float CORNER = 10;
// where the wedge of the difficulty starts and ends, from the top of the
// screen, the one of the title above it.
static constexpr float DIFFICULTY_TOP = 120;
static constexpr float TITLE_BOTTOM = 203;
static constexpr float ROW = 50;
static constexpr float ROW_PITCH = 54;
// how wide a nub of the star slider is.
static constexpr float NUB = 34.8f;
// lazer's global beatmap follows the selection this long after it.
static constexpr double DEBOUNCE = 150;
// lazer's REVEAL_BACKGROUND_DELAY, how long a press is held before only the
// background is left.
static constexpr double REVEAL = 200;
// the pictures of the sets kept: lazer lets go of those off the screen, about
// a dozen show at once.
static constexpr uint32_t THUMBS = 32;
static constexpr uint32_t LIGHTS = 64;
static constexpr uint32_t HITS = 512;
static constexpr uint32_t TIPS = 128;
static constexpr uint32_t QUEUE = 16;
// the players whose avatars are kept.
static constexpr uint32_t AVATARS = 16;
static constexpr uint32_t TEAMS = 32;
static constexpr uint32_t FLAGS = 64;
static constexpr float BEST = 112;
static constexpr uint32_t ASKS = 8;
static constexpr uint32_t QUERY = 128;

// lazer's blue scheme, of hue 200, and the colours of OsuColour.
static constexpr uint32_t BACKGROUND1 = 0x5c6970;
static constexpr uint32_t BACKGROUND2 = 0x454f54;
static constexpr uint32_t BACKGROUND3 = 0x394246;
static constexpr uint32_t BACKGROUND4 = 0x2e3538;
static constexpr uint32_t BACKGROUND5 = 0x22282a;
static constexpr uint32_t BACKGROUND6 = 0x171a1c;
static constexpr uint32_t CONTENT2 = 0xdbe9f0;
static constexpr uint32_t LIGHT1 = 0xb8d3e0;
static constexpr uint32_t LIGHT2 = 0xa6c8d9;
static constexpr uint32_t LIGHT4 = 0x4c90b2;
static constexpr uint32_t HIGHLIGHT = 0x66ccff;
static constexpr uint32_t COLOUR0 = 0x99ddff;
static constexpr uint32_t FOREGROUND = 0x8f9ca3;
static constexpr uint32_t YELLOW = 0xffcc22;
static constexpr uint32_t LIME = 0xb2ff66;
static constexpr uint32_t PURPLE = 0x8c66ff;
static constexpr uint32_t RED = 0xff6666;
static constexpr uint32_t ORANGE = 0xffd966;
static constexpr uint32_t SELECTED = 0x4ebfff;
// lazer's footer keeps a scheme of its own, of hue 160, and takes that of
// the mod select, of hue 125, while it is shown.
// lazer's footer is Blue until its first overlay closes, Aquamarine then
// for as long as the game runs, Green while the mod select is shown.
static constexpr uint32_t FOOTER5 = 0x222a28;
static constexpr uint32_t OVERLAY5 = 0x222a23;
static bool aquamarine;
static constexpr uint32_t ORANGE2 = 0xebc247;
static constexpr civue_color WHITE = {1, 1, 1, 1};

static constexpr float GROUP_HEIGHT = 54;
static constexpr float STANDALONE_HEIGHT = 72;
static constexpr float SPACING = 3;

typedef enum : uint8_t {
  ITEM_GROUP,
  ITEM_SET,
  ITEM_MAP,
} item_kind;

// what lazer's carousel shows: a group, a set of a group, or a beatmap of a
// group, alone when sets are not kept together.
typedef struct {
  item_kind kind;
  bool visible, expanded;
  // the group it is in, -1 for none.
  int32_t group;
  // the set and the beatmap, in the library.
  uint32_t set, map;
  // how many sets or beatmaps a group has.
  uint32_t nested;
  float y, height;
} item;

// how a score of the leaderboard is: lit under the pointer, its place
// shown over its avatar, and where lazer's triangles of its right part are
// rising, from `seed`.
typedef struct {
  tween lit, overlay;
  float tx[8], ty[8], speed[8];
  uint32_t seed;
  double moved;
} row_state;

// how a panel of the list is.
typedef struct {
  float y;
  bool placed;
  double born, gone;
  tween x, hover, flash, chosen, keyed, open;
  // lazer's StarRatingDisplay of a beatmap, going to its stars with the
  // mods.
  tween stars;
  // the white tab of an open set, and its arrow. a group has only the
  // chevron.
  tween tab, arrow;
} panel;

typedef enum : uint8_t {
  LOOK_PLAIN,
  LOOK_STARS,
  LOOK_STATUS,
  LOOK_RANK,
} group_look;

// lazer's GroupDefinition, the same as any other of its title in any case.
typedef struct {
  char title[128];
  int32_t order;
  // its panel, coloured by the stars, the status or the rank in `value`.
  group_look look;
  int32_t value;
  uint64_t key;
} group;

// what lazer's carousel selects or has the keys on: a group, or a set or a
// beatmap of a group, by the key of the group, 0 for none.
typedef struct {
  bool some;
  item_kind kind;
  uint64_t group;
  uint32_t id;
} model;

// a beatmap of a group.
typedef struct {
  uint32_t group, map;
} pair;

// a beatmap of a collection.
typedef struct {
  char md5[33];
  uint32_t collection;
} held;

typedef struct {
  // the maps of the set, from s->order.
  uint32_t first, count;
  // what lazer's sorting takes of its beatmaps not hidden, if any.
  bool any;
  double bpm, length;
  int64_t played;
} set_info;

// a picture of a set for its panel, made on a thread of its own.
typedef struct {
  char hash[65];
  canvas_image image;
  uint64_t used;
  double came;
} thumb;

typedef struct {
  char hash[65];
  uint8_t *rgba;
  uint32_t w, h;
} decoded;

// what a click finds: the last drawn is on top.
typedef struct {
  int32_t id;
  civue_rect r;
  float lean;
} hit;

// what the pointer can rest on for a tooltip, as lazer's IHasTooltip and
// IHasCustomTooltip are: the length and the tempo of the title, its mapper,
// of a score its place, its flag, its date, its mods and itself, and of
// the bar of the mods on its badge, the count of them and each of them,
// each of the difficulty, the button of a collection to hold the beatmap
// and each half of the stars. `arg` is which score, for a mod of a score
// eight times that and which of its acronyms, for a mod on which one, for
// the difficulty its circle size, approach rate, accuracy or drain, which
// collection, and 1 for the upper half of the stars. TIP_FULL is lazer's
// TruncatingSpriteText, the whole of what is cut short: the name of the
// difficulty at 0, a dropdown from 1, the creator at 64, the source at 65
// and the player of a score from 1024.
typedef enum : uint8_t {
  TIP_NONE,
  TIP_LENGTH,
  TIP_BPM,
  TIP_MAPPER,
  TIP_PLACE,
  TIP_FLAG,
  TIP_TEAM,
  TIP_DATE,
  TIP_SCORE,
  TIP_MOD,
  TIP_UNRANKED,
  TIP_MODS,
  TIP_MOD_ON,
  TIP_ATTRIBUTE,
  TIP_HOLD,
  TIP_STARS,
  TIP_FULL,
} tip_kind;

typedef struct {
  tip_kind kind;
  uint32_t arg;
} tip;

// where one is: over `at`, only while the pointer is on what has its id.
typedef struct {
  hit at;
  tip what;
} tip_spot;

// one of lazer's Triangles of the DrawableRank of a tooltip, in its 64 by
// 32: the middle of its top across it, its top down it, how large it is
// and its colour.
typedef struct {
  float x, y, scale;
  civue_color color;
} pill_triangle;

// where the pointer was when, in units of the window.
typedef struct {
  double time;
  aoku_vec2 at;
} tip_seen;

// lazer's PerformanceStatisticRow rates a score that kept no pp on a
// thread: the one it is of, what it is read with, and what came of it.
typedef struct {
  pthread_t thread;
  bool running, ready;
  atomic_bool done;
  uint8_t id[16];
  char path[2048];
  aoku_mods mods;
  aoku_score_state state;
  double pp;
} pp_job;

enum {
  HIT_NONE = -1,
  HIT_BACK,
  HIT_MODS,
  HIT_RANDOM,
  HIT_OPTIONS,
  HIT_DETAILS,
  HIT_RANKING,
  // the dropdowns, in the order of `drop`.
  HIT_SCOPE,
  HIT_ORDER,
  HIT_SORT,
  HIT_GROUP,
  HIT_COLLECTION,
  HIT_MOD_FILTER,
  HIT_SEARCH,
  HIT_SLIDER,
  HIT_CONVERTS,
  // why the leaderboard shows no score, when lazer makes a button of it.
  HIT_WHY,
  // the links of the title wedge.
  HIT_TITLE,
  HIT_ARTIST,
  HIT_MAPPER,
  HIT_FAVOURITE,
  // those of the metadata, its tags then those players gave, and the buttons
  // of both listing what their line left out.
  HIT_CREATOR,
  HIT_SOURCE,
  HIT_MORE_TAGS,
  HIT_MORE_USER_TAGS,
  HIT_TAG,
  HIT_USER_TAG = HIT_TAG + 64,
  HIT_MENU = HIT_USER_TAG + 64,
  // the choices of the dropdown open.
  HIT_ITEM,
  HIT_LEFT = HIT_ITEM + 256,
  HIT_LIST,
  // lazer's InputBlockingContainer, as its WedgeBackground is: no press on
  // it reaches the screen or the list. the wheel goes on to what is under
  // it.
  HIT_BLOCK,
  // what is lit when the pointer is on it.
  HIT_CONTROLS,
  // the entries of the menu of a panel, of its submenu, the buttons of the
  // options, the menu and the options themselves.
  HIT_ENTRY = 1 << 10,
  HIT_SUB = HIT_ENTRY + 64,
  HIT_OPTION = HIT_ENTRY + 256,
  HIT_CONTEXT = HIT_ENTRY + 512,
  HIT_POPOVER,
  // the buttons of the collections in their menu.
  HIT_HOLD = 1 << 11,
  // the scores, then the panels of the list, by their place.
  HIT_SCORE = 1 << 12,
  HIT_PANEL = 1 << 13,
};

// what a press scrolls once it moves: the list, the menu of a dropdown or
// the submenu of a panel.
typedef enum : uint8_t {
  GRAB_NONE,
  GRAB_LIST,
  GRAB_MENU,
  GRAB_SUB,
  GRAB_BOARD,
} grab;

typedef enum : int8_t {
  DROP_NONE = -1,
  DROP_SCOPE,
  DROP_ORDER,
  DROP_SORT,
  DROP_GROUP,
  DROP_COLLECTION,
  DROP_COUNT,
} drop;

typedef struct {
  const char *label;
  // what lazer shows, and what its game.ini says.
  const char *const *shown;
  const char *const *named;
  uint32_t count;
} drop_kind;

static const char *const SORTS_SHOWN[] = {
  "Artist",      "Author",         "BPM",        "Date Added",
  "Date Ranked", "Date Submitted", "Difficulty", "Last Played",
  "Length",      "Source",         "Title",
};
static const char *const SORTS[] = {
  "Artist",     "Author",        "BPM",        "DateAdded",
  "DateRanked", "DateSubmitted", "Difficulty", "LastPlayed",
  "Length",     "Source",        "Title",
};
static const char *const GROUPS_SHOWN[] = {
  "None",          "Artist",        "Author",      "BPM",
  "Collections",   "Date Added",    "Date Ranked", "Difficulty",
  "Favourites",    "Last Played",   "Length",      "My Maps",
  "Rank Achieved", "Ranked Status", "Source",      "Title",
};
static const char *const GROUPS[] = {
  "None",         "Artist",       "Author",     "BPM",
  "Collections",  "DateAdded",    "DateRanked", "Difficulty",
  "Favourites",   "LastPlayed",   "Length",     "MyMaps",
  "RankAchieved", "RankedStatus", "Source",     "Title",
};
static const char *const SCOPES_SHOWN[] = {"Local", "Global", "Country",
                                           "Friend", "Team"};
static const char *const SCOPES[] = {"Local", "Global", "Country", "Friends",
                                     "Team"};
static const char *const ORDERS_SHOWN[] = {"Score", "Accuracy", "Max Combo",
                                           "Misses", "Date"};
static const char *const ORDERS[] = {"Score", "Accuracy", "MaxCombo", "Misses",
                                     "Date"};

static const drop_kind DROPS[DROP_COUNT] = {
  [DROP_SCOPE] = {"Scope", SCOPES_SHOWN, SCOPES, countof(SCOPES)},
  [DROP_ORDER] = {"Sort", ORDERS_SHOWN, ORDERS, countof(ORDERS)},
  [DROP_SORT] = {"Sort", SORTS_SHOWN, SORTS, countof(SORTS)},
  [DROP_GROUP] = {"Group", GROUPS_SHOWN, GROUPS, countof(GROUPS)},
  [DROP_COLLECTION] = {"Collection", nullptr, nullptr, 0},
};

enum {
  SORT_ARTIST,
  SORT_AUTHOR,
  SORT_BPM,
  SORT_ADDED,
  SORT_RANKED,
  SORT_SUBMITTED,
  SORT_DIFFICULTY,
  SORT_PLAYED,
  SORT_LENGTH,
  SORT_SOURCE,
  SORT_TITLE,
};

enum {
  GROUPING_NONE,
  GROUPING_ARTIST,
  GROUPING_AUTHOR,
  GROUPING_BPM,
  GROUPING_COLLECTIONS,
  GROUPING_ADDED,
  GROUPING_RANKED,
  GROUPING_DIFFICULTY,
  GROUPING_FAVOURITES,
  GROUPING_PLAYED,
  GROUPING_LENGTH,
  GROUPING_MINE,
  GROUPING_RANK,
  GROUPING_STATUS,
  GROUPING_SOURCE,
  GROUPING_TITLE,
};

enum {
  ORDER_SCORE,
  ORDER_ACCURACY,
  ORDER_COMBO,
  ORDER_MISSES,
  ORDER_DATE,
};

// the buttons of the footer, as lazer's ScreenFooter has them for its song
// select.
typedef struct {
  const char *text;
  canvas_icon_kind icon;
  uint32_t color;
} footer_kind;

static const footer_kind FOOTERS[] = {
  {"Mods", ICON_SWAP, LIME},
  {"Random", ICON_SHUFFLE, HIGHLIGHT},
  {"Options", ICON_COG, PURPLE},
};

typedef struct {
  float u, top, w, h;
  // how wide the screen is, in units, and its columns: the wedges on the
  // left, the list on the right.
  float sw, lw, rw;
  // where its left edge is, in pixels, moved while it is wider than the
  // window.
  float ox;
} frame;

// an avatar asked of the site on a thread of its own, which frees it when
// the screen has gone before it came.
typedef enum : uint32_t {
  AVATAR_ASKING,
  AVATAR_CAME,
  AVATAR_LEFT,
} avatar_state;

typedef struct {
  _Atomic(uint32_t) state;
  char url[512];
  uint8_t *rgba;
  uint32_t w, h;
} avatar_ask;

// the avatar of a player, while it is asked for, then when it came.
typedef struct {
  int64_t id;
  avatar_ask *ask;
  canvas_image image;
  double came;
} avatar;

// lazer's HighlightType of a score.
typedef enum : uint8_t {
  LIGHT_NONE,
  LIGHT_OWN,
  LIGHT_FRIEND,
} light_kind;

// a score of the internet: lazer's SoloScoreInfo as a play, and what a
// play of the library has not. its place is 0 when the site gave none.
typedef struct {
  library_play play;
  uint32_t place;
  int64_t team_id;
  char team[512], team_name[128];
  light_kind light;
} net_score;

// lazer's GetScoresRequest on a thread of its own, which frees it when
// another was asked before it came.
typedef struct {
  _Atomic(uint32_t) state;
  select_fetch *fetch;
  char *access;
  size_t access_size;
  int64_t beatmap;
  online_scope scope;
  char mods[AOKU_MOD_COUNT][4];
  uint32_t nmods;
  online_reply reply;
  online_board board;
} board_ask;

struct song_select {
  canvas *c;
  library *l;
  const storage *store;
  select_settings set;

  // the maps of each set, from the easiest.
  uint32_t *order;
  set_info *sets;
  // the beatmaps the filter leaves in the order of the list, and how many
  // the list has.
  uint32_t *matched;
  uint32_t nmatched, matches;
  // the groups they are in.
  group *groups;
  uint32_t ngroups, groups_room;
  pair *pairs;
  uint32_t npairs, pairs_room;
  held *held;
  uint32_t nheld, held_room;
  // the rank of the best play of each beatmap, and which play it is.
  int32_t *ranks;
  uint32_t *best;
  // the list, and a panel for each of it.
  item *items;
  panel *panels;
  uint32_t nitems, items_room;
  // lazer's BeatmapSetsGroupedTogether.
  bool together;
  float extent;

  // the beatmap selected and its group, the one heard.
  int32_t selected, current;
  uint64_t selected_group;
  // lazer's ExpandedBeatmapSet and its group, and its ExpandedGroup.
  int64_t expanded;
  uint64_t expanded_group, open_group;
  // what the keys are on.
  model key;
  double changed;
  bool previewed;
  // the beatmaps random went to, and the selections it left.
  bool *visited;
  model history[64];
  uint32_t nhistory;
  bool random_permutation;
  // how the list is grouped, the collection it shows, -1 for all, and the
  // set it shows alone, -1 for none.
  int32_t group_by, collection, scoped;
  // the collection chosen, found again by its id as they change.
  bool by_collection;
  uint8_t collection_id[16];
  char (*kept)[33];
  uint32_t nkept;
  // a number searched alone, -1 for none.
  int32_t number;

  float scroll, scroll_to;
  // how far the menu of a dropdown is scrolled, heads for and goes.
  float menu_scroll, menu_scroll_to, menu_extent;
  scroll_motion menu_motion;
  // the mods on, and the stars of the beatmaps with them. the wedge shows
  // those of the beatmap selected.
  aoku_mods mods;
  stars *rated;
  tween wedge_stars;
  int32_t wedge_stars_of;
  // lazer's mod select over the screen, the beatmap and the stars it was
  // told of, and since when it is shown or not.
  mod_select *overlay;
  int32_t overlay_map;
  double overlay_stars;
  bool overlaid;
  double overlaid_at;
  // the buttons after the one of the mods go under the footer while it is
  // shown, and the logo in the corner fades.
  tween others, logo;
  // lazer's FooterButtonMods: the bar of the mods on over it, its badge and
  // how far in it is, how wide the button is, and what its multiplier is
  // tinted, from lime at -1 to red at 1.
  tween bar, badge, badge_in, wide, tint;
  // the colour of the multiplier on its way, and the buttons taking the mods
  // on at once when made.
  uint32_t tint_from, tint_to;
  bool snap_mods;
  // the count of the mods covering them when they do not fit.
  bool mods_over;
  tween mods_count;
  bool had_mods, had_unranked;
  // they changed since select_mods_changed was asked.
  bool mods_changed;
  // the preset a dialog asks about.
  uint32_t asked_preset;
  // lazer's dialogs over the screen.
  dialog *dialog;
  collections *manage;
  // what a dialog asks about, -1 for nothing, and the play it asks about.
  int32_t asked_set, asked_map;
  uint8_t asked_play[16];
  // the menu of a panel or of the score of a row, where it opened and its
  // submenu.
  bool context;
  double context_at, sub_at;
  int32_t context_item, context_score, sub;
  float context_x, context_y;
  float sub_scroll, sub_scroll_to, sub_extent;
  scroll_motion sub_motion;
  // the options of the beatmap selected, closed at `options_close`.
  bool options;
  double options_at, options_close;
  // when the random button last rewound, its word falling from it.
  double rewound_at;
  // the pointer is on lazer's left side.
  bool on_left;
  // lazer's OsuButton of each option: white added under the pointer, a
  // flash when clicked, and its size while pressed.
  tween option_hover[16][2], option_flash[16], option_size[16];
  int32_t option_over, option_pressed;
  int32_t options_map;
  char set_title[512];
  grab grabbed;
  bool scrolled;
  float drag_from, drag_scroll;
  scroll_motion motion;
  aoku_vec2 pointer;

  char query[QUERY];
  int32_t sort, scope, order_by, slider;
  float stars_min, stars_max;
  // where the nubs of the star slider are along it, how much each glows,
  // and where a drag that took one started.
  tween lower, upper, glows[2];
  float slide_from, slide_value;
  bool slide_relative;
  canvas_image spectrum;
  bool converts, mod_filter, ranking;

  // what the pointer is on and what it pressed.
  hit hits[HITS];
  uint32_t nhits;
  // lazer's TooltipContainer: where tooltips are this frame, what the
  // pointer is on and where it was since, what is shown and what it writes,
  // where, since when its text changed, in which clock and for how large a
  // pointer.
  tip_spot tips[TIPS];
  uint32_t ntips;
  tip tip_over, tip_shown;
  tip_seen seen[16];
  uint32_t nseen;
  double tip_recorded, tip_flash, tip_made;
  char tip_said[512];
  aoku_vec2 tip_at;
  bool tip_on, tip_placed, tip_24h;
  float tip_cursor;
  tween tip_alpha, tip_w, tip_h;
  pp_job rating;
  // the triangles of the rank it shows, made for the score it shows.
  pill_triangle pill[4];
  uint32_t npill;
  tip pill_of;
  double pill_moved;
  int32_t over, pressed;
  double hovered_at, traversed_at;
  tween hovers[HIT_CONTROLS], flashes[HIT_CONTROLS];
  // lazer's buttons shrink while they are held: which, and how large.
  int32_t squeezing;
  tween squeeze;
  drop open;
  tween drop_open;

  // the scores of the beatmap heard, by their place among the plays, and
  // how each is. those shown before slide away since `gone_at`, as why
  // there were none fades.
  uint32_t *rows, *gone;
  row_state *states, *gone_states;
  uint32_t nrows, ngone, rows_room, gone_room;
  double rows_at, gone_at, gone_rows_at;
  uint32_t sounded;
  const char *why, *gone_why;
  // the scores of the internet shown and those sliding away, which the
  // rows are then by their place in. the last is the best of the player
  // when `own`, which is no row.
  net_score *net, *gone_net;
  uint32_t nnet, ngone_net;
  bool online, gone_online, own, gone_own;
  // how many scores the site has, and how much of lazer's personal best
  // display is there: where it is, and what the scroll leaves it.
  uint32_t board_total, gone_total;
  tween best_in, best_room;
  // who is signed in, with who they follow.
  select_account who;
  int64_t *friends;
  // lazer's Retrieving: the scores are waited for since `retrieving_at`,
  // asked at `fetch_at` when `fetch_due`, then until the token of who
  // signs in is known while `fetch_waits`.
  bool retrieving, fetch_due, fetch_waits, fetched;
  double retrieving_at, fetch_at;
  board_ask *asking;
  tween loading;
  spinner spin;
  // the link lazer asks about before it opens it.
  char link[512];
  // their scroll, lazer's OsuScrollContainer, and where it takes the wheel.
  float board_scroll, board_scroll_to, board_extent;
  scroll_motion board_motion;
  hit board_area;
  // lazer's DisplayMode of a score as wide as they are: how wide the column
  // of its place is and how much it is there, and how much its statistics
  // are, how large, stacked or not, and how far right they went.
  int32_t row_mode;
  tween rank_w, rank_a, stats_a, stats_k, stats_dx;
  bool stats_down;
  const aoku_beatmap *map;
  uint32_t circles, sliders, spinners;
  // the tempos of the beatmap, in beats a minute, 0 when unknown.
  double bpm_min, bpm_max, bpm_most;
  // when the beatmap shown last changed.
  double current_at;

  double opened, left;
  bool leaving, back_asked;
  // lazer's VisuallyFocusSelected, while a play or results are over the
  // screen: every panel but the beatmap chosen goes this far right.
  bool focused;
  float focus_dx;
  // lazer's PopIn and PopOut of its wedges and of its filter, how far they
  // moved and how much they are there.
  tween wedge_dx, wedge_a, filter_dx, filter_a;
  tween footer, present;
  // how much of lazer's footer buttons are there, gone with the footer.
  tween flow;
  // lazer's background reveal: a press on the screen shows the background
  // alone from `reveal_at` on, the screen growing away and fading.
  double reveal_at;
  bool revealed;
  tween spread, content;
  // where the strip under the tabs is, and how much the leaderboard is
  // there.
  tween strip, board;
  // the controls of the leaderboard, and the metadata of the Details tab
  // with how far left it went, as their tab comes and goes.
  tween controls, meta, meta_dx;
  // each tab lit, as chosen or under the pointer.
  tween tab_lit[2];
  bool tab_on[2];
  // how much the tags players gave are there, how high the metadata is
  // with them or without.
  tween user_tags, meta_h;
  bool meta_tall;
  tween stars_shown;
  // the 7 bars of the title heading for what they show, as lazer's
  // StatisticDifficulty does: how full, how full with the mods, how much the
  // bar is there, and how red and how green the mods make it.
  tween bar_fill[7], bar_adjusted[7], bar_alpha[7], bar_red[7], bar_lime[7];
  float bar_goal[7][3];
  // they fade in when made, and lazer's tiny grid of the counts instead.
  tween stats_in, tiny_in;
  bool tiny;
  // the status pill of the title going from one colour to another, and
  // to its width.
  int32_t pill_status;
  uint32_t pill_from, pill_to, pill_ink_from, pill_ink_to;
  tween pill_mix, pill_wide;

  thumb thumbs[THUMBS];
  uint64_t frame_count;
  canvas_image lights[LIGHTS];
  uint32_t light_rgb[LIGHTS];
  uint32_t nlights, light_next;
  canvas_image guest;
  avatar avatars[AVATARS];
  uint32_t navatars, avatar_next;
  // the flags of the teams, by what each team is on the site.
  avatar teams[TEAMS];
  uint32_t nteams, team_next;
  // whether the icon of each mod was read: 0 not yet, 1 it was, 2 it can't.
  uint8_t mod_icons[64];
  // the flags of the countries shown, by their codes, and the frame each
  // was last drawn on.
  canvas_image flags[FLAGS];
  char flag_of[FLAGS][4];
  uint64_t flag_used[FLAGS];

  // the thread that reads pictures.
  pthread_t loader;
  pthread_mutex_t lock;
  pthread_cond_t wake;
  bool quit, started;
  char wanted[QUEUE][65];
  uint32_t nwanted;
  decoded done[QUEUE];
  uint32_t ndone;

  select_request asks[ASKS];
  uint32_t nasks;
  uint32_t sounds;
  char grouping[8];
  // the frame drawn last, for the events after it.
  frame view;
  double drawn;
  // how long after the one before it.
  float dt;
  bool shift;
};

/* ========================================================================== */
/* colours.                                                                   */
/* ========================================================================== */

static float to_linear(float c) {
  return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

static float to_srgb(float c) {
  return c <= 0.0031308f ? c * 12.92f : 1.055f * powf(c, 1 / 2.4f) - 0.055f;
}

typedef struct {
  float at;
  uint32_t rgb;
} stop;

// lazer's ColourUtils.SampleFromLinearGradient, which mixes in linear light.
static civue_color sample(const stop *stops, uint32_t count, float at) {
  if (at < stops[0].at) {
    return rgb(stops[0].rgb, 1);
  }

  for (uint32_t i = 0; i + 1 < count; i++) {
    if (at >= stops[i].at && at < stops[i + 1].at) {
      civue_color a = rgb(stops[i].rgb, 1);
      civue_color b = rgb(stops[i + 1].rgb, 1);
      float t = (at - stops[i].at) / (stops[i + 1].at - stops[i].at);

      return (civue_color){
        to_srgb(lerp(to_linear(a.r), to_linear(b.r), t)),
        to_srgb(lerp(to_linear(a.g), to_linear(b.g), t)),
        to_srgb(lerp(to_linear(a.b), to_linear(b.b), t)),
        1,
      };
    }
  }

  return rgb(stops[count - 1].rgb, 1);
}

static const stop SPECTRUM[] = {
  {0.1f, 0xaaaaaa}, {0.1f, 0x4290fb}, {1.25f, 0x4fc0ff}, {2.0f, 0x4fffd5},
  {2.5f, 0x7cff4f}, {3.3f, 0xf6f05c}, {4.2f, 0xff8068},  {4.9f, 0xff4e6f},
  {5.8f, 0xc645b8}, {6.7f, 0x6563de}, {7.7f, 0x18158e},  {9.0f, 0x000000},
};

static const stop TEXT_SPECTRUM[] = {
  {9.0f, 0xf6f05c},  {9.9f, 0xff8068},  {10.6f, 0xff4e6f},
  {11.5f, 0xc645b8}, {12.4f, 0x6563de},
};

civue_color select_star_color(double stars) {
  return sample(SPECTRUM, countof(SPECTRUM), roundf((float)stars * 100) / 100);
}

// what is written over that colour.
civue_color select_star_text(double stars) {
  if (stars < 6.5) {
    return rgb(0x000000, 0.75f);
  }

  if (stars < 9) {
    return rgb(ORANGE, 1);
  }

  return sample(TEXT_SPECTRUM, countof(TEXT_SPECTRUM), (float)stars);
}

static uint32_t lerp_hex(uint32_t a, uint32_t b, float t) {
  uint32_t out = 0;

  for (uint32_t shift = 0; shift < 24; shift += 8) {
    float x = (float)(a >> shift & 255);
    float y = (float)(b >> shift & 255);

    out |= (uint32_t)lroundf(lerp(x, y, clampf(t, 0, 1))) << shift;
  }

  return out;
}

static uint32_t hex_of(civue_color c) {
  return (uint32_t)lroundf(clampf(c.r, 0, 1) * 255) << 16 |
         (uint32_t)lroundf(clampf(c.g, 0, 1) * 255) << 8 |
         (uint32_t)lroundf(clampf(c.b, 0, 1) * 255);
}

// lazer's pills of the status of a set.
static bool status_of(int32_t status, const char **text, uint32_t *color) {
  switch (status) {
    case -4:
      *text = "LOCAL";
      *color = 0xff4500;
      return true;
    case -2:
      *text = "GRAVEYARD";
      *color = 0x000000;
      return true;
    case -1:
      *text = "WIP";
      *color = 0xff9966;
      return true;
    case 0:
      *text = "PENDING";
      *color = ORANGE;
      return true;
    case 1:
      *text = "RANKED";
      *color = 0xb3ff66;
      return true;
    case 2:
      *text = "APPROVED";
      *color = 0xb3ff66;
      return true;
    case 3:
      *text = "QUALIFIED";
      *color = HIGHLIGHT;
      return true;
    case 4:
      *text = "LOVED";
      *color = 0xff66ab;
      return true;
    default:
      return false;
  }
}

/* ========================================================================== */
/* drawing in units of the screen.                                            */
/* ========================================================================== */

static float px(const frame *f, float x) {
  return f->ox + x * f->u;
}

static float py(const frame *f, float y) {
  return f->top + y * f->u;
}

static civue_rect box(const frame *f, float x0, float y0, float x1, float y1) {
  return (civue_rect){px(f, x0), py(f, y0), px(f, x1), py(f, y1)};
}

// text whose line starts `y` units under the top of the screen, from `x`
// as `anchor` says. returns its width in units.
static float say(song_select *s, const frame *f, const char *text, float x,
                 float y, float size, float weight, canvas_font font,
                 civue_color color, float anchor) {
  canvas_style style = {
    .size = size * f->u,
    .weight = weight,
    .anchor = anchor,
    .font = font,
    .shadow = color.a > 0,
  };

  return canvas_text(s->c, text, (aoku_vec2){px(f, x), py(f, y + size / 2)},
                     style, color) /
         f->u;
}

// the same without lazer's shadow, for what it writes plainly.
static float plain(song_select *s, const frame *f, const char *text, float x,
                   float y, float size, float weight, canvas_font font,
                   civue_color color, float anchor, bool fixed, float spacing) {
  canvas_style style = {
    .size = size * f->u,
    .weight = weight,
    .anchor = anchor,
    .font = font,
    .fixed = fixed,
    .spacing = spacing * f->u,
  };

  return canvas_text(s->c, text, (aoku_vec2){px(f, x), py(f, y + size / 2)},
                     style, color) /
         f->u;
}

static float measure(song_select *s, const frame *f, const char *text,
                     float size, float weight, canvas_font font) {
  return say(s, f, text, 0, 0, size, weight, font, (civue_color){}, 0);
}

// lazer's text without its full glyph height is only as high as its glyphs
// cover: how far below the top of its line that starts, and in `high` how
// high it is.
static float ink_top(song_select *s, const frame *f, const char *text,
                     float size, float weight, canvas_font font, bool fixed,
                     float spacing, float *high) {
  canvas_style style = {
    .size = size * f->u,
    .weight = weight,
    .font = font,
    .fixed = fixed,
    .spacing = spacing * f->u,
  };
  civue_rect r = canvas_ink(s->c, text, (aoku_vec2){0, size * f->u / 2}, style);

  *high = (float)(r.y1 - r.y0) / f->u;
  return (float)r.y0 / f->u;
}

static void icon(song_select *s, const frame *f, canvas_icon_kind kind, float x,
                 float y, float size, civue_color color) {
  canvas_icon(s->c, kind, (aoku_vec2){px(f, x), py(f, y)}, size * f->u, color);
}

// a light of `rgb`, added to what is under it.
static const canvas_image *light(song_select *s, uint32_t rgb) {
  for (uint32_t i = 0; i < s->nlights; i++) {
    if (s->light_rgb[i] == rgb) {
      return &s->lights[i];
    }
  }

  uint32_t slot = s->nlights < LIGHTS ? s->nlights++ : s->light_next++ % LIGHTS;

  canvas_image_free(s->c, &s->lights[slot]);
  s->lights[slot] = canvas_light(s->c, rgb);
  s->light_rgb[slot] = rgb;
  return &s->lights[slot];
}

static void glow(song_select *s, civue_rect r, uint32_t rgb, float alpha,
                 const float uv[4]) {
  const canvas_image *l = light(s, rgb);

  if (l->texture && alpha > 0 && r.x1 > r.x0 && r.y1 > r.y0) {
    civue_dl_image(&s->c->list, l->texture, r, uv, alpha, 0, false);
  }
}

static const hit *hit_of(const song_select *s, int32_t id) {
  for (uint32_t i = 0; i < s->nhits; i++) {
    if (s->hits[i].id == id) {
      return &s->hits[i];
    }
  }

  return nullptr;
}

static void add_hit(song_select *s, int32_t id, civue_rect r, float lean) {
  if (s->nhits < HITS) {
    s->hits[s->nhits++] = (hit){id, r, lean};
  }
}

static void add_tip(song_select *s, int32_t owner, civue_rect r, float lean,
                    tip_kind kind, uint32_t arg) {
  if (s->ntips < TIPS) {
    s->tips[s->ntips++] = (tip_spot){{owner, r, lean}, {kind, arg}};
  }
}

static bool inside(const hit *h, aoku_vec2 p) {
  if (p.y < h->r.y0 || p.y >= h->r.y1) {
    return false;
  }

  float in = h->lean * (p.y - h->r.y0);

  return p.x >= h->r.x0 - in && p.x < h->r.x1 - in;
}

static int32_t hit_at(const song_select *s, aoku_vec2 p) {
  for (uint32_t i = s->nhits; i-- > 0;) {
    if (inside(&s->hits[i], p)) {
      return s->hits[i].id;
    }
  }

  return HIT_NONE;
}

static void request_start(song_select *s, uint32_t map, bool autoplay) {
  if (s->nasks < ASKS) {
    s->asks[s->nasks++] =
      (select_request){.ask = SELECT_START, .map = map, .autoplay = autoplay};
  }
}

static void request(song_select *s, select_ask ask, uint32_t map) {
  if (s->nasks < ASKS) {
    s->asks[s->nasks++] = (select_request){.ask = ask, .map = map};
  }
}

// a number with lazer's separators of thousands, as the system writes them.
static void thousands(char *out, size_t size, uint64_t n, const char *sep) {
  char digits[32];
  int len = snprintf(digits, sizeof digits, "%llu", (unsigned long long)n);
  size_t at = 0;

  for (int i = 0; i < len && at + 8 < size; i++) {
    if (i && (len - i) % 3 == 0) {
      at += (size_t)snprintf(out + at, size - at, "%s", sep);
    }

    out[at++] = digits[i];
  }

  out[at] = 0;
}

static const char *grouping(song_select *s) {
  if (s->grouping[0]) {
    return s->grouping;
  }

  CFLocaleRef locale = CFLocaleCopyCurrent();
  CFStringRef sep =
    locale ? CFLocaleGetValue(locale, kCFLocaleGroupingSeparator) : nullptr;

  if (!sep || !CFStringGetCString(sep, s->grouping, sizeof s->grouping,
                                  kCFStringEncodingUTF8)) {
    snprintf(s->grouping, sizeof s->grouping, ",");
  }

  if (locale) {
    CFRelease(locale);
  }

  return s->grouping;
}

// lazer's ToShortRelativeTime: "now", "5min", "3hrs", "11mos".
static void ago(char *out, size_t size, int64_t when) {
  int64_t now = (int64_t)time(nullptr);
  int64_t gone = now - when;

  if (when <= 0) {
    snprintf(out, size, "-");
    return;
  }

  struct tm then_tm, now_tm;
  time_t then_t = (time_t)when, now_t = (time_t)now;

  localtime_r(&then_t, &then_tm);
  localtime_r(&now_t, &now_tm);

  int32_t months = (now_tm.tm_year - then_tm.tm_year) * 12 + now_tm.tm_mon -
                   then_tm.tm_mon - (now_tm.tm_mday < then_tm.tm_mday);

  if (gone < 30) {
    snprintf(out, size, "now");
  }
  else if (gone < 60) {
    snprintf(out, size, "%lldsec%s", (long long)gone, gone == 1 ? "" : "s");
  }
  else if (gone < 3600) {
    snprintf(out, size, "%lldmin%s", (long long)(gone / 60),
             gone / 60 == 1 ? "" : "s");
  }
  else if (gone < 86400) {
    snprintf(out, size, "%lldhr%s", (long long)(gone / 3600),
             gone / 3600 == 1 ? "" : "s");
  }
  else if (months < 1) {
    snprintf(out, size, "%lldd%s", (long long)(gone / 86400),
             gone / 86400 == 1 ? "y" : "ys");
  }
  else if (months < 12) {
    snprintf(out, size, "%dmo%s", months, months == 1 ? "" : "s");
  }
  else {
    snprintf(out, size, "%dyr%s", months / 12, months / 12 == 1 ? "" : "s");
  }
}

/* ========================================================================== */
/* the pictures of the sets.                                                  */
/* ========================================================================== */

static void *read_pictures(void *ctx) {
  song_select *s = ctx;

  pthread_mutex_lock(&s->lock);

  while (!s->quit) {
    if (!s->nwanted || s->ndone == QUEUE) {
      pthread_cond_wait(&s->wake, &s->lock);
      continue;
    }

    char hash[65];

    memcpy(hash, s->wanted[--s->nwanted], sizeof hash);
    pthread_mutex_unlock(&s->lock);

    char path[2048];
    decoded d = {};

    memcpy(d.hash, hash, sizeof hash);

    if (storage_file(s->store, hash, path, sizeof path)) {
      uint8_t *rgba;
      uint32_t w, h;

      // lazer keeps the middle of it, 512 wide for 80 high.
      if (gpu_decode_image(path, 1024, &rgba, &w, &h)) {
        uint32_t tall = (uint32_t)ceilf((float)w * 80 / 512);

        tall = tall > h ? h : tall;
        d.rgba = malloc((size_t)w * tall * 4);

        if (d.rgba) {
          memcpy(d.rgba, rgba + (size_t)((h - tall) / 2) * w * 4,
                 (size_t)w * tall * 4);
          d.w = w;
          d.h = tall;
        }

        free(rgba);
      }
    }

    pthread_mutex_lock(&s->lock);
    s->done[s->ndone++] = d;
  }

  pthread_mutex_unlock(&s->lock);
  return nullptr;
}

static thumb *thumb_of(song_select *s, const char *hash) {
  for (uint32_t i = 0; i < THUMBS; i++) {
    if (s->thumbs[i].hash[0] && !strcmp(s->thumbs[i].hash, hash)) {
      s->thumbs[i].used = s->frame_count;
      return &s->thumbs[i];
    }
  }

  return nullptr;
}

// the picture of a set, asked for when it is not there yet.
static const thumb *picture(song_select *s, const char *hash) {
  if (!hash[0]) {
    return nullptr;
  }

  thumb *t = thumb_of(s, hash);

  if (t) {
    return t;
  }

  pthread_mutex_lock(&s->lock);

  bool asked = false;

  for (uint32_t i = 0; i < s->nwanted && !asked; i++) {
    asked = !strcmp(s->wanted[i], hash);
  }

  if (!asked) {
    // the latest asked are read first, the oldest are forgotten.
    if (s->nwanted == QUEUE) {
      memmove(s->wanted[0], s->wanted[1], (QUEUE - 1) * sizeof s->wanted[0]);
      s->nwanted--;
    }

    memcpy(s->wanted[s->nwanted++], hash, 65);
    pthread_cond_signal(&s->wake);
  }

  pthread_mutex_unlock(&s->lock);
  return nullptr;
}

// what the thread read goes to the gpu.
static void take_pictures(song_select *s, double time) {
  decoded done[QUEUE];
  uint32_t count;

  pthread_mutex_lock(&s->lock);
  count = s->ndone;
  memcpy(done, s->done, count * sizeof *done);
  s->ndone = 0;
  pthread_cond_signal(&s->wake);
  pthread_mutex_unlock(&s->lock);

  for (uint32_t i = 0; i < count; i++) {
    uint32_t oldest = 0;

    for (uint32_t k = 1; k < THUMBS; k++) {
      if (s->thumbs[k].used < s->thumbs[oldest].used) {
        oldest = k;
      }
    }

    thumb *t = &s->thumbs[oldest];

    canvas_image_free(s->c, &t->image);
    *t = (thumb){.used = s->frame_count, .came = time};
    memcpy(t->hash, done[i].hash, sizeof t->hash);

    if (done[i].rgba) {
      t->image = canvas_image_of(s->c, done[i].rgba, done[i].w, done[i].h);
      free(done[i].rgba);
    }
  }
}

/* ========================================================================== */
/* the avatars of the players.                                                */
/* ========================================================================== */

static void *ask_avatar(void *ctx) {
  avatar_ask *a = ctx;
  uint32_t asking = AVATAR_ASKING;

  if (!online_picture(a->url, 256, &a->rgba, &a->w, &a->h)) {
    a->rgba = nullptr;
  }

  if (!atomic_compare_exchange_strong(&a->state, &asking, AVATAR_CAME)) {
    free(a->rgba);
    free(a);
  }

  return nullptr;
}

static void forget_avatar(song_select *s, avatar *a) {
  uint32_t asking = AVATAR_ASKING;

  // one still on its way frees itself.
  if (a->ask &&
      !atomic_compare_exchange_strong(&a->ask->state, &asking, AVATAR_LEFT)) {
    free(a->ask->rgba);
    free(a->ask);
  }

  canvas_image_free(s->c, &a->image);
  *a = (avatar){};
}

// the picture at `url`, kept as `id` among the `count` of `list`, which has
// room for `room`. it is asked for the first time, and in `came` when it
// came. nullptr while it is on its way, one without a texture when none
// came.
static const canvas_image *picture_of(song_select *s, avatar *list,
                                      uint32_t *count, uint32_t *next,
                                      uint32_t room, int64_t id,
                                      const char *url, double time,
                                      double *came) {
  avatar *a = nullptr;

  *came = 0;

  for (uint32_t i = 0; i < *count && !a; i++) {
    a = list[i].id == id ? &list[i] : nullptr;
  }

  if (!a) {
    pthread_t thread;
    avatar_ask *ask = calloc(1, sizeof *ask);

    // the oldest goes when there is no room.
    a = *count < room ? &list[(*count)++] : &list[(*next)++ % room];
    forget_avatar(s, a);
    a->id = id;

    if (!ask) {
      return &a->image;
    }

    snprintf(ask->url, sizeof ask->url, "%s", url);
    atomic_store(&ask->state, AVATAR_ASKING);

    if (pthread_create(&thread, nullptr, ask_avatar, ask)) {
      free(ask);
      return &a->image;
    }

    pthread_detach(thread);
    a->ask = ask;
  }

  if (a->ask && atomic_load(&a->ask->state) == AVATAR_CAME) {
    if (a->ask->rgba) {
      a->image = canvas_image_of(s->c, a->ask->rgba, a->ask->w, a->ask->h);
    }

    free(a->ask->rgba);
    free(a->ask);
    a->ask = nullptr;
    a->came = time;
  }

  if (a->ask) {
    return nullptr;
  }

  *came = a->came;
  return &a->image;
}

// lazer's DrawableAvatar asks a.ppy.sh for the avatar of a player by their
// id when it knows no other. the guest's for a guest or when none came.
static const canvas_image *avatar_of(song_select *s, int64_t id, double time,
                                     double *came) {
  char url[64];

  *came = 0;

  if (id <= 1) {
    return &s->guest;
  }

  snprintf(url, sizeof url, "https://a.ppy.sh/%lld", (long long)id);

  const canvas_image *got = picture_of(
    s, s->avatars, &s->navatars, &s->avatar_next, AVATARS, id, url, time, came);

  return !got ? nullptr : got->texture ? got : &s->guest;
}

/* ========================================================================== */
/* the list: lazer's carousel matches the beatmaps, sorts them, puts them in  */
/* groups, then lays out what is shown of it.                                 */
/* ========================================================================== */

static song_select *sorting;

static const library_map *first_of(const song_select *s, uint32_t set) {
  return &s->l->maps[s->order[s->sets[set].first]];
}

// lazer's OrdinalSortByCaseStringComparer: letters of any case alike, then
// the small ones first.
static int compare_text(const char *a, const char *b) {
  a = a ? a : "";
  b = b ? b : "";

  for (size_t i = 0;; i++) {
    int x = toupper((uint8_t)a[i]);
    int y = toupper((uint8_t)b[i]);

    if (x != y) {
      return x < y ? -1 : 1;
    }

    if (!x) {
      break;
    }
  }

  int c = strcmp(a, b);

  return (c < 0) - (c > 0);
}

static int compare_number(double a, double b) {
  return (a > b) - (a < b);
}

// .NET's Nullable.Compare, 0 being none, which comes first.
static int compare_maybe(int64_t a, int64_t b) {
  if (!a || !b) {
    return (a != 0) - (b != 0);
  }

  return (a > b) - (a < b);
}

// lazer's compareUsingAggregateMax: the most of the beatmaps of each set
// that are not hidden.
static int compare_most(const set_info *a, const set_info *b, double x,
                        double y) {
  if (!a->any || !b->any) {
    return a->any - b->any;
  }

  return compare_number(x, y);
}

// DateTimeOffset.MinValue, in seconds since 1970.
static constexpr int64_t NEVER = -62135596800;

static void sum_sets(song_select *s) {
  for (uint32_t i = 0; i < s->l->nsets; i++) {
    set_info *k = &s->sets[i];

    k->any = false;
    k->bpm = k->length = 0;
    k->played = NEVER;

    for (uint32_t j = 0; j < k->count; j++) {
      const library_map *m = &s->l->maps[s->order[k->first + j]];

      if (m->hidden) {
        continue;
      }

      k->any = true;
      k->bpm = fmax(k->bpm, m->bpm);
      k->length = fmax(k->length, m->length);
      k->played = m->played > k->played ? m->played : k->played;
    }
  }
}

// lazer's compare of BeatmapCarouselFilterSorting, `most` for sets kept
// together.
static int compare_sets(const song_select *s, const library_map *a,
                        const library_map *b, bool most) {
  const set_info *sa = &s->sets[a->set];
  const set_info *sb = &s->sets[b->set];
  const library_map *ha = first_of(s, a->set);
  const library_map *hb = first_of(s, b->set);
  int c = 0;

  switch (s->sort) {
    case SORT_ARTIST:
      c = compare_text(ha->artist, hb->artist);
      break;
    case SORT_AUTHOR:
      c = compare_text(ha->mapper, hb->mapper);
      break;
    case SORT_SOURCE:
      c = compare_text(ha->source, hb->source);
      break;
    case SORT_DIFFICULTY:
      c = compare_number(a->stars, b->stars);
      break;
    case SORT_ADDED:
      c = compare_number((double)b->added, (double)a->added);
      break;
    case SORT_RANKED:
      c = compare_maybe(b->ranked, a->ranked);
      break;
    case SORT_SUBMITTED:
      c = compare_maybe(b->submitted, a->submitted);
      break;
    case SORT_PLAYED:
      c = most ? compare_most(sb, sa, (double)sb->played, (double)sa->played)
               : compare_maybe(b->played, a->played);
      break;
    case SORT_BPM:
      c = most ? compare_most(sa, sb, sa->bpm, sb->bpm)
               : compare_number(a->bpm, b->bpm);
      break;
    case SORT_LENGTH:
      c = most ? compare_most(sa, sb, sa->length, sb->length)
               : compare_number(a->length, b->length);
      break;
    default:
      break;
  }

  if (!c) {
    c = compare_text(ha->title, hb->title);
  }

  if (!c) {
    c = compare_number((double)b->added, (double)a->added);
  }

  if (!c) {
    int d = memcmp(b->set_id, a->set_id, sizeof a->set_id);

    c = (d > 0) - (d < 0);
  }

  return c;
}

static int by_sort(const void *pa, const void *pb) {
  const song_select *s = sorting;
  uint32_t ia = *(const uint32_t *)pa;
  uint32_t ib = *(const uint32_t *)pb;
  const library_map *a = &s->l->maps[ia];
  const library_map *b = &s->l->maps[ib];
  int c = s->together && a->set == b->set ? compare_number(a->stars, b->stars)
                                          : compare_sets(s, a, b, s->together);

  return c ? c : (ia > ib) - (ia < ib);
}

static int by_stars(const void *pa, const void *pb) {
  const library_map *a = &sorting->l->maps[*(const uint32_t *)pa];
  const library_map *b = &sorting->l->maps[*(const uint32_t *)pb];

  return (a->stars > b->stars) - (a->stars < b->stars);
}

static bool has_text(const char *field, const char *term, size_t len) {
  if (!field) {
    return false;
  }

  for (const char *p = field; *p; p++) {
    if (!strncasecmp(p, term, len)) {
      return true;
    }
  }

  return false;
}

// whether `a` is the guid `b`, in either order .net wrote it.
static bool same_id(const uint8_t a[16], const uint8_t b[16]) {
  static const uint8_t OLD[16] = {3, 2, 1,  0,  5,  4,  7,  6,
                                  8, 9, 10, 11, 12, 13, 14, 15};
  bool old = true;

  for (uint32_t i = 0; i < 16; i++) {
    old = old && a[i] == b[OLD[i]];
  }

  return old || !memcmp(a, b, 16);
}

static int by_md5(const void *a, const void *b) {
  return strcmp(a, b);
}

// lazer's CheckCriteriaMatch: every word is somewhere in the beatmap or its
// number is searched, its stars are in the range and it is in the
// collection chosen. a set scoped to shows all its beatmaps.
static bool passes(const song_select *s, uint32_t index) {
  const library_map *m = &s->l->maps[index];

  if (m->hidden || m->deleted) {
    return false;
  }

  if (s->scoped >= 0) {
    return m->set == (uint32_t)s->scoped;
  }

  bool words = true;

  for (const char *p = s->query; *p && words;) {
    while (*p == ' ') {
      p++;
    }

    size_t len = strcspn(p, " ");

    if (!len) {
      break;
    }

    words = has_text(m->difficulty, p, len) || has_text(m->mapper, p, len) ||
            has_text(m->artist, p, len) || has_text(m->title, p, len) ||
            has_text(m->source, p, len) || has_text(m->tags, p, len);
    p += len;
  }

  if (!words && s->number >= 0) {
    words = m->online_id == s->number || m->set_online_id == s->number;
  }

  if (!words) {
    return false;
  }

  double most = s->stars_max > 10 ? INFINITY : s->stars_max;

  if (m->stars < s->stars_min - 0.005 || m->stars > most + 0.005) {
    return false;
  }

  return !s->kept ||
         bsearch(m->md5, s->kept, s->nkept, sizeof *s->kept, by_md5);
}

// lazer's ShouldGroupBeatmapsTogether.
static bool keeps_together(const song_select *s) {
  return s->sort != SORT_DIFFICULTY && s->group_by != GROUPING_DIFFICULTY &&
         !(s->sort == SORT_PLAYED && s->group_by == GROUPING_PLAYED) &&
         s->group_by != GROUPING_RANK;
}

// a group is the same as any of the same title, in whatever case.
static uint64_t key_of(const char *title) {
  uint64_t h = 14695981039346656037ull;

  for (const uint8_t *p = (const uint8_t *)title; *p; p++) {
    h ^= (uint8_t)tolower(*p);
    h *= 1099511628211ull;
  }

  return h ? h : 1;
}

[[gnu::format(printf, 5, 6)]]
static group *define(group *out, int32_t order, group_look look, int32_t value,
                     const char *format, ...) {
  va_list args;

  va_start(args, format);
  vsnprintf(out->title, sizeof out->title, format, args);
  va_end(args);
  out->order = order;
  out->look = look;
  out->value = value;
  out->key = key_of(out->title);
  return out;
}

static const char *plural(int32_t n, const char *one, const char *many) {
  return n == 1 ? one : many;
}

// lazer's defineGroupAlphabetically.
static void by_letter(group *out, const char *name) {
  uint8_t first = name ? (uint8_t)name[0] : 0;

  if (first >= '0' && first <= '9') {
    define(out, INT32_MIN, LOOK_PLAIN, 0, "0-9");
  }
  else if (isascii(first) && isalpha(first)) {
    define(out, toupper(first) - 'A', LOOK_PLAIN, 0, "%c", toupper(first));
  }
  else {
    define(out, INT32_MAX, LOOK_PLAIN, 0, "Other");
  }
}

// lazer's defineGroupByDate.
static void by_date(group *out, int64_t when) {
  double days = (double)((int64_t)time(nullptr) - when) / 86400;

  if (days < 1) {
    define(out, 0, LOOK_PLAIN, 0, "Today");
    return;
  }

  if (days < 2) {
    define(out, 1, LOOK_PLAIN, 0, "Yesterday");
    return;
  }

  if (days < 7) {
    define(out, 2, LOOK_PLAIN, 0, "Last week");
    return;
  }

  if (days < 30) {
    define(out, 3, LOOK_PLAIN, 0, "Last month");
    return;
  }

  for (int32_t i = 60; i <= 150; i += 30) {
    if (days < i) {
      int32_t months = i / 30 - 1;

      define(out, i, LOOK_PLAIN, 0, "%d %s ago", months,
             plural(months, "month", "months"));
      return;
    }
  }

  define(out, 151, LOOK_PLAIN, 0, "Over 5 months ago");
}

// lazer's defineGroupByStatus, from the statuses of the library.
static void by_status(group *out, int32_t status) {
  static const struct {
    int32_t status, order;
    const char *title;
  } STATUSES[] = {
    {1, 0, "Ranked"}, {2, 0, "Ranked"},   {3, 1, "Qualified"},
    {-1, 2, "WIP"},   {0, 3, "Pending"},  {-2, 4, "Graveyard"},
    {-4, 5, "Local"}, {-3, 6, "Unknown"}, {4, 7, "Loved"},
  };

  for (uint32_t i = 0; i < countof(STATUSES); i++) {
    if (STATUSES[i].status == status) {
      define(out, STATUSES[i].order, LOOK_STATUS, status == 2 ? 1 : status,
             "%s", STATUSES[i].title);
      return;
    }
  }

  define(out, 6, LOOK_STATUS, -3, "Unknown");
}

// the rank of the best play of each beatmap by who plays, as lazer's
// GetBeatmapInfoGuidToTopRankMapping reads it, -2 for none.
static void best_ranks(song_select *s) {
  int64_t user = s->l->user_id;

  for (uint32_t i = 0; i < s->l->nmaps; i++) {
    s->ranks[i] = -2;
  }

  for (uint32_t i = 0; i < s->l->nmaps; i++) {
    s->best[i] = UINT32_MAX;
  }

  for (uint32_t i = 0; i < s->l->nplays; i++) {
    const library_play *p = &s->l->plays[i];

    if (p->map >= s->l->nmaps || (p->user_id != user && p->user_id > 1)) {
      continue;
    }

    uint32_t was = s->best[p->map];
    const library_play *b = was == UINT32_MAX ? nullptr : &s->l->plays[was];

    if (!b || p->total > b->total ||
        (p->total == b->total && p->date < b->date)) {
      s->best[p->map] = i;
      s->ranks[p->map] = p->rank;
    }
  }
}

static const char *const RANK_TITLES[] = {
  "D", "C", "B", "A", "S", "Silver S", "SS", "Silver SS",
};

// the groups lazer puts a beatmap in, none or one but for collections.
static uint32_t groups_of(const song_select *s, uint32_t index, group *out,
                          uint32_t most) {
  const library_map *m = &s->l->maps[index];
  const library_map *head = first_of(s, m->set);

  switch (s->group_by) {
    case GROUPING_ARTIST:
      by_letter(out, head->artist);
      return 1;

    case GROUPING_AUTHOR:
      by_letter(out, head->mapper);
      return 1;

    case GROUPING_TITLE:
      by_letter(out, head->title);
      return 1;

    case GROUPING_ADDED:
      by_date(out, m->added);
      return 1;

    case GROUPING_RANKED:
      if (!m->ranked) {
        define(out, 0, LOOK_PLAIN, 0, "Unranked");
      }
      else {
        time_t when = (time_t)m->ranked;
        struct tm at;

        gmtime_r(&when, &at);
        define(out, -(at.tm_year + 1900), LOOK_PLAIN, 0, "%d",
               at.tm_year + 1900);
      }

      return 1;

    case GROUPING_PLAYED:
      if (!m->played) {
        define(out, INT32_MAX, LOOK_PLAIN, 0, "Never");
      }
      else {
        by_date(out, m->played);
      }

      return 1;

    case GROUPING_STATUS:
      by_status(out, m->status);
      return 1;

    case GROUPING_BPM: {
      double bpm = rint(m->bpm);

      if (bpm < 60) {
        define(out, 60, LOOK_PLAIN, 0, "Under 60 BPM");
        return 1;
      }

      for (int32_t i = 70; i <= 300; i += 10) {
        if (bpm < i) {
          define(out, i, LOOK_PLAIN, 0, "%d - %d BPM", i - 10, i);
          return 1;
        }
      }

      define(out, 301, LOOK_PLAIN, 0, "Over 300 BPM");
      return 1;
    }

    case GROUPING_DIFFICULTY: {
      int32_t stars = (int32_t)m->stars;

      if (stars == 0) {
        define(out, 0, LOOK_STARS, 0, "Below 1 star");
      }
      else if (stars < 15) {
        define(out, stars, LOOK_STARS, stars, "%d %s", stars,
               plural(stars, "star", "stars"));
      }
      else {
        define(out, 15, LOOK_STARS, 15, "Over 15 stars");
      }

      return 1;
    }

    case GROUPING_LENGTH:
      for (int32_t i = 1; i < 6; i++) {
        if (m->length <= i * 60000.0) {
          define(out, i, LOOK_PLAIN, 0, "%d %s or less", i,
                 plural(i, "minute", "minutes"));
          return 1;
        }
      }

      if (m->length <= 600000) {
        define(out, 10, LOOK_PLAIN, 0, "10 minutes or less");
      }
      else {
        define(out, 11, LOOK_PLAIN, 0, "Over 10 minutes");
      }

      return 1;

    case GROUPING_SOURCE:
      if (!head->source || !head->source[0]) {
        define(out, 1, LOOK_PLAIN, 0, "Unsourced");
      }
      else {
        define(out, 0, LOOK_PLAIN, 0, "%s", head->source);
      }

      return 1;

    case GROUPING_COLLECTIONS: {
      uint32_t n = 0;
      uint32_t lo = 0, hi = s->nheld;

      while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;

        if (strcmp(s->held[mid].md5, m->md5) < 0) {
          lo = mid + 1;
        }
        else {
          hi = mid;
        }
      }

      for (uint32_t i = lo; i < s->nheld && n < most; i++) {
        uint32_t c = s->held[i].collection;

        if (strcmp(s->held[i].md5, m->md5)) {
          break;
        }

        define(&out[n++], (int32_t)c, LOOK_PLAIN, 0, "%s",
               s->l->collections[c].name ? s->l->collections[c].name : "");
      }

      if (!n) {
        define(out, INT32_MAX, LOOK_PLAIN, 0, "Not in collection");
        n = 1;
      }

      return n;
    }

    case GROUPING_MINE: {
      const char *user = s->l->user;

      if (head->author_id == s->l->user_id ||
          (head->author_id <= 1 && head->mapper &&
           !strcmp(head->mapper, user))) {
        define(out, 0, LOOK_PLAIN, 0, "My maps");
        return 1;
      }

      return 0;
    }

    case GROUPING_RANK: {
      int32_t rank = s->ranks[index];

      if (rank >= 0 && rank < (int32_t)countof(RANK_TITLES)) {
        define(out, -rank, LOOK_RANK, rank, "%s", RANK_TITLES[rank]);
      }
      else if (rank == -1) {
        define(out, 1, LOOK_RANK, -1, "F");
      }
      else {
        define(out, INT32_MAX, LOOK_PLAIN, 0, "Unplayed");
      }

      return 1;
    }

    // the favourites of the player are only known online.
    default:
      return 0;
  }
}

static bool grow(void **at, uint32_t *room, uint32_t need, size_t size) {
  if (need <= *room) {
    return true;
  }

  uint32_t next = *room ? *room : 64;

  while (next < need) {
    next *= 2;
  }

  void *grown = realloc(*at, next * size);

  if (!grown) {
    return false;
  }

  *at = grown;
  *room = next;
  return true;
}

static int by_held(const void *pa, const void *pb) {
  const held *a = pa;
  const held *b = pb;
  int c = strcmp(a->md5, b->md5);

  return c ? c
           : (a->collection > b->collection) - (a->collection < b->collection);
}

// every beatmap of every collection, sorted to find those of a beatmap.
static void hold(song_select *s) {
  const library *l = s->l;
  uint32_t count = 0;

  s->nheld = 0;

  for (uint32_t i = 0; i < l->ncollections; i++) {
    count += l->collections[i].count;
  }

  if (!grow((void **)&s->held, &s->held_room, count, sizeof *s->held)) {
    return;
  }

  for (uint32_t i = 0; i < l->ncollections; i++) {
    for (uint32_t j = 0; j < l->collections[i].count; j++) {
      held *h = &s->held[s->nheld++];

      memcpy(h->md5, l->collections[i].md5s[j], sizeof h->md5);
      h->collection = i;
    }
  }

  qsort(s->held, s->nheld, sizeof *s->held, by_held);
}

static int32_t find_group(const song_select *s, uint64_t key) {
  for (uint32_t i = 0; i < s->ngroups; i++) {
    if (s->groups[i].key == key) {
      return (int32_t)i;
    }
  }

  return -1;
}

static int by_group(const void *pa, const void *pb) {
  const group *a = &sorting->groups[*(const uint32_t *)pa];
  const group *b = &sorting->groups[*(const uint32_t *)pb];

  if (a->order != b->order) {
    return a->order < b->order ? -1 : 1;
  }

  return strcmp(a->title, b->title);
}

static model model_of(const song_select *s, const item *it) {
  uint64_t g = it->group >= 0 ? s->groups[it->group].key : 0;

  switch (it->kind) {
    case ITEM_GROUP:
      return (model){.some = true, .kind = ITEM_GROUP, .group = g};
    case ITEM_SET:
      return (model){.some = true, .kind = ITEM_SET, .group = g, .id = it->set};
    default:
      return (model){.some = true, .kind = ITEM_MAP, .group = g, .id = it->map};
  }
}

static bool same_model(model a, model b) {
  return a.some && b.some && a.kind == b.kind && a.group == b.group &&
         a.id == b.id;
}

static model selection_of(const song_select *s) {
  if (s->selected < 0) {
    return (model){};
  }

  return (model){.some = true,
                 .kind = ITEM_MAP,
                 .group = s->selected_group,
                 .id = (uint32_t)s->selected};
}

static int32_t find(const song_select *s, model m) {
  if (!m.some) {
    return -1;
  }

  for (uint32_t i = 0; i < s->nitems; i++) {
    if (same_model(model_of(s, &s->items[i]), m)) {
      return (int32_t)i;
    }
  }

  return -1;
}

static uint64_t group_key(const song_select *s, const item *it) {
  return it->group >= 0 ? s->groups[it->group].key : 0;
}

// lazer's expansion of its groups and sets: what is shown of each.
static void expand(song_select *s) {
  bool grouped = s->ngroups > 0;

  for (uint32_t i = 0; i < s->nitems; i++) {
    item *it = &s->items[i];
    uint64_t g = group_key(s, it);
    bool open = !grouped || g == s->open_group;

    switch (it->kind) {
      case ITEM_GROUP:
        it->visible = true;
        it->expanded = g == s->open_group;
        break;

      case ITEM_SET:
        it->visible = open;
        it->expanded =
          (int64_t)it->set == s->expanded && g == s->expanded_group;
        break;

      default:
        it->visible = s->together ? open && (int64_t)it->set == s->expanded &&
                                      g == s->expanded_group
                                  : open;
        break;
    }
  }
}

// lazer's GetSpacingBetweenPanels.
static float spacing(const song_select *s, const item *top,
                     const item *bottom) {
  if ((top->kind == ITEM_GROUP) != (bottom->kind == ITEM_GROUP)) {
    return SPACING * 2;
  }

  if (s->together) {
    if (bottom->kind == ITEM_SET && bottom->expanded) {
      return SPACING * 2;
    }

    if (top->kind == ITEM_MAP && bottom->kind == ITEM_SET) {
      return SPACING * 2;
    }

    if (top->kind == ITEM_MAP || bottom->kind == ITEM_MAP) {
      return SPACING;
    }
  }
  else if (s->selected >= 0) {
    model chosen = selection_of(s);

    if (same_model(model_of(s, top), chosen) ||
        same_model(model_of(s, bottom), chosen)) {
      return SPACING * 2;
    }
  }

  return -SPACING;
}

// lazer's updateYPositions: what is not shown takes no room.
static void layout(song_select *s) {
  float y = HALF;
  const item *above = nullptr;

  for (uint32_t i = 0; i < s->nitems; i++) {
    item *it = &s->items[i];

    if (above && it->visible) {
      y += spacing(s, above, it);
    }

    it->y = y;

    if (it->visible) {
      y += it->height;
      above = it;
    }
  }

  s->extent = y + HALF;
}

static panel *panel_of(song_select *s, const item *it) {
  return &s->panels[it - s->items];
}

static bool push_item(song_select *s, item it) {
  if (!grow((void **)&s->items, &s->items_room, s->nitems + 1,
            sizeof *s->items)) {
    return false;
  }

  s->items[s->nitems++] = it;
  return true;
}

// the list lazer's filters make: the beatmaps matched, sorted, then put in
// their groups, a set before its beatmaps when they are kept together. the
// panels of what was there before stay with it.
static void rebuild(song_select *s) {
  const library *l = s->l;

  // the menu of a panel goes with it.
  s->context = false;
  item *old = s->items;
  panel *was = s->panels;
  uint32_t nold = s->nitems;
  bool fresh = s->together != keeps_together(s);
  model *old_models = calloc(nold ? nold : 1, sizeof *old_models);

  for (uint32_t i = 0; i < nold && old_models; i++) {
    old_models[i] = model_of(s, &old[i]);
  }

  // the collection chosen, its beatmaps sorted to be found.
  free(s->kept);
  s->kept = nullptr;
  s->nkept = 0;

  s->collection = -1;

  for (uint32_t i = 0; s->by_collection && i < l->ncollections; i++) {
    if (same_id(l->collections[i].id, s->collection_id)) {
      s->collection = (int32_t)i;
    }
  }

  if (s->collection >= 0) {
    const library_collection *c = &l->collections[s->collection];

    s->kept = malloc((c->count ? c->count : 1) * sizeof *s->kept);

    if (s->kept) {
      memcpy(s->kept, c->md5s, c->count * sizeof *s->kept);
      s->nkept = c->count;
      qsort(s->kept, s->nkept, sizeof *s->kept, by_md5);
    }
  }

  // a search of a number alone finds beatmaps by their number too.
  char *end = nullptr;
  const char *q = s->query;

  while (*q == ' ') {
    q++;
  }

  long number = *q ? strtol(q, &end, 10) : -1;

  s->number = end && end != q && !end[strspn(end, " ")] && number >= 0 &&
                  number <= INT32_MAX
                ? (int32_t)number
                : -1;

  s->together = keeps_together(s);
  s->nmatched = 0;

  for (uint32_t i = 0; i < l->nmaps; i++) {
    if (passes(s, i)) {
      s->matched[s->nmatched++] = i;
    }
  }

  sum_sets(s);
  sorting = s;
  qsort(s->matched, s->nmatched, sizeof *s->matched, by_sort);

  if (s->group_by == GROUPING_RANK) {
    best_ranks(s);
  }

  if (s->group_by == GROUPING_COLLECTIONS) {
    hold(s);
  }

  // which groups each beatmap goes in, in the order of the beatmaps.
  s->ngroups = 0;
  s->npairs = 0;

  for (uint32_t k = 0; k < s->nmatched; k++) {
    group found[64];
    uint32_t n = s->group_by == GROUPING_NONE
                   ? 0
                   : groups_of(s, s->matched[k], found, countof(found));

    for (uint32_t j = 0; j < n; j++) {
      bool twice = false;

      // a beatmap is once in a group, however many collections of the
      // same name have it.
      for (uint32_t i = 0; i < j && !twice; i++) {
        twice = found[i].key == found[j].key;
      }

      if (twice) {
        continue;
      }

      int32_t g = find_group(s, found[j].key);

      if (g < 0) {
        if (!grow((void **)&s->groups, &s->groups_room, s->ngroups + 1,
                  sizeof *s->groups)) {
          continue;
        }

        g = (int32_t)s->ngroups;
        s->groups[s->ngroups++] = found[j];
      }

      if (!grow((void **)&s->pairs, &s->pairs_room, s->npairs + 1,
                sizeof *s->pairs)) {
        continue;
      }

      s->pairs[s->npairs++] = (pair){(uint32_t)g, s->matched[k]};
    }
  }

  // the groups in lazer's order, and the beatmaps of each in theirs.
  uint32_t *rank = calloc(s->ngroups ? s->ngroups : 1, sizeof *rank);
  uint32_t *place = calloc(s->ngroups ? s->ngroups : 1, sizeof *place);
  uint32_t *start = calloc(s->ngroups + 1, sizeof *start);
  pair *sorted = calloc(s->npairs ? s->npairs : 1, sizeof *sorted);

  s->nitems = 0;
  s->items = nullptr;
  s->items_room = 0;
  s->matches = 0;

  if (rank && place && start && sorted) {
    for (uint32_t g = 0; g < s->ngroups; g++) {
      place[g] = g;
    }

    qsort(place, s->ngroups, sizeof *place, by_group);

    for (uint32_t g = 0; g < s->ngroups; g++) {
      rank[place[g]] = g;
    }

    for (uint32_t i = 0; i < s->npairs; i++) {
      start[rank[s->pairs[i].group] + 1]++;
    }

    for (uint32_t g = 0; g < s->ngroups; g++) {
      start[g + 1] += start[g];
    }

    for (uint32_t i = 0; i < s->npairs; i++) {
      sorted[start[rank[s->pairs[i].group]]++] = s->pairs[i];
    }

    // what lazer's grouping filter makes of them.
    uint32_t at = 0;
    uint32_t rounds = s->group_by == GROUPING_NONE ? 1 : s->ngroups;

    for (uint32_t r = 0; r < rounds; r++) {
      int32_t g = s->group_by == GROUPING_NONE ? -1 : (int32_t)place[r];
      int32_t head = -1;
      int64_t last = -1;
      uint32_t count = g < 0 ? s->nmatched : 0;

      if (g >= 0) {
        while (at + count < s->npairs &&
               sorted[at + count].group == (uint32_t)g) {
          count++;
        }

        head = (int32_t)s->nitems;
        push_item(
          s, (item){.kind = ITEM_GROUP, .group = g, .height = GROUP_HEIGHT});
      }

      for (uint32_t k = 0; k < count; k++) {
        uint32_t map = g < 0 ? s->matched[k] : sorted[at + k].map;
        uint32_t set = l->maps[map].set;
        bool next_set = last != set;

        if (s->together && next_set) {
          if (head >= 0) {
            s->items[head].nested++;
          }

          push_item(s, (item){.kind = ITEM_SET,
                              .group = g,
                              .set = set,
                              .height = SET_HEIGHT});
        }
        else if (!s->together && head >= 0) {
          s->items[head].nested++;
        }

        push_item(
          s, (item){.kind = ITEM_MAP,
                    .group = g,
                    .set = set,
                    .map = map,
                    .height = s->together ? MAP_HEIGHT : STANDALONE_HEIGHT});
        last = set;
        s->matches++;
      }

      at += g >= 0 ? count : 0;
    }
  }

  free(rank);
  free(place);
  free(start);
  free(sorted);

  // the panels follow what they show.
  s->panels = calloc(s->nitems ? s->nitems : 1, sizeof *s->panels);

  if (s->panels && !fresh && old_models && nold) {
    uint32_t size = 1;

    while (size < nold * 2) {
      size *= 2;
    }

    int32_t *table = malloc(size * sizeof *table);

    if (table) {
      memset(table, 0xff, size * sizeof *table);

      for (uint32_t i = 0; i < nold; i++) {
        model m = old_models[i];
        uint64_t h =
          (m.group ^ ((uint64_t)m.kind << 40 | m.id)) * 0x9e3779b97f4a7c15ull;
        uint32_t at = (uint32_t)(h >> 32) & (size - 1);

        while (table[at] >= 0) {
          at = (at + 1) & (size - 1);
        }

        table[at] = (int32_t)i;
      }

      for (uint32_t i = 0; i < s->nitems; i++) {
        model m = model_of(s, &s->items[i]);
        uint64_t h =
          (m.group ^ ((uint64_t)m.kind << 40 | m.id)) * 0x9e3779b97f4a7c15ull;
        uint32_t at = (uint32_t)(h >> 32) & (size - 1);

        while (table[at] >= 0) {
          if (same_model(old_models[table[at]], m)) {
            s->panels[i] = was[table[at]];
            break;
          }

          at = (at + 1) & (size - 1);
        }
      }

      free(table);
    }
  }

  free(old);
  free(was);
  free(old_models);
}

// the keys go to `m`, and the list scrolls to have it in its middle.
static void scroll_to_key(song_select *s, bool now) {
  int32_t i = find(s, s->key);

  // lazer's GetScrollTarget: the set expanded, then the group open, when
  // what the keys were on is gone.
  if (i < 0) {
    i = find(s, (model){.some = s->expanded >= 0,
                        .kind = ITEM_SET,
                        .group = s->expanded_group,
                        .id = (uint32_t)s->expanded});
  }

  if (i < 0) {
    i = find(s, (model){.some = s->open_group != 0,
                        .kind = ITEM_GROUP,
                        .group = s->open_group});
  }

  if (i < 0) {
    return;
  }

  const item *it = &s->items[i];

  s->scroll_to = it->y + it->height / 2 - HALF + LIST_TOP;

  if (now) {
    s->scroll = s->scroll_to;
  }
}

static void tween_toward(tween *t, double time, float to, double length,
                         ease kind, bool now) {
  if (now) {
    tween_set(t, to);
  }
  else if (t->to != to) {
    tween_to(t, time, to, 0, length, kind);
  }
}

// a panel heads for what its state is: lazer's offsets of it, its layers.
// one just shown is there at once.
static void restyle_one(song_select *s, const item *it, double time, bool now) {
  panel *p = panel_of(s, it);
  model m = model_of(s, it);
  bool keyed = same_model(m, s->key);
  bool chosen = same_model(m, selection_of(s));
  bool lit = chosen || it->expanded;
  float x = (it->kind == ITEM_GROUP ? 0
             : it->kind == ITEM_SET ? 20
             : s->together          ? 60
                                    : 20) +
            CORNER;

  x += lit ? 0 : it->kind == ITEM_MAP ? 50 : 100;
  x += keyed ? 0 : 25;

  tween_toward(&p->x, time, x, 400, EASE_OUT_QUINT, now);
  tween_toward(&p->chosen, time, lit ? 1 : 0, lit ? 100 : 200, EASE_OUT_QUINT,
               now);

  bool open = it->expanded;

  if (it->kind == ITEM_SET) {
    tween_toward(&p->open, time, open ? 1 : 0, open ? 600 : 400,
                 open ? EASE_OUT_ELASTIC_QUARTER : EASE_OUT_QUINT, now);
    tween_toward(&p->tab, time, open ? 1 : 0, open ? 200 : 400, EASE_OUT_QUINT,
                 now);
    tween_toward(&p->arrow, time, open ? 1 : 0, 400, EASE_OUT_QUINT, now);
  }
  else if (it->kind == ITEM_GROUP) {
    // the chevron of an open group and its glow.
    tween_toward(&p->open, time, open ? 1 : 0, 500, EASE_OUT_QUINT, now);
    tween_toward(&p->arrow, time, open ? 1 : 0, 500, EASE_OUT_QUINT, now);
  }

  float glow_to = keyed ? 0.5f : 0;

  if (now) {
    tween_set(&p->keyed, glow_to);
  }
  else if (p->keyed.to != glow_to) {
    if (keyed) {
      tween_set(&p->keyed, 1);
      tween_to(&p->keyed, time, 0.5f, 80, 2000, EASE_OUT_QUINT);
    }
    else {
      tween_to(&p->keyed, time, 0, 0, 1000, EASE_OUT_QUINT);
    }
  }
}

static void restyle(song_select *s, double time) {
  for (uint32_t i = 0; i < s->nitems; i++) {
    if (s->panels[i].placed) {
      restyle_one(s, &s->items[i], time, false);
    }
  }
}

// lazer's refreshAfterSelection: the list is laid out again, what the keys
// are on staying where it is on the screen.
static void relayout(song_select *s, double time) {
  int32_t before = find(s, s->key);
  float was = before >= 0 ? s->items[before].y : 0;

  expand(s);
  layout(s);

  int32_t after = find(s, s->key);

  if (before >= 0 && after >= 0) {
    s->scroll += s->items[after].y - was;
  }

  restyle(s, time);
}

// lazer's CurrentSelection set to the beatmap `map` of the group `g`: its
// group opens and its set expands, and the keys go to it.
static void choose(song_select *s, int32_t map, uint64_t g, double time) {
  if (map < 0) {
    return;
  }

  if (s->selected != map || s->selected_group != g) {
    s->selected = map;
    s->selected_group = g;
    s->changed = time;
    s->previewed = false;
    s->open_group = g;
    s->expanded = s->l->maps[map].set;
    s->expanded_group = g;
  }

  s->key = selection_of(s);
  relayout(s, time);
  scroll_to_key(s, false);
}

// the beatmaps under the set of item `index`, the first lazer's
// recommendation without its online one.
static int32_t recommended(const song_select *s, uint32_t index) {
  const item *set = &s->items[index];

  for (uint32_t i = 0; i < s->nitems; i++) {
    const item *it = &s->items[i];

    if (it->kind == ITEM_MAP && it->set == set->set &&
        it->group == set->group) {
      return (int32_t)it->map;
    }
  }

  return -1;
}

static void flash(panel *p, double time) {
  tween_set(&p->flash, 1);
  tween_to(&p->flash, time, 0, 0, 1000, EASE_OUT_QUINT);
}

// lazer's Activate: the keys go to the item, then a group opens or closes,
// a set has its first beatmap selected, and a beatmap is selected or
// played when it already was.
static void activate(song_select *s, uint32_t index, double time) {
  item *it = &s->items[index];
  model m = model_of(s, it);

  flash(&s->panels[index], time);
  s->key = m;

  switch (it->kind) {
    case ITEM_GROUP:
      s->sounds |= SELECT_SOUND_GROUP;

      if (s->open_group == m.group) {
        s->open_group = 0;
        relayout(s, time);
        break;
      }

      s->open_group = m.group;
      expand(s);

      if (s->selected >= 0) {
        int32_t chosen = find(s, selection_of(s));

        if (chosen >= 0 && s->items[chosen].visible) {
          s->key = selection_of(s);
        }
      }

      relayout(s, time);
      scroll_to_key(s, false);
      break;

    case ITEM_SET:
      s->sounds |= SELECT_SOUND_EXPAND;
      choose(s, recommended(s, index), m.group, time);
      break;

    default:
      s->sounds |= SELECT_SOUND_DIFFICULTY;

      if (same_model(m, selection_of(s))) {
        s->sounds |= SELECT_SOUND_CONFIRM;
        request(s, SELECT_START, it->map);
        restyle(s, time);
        break;
      }

      choose(s, (int32_t)it->map, m.group, time);
      break;
  }
}

// the items random takes from: those of the group open, or all.
static bool in_reach(const song_select *s, const item *it) {
  return !s->open_group || find_group(s, s->open_group) < 0 ||
         group_key(s, it) == s->open_group;
}

static bool set_visited(const song_select *s, uint32_t set) {
  for (uint32_t i = 0; i < s->sets[set].count; i++) {
    if (s->visited[s->order[s->sets[set].first + i]]) {
      return true;
    }
  }

  return false;
}

// lazer's nextRandomBeatmap and nextRandomSet, RandomPermutation going
// through each before any again.
static bool random_pick(song_select *s, double time) {
  item_kind kind = s->together ? ITEM_SET : ITEM_MAP;
  bool shuffle = s->random_permutation;
  uint32_t left = 0;

  for (uint32_t i = 0; i < s->nitems; i++) {
    const item *it = &s->items[i];

    if (it->kind != kind || !in_reach(s, it)) {
      continue;
    }

    left += kind == ITEM_SET ? !set_visited(s, it->set) : !s->visited[it->map];
  }

  bool again = shuffle && !left;

  if (again) {
    for (uint32_t i = 0; i < s->nitems; i++) {
      const item *it = &s->items[i];

      if (it->kind != kind || !in_reach(s, it)) {
        continue;
      }

      for (uint32_t j = 0; kind == ITEM_SET && j < s->sets[it->set].count;
           j++) {
        s->visited[s->order[s->sets[it->set].first + j]] = false;
      }

      if (kind == ITEM_MAP) {
        s->visited[it->map] = false;
      }
    }
  }

  model chosen = selection_of(s);
  uint32_t count = 0;

  // those not visited yet, or all but the one selected when that ran out.
  for (int32_t pass = 0; pass < 2; pass++) {
    uint32_t pick = pass ? arc4random_uniform(count) : 0;

    if (pass && !count) {
      return false;
    }

    for (uint32_t i = 0; i < s->nitems; i++) {
      const item *it = &s->items[i];
      bool takes;

      if (it->kind != kind || !in_reach(s, it)) {
        continue;
      }

      if (!shuffle) {
        takes = true;
      }
      else if (again) {
        takes = kind == ITEM_SET ? !(s->selected >= 0 &&
                                     s->l->maps[s->selected].set == it->set)
                                 : !same_model(model_of(s, it), chosen);
      }
      else {
        takes =
          kind == ITEM_SET ? !set_visited(s, it->set) : !s->visited[it->map];
      }

      if (!takes) {
        continue;
      }

      if (!pass) {
        count++;
        continue;
      }

      if (pick--) {
        continue;
      }

      model m = model_of(s, it);

      if (kind == ITEM_SET) {
        choose(s, recommended(s, i), m.group, time);
      }
      else {
        choose(s, (int32_t)it->map, m.group, time);
      }

      return true;
    }
  }

  return false;
}

// lazer's NextRandom: the selection is kept to go back to.
static void random_set(song_select *s, double time) {
  if (!s->nitems) {
    s->sounds |= SELECT_SOUND_ERROR;
    return;
  }

  bool kept = s->selected >= 0 && find(s, selection_of(s)) >= 0;

  if (kept) {
    if (s->nhistory == countof(s->history)) {
      memmove(s->history, s->history + 1, --s->nhistory * sizeof *s->history);
    }

    s->history[s->nhistory++] = selection_of(s);
    s->visited[s->selected] = true;
  }

  if (!random_pick(s, time)) {
    s->nhistory -= kept;
    s->sounds |= SELECT_SOUND_ERROR;
    return;
  }

  s->sounds |= SELECT_SOUND_RANDOM | SELECT_SOUND_SPIN;
}

// lazer's PreviousRandom: back to the beatmap before, in its group when it
// is still there.
static void rewind_selection(song_select *s, double time) {
  if (!s->nitems || !s->nhistory) {
    s->sounds |= SELECT_SOUND_ERROR;
    return;
  }

  model back = s->history[--s->nhistory];
  int32_t found = find(s, back);

  for (uint32_t i = 0; i < s->nitems && found < 0; i++) {
    if (s->items[i].kind == ITEM_MAP && s->items[i].map == back.id) {
      found = (int32_t)i;
    }
  }

  if (found < 0) {
    s->sounds |= SELECT_SOUND_ERROR;
    return;
  }

  if (s->selected >= 0 && s->random_permutation) {
    s->visited[s->selected] = false;
  }

  s->sounds |= SELECT_SOUND_RANDOM | SELECT_SOUND_SPIN;
  choose(s, (int32_t)s->items[found].map, group_key(s, &s->items[found]), time);
}

// lazer's flash of a button, when clicked or its key pressed.
static void flash_button(song_select *s, int32_t id, double time) {
  tween_set(&s->flashes[id], 1);
  tween_to(&s->flashes[id], time, 0, 0, 800, EASE_OUT_QUINT);
}

// lazer's FooterButtonRandom going back: a "Rewind" falls from it as its
// word fades in again.
static void rewind_random(song_select *s, double time) {
  flash_button(s, HIT_RANDOM, time);
  s->rewound_at = time;
  rewind_selection(s, time);
}

// what lazer does once a filter is done: with a single set left its first
// beatmap is selected, the selection moves to another group of its
// beatmap when its own is gone, and the list keeps what was open.
static void filtered(song_select *s, double time) {
  int64_t only = -1;
  bool single = true;
  int32_t first = -1;

  for (uint32_t i = 0; i < s->nitems && single; i++) {
    const item *it = &s->items[i];

    if (it->kind != ITEM_MAP) {
      continue;
    }

    if (first < 0) {
      first = (int32_t)i;
    }

    single = only < 0 || only == it->set;
    only = it->set;
  }

  if (single && first >= 0) {
    bool had = false;

    for (uint32_t i = 0; i < s->nitems && !had; i++) {
      had = s->items[i].kind == ITEM_MAP &&
            same_model(model_of(s, &s->items[i]), selection_of(s));
    }

    if (!had) {
      const item *it = &s->items[first];

      s->selected = -1;
      choose(s, (int32_t)it->map, group_key(s, it), time);
    }
  }

  if (s->selected >= 0 && find(s, selection_of(s)) < 0) {
    for (uint32_t i = 0; i < s->nitems; i++) {
      const item *it = &s->items[i];

      if (it->kind == ITEM_MAP && (int32_t)it->map == s->selected) {
        uint64_t g = group_key(s, it);

        s->selected_group = g;
        s->open_group = g;
        s->expanded = it->set;
        s->expanded_group = g;
        s->key = selection_of(s);
        break;
      }
    }
  }

  relayout(s, time);
}

// the filter or how the list is sorted or grouped changed.
static void refilter(song_select *s, double time) {
  rebuild(s);
  filtered(s, time);
  scroll_to_key(s, true);
}

/* ========================================================================== */
/* the scores of the beatmap heard.                                           */
/* ========================================================================== */

static int by_order(const void *pa, const void *pb) {
  const library_play *a = &sorting->l->plays[*(const uint32_t *)pa];
  const library_play *b = &sorting->l->plays[*(const uint32_t *)pb];
  int c = 0;

  switch (sorting->order_by) {
    case ORDER_ACCURACY:
      c = (b->accuracy > a->accuracy) - (b->accuracy < a->accuracy);
      break;
    case ORDER_COMBO:
      c = (b->max_combo > a->max_combo) - (b->max_combo < a->max_combo);
      break;
    case ORDER_MISSES:
      c = (a->misses > b->misses) - (a->misses < b->misses);
      break;
    case ORDER_DATE:
      c = (b->date > a->date) - (b->date < a->date);
      break;
    default:
      break;
  }

  return c ? c : (b->total > a->total) - (b->total < a->total);
}

// lazer's filter of the selected mods: the scores with the same ones, by
// their acronyms.
static bool same_acronyms(const song_select *s, const library_play *p) {
  uint64_t had = 0;

  for (uint8_t i = 0; i < p->nmods; i++) {
    aoku_mod mod = aoku_mod_of(p->mods[i], strnlen(p->mods[i], 4));

    if (mod == AOKU_MOD_COUNT) {
      return false;
    }

    had |= AOKU_MOD_BIT(mod);
  }

  return had == s->mods.on;
}

static float row_random(row_state *st) {
  st->seed ^= st->seed << 13;
  st->seed ^= st->seed >> 17;
  st->seed ^= st->seed << 5;
  return (float)(st->seed >> 8) / (float)(1u << 24);
}

static constexpr char WHY_NONE[] = "Please select a beatmap!";
static constexpr char WHY_EMPTY[] = "No records yet!";
static constexpr char WHY_SIGN_IN[] =
  "Please sign in to view online leaderboards!";
static constexpr char WHY_BEATMAP[] =
  "Leaderboards are not available for this beatmap!";
static constexpr char WHY_SUPPORTER[] =
  "Please invest in an osu!supporter tag to view this leaderboard!";
static constexpr char WHY_TEAM[] =
  "You are not on a team. Maybe you should join one!";
static constexpr char WHY_FAILED[] = "Couldn't fetch scores!";

// how many scores there are to point at: the rows, then the best of the
// player when lazer shows it under them.
static uint32_t scores_shown(const song_select *s) {
  return s->nrows + (s->own ? 1 : 0);
}

// the score `row` is, and what it has more when it is one of the internet.
static const net_score *row_net(const song_select *s, uint32_t row) {
  return s->online && row < scores_shown(s) && s->rows[row] < s->nnet
           ? &s->net[s->rows[row]]
           : nullptr;
}

static const library_play *row_play(const song_select *s, uint32_t row) {
  if (row >= scores_shown(s)) {
    return nullptr;
  }

  if (s->online) {
    return s->rows[row] < s->nnet ? &s->net[s->rows[row]].play : nullptr;
  }

  return s->rows[row] < s->l->nplays ? &s->l->plays[s->rows[row]] : nullptr;
}

static const net_score *gone_net(const song_select *s, uint32_t row) {
  return s->gone_online && s->gone[row] < s->ngone_net
           ? &s->gone_net[s->gone[row]]
           : nullptr;
}

static const library_play *gone_play(const song_select *s, uint32_t row) {
  if (s->gone_online) {
    return s->gone[row] < s->ngone_net ? &s->gone_net[s->gone[row]].play
                                       : nullptr;
  }

  return s->gone[row] < s->l->nplays ? &s->l->plays[s->gone[row]] : nullptr;
}

// the place lazer writes beside a score, 0 for none.
static uint32_t row_place(const song_select *s, uint32_t row) {
  const net_score *net = row_net(s, row);

  return net ? net->place : row + 1;
}

static void free_net(net_score *net, uint32_t count) {
  for (uint32_t i = 0; i < count; i++) {
    free(net[i].play.mods_json);
  }

  free(net);
}

static void free_ask(board_ask *a) {
  online_board_free(&a->board);

  if (a->access) {
    memset_s(a->access, a->access_size, 0, a->access_size);
  }

  free(a->access);
  free(a);
}

// lazer cancels the request in flight: what it answers is for nobody.
static void drop_ask(song_select *s) {
  uint32_t asking = AVATAR_ASKING;

  if (s->asking && !atomic_compare_exchange_strong(&s->asking->state, &asking,
                                                   AVATAR_LEFT)) {
    free_ask(s->asking);
  }

  s->asking = nullptr;
}

static void *ask_board(void *ctx) {
  board_ask *a = ctx;
  uint32_t asking = AVATAR_ASKING;
  const char *mods[AOKU_MOD_COUNT];

  for (uint32_t i = 0; i < a->nmods; i++) {
    mods[i] = a->mods[i];
  }

  a->reply =
    a->fetch(a->access, a->beatmap, a->scope, mods, a->nmods, &a->board);

  if (!atomic_compare_exchange_strong(&a->state, &asking, AVATAR_CAME)) {
    free_ask(a);
  }

  return nullptr;
}

// room for `count` rows and how each is.
static bool rows_for(song_select *s, uint32_t count) {
  uint32_t had = s->rows_room;

  if (count <= s->rows_room) {
    return true;
  }

  if (!grow((void **)&s->rows, &s->rows_room, count, sizeof *s->rows)) {
    return false;
  }

  row_state *grown =
    realloc(s->states, (size_t)s->rows_room * sizeof *s->states);

  if (!grown) {
    s->rows_room = had;
    return false;
  }

  s->states = grown;
  return true;
}

// lazer's clearScores: what was shown slides away, why there were none
// fades, and its personal best leaves.
static void clear_rows(song_select *s, double time) {
  uint32_t *rows = s->gone;
  row_state *states = s->gone_states;
  uint32_t room = s->gone_room;

  free_net(s->gone_net, s->ngone_net);
  s->gone = s->rows;
  s->gone_states = s->states;
  s->gone_room = s->rows_room;
  s->gone_net = s->net;
  s->ngone_net = s->nnet;
  s->gone_online = s->online;
  s->gone_total = s->board_total;
  s->rows = rows;
  s->states = states;
  s->rows_room = room;
  s->net = nullptr;
  s->nnet = 0;
  s->online = false;
  s->ngone = s->nrows;
  s->gone_rows_at = s->rows_at;
  s->gone_why = s->why;
  s->gone_at = time;
  s->nrows = 0;
  s->rows_at = time;
  s->sounded = 0;
  s->why = nullptr;

  s->gone_own = s->own;

  if (s->own) {
    s->own = false;
    tween_to(&s->best_in, time, 0, 0, 300, EASE_OUT_QUINT);
    tween_to(&s->best_room, time, 0, 0, 300, EASE_OUT_QUINT);
  }

  // the menu of a score goes with it.
  if (s->context_score >= 0) {
    s->context = false;
    s->context_score = -1;
  }
}

// lazer's SetState of why there is no score, which comes as the one before
// fades.
static void say_why(song_select *s, const char *why, double time) {
  s->retrieving = false;
  s->fetch_due = false;
  s->fetch_waits = false;
  s->why = why;
  s->rows_at = time;
}

// the plays of the beatmap the library has, as lazer's local scope orders
// them.
static void read_local(song_select *s) {
  uint32_t count = 0;

  for (uint32_t pass = 0; pass < 2; pass++) {
    for (uint32_t i = 0; i < s->l->nplays; i++) {
      const library_play *p = &s->l->plays[i];

      if (p->map != (uint32_t)s->current ||
          (s->mod_filter && !same_acronyms(s, p))) {
        continue;
      }

      if (pass) {
        s->rows[s->nrows++] = i;
      }
      else {
        count++;
      }
    }

    if (pass || !count || !rows_for(s, count)) {
      break;
    }
  }

  sorting = s;
  qsort(s->rows, s->nrows, sizeof *s->rows, by_order);

  for (uint32_t i = 0; i < s->nrows; i++) {
    s->states[i] = (row_state){.seed = 0x9e3779b9u ^ (s->rows[i] + 1) * 7919u};
  }
}

static void step_board(song_select *s, double time);

// lazer's RefetchScores: nothing is shown while the scores are waited for,
// those of the internet being asked for 300 ms later once its wedge asked
// for some.
static void read_rows(song_select *s, double time) {
  clear_rows(s, time);
  drop_ask(s);
  s->retrieving = false;
  s->fetch_due = false;
  s->fetch_waits = false;

  if (s->current < 0) {
    say_why(s, WHY_NONE, time);
    return;
  }

  if (s->scope == 0) {
    read_local(s);
    s->fetched = true;
    s->why = s->nrows ? nullptr : WHY_EMPTY;
    return;
  }

  // lazer's wedge is only there on its Ranking tab: the site is asked
  // nothing from the other.
  if (!s->ranking) {
    return;
  }

  s->retrieving = true;
  s->retrieving_at = time;
  s->fetch_due = true;
  s->fetch_at = time + (s->fetched ? 300 : 0);

  // the first is asked for at once.
  if (!s->fetched) {
    step_board(s, time);
  }
}

static bool follows(const song_select *s, int64_t player) {
  for (uint32_t i = 0; i < s->who.nfriends; i++) {
    if (s->friends[i] == player) {
      return true;
    }
  }

  return false;
}

// lazer's ToScoreInfo: a score of the site as a play. its mods are taken
// from it.
static void net_of(const song_select *s, online_score *from, net_score *out) {
  library_play *p = &out->play;

  *out = (net_score){.team_id = from->team_id};
  *p = (library_play){
    .map = (uint32_t)s->current,
    .total = from->total,
    .accuracy = from->accuracy,
    .max_combo = from->max_combo,
    .rank = from->rank,
    .date = from->date,
    .user_id = from->user_id,
    .perfect = from->accuracy >= 1,
    .pp = from->pp,
    .legacy_total = from->legacy_total,
    .legacy = from->legacy_id >= 0,
    .online_id = from->id,
    .legacy_online_id = from->legacy_id,
    .mods_json = from->mods,
  };
  from->mods = nullptr;
  snprintf(p->user, sizeof p->user, "%s", from->user);
  snprintf(p->country, sizeof p->country, "%s", from->country);
  snprintf(out->team, sizeof out->team, "%s", from->team);
  snprintf(out->team_name, sizeof out->team_name, "%s", from->team_name);
  library_counts(from->statistics, p->statistics);
  library_counts(from->maximum, p->maximum);
  p->misses = p->statistics[LIBRARY_HIT_MISS];
  p->nmods = library_acronyms(p->mods_json, p->mods);
}

// lazer's OrderByTotalScore: the highest first, then the oldest on the
// site.
static int by_total(const void *pa, const void *pb) {
  const net_score *a = pa, *b = pb;

  if (a->play.total != b->play.total) {
    return a->play.total < b->play.total ? 1 : -1;
  }

  if (a->play.online_id != b->play.online_id) {
    return a->play.online_id < b->play.online_id ? -1 : 1;
  }

  return (a->play.date > b->play.date) - (a->play.date < b->play.date);
}

// lazer's SetScores of what the site answered: its scores in their order,
// each lit when it is the player's best or of who they follow, and their
// best under them.
static void take_board(song_select *s, online_board *board, double time) {
  uint32_t count = board->count + (board->own ? 1 : 0);
  net_score *net = count ? calloc(count, sizeof *net) : nullptr;

  s->retrieving = false;
  s->rows_at = time;
  s->sounded = 0;

  if (!board->count || !net || !rows_for(s, count)) {
    free(net);
    s->why = WHY_EMPTY;
    return;
  }

  for (uint32_t i = 0; i < board->count; i++) {
    net_of(s, &board->scores[i], &net[i]);
  }

  qsort(net, board->count, sizeof *net, by_total);

  for (uint32_t i = 0; i < board->count; i++) {
    net[i].place = i + 1;

    if (board->own && net[i].play.online_id == board->mine.id) {
      net[i].light = LIGHT_OWN;
    }
    else if (s->scope != 1 + ONLINE_SCORES_FRIEND &&
             follows(s, net[i].play.user_id)) {
      net[i].light = LIGHT_FRIEND;
    }
  }

  if (board->own) {
    net_of(s, &board->mine, &net[board->count]);
    net[board->count].place = board->position;
    net[board->count].light = LIGHT_OWN;
  }

  s->net = net;
  s->nnet = count;
  s->online = true;
  s->nrows = board->count;
  s->board_total = board->total;
  s->own = board->own;
  s->why = nullptr;

  for (uint32_t i = 0; i < count; i++) {
    s->rows[i] = i;
    s->states[i] = (row_state){.seed = 0x9e3779b9u ^ (i + 1) * 7919u};
  }

  if (s->own) {
    s->gone_own = false;
    tween_to(&s->best_in, time, 1, 0, 600, EASE_OUT_QUINT);
    tween_to(&s->best_room, time, 1, 0, 300, EASE_OUT_QUINT);
  }
}

// lazer's FetchWithCriteria for a scope of the internet: why its scores
// cannot be asked for, or the request.
static void fetch(song_select *s, double time) {
  const library_map *m = &s->l->maps[s->current];
  online_scope scope = (online_scope)(s->scope - 1);

  s->fetch_due = false;
  s->fetched = true;

  if (s->who.signed_in == SELECT_SIGNED_OUT) {
    say_why(s, WHY_SIGN_IN, time);
  }
  else if (m->online_id <= 0 || m->status <= 0) {
    say_why(s, WHY_BEATMAP, time);
  }
  // lazer's RequiresSupporter.
  else if ((scope == ONLINE_SCORES_COUNTRY || scope == ONLINE_SCORES_FRIEND ||
            s->mod_filter) &&
           !s->who.supporter) {
    say_why(s, WHY_SUPPORTER, time);
  }
  else if (scope == ONLINE_SCORES_TEAM && !s->who.teamed) {
    say_why(s, WHY_TEAM, time);
  }
  else {
    s->fetch_waits = true;
  }
}

// lazer queues its request until who signs in is, and fails it when they
// are not after all.
static void send_fetch(song_select *s, double time) {
  size_t room = sizeof(online_token);
  board_ask *a = nullptr;
  pthread_t thread;

  if (s->who.signed_in == SELECT_SIGNED_OUT) {
    say_why(s, WHY_FAILED, time);
    return;
  }

  if (s->who.signed_in != SELECT_SIGNED_IN || !s->who.access) {
    return;
  }

  char *access = calloc(1, room);

  if (!access || !s->who.access(s->who.ctx, access, room)) {
    free(access);
    return;
  }

  s->fetch_waits = false;
  a = calloc(1, sizeof *a);

  if (!a || !access[0]) {
    memset_s(access, room, 0, room);
    free(access);
    free(a);
    say_why(s, WHY_FAILED, time);
    return;
  }

  a->fetch = s->who.fetch ? s->who.fetch : online_scores;
  a->access = access;
  a->access_size = room;
  a->beatmap = s->l->maps[s->current].online_id;
  a->scope = (online_scope)(s->scope - 1);

  // lazer asks for the scores without a mod by the acronym of its NoMod.
  for (uint32_t i = 0; s->mod_filter && i < AOKU_MOD_COUNT; i++) {
    if (s->mods.on & AOKU_MOD_BIT(i)) {
      snprintf(a->mods[a->nmods++], sizeof a->mods[0], "%s",
               aoku_mod_infos[i].acronym);
    }
  }

  if (s->mod_filter && !a->nmods) {
    snprintf(a->mods[a->nmods++], sizeof a->mods[0], "NM");
  }

  atomic_store(&a->state, AVATAR_ASKING);

  // a test's site answers here.
  if (s->who.fetch) {
    ask_board(a);
  }
  else if (pthread_create(&thread, nullptr, ask_board, a)) {
    free_ask(a);
    say_why(s, WHY_FAILED, time);
    return;
  }
  else {
    pthread_detach(thread);
  }

  s->asking = a;
}

// what became of the scores asked for, as of `time`.
static void step_board(song_select *s, double time) {
  if (s->fetch_due && time >= s->fetch_at && s->current >= 0) {
    fetch(s, time);
  }

  if (s->fetch_waits) {
    send_fetch(s, time);
  }

  if (s->asking && atomic_load(&s->asking->state) == AVATAR_CAME) {
    board_ask *a = s->asking;

    s->asking = nullptr;

    if (a->reply.outcome == ONLINE_DONE) {
      take_board(s, &a->board, time);
    }
    else {
      say_why(s, WHY_FAILED, time);
    }

    free_ask(a);
  }

  // lazer's LoadingLayer comes 250 ms after its scores are waited for.
  bool loading = s->retrieving && time >= s->retrieving_at + 250;

  if (loading != (s->loading.to > 0)) {
    tween_to(&s->loading, time, loading ? 1 : 0, loading ? 50 : 0,
             loading ? 500 : 250, EASE_OUT_QUINT);
  }
}

// the best of the plays of a map, for the rank its panel shows.
static int32_t best_rank(const song_select *s, uint32_t map) {
  const library_play *best = nullptr;

  for (uint32_t i = 0; i < s->l->nplays; i++) {
    const library_play *p = &s->l->plays[i];

    if (p->map == map && (!best || p->total > best->total)) {
      best = p;
    }
  }

  return best ? best->rank : -2;
}

/* ========================================================================== */
/* the panels of the list.                                                    */
/* ========================================================================== */

// lazer's animated StarRatingDisplay: from what it shows to the stars of
// `map` with the mods, slower the more they change. it stays while they are
// worked out.
// lazer's StarRatingDisplay takes longer to go further.
static void stars_to(tween *t, double stars, double time) {
  double length = fmin(1000, 100 + 80 * fabs(stars - t->to));

  tween_to(t, time, (float)stars, 0, length, EASE_OUT_QUINT);
}

static float shown_stars(song_select *s, tween *t, uint32_t map, double time) {
  double stars = stars_of(s->rated, map);

  if (!isnan(stars) && (float)stars != t->to) {
    stars_to(t, stars, time);
  }

  return tween_at(t, time);
}

static float panel_stars(song_select *s, uint32_t index, double time) {
  return shown_stars(s, &s->panels[index].stars, s->items[index].map, time);
}

// lazer's StarRatingDisplay: the stars on the colour they are of, `margin`
// on its sides and `pad` over and under its text, 8 and 2 for its Regular
// size, 7 and 0 for its Small one.
static float star_pill(song_select *s, const frame *f, float x, float y,
                       float scale, float margin, float pad, double stars,
                       float alpha, bool draw) {
  char text[16];
  float size = 14.4f * scale;
  float h = (size + 1.5f * scale) + 2 * pad * scale;

  snprintf(text, sizeof text, "%.2f", floor(stars * 100) / 100);

  float wide = fmaxf(plain(s, f, text, 0, 0, size, 700, FONT_TORUS,
                           (civue_color){}, 0, true, -1.4f * scale),
                     25 * scale);
  margin *= scale;

  float width = margin * 2 + 8 * scale + 3 * scale + wide;

  if (!draw) {
    return width;
  }

  civue_color text_color = select_star_text(stars);

  civue_dl_fill(&s->c->list, box(f, x, y, x + width, y + h), h / 2 * f->u,
                fade(select_star_color(stars), alpha));
  icon(s, f, ICON_STAR, x + margin + 4 * scale, y + h / 2, 8 * scale,
       fade(text_color, alpha));
  plain(s, f, text, x + margin + 11 * scale + wide / 2,
        y + h / 2 - size / 2 - 0.75f * scale, size, 700, FONT_TORUS,
        fade(text_color, alpha), 0.5f, true, -1.4f * scale);
  return width;
}

// lazer's BeatmapSetOnlineStatusPill, its text `size` high with `hpad` on
// its sides, `top` over it and `bottom` under it.
static float status_pill(song_select *s, const frame *f, float x, float y,
                         int32_t status, float size, float hpad, float top,
                         float bottom, float alpha) {
  const char *text;
  uint32_t color;

  if (!status_of(status, &text, &color)) {
    return 0;
  }

  float wide = measure(s, f, text, size, 700, FONT_TORUS) + hpad * 2;
  float h = size + top + bottom;

  if (alpha > 0) {
    civue_dl_fill(&s->c->list, box(f, x, y, x + wide, y + h), h / 2 * f->u,
                  rgb(color, alpha));
    say(s, f, text, x + wide / 2, y + top, size, 700, FONT_TORUS,
        rgb(status == -2 ? BACKGROUND1 : BACKGROUND3, alpha), 0.5f);
  }

  return wide;
}

static void panel_layers(song_select *s, civue_rect r, const panel *p,
                         uint32_t accent, float pulse, float alpha,
                         double time) {
  float hover = tween_at(&p->hover, time);
  float chosen = tween_at(&p->chosen, time);
  float keyed = tween_at(&p->keyed, time);
  float flash_at = tween_at(&p->flash, time);
  float w = (float)(r.x1 - r.x0);

  glow(s, r, HIGHLIGHT, 0.1f * hover * alpha, CANVAS_LIGHT_FLAT);
  glow(s, (civue_rect){r.x0 + w * 0.2f, r.y0, r.x1, r.y1}, accent,
       0.5f * chosen * pulse * alpha, CANVAS_LIGHT_LEFT);
  glow(s, r, HIGHLIGHT, 0.1f * keyed * alpha, CANVAS_LIGHT_FLAT);
  glow(s, r, HIGHLIGHT, 0.3f * keyed * alpha, CANVAS_LIGHT_LEFT);
  glow(s, r, 0xffffff, 0.4f * flash_at * alpha, CANVAS_LIGHT_FLAT);
}

static void edge(song_select *s, civue_rect r, float u, bool lit,
                 uint32_t accent, float alpha) {
  if (lit) {
    shape_shadow(s->c, r, 0, CORNER * u, 2 * u, true,
                 rgb(accent, 0.8f * alpha));
  }
  else {
    r.y0 += u;
    r.y1 += u;
    shape_shadow(s->c, r, 0, CORNER * u, 4 * u, true, rgb(0, 0.2f * alpha));
  }
}

// lazer's PanelSetBackground over `inner`, `x` its left and `y` its top:
// the picture of the set darkened leaning far over the blend of the panel.
static void set_picture(song_select *s, const frame *f, civue_rect inner,
                        float x, float y, float w, float h,
                        const library_map *m, float alpha, double time) {
  civue_draw_list *d = &s->c->list;

  shape_blend(s->c, inner, rgb(BACKGROUND3, alpha), rgb(BACKGROUND4, alpha),
              false);

  const thumb *t = picture(s, m->background);

  if (t && t->image.texture) {
    float iw = (float)t->image.width;
    float ih = (float)t->image.height;
    float pw = (float)(inner.x1 - inner.x0);
    float ph = (float)(inner.y1 - inner.y0);
    float scale = fmaxf(pw / iw, ph / ih);
    float u0 = 0.5f - pw / (iw * scale) / 2;
    float v0 = 0.5f - ph / (ih * scale) / 2;
    float came = clampf((float)((time - t->came) / 400), 0, 1);

    civue_dl_image(d, t->image.texture, inner,
                   (float[4]){u0, v0, 1 - u0, 1 - v0},
                   alpha * eased(EASE_OUT_QUINT, came), 0, false);
  }

  // lazer's dark over it, leaning far: in bands of whole pixels, cut on
  // whole pixels too. two soft edges side by side would let a line of the
  // picture through.
  static constexpr float BAND = 8;
  float top = floorf(py(f, y));
  float bottom = ceilf(py(f, y + h));
  float wide = w * f->u;

  for (float y0 = top; y0 < bottom; y0 += BAND) {
    float y1 = fminf(y0 + BAND, bottom);
    float x0 = roundf(px(f, x) - 0.8f * ((y0 + y1) / 2 - py(f, y)));
    float x1 = x0 + roundf(wide * 0.4f);
    float x2 = x0 + roundf(wide * 0.6f);
    float x3 = x0 + roundf(wide * 1.05f);

    civue_dl_fill(d, (civue_rect){x0, y0, x1, y1}, 0, rgb(0, 0.5f * alpha));
    shape_fade(s->c, (civue_rect){x1, y0, x2, y1}, rgb(0, alpha), 0.5f, 0.3f,
               false);
    shape_fade(s->c, (civue_rect){x2, y0, x3, y1}, rgb(0, alpha), 0.3f, 0.2f,
               false);
  }
}

// whether the set of item `index` shows the beatmap `map` under it, lazer's
// VisibleBeatmaps.
static bool under_set(const song_select *s, uint32_t index, uint32_t map) {
  for (uint32_t i = index + 1; i < s->nitems; i++) {
    const item *it = &s->items[i];

    if (it->kind != ITEM_MAP) {
      break;
    }

    if (it->map == map) {
      return true;
    }
  }

  return false;
}

// lazer's PanelBeatmapSet, 72 high and as wide as the column from `x`:
// the white tab and its arrow while it is open, then over the rest its
// picture darkened leaning far, its title, artist, status and the dots of
// its beatmaps.
static void draw_set(song_select *s, const frame *f, uint32_t index, float x,
                     float y, float alpha, float pulse, double time) {
  const item *it = &s->items[index];
  const panel *p = &s->panels[index];
  const library_map *m = first_of(s, it->set);
  civue_draw_list *d = &s->c->list;
  float open = tween_at(&p->open, time);
  float tab = fmaxf(18 * open, 0);
  float w = f->rw;
  civue_rect r = box(f, x, y, x + w, y + SET_HEIGHT);
  float corner = CORNER * f->u;
  float radii[4] = {corner, corner, corner, corner};

  edge(s, r, f->u, tween_at(&p->chosen, time) > 0.5f, SELECTED, alpha);
  civue_dl_push_round(d, r, radii);
  civue_dl_push_clip(d, r);
  civue_dl_fill(d, r, 0, fade(WHITE, tween_at(&p->tab, time) * alpha));

  float arrow = tween_at(&p->arrow, time);

  if (arrow > 0 && tab > 0) {
    icon(s, f, ICON_RIGHT, x + tab / 2 + 1, y + SET_HEIGHT / 2, 8,
         rgb(BACKGROUND5, arrow * alpha));
  }

  civue_rect inner = box(f, x + tab, y, x + w, y + SET_HEIGHT);

  civue_dl_push_round(d, inner, radii);
  civue_dl_push_clip(d, inner);
  set_picture(s, f, inner, x + tab, y, w - tab, SET_HEIGHT, m, alpha, time);

  // its texts down from 7.5 under the top of a flow 76.5 high, about the
  // middle of the panel.
  float tx = x + tab + 15;
  float ty = (SET_HEIGHT - 76.5f) / 2 + 7.5f + y;

  say(s, f, m->title ? m->title : "", tx, ty, 22, 700, FONT_ALTERNATE,
      fade(WHITE, alpha), 0);
  say(s, f, m->artist ? m->artist : "", tx, ty + 22, 16, 600, FONT_TORUS,
      fade(WHITE, alpha), 0);

  // its status, then the spread of its beatmaps, about the middle of a row
  // 14 high.
  float rx = tx;
  float mid = ty + 22 + 16 + 4 + 7;
  float pill = status_pill(s, f, rx, mid - 6.5f, m->status, 12, 4, 0, 1, alpha);

  rx += pill > 0 ? pill + 5 : 0;

  const set_info *range = &s->sets[it->set];
  uint32_t visible = 0;

  for (uint32_t i = 0; i < range->count; i++) {
    visible += under_set(s, index, s->order[range->first + i]);
  }

  bool show_visible = visible <= 12;
  bool show_hidden = range->count <= 12;
  uint32_t over_visible = 0, over_hidden = 0;
  int8_t last = -1;

  rx += 5;
  icon(s, f, ICON_OSU, rx + 7, mid, 14, fade(WHITE, alpha));
  rx += 14;

  for (uint32_t i = 0; i < range->count; i++) {
    uint32_t map = s->order[range->first + i];
    const library_map *dm = &s->l->maps[map];
    bool shown = under_set(s, index, map);

    if (shown ? !show_visible : !show_hidden) {
      over_visible += shown;
      over_hidden += !shown;
      continue;
    }

    float dw = shown ? 7 : 5;
    float dh = shown ? 12 : 10;

    rx += 1 + (last >= 0 && last != shown ? 1 : 0);
    civue_dl_fill(
      d, box(f, rx, mid - dh / 2, rx + dw, mid + dh / 2), dw / 2 * f->u,
      fade(select_star_color(dm->stars), alpha * (shown ? 1 : 0.5f)));
    rx += dw;
    last = shown;
  }

  char count[16];

  if (over_visible) {
    snprintf(count, sizeof count, "%u", over_visible);
    rx += 1 + say(s, f, count, rx + 1, mid - 6, 12, 400, FONT_TORUS,
                  fade(WHITE, alpha), 0);
  }

  if (over_hidden) {
    snprintf(count, sizeof count, "+%u", over_hidden);
    say(s, f, count, rx + 1, mid - 6, 12, 400, FONT_TORUS,
        fade(WHITE, 0.7f * alpha), 0);
  }

  civue_dl_pop_clip(d);
  civue_dl_pop_round(d);
  panel_layers(s, r, p, 0xffffff, pulse, alpha, time);
  civue_dl_pop_clip(d);
  civue_dl_pop_round(d);
}

// lazer's TrianglesV2 of a panel `h` high, a few outlines rising slowly in
// a colour going from `left` to `right`.
static void triangles(song_select *s, const frame *f, float x, float y, float w,
                      float h, uint32_t seed, civue_color left,
                      civue_color right, double time) {
  civue_draw_list *d = &s->c->list;

  for (uint32_t i = 0; i < 14; i++) {
    uint32_t k = (seed + i) * 2654435761u;
    float at = (float)(k % 1000) / 1000;
    float tx = x + at * w;
    float speed = 15 * (0.5f + (float)(k >> 10 & 255) / 255 * 0.3f);
    float span = h + 125;
    float ty =
      y + h -
      fmodf((float)(k >> 18 & 1023) + (float)(time / 1000) * speed, span) + 10;
    float side = 120 * 1.2f * (0.5f + (float)(k >> 3 & 127) / 127 * 0.5f);
    float tall = side * 0.866f;
    civue_vec2 a = {px(f, tx), py(f, ty - tall)};
    civue_vec2 b = {px(f, tx - side / 2), py(f, ty)};
    civue_vec2 c = {px(f, tx + side / 2), py(f, ty)};
    float thick = fmaxf(side * 0.01f * f->u, 1);
    civue_color color = {lerp(left.r, right.r, at), lerp(left.g, right.g, at),
                         lerp(left.b, right.b, at), lerp(left.a, right.a, at)};

    civue_dl_line(d, a, b, thick, color, false);
    civue_dl_line(d, b, c, thick, color, false);
    civue_dl_line(d, c, a, thick, color, false);
  }
}

// lazer's DrawableRank, 64 by 32 drawn `w` wide: the letters of the rank
// on its colour.
static void rank_badge(song_select *s, const frame *f, float x, float y,
                       float w, int32_t rank, float alpha) {
  float k = w / 64;
  float h = 32 * k;
  const char *letters = rank_letters(rank);
  float size = 25 * k;

  civue_dl_fill(&s->c->list, box(f, x, y, x + w, y + h), h / 2 * f->u,
                rgb(rank_color(rank), alpha));
  plain(s, f, letters, x + w / 2, y + 6 * k + 2 * k, size, 700, FONT_VENERA,
        rgb(0x000000, 0.3f * alpha), 0.5f, false, -3 * k);
  plain(s, f, letters, x + w / 2, y + 6 * k, size, 700, FONT_VENERA,
        rgb(rank_letter_color(rank), alpha), 0.5f, false, -3 * k);
}

// lazer's StarCounter at 0.4 from `x`, its middle at `y`: ten stars 20 wide
// 4 apart.
static void star_counter(song_select *s, const frame *f, float x, float y,
                         double stars, civue_color color, float alpha) {
  for (uint32_t i = 0; i < 10; i++) {
    float part = lerp(0.4f, 1, clampf((float)stars - (float)i, 0, 1));

    icon(s, f, ICON_STAR, x + 9.6f * (float)i + 4, y, 8 * part,
         fade(color, alpha * part));
  }
}

// lazer's PanelBeatmap, 45 high: the colour of its stars down its left
// under its ruleset, then its name, who mapped it and its stars.
static void draw_map(song_select *s, const frame *f, uint32_t index, float x,
                     float y, float alpha, float pulse, double time) {
  const item *it = &s->items[index];
  const panel *p = &s->panels[index];
  const library_map *m = &s->l->maps[it->map];
  civue_draw_list *d = &s->c->list;
  float rated = panel_stars(s, index, time);
  civue_color color = select_star_color(rated);
  civue_color ink = select_star_text(rated);
  uint32_t accent = hex_of(color);
  float w = f->rw;
  civue_rect r = box(f, x, y, x + w, y + MAP_HEIGHT);
  float corner = CORNER * f->u;
  float radii[4] = {corner, corner, corner, corner};

  edge(s, r, f->u, tween_at(&p->chosen, time) > 0.5f, accent, alpha);
  civue_dl_push_round(d, r, radii);
  civue_dl_push_clip(d, r);
  civue_dl_fill(d, r, 0, fade(color, alpha));
  icon(s, f, ICON_OSU, x + 2.5f + 4.5f, y + MAP_HEIGHT / 2, 9,
       fade(ink, ink.a * alpha));

  // past its icon, 9 wide with 2.5 and 1.5 around it.
  float left = x + 13;
  civue_rect inner = box(f, left, y, x + w, y + MAP_HEIGHT);

  civue_dl_push_round(d, inner, radii);
  civue_dl_push_clip(d, inner);
  shape_blend(s->c, inner, rgb(BACKGROUND3, alpha), rgb(BACKGROUND4, alpha),
              false);
  shape_fade(s->c, inner, fade(color, alpha), 0.25f, 0, false);
  triangles(s, f, left, y, w - 13, MAP_HEIGHT, it->map,
            fade(color, 0.12f * alpha), fade(color, 0.12f * alpha), time);

  // its rank, then the rest 5 after it, or 3 back when there is none.
  float fx = left + 6.5f;
  int32_t rank = best_rank(s, it->map);

  if (rank > -2) {
    rank_badge(s, f, fx, y + (MAP_HEIGHT - 16) / 2, 32, rank, alpha);
    fx += 32 + 5;
  }
  else {
    fx += 5 - 3 / 0.875f;
  }

  // two rows 20 and 13.9 high with 3.5 under them, about the middle.
  float top = y + (MAP_HEIGHT - (20 + 15.9f * 0.875f + 3.5f)) / 2;
  char by[256];
  float named = say(s, f, m->difficulty ? m->difficulty : "", fx, top, 16, 600,
                    FONT_TORUS, fade(WHITE, alpha), 0);

  snprintf(by, sizeof by, "mapped by %s", m->mapper ? m->mapper : "");
  say(s, f, by, fx + named + 3, top + 2, 14, 600, FONT_TORUS,
      rgb(CONTENT2, alpha), 0);

  float row = top + 20;
  float pill = star_pill(s, f, fx, row, 0.875f, 7, 0, rated, alpha, true);

  star_counter(s, f, fx + pill + 3, row + 15.9f * 0.875f / 2, rated, color,
               alpha);
  civue_dl_pop_clip(d);
  civue_dl_pop_round(d);
  panel_layers(s, r, p, accent, pulse, alpha, time);
  civue_dl_pop_clip(d);
  civue_dl_pop_round(d);
}

// lazer's SpreadDisplay of a standalone beatmap, from `x` with its middle at
// `y`: the stars of the other beatmaps of its set around its own, eleven of
// them at most. returns its width.
static float spread(song_select *s, const frame *f, float x, float y,
                    uint32_t map, float alpha) {
  const library_map *m = &s->l->maps[map];
  const set_info *range = &s->sets[m->set];
  double others[256];
  uint32_t n = 0;

  for (uint32_t i = 0; i < range->count && n < countof(others); i++) {
    uint32_t other = s->order[range->first + i];

    if (other != map) {
      others[n++] = s->l->maps[other].stars;
    }
  }

  if (!n) {
    return 0;
  }

  // s->order has them from the easiest already.
  constexpr uint32_t MOST = 11;
  uint32_t from = 0, to = n - 1;

  if (n > MOST) {
    uint32_t below = 0;

    while (below < n && others[below] <= m->stars) {
      below++;
    }

    int32_t start = (int32_t)below - 1 - (int32_t)MOST / 2;

    from = (uint32_t)(start<0 ? 0 : start>(int32_t) n - 1 ? n - 1 : start);
    to = from + MOST > n - 1 ? n - 1 : from + MOST;
  }

  uint32_t before = 0, after = 0;

  for (uint32_t i = from; i <= to; i++) {
    before += others[i] < m->stars;
    after += others[i] >= m->stars;
  }

  float at = x + 5;
  uint32_t k = 0;

  for (uint32_t i = from; i <= to && others[i] < m->stars; i++, k++) {
    float fading = from > 0 ? (1 + 4 * (float)(k + 1) / (float)before) / 5 : 1;

    civue_dl_fill(&s->c->list, box(f, at, y - 5, at + 5, y + 5), 2.5f * f->u,
                  fade(select_star_color(others[i]), 0.5f * fading * alpha));
    at += 6;
  }

  at += before ? 1 : 0;
  civue_dl_fill(&s->c->list, box(f, at, y - 6, at + 7, y + 6), 3.5f * f->u,
                fade(select_star_color(m->stars), alpha));
  at += 7 + 2;
  k = 0;

  for (uint32_t i = from; i <= to; i++) {
    if (others[i] < m->stars) {
      continue;
    }

    float fading =
      to < n - 1 ? (1 + 4 * (float)(after - k) / (float)after) / 5 : 1;

    civue_dl_fill(&s->c->list, box(f, at, y - 5, at + 5, y + 5), 2.5f * f->u,
                  fade(select_star_color(others[i]), 0.5f * fading * alpha));
    at += 6;
    k++;
  }

  at -= after ? 1 : 2;

  uint32_t hidden = n - (to - from + 1);

  if (hidden) {
    char count[16];

    snprintf(count, sizeof count, "+%u", hidden);
    at += 5 + plain(s, f, count, at + 5, y - 6, 12, 400, FONT_TORUS,
                    fade(WHITE, alpha), 0, false, 0);
  }

  return at + 5 - x;
}

// lazer's PanelBeatmapStandalone, 72 high: a beatmap alone, coloured by its
// stars down its left, over the picture of its set with its title, artist,
// status, name, who mapped it, its stars and those of its set.
static void draw_standalone(song_select *s, const frame *f, uint32_t index,
                            float x, float y, float alpha, float pulse,
                            double time) {
  const item *it = &s->items[index];
  const panel *p = &s->panels[index];
  const library_map *m = &s->l->maps[it->map];
  civue_draw_list *d = &s->c->list;
  float rated = panel_stars(s, index, time);
  civue_color color = select_star_color(rated);
  civue_color ink = select_star_text(rated);
  uint32_t accent = hex_of(color);
  float w = f->rw;
  civue_rect r = box(f, x, y, x + w, y + STANDALONE_HEIGHT);
  float corner = CORNER * f->u;
  float radii[4] = {corner, corner, corner, corner};

  edge(s, r, f->u, tween_at(&p->chosen, time) > 0.5f, accent, alpha);
  civue_dl_push_round(d, r, radii);
  civue_dl_push_clip(d, r);
  civue_dl_fill(d, r, 0, fade(color, alpha));

  // its ruleset, 12 wide with 4 and 3 around it.
  icon(s, f, ICON_OSU, x + 4 + 6, y + STANDALONE_HEIGHT / 2, 12,
       fade(ink, ink.a * alpha));

  float left = x + 19;
  civue_rect inner = box(f, left, y, x + w, y + STANDALONE_HEIGHT);

  civue_dl_push_round(d, inner, radii);
  civue_dl_push_clip(d, inner);
  set_picture(s, f, inner, left, y, w - 19, STANDALONE_HEIGHT, m, alpha, time);

  float fx = left + 6.5f;
  int32_t rank = best_rank(s, it->map);

  if (rank > -2) {
    rank_badge(s, f, fx, y + (STANDALONE_HEIGHT - 16) / 2, 32, rank, alpha);
    fx += 32 + 5;
  }
  else {
    fx += 5 - 3 / 0.875f;
  }

  // its title 18 high, its artist 14 from 2 higher, a row of 16 with 2 over
  // and under it, and the row of its stars, with 4.8 under all of them.
  float stars_h = 15.9f * 0.875f;
  float top = y + (STANDALONE_HEIGHT - (18 + 12 + 20 + stars_h + 4.8f)) / 2;

  say(s, f, m->title ? m->title : "", fx, top, 18, 700, FONT_ALTERNATE,
      fade(WHITE, alpha), 0);
  say(s, f, m->artist ? m->artist : "", fx, top + 18 - 2, 14, 600, FONT_TORUS,
      fade(WHITE, alpha), 0);

  float row = top + 18 + 12 + 2;
  float rx = fx;
  float pill =
    status_pill(s, f, rx, row + 16 - 13, m->status, 12, 4, 0, 1, alpha);

  rx += pill > 0 ? pill + 4 : 0;
  rx += 3 + say(s, f, m->difficulty ? m->difficulty : "", rx, row, 16, 600,
                FONT_TORUS, fade(WHITE, alpha), 0);

  char by[256];

  snprintf(by, sizeof by, "mapped by %s", m->mapper ? m->mapper : "");
  say(s, f, by, rx, row + 2, 14, 600, FONT_TORUS, rgb(CONTENT2, alpha), 0);

  float stars_y = row + 16 + 2;
  float star = star_pill(s, f, fx, stars_y, 0.875f, 7, 0, rated, alpha, true);

  spread(s, f, fx + star + 3, stars_y + stars_h / 2, it->map, alpha);
  civue_dl_pop_clip(d);
  civue_dl_pop_round(d);
  panel_layers(s, r, p, accent, pulse, alpha, time);
  civue_dl_pop_clip(d);
  civue_dl_pop_round(d);
}

static civue_color mix(civue_color a, civue_color b, float t) {
  return (civue_color){lerp(a.r, b.r, t), lerp(a.g, b.g, t), lerp(a.b, b.b, t),
                       lerp(a.a, b.a, t)};
}

// osu!framework's Darken.
static civue_color darken_by(civue_color c, float by) {
  float k = fmaxf(1, 1 + by);

  return (civue_color){c.r / k, c.g / k, c.b / k, c.a};
}

// lazer's PanelGroup and its kinds for stars, statuses and ranks, 54 high:
// a chevron while it is open, its title, and how many it has pinned to the
// right of the screen.
static void draw_group(song_select *s, const frame *f, uint32_t index, float x,
                       float y, float alpha, float pulse, double time) {
  const item *it = &s->items[index];
  const panel *p = &s->panels[index];
  const group *g = &s->groups[it->group];
  civue_draw_list *d = &s->c->list;
  float open = tween_at(&p->open, time);
  float chevron = tween_at(&p->arrow, time);
  float w = f->rw;
  civue_rect r = box(f, x, y, x + w, y + GROUP_HEIGHT);
  float corner = CORNER * f->u;
  float radii[4] = {corner, corner, corner, corner};
  civue_color accent = rgb(HIGHLIGHT, 1);
  civue_color inside = rgb(BACKGROUND5, 1);
  civue_color title = WHITE;
  civue_color mark = rgb(BACKGROUND3, 1);
  civue_color from = mix(rgb(BACKGROUND6, 1), rgb(HIGHLIGHT, 0.25f), open);
  civue_color to = mix(rgb(BACKGROUND5, 1), rgb(HIGHLIGHT, 0), open);

  switch (g->look) {
    case LOOK_STARS:
      accent = g->value >= 9 ? (civue_color){0.2f, 0.2f, 0.2f, 1}
                             : select_star_color(g->value);
      mark = g->value >= 7 ? WHITE : rgb(BACKGROUND5, 1);
      from = g->value >= 8 ? accent : darken_by(accent, 0.6f);
      to = g->value >= 8 ? darken_by(accent, 0.2f) : darken_by(accent, 0.8f);
      break;

    case LOOK_STATUS: {
      static const struct {
        int32_t status;
        uint32_t color;
      } COLORS[] = {
        {-3, 0xbc8f8f}, {-4, 0xff4500}, {1, 0xb3ff66},  {4, 0xff66ab},
        {3, 0x66ccff},  {0, 0xffd966},  {-1, 0xff9966}, {-2, 0x555555},
      };

      for (uint32_t i = 0; i < countof(COLORS); i++) {
        if (COLORS[i].status == g->value) {
          accent = rgb(COLORS[i].color, 1);
        }
      }

      mark = g->value == -2 ? WHITE : rgb(BACKGROUND5, 1);
      from = darken_by(accent, 0.6f);
      to = darken_by(accent, 0.8f);
      break;
    }

    case LOOK_RANK:
      accent = rgb(rank_color(g->value), 1);
      title = g->value == 4 || g->value >= 5 || g->value == -1
                ? rgb(rank_letter_color(g->value), 1)
                : WHITE;
      mark = g->value == -1 ? WHITE : rgb(BACKGROUND5, 1);
      from = darken_by(accent, 0.6f);
      to = darken_by(accent, 0.8f);
      break;

    default:
      break;
  }

  if (g->look != LOOK_PLAIN) {
    inside = darken_by(accent, 1);
  }

  uint32_t lit = hex_of(accent);

  edge(s, r, f->u, tween_at(&p->chosen, time) > 0.5f, lit, alpha);
  civue_dl_push_round(d, r, radii);
  civue_dl_push_clip(d, r);
  civue_dl_fill(d, r, 0, fade(accent, alpha));

  // its chevron, in a box from 5 to 20 wide as it opens.
  float wide = lerp(5, 20, chevron);

  if (chevron > 0) {
    icon(s, f, ICON_DOWN, x + wide / 2, y + GROUP_HEIGHT / 2, 12,
         fade(mark, chevron * alpha));
  }

  float left = x + wide;
  civue_rect inner = box(f, left, y, x + w, y + GROUP_HEIGHT);

  civue_dl_push_round(d, inner, radii);
  civue_dl_push_clip(d, inner);
  civue_dl_fill(d, inner, 0, fade(inside, alpha));
  triangles(s, f, left, y, w - wide, GROUP_HEIGHT, index * 7 + 3,
            fade(from, from.a * alpha), fade(to, to.a * alpha), time);
  shape_fade(s->c, box(f, left, y, left + (w - wide) / 2, y + GROUP_HEIGHT),
             fade(accent, 0.4f * open * alpha), 1, 0, false);
  say(s, f, g->title, left + 10, y + GROUP_HEIGHT / 2 - 9, 18, 600, FONT_TORUS,
      fade(title, alpha), 0);
  civue_dl_pop_clip(d);
  civue_dl_pop_round(d);

  // how many it has, 50 by 14 and 30 from the right of the screen.
  char count[32];
  float right = x + w - 30 - tween_at(&p->x, time);

  thousands(count, sizeof count, it->nested, grouping(s));
  civue_dl_fill(d, box(f, right - 50, y + 20, right, y + 34), 7 * f->u,
                rgb(0, 0.7f * alpha));
  plain(s, f, count, right - 25, y + 20, 14, 700, FONT_TORUS,
        fade(WHITE, alpha), 0.5f, false, 0);
  panel_layers(s, r, p, lit, pulse, alpha, time);
  civue_dl_pop_clip(d);
  civue_dl_pop_round(d);
}

// lazer's BeatSyncedContainer: the beat `early` ms ahead of the song, taken
// two or more at a time while under `least` ms long. without a song, one
// each second of `time`.
static int64_t beat_of(const select_beat *b, double time, double early,
                       double least, double *into, double *length) {
  bool heard = b->index >= 0 && b->length > 0;
  double each = heard ? b->length : 1000;
  double at = (heard ? (double)b->index * b->length + b->since : time) + early;

  while (each < least) {
    each *= 2;
  }

  double which = floor(at / each);

  *into = at - which * each;
  *length = each;
  return (int64_t)which;
}

// lazer's PulsatingBox of a selected panel, every `every` beats: to 0.8
// over 40ms then back to 0.4 over a beat of 250ms or more.
static float pulse_of(const select_beat *b, double time, int64_t every) {
  double into, length;
  int64_t which = beat_of(b, time, 40, 0, &into, &length);
  int64_t since = which % every;

  if (since < 0) {
    since += every;
  }

  double beat = b->index >= 0 && b->length > 0 ? b->length : 1000;
  double fading = beat;
  double past = (double)since * length + into;

  while (fading < 250) {
    fading *= 2;
  }

  if (past < 40) {
    return lerp(0.4f, 0.8f, eased(EASE_OUT, (float)(past / 40)));
  }

  return lerp(0.8f, 0.4f,
              eased(EASE_OUT, clampf((float)((past - 40) / fading), 0, 1)));
}

// lazer's getFlashInterval: how many beats a panel of depth `layer` flashes
// every, the deeper the less often while staying on the bars.
static int64_t flash_every(int32_t meter, int32_t layer) {
  int64_t beats = 1;
  int32_t left = meter;

  for (int32_t i = 0; i < layer; i++) {
    int32_t factor = left;

    for (int32_t k = 2; k <= left / k; k++) {
      if (left % k == 0) {
        factor = k;
        break;
      }
    }

    factor = factor <= 1 ? 2 : factor;
    beats *= factor;

    if (left % factor == 0) {
      left /= factor;
    }
  }

  return beats;
}

typedef struct {
  uint32_t index;
  float depth;
} drawn_panel;

static int by_depth(const void *pa, const void *pb) {
  const drawn_panel *a = pa;
  const drawn_panel *b = pb;

  return (a->depth < b->depth) - (a->depth > b->depth);
}

static void draw_list(song_select *s, const frame *f, double time,
                      const select_beat *b, float elapsed) {
  float column = f->sw - f->rw;
  float bottom = SCREEN_HEIGHT - FOOTER;
  float half_life = 1 - powf(0.5f, elapsed / 50);
  float present = tween_at(&s->present, time);

  s->focus_dx +=
    ((s->focused ? 300 : 0) - s->focus_dx) * (1 - powf(0.5f, elapsed / 100));
  // groups flash on fewer beats than sets, and sets than beatmaps.
  float pulses[3] = {
    pulse_of(b, time, flash_every(b->meter, 0)),
    pulse_of(b, time, flash_every(b->meter, 1)),
    pulse_of(b, time, flash_every(b->meter, 2)),
  };

  // the dark lazer puts behind the list.
  shape_fade(s->c, box(f, column, 0, f->sw, bottom), rgb(0, present), 0, 0.5f,
             false);
  add_hit(s, HIT_LIST, box(f, column, 0, f->sw, bottom), 0);

  // lazer's range of what has a panel: from the item before the first one
  // 100 above the screen to the one before the first 100 under it, what is
  // shown of them. one gone fades away.
  float above = s->scroll - LIST_TOP - 100;
  float under = s->scroll - LIST_TOP + SCREEN_HEIGHT + 100;
  uint32_t first = 0, last = 0;

  while (first < s->nitems && s->items[first].y < above) {
    first++;
  }

  last = first;

  while (last < s->nitems && s->items[last].y < under) {
    last++;
  }

  first = first > 0 ? first - 1 : 0;
  last = last > 0 ? last - 1 : 0;

  drawn_panel drawn[256];
  uint32_t ndrawn = 0;
  bool spawned = false;
  int32_t chosen = find(s, selection_of(s));
  float chosen_y = chosen >= 0 ? s->items[chosen].y : 0;

  for (uint32_t i = 0; i < s->nitems; i++) {
    item *it = &s->items[i];
    panel *p = &s->panels[i];
    int32_t layer = it->kind == ITEM_GROUP ? -2 : it->kind == ITEM_SET ? -1 : 0;

    if (i < first || i > last || !it->visible) {
      if (p->placed) {
        p->placed = false;
        p->gone = time;
      }

      if (p->gone > 0 && time - p->gone < 200 && ndrawn < countof(drawn)) {
        drawn[ndrawn++] = (drawn_panel){i, 1024 + (float)layer};
      }

      continue;
    }

    if (!p->placed) {
      p->placed = true;
      p->born = time;
      p->gone = 0;
      p->y = it->y;

      // its stars are the ones known, those lazer keeps until they are.
      if (it->kind == ITEM_MAP) {
        double known = stars_of(s->rated, it->map);

        tween_set(&p->stars,
                  (float)(isnan(known) ? s->l->maps[it->map].stars : known));
      }

      restyle_one(s, it, time, true);
      spawned = true;
    }

    if (ndrawn < countof(drawn)) {
      drawn[ndrawn++] =
        (drawn_panel){i, (float)layer + fabsf(chosen_y - it->y) / LIST_HEIGHT};
    }
  }

  // a panel just shown on screen comes from where the one before it is
  // drawn, but for the first and the last.
  if (spawned) {
    uint32_t shown[256];
    uint32_t nshown = 0;

    for (uint32_t i = first; i <= last && i < s->nitems; i++) {
      const panel *p = &s->panels[i];
      float y = LIST_TOP + p->y - s->scroll;

      if (p->placed && y + s->items[i].height > LIST_TOP &&
          y < LIST_TOP + LIST_HEIGHT && nshown < countof(shown)) {
        shown[nshown++] = i;
      }
    }

    for (uint32_t k = 1; k + 1 < nshown; k++) {
      panel *p = &s->panels[shown[k]];

      if (p->born == time) {
        p->y = s->panels[shown[k - 1]].y;
      }
    }
  }

  for (uint32_t i = first; i <= last && i < s->nitems; i++) {
    panel *p = &s->panels[i];

    if (p->placed) {
      p->y += (s->items[i].y - p->y) * half_life;
    }
  }

  qsort(drawn, ndrawn, sizeof *drawn, by_depth);

  for (uint32_t k = 0; k < ndrawn; k++) {
    uint32_t i = drawn[k].index;
    item *it = &s->items[i];
    panel *p = &s->panels[i];
    float y = LIST_TOP + p->y - s->scroll;
    float middle = (y + it->height / 2) / HALF;
    float far = fabsf(1 - middle);
    float curve = (3 - sqrtf(fmaxf(0, 9 - far * far))) * HALF;
    float x = column + curve + tween_at(&p->x, time) +
              ((int32_t)i == chosen ? 0 : s->focus_dx);
    float born = clampf((float)((time - p->born) / 400), 0, 1);
    float alpha = eased(EASE_OUT_QUINT, born) * present;
    bool leaving = !p->placed;

    if (leaving) {
      float gone = (float)(time - p->gone);

      alpha = present * (1 - eased(EASE_OUT_QUINT, clampf(gone / 150, 0, 1)));
      x += 100 * eased(EASE_OUT, clampf(gone / 200, 0, 1));
    }

    if (alpha <= 0) {
      continue;
    }

    switch (it->kind) {
      case ITEM_GROUP:
        draw_group(s, f, i, x, y, alpha, pulses[2], time);
        break;
      case ITEM_SET:
        draw_set(s, f, i, x, y, alpha, pulses[1], time);
        break;
      default:
        if (s->together) {
          draw_map(s, f, i, x, y, alpha, pulses[0], time);
        }
        else {
          draw_standalone(s, f, i, x, y, alpha, pulses[0], time);
        }

        break;
    }

    if (!leaving) {
      add_hit(s, HIT_PANEL + (int32_t)i, box(f, x, y, f->sw, y + it->height),
              0);
    }
  }

  // lazer's bar of where the list is, additive and kept clear of the logo
  // at the bottom.
  float most = fmaxf(s->extent - LIST_HEIGHT, 0);
  float bar =
    LIST_HEIGHT * clampf(LIST_HEIGHT / s->extent, 30 / LIST_HEIGHT, 1);
  float at =
    LIST_TOP + 5 +
    (LIST_HEIGHT - bar - 75) * (most > 0 ? clampf(s->scroll / most, 0, 1) : 0);
  uint32_t quads = s->c->list.quads.len;

  civue_dl_fill(&s->c->list, box(f, f->sw - 13, at, f->sw - 3, at + bar),
                5 * f->u, rgb(0x888888, present));
  canvas_added_since(s->c, quads);
}

/* ========================================================================== */
/* the wedges on the left.                                                    */
/* ========================================================================== */

// lazer's WedgeBackground in a box leaning by SHEAR, its top from x0 to x1:
// a light of B2 added over 60% of it, then B5 at 0.9 over 70% of it fading
// to 0.6. `mirrored` for the one of the filter, which lazer flips. its
// parts lean with it in bands of whole pixels, cut on whole pixels too: two
// soft edges side by side would let a line of what is under them through.
// the box itself is the 0.6 of it.
static void wedge(song_select *s, const frame *f, float x0, float y0, float x1,
                  float y1, float alpha, bool mirrored) {
  static constexpr float BAND = 4;
  civue_draw_list *d = &s->c->list;
  civue_rect r = box(f, x0, y0, x1, y1);
  float wide = (x1 - x0) * f->u;
  float top = floorf((float)r.y0);
  float bottom = ceilf((float)r.y1);
  // what over 0.6 makes 0.9.
  float over = 0.75f;
  civue_color dark = rgb(BACKGROUND5, alpha);

  civue_dl_push_clip(
    d, (civue_rect){r.x0 - SHEAR * (float)(r.y1 - r.y0), r.y0, r.x1, r.y1});

  for (float a = top; a < bottom; a += BAND) {
    float b = fminf(a + BAND, bottom);
    float left = roundf((float)r.x0 - SHEAR * ((a + b) / 2 - (float)r.y0));

    if (mirrored) {
      float cut = left + roundf(wide * 0.4f);

      glow(s, (civue_rect){cut, a, left + roundf(wide), b}, BACKGROUND2,
           0.5f * alpha, CANVAS_LIGHT_LEFT);
    }
    else {
      glow(s, (civue_rect){left, a, left + roundf(wide * 0.6f), b}, BACKGROUND2,
           0.5f * alpha, CANVAS_LIGHT_RIGHT);
    }
  }

  shape_lean(s->c, r, SHEAR, CORNER * f->u, SHAPE_BOTH, fade(dark, 0.6f));

  for (float a = top; a < bottom; a += BAND) {
    float b = fminf(a + BAND, bottom);
    float left = roundf((float)r.x0 - SHEAR * ((a + b) / 2 - (float)r.y0));
    float right = left + roundf(wide);

    if (mirrored) {
      float cut = left + roundf(wide * 0.3f);

      shape_fade(s->c, (civue_rect){left, a, cut, b}, dark, 0, over, false);
      civue_dl_fill(d, (civue_rect){cut, a, right, b}, 0, fade(dark, over));
    }
    else {
      float cut = left + roundf(wide * 0.7f);

      civue_dl_fill(d, (civue_rect){left, a, cut, b}, 0, fade(dark, over));
      shape_fade(s->c, (civue_rect){cut, a, right, b}, dark, over, 0, false);
    }
  }

  civue_dl_pop_clip(d);
}

// `text` cut with lazer's ellipsis to be `room` wide at most.
static const char *truncated(song_select *s, const frame *f, const char *text,
                             float size, float weight, float room, char *out,
                             size_t out_size) {
  if (measure(s, f, text, size, weight, FONT_TORUS) <= room) {
    return text;
  }

  size_t len = strlen(text);

  while (len > 0) {
    // a whole character, however many bytes it is.
    do {
      len--;
    } while (len > 0 && ((uint8_t)text[len] & 0xc0) == 0x80);

    snprintf(out, out_size, "%.*s\xe2\x80\xa6", (int)len, text);

    if (measure(s, f, out, size, weight, FONT_TORUS) <= room) {
      return out;
    }
  }

  return "";
}

// a text of lazer's MarqueeContainer, `width` wide from `x`: one longer
// waits a second, then goes left 50 units a second with a copy of itself
// 50 behind it, over and over. only the wedge cuts it, leaning from `left`
// to `right` where its top is, at -20: a band of a unit at a time.
static void marquee(song_select *s, const frame *f, const char *text, float x,
                    float y, float width, float size, float weight,
                    canvas_font font, civue_color color, double since,
                    float left, float right) {
  float wide = measure(s, f, text, size, weight, font);

  if (wide <= width) {
    say(s, f, text, x, y, size, weight, font, color, 0);
    return;
  }

  float span = wide + 50;
  double period = 1000 + span * 20;
  double into = fmod(fmax(since, 0), period);
  float moved = into < 1000 ? 0 : (float)(into - 1000) / 20;

  for (float a = floorf(y - size * 0.3f); a < y + size * 1.3f; a++) {
    float lean = SHEAR * (a + 0.5f + 20);

    civue_dl_push_clip(&s->c->list,
                       box(f, left - lean, a, right - lean, a + 1));
    say(s, f, text, x - moved, y, size, weight, font, color, 0);
    say(s, f, text, x - moved + span, y, size, weight, font, color, 0);
    civue_dl_pop_clip(&s->c->list);
  }
}

typedef struct {
  const char *label;
  char value[16];
  // how full its bar is, and how full the mods make it: harder over 0,
  // easier under.
  float fill, adjusted;
  int8_t change;
  // how much of the bar is there, and of the red and the green of the mods,
  // on their way.
  float alpha, red, lime;
  // which of the difficulty it is from 1, its tooltip telling of it, 0 for
  // none.
  uint8_t attribute;
} stat;

// lazer's StatisticDifficulty heads for what it shows over 300 ms.
static void animate_stat(song_select *s, uint32_t i, stat *st, double time) {
  float goal[3] = {st->fill, st->adjusted, (float)st->change};

  if (memcmp(goal, s->bar_goal[i], sizeof goal)) {
    memcpy(s->bar_goal[i], goal, sizeof goal);
    tween_to(&s->bar_fill[i], time, clampf(st->fill, 0, 1), 0, 300,
             EASE_OUT_QUINT);
    tween_to(&s->bar_adjusted[i], time, clampf(st->adjusted, 0, 1), 0, 300,
             EASE_OUT_QUINT);
    tween_to(&s->bar_alpha[i], time, st->change < 0 ? 0.5f : 1, 0, 300,
             EASE_OUT_QUINT);
    tween_to(&s->bar_red[i], time, st->change > 0 ? 1 : 0, 0, 300,
             EASE_OUT_QUINT);
    tween_to(&s->bar_lime[i], time, st->change < 0 ? 1 : 0, 0, 300,
             EASE_OUT_QUINT);
  }

  st->fill = tween_at(&s->bar_fill[i], time);
  st->adjusted = tween_at(&s->bar_adjusted[i], time);
  st->alpha = tween_at(&s->bar_alpha[i], time);
  st->red = tween_at(&s->bar_red[i], time);
  st->lime = tween_at(&s->bar_lime[i], time);
}

// lazer's StatisticDifficulty: a bar 2 high filled to `fill`, its label
// under it and its value under that, `width` wide. what the mods make
// harder is red behind the bar, what they make easier green over it.
static void statistic(song_select *s, const frame *f, float x, float y,
                      const stat *st, float width, civue_color accent,
                      float alpha) {
  civue_draw_list *d = &s->c->list;
  civue_rect bar = box(f, x, y, x + width * clampf(st->fill, 0, 1), y + 2);
  civue_rect adjusted =
    box(f, x, y, x + width * clampf(st->adjusted, 0, 1), y + 2);
  // white going to red or to green, each to the other.
  uint32_t ink = lerp_hex(
    lerp_hex(0xffffff, RED, fminf(st->red / fmaxf(1 - st->lime, 1e-3f), 1)),
    LIME, st->lime);

  civue_dl_fill(d, box(f, x, y, x + width, y + 2), f->u, rgb(0, alpha));

  // the bars, the label 2 under them and the value under it.
  if (st->attribute && alpha > 0) {
    add_tip(s, HIT_BLOCK, box(f, x, y, x + width, y + 34), 0, TIP_ATTRIBUTE,
            st->attribute - 1u);
  }

  // harder, black going red behind the bar.
  if (st->red > 0) {
    civue_dl_fill(d, adjusted, f->u, rgb(0, st->red * alpha));
    shape_fade(s->c, adjusted, rgb(RED, st->red * alpha), 0, 1, false);
  }

  civue_dl_fill(d, bar, f->u, fade(accent, st->alpha * alpha));

  // easier, green over it.
  if (st->lime > 0) {
    civue_dl_fill(d, adjusted, f->u, rgb(LIME, st->lime * alpha));
  }

  say(s, f, st->label, x, y + 4, 14, 600, FONT_TORUS, rgb(CONTENT2, alpha), 0);

  float wide =
    say(s, f, st->value, x, y + 18, 16, 400, FONT_TORUS, rgb(ink, alpha), 0);

  // its icon is 8 high with a margin of -4 over it, which lifts it by 2.
  if (st->change) {
    icon(s, f, st->change > 0 ? ICON_SORT_UP : ICON_SORT_DOWN, x + wide + 6,
         y + 18 + 8 - 2, 8, rgb(ink, alpha));
  }
}

// lazer's DifficultyStatisticsDisplay: each as wide as the widest label,
// 65 at least, 8 apart from `x`. too narrow for them, they are lines of
// a label and its value instead, around `middle`.
static float statistics(song_select *s, const frame *f, const stat *stats,
                        uint32_t count, float x, float y, float room,
                        civue_color accent, float alpha) {
  float wide = 65;

  for (uint32_t i = 0; i < count; i++) {
    wide = fmaxf(wide,
                 fminf(measure(s, f, stats[i].label, 14, 600, FONT_TORUS), 85));
  }

  float all = wide * (float)count + 8 * (float)(count - 1);

  if (alpha <= 0) {
    return all;
  }

  bool tiny = room >= 0 && room < all - 20;

  // lazer fades in what it switches to over 200 ms, and hides the other.
  if (room >= 0 && tiny != s->tiny) {
    s->tiny = tiny;
    tween_set(&s->tiny_in, 0);
    tween_to(&s->tiny_in, s->drawn, 1, 0, 200, EASE_IN_QUINT);
  }

  if (room >= 0) {
    alpha *= tween_at(&s->tiny_in, s->drawn);
  }

  if (tiny) {
    float labels = 0;

    for (uint32_t i = 0; i < count; i++) {
      labels =
        fmaxf(labels, measure(s, f, stats[i].label, 12, 600, FONT_TORUS));
    }

    float top = y + 18 - 6 * (float)count;

    for (uint32_t i = 0; i < count; i++) {
      say(s, f, stats[i].label, x, top + 12 * (float)i, 12, 600, FONT_TORUS,
          rgb(CONTENT2, alpha), 0);
      say(s, f, stats[i].value, x + labels + 8, top + 12 * (float)i, 12, 600,
          FONT_TORUS, fade(WHITE, alpha), 0);
    }

    return all;
  }

  for (uint32_t i = 0; i < count; i++) {
    statistic(s, f, x + (wide + 8) * (float)i, y, &stats[i], wide, accent,
              alpha);
  }

  return all;
}

// how much more room than its width a box `high` units high, leaning and
// rounded by `radius`, takes in lazer's flows. its bounding box hugs its
// rounded corners, so it is less than the whole lean.
static float lean_room(float high, float radius) {
  return SHEAR * high - 2 * radius * (1 + SHEAR - sqrtf(1 + SHEAR * SHEAR));
}

// lazer's Statistic of the title: an icon and a text, on a dark box
// leaning from `x` when `boxed` with `pad` before the icon. returns how
// far the next one starts.
static float title_statistic(song_select *s, const frame *f,
                             canvas_icon_kind kind, const char *text, float x,
                             float y, float pad, float least, bool boxed,
                             int32_t id, float alpha, double time) {
  civue_color soft = rgb(CONTENT2, alpha);
  float cell = fmaxf(least, measure(s, f, text, 18, 600, FONT_TORUS));
  // its inside is upright, moved by the lean of its middle.
  float at = boxed ? x + pad - SHEAR * 15 : x;
  float wide = 22 + cell + (boxed ? pad + 13 : 0);

  if (boxed) {
    civue_rect r = box(f, x, y, x + wide, y + 30);

    shape_lean(s->c, r, SHEAR, 5 * f->u, SHAPE_BOTH, rgb(0, 0.2f * alpha));

    // lazer's favourite button: white added over it under the pointer, its
    // heart white.
    if (id >= 0) {
      float lit = tween_at(&s->hovers[id], time);

      if (lit > 0) {
        uint32_t quads = s->c->list.quads.len;

        shape_lean(s->c, r, SHEAR, 5 * f->u, SHAPE_BOTH,
                   fade(WHITE, 0.1f * lit * alpha));
        canvas_added_since(s->c, quads);
      }

      add_hit(s, id, r, SHEAR);
    }
  }

  icon(s, f, kind, at + 9, y + 15, 18, id >= 0 ? fade(WHITE, alpha) : soft);
  say(s, f, text, at + 22 + cell / 2, y + 5, 18, 600, FONT_TORUS, soft, 0.5f);

  return x + wide + 2 + (boxed ? lean_room(30, 5) : 0);
}

// lazer's tempo of a beatmap: its slowest, its fastest, and the one it
// keeps the longest until its last object, the first from the start.
static void tempos(song_select *s, const aoku_beatmap *b) {
  s->bpm_min = s->bpm_max = s->bpm_most = 0;

  if (!b) {
    return;
  }

  double shortest = INFINITY, longest = 0, first = 0, last = 0;
  uint32_t points = 0;

  for (uint32_t i = 0; i < b->ntimings; i++) {
    const aoku_timing *t = &b->timings[i];

    if (t->uninherited) {
      shortest = fmin(shortest, t->beat_length);
      longest = fmax(longest, t->beat_length);
      first = points++ ? first : t->beat_length;
      last = t->time;
    }
  }

  if (!points) {
    shortest = longest = first = 1000;
  }

  if (b->nobjects) {
    last = 0;

    for (uint32_t i = 0; i < b->nobjects; i++) {
      last = fmax(last, b->objects[i].end_time);
    }
  }

  double most = 0, most_for = -1;

  for (uint32_t i = 0, k = 0; i < b->ntimings; i++) {
    const aoku_timing *t = &b->timings[i];

    if (!t->uninherited) {
      continue;
    }

    double length = round(t->beat_length * 1000) / 1000;
    bool seen = false;

    for (uint32_t j = 0; j < i && !seen; j++) {
      seen = b->timings[j].uninherited &&
             round(b->timings[j].beat_length * 1000) / 1000 == length;
    }

    if (!seen) {
      double total = 0;

      for (uint32_t j = i, kj = k; j < b->ntimings; j++) {
        const aoku_timing *u = &b->timings[j];

        if (!u->uninherited) {
          continue;
        }

        if (round(u->beat_length * 1000) / 1000 == length && u->time <= last) {
          double next = last;

          for (uint32_t n = j + 1; n < b->ntimings; n++) {
            if (b->timings[n].uninherited) {
              next = b->timings[n].time;
              break;
            }
          }

          total += next - (kj == 0 ? 0 : u->time);
        }

        kj++;
      }

      if (total > most_for) {
        most_for = total;
        most = length;
      }
    }

    k++;
  }

  s->bpm_min = 60000 / longest;
  s->bpm_max = 60000 / shortest;
  s->bpm_most = 60000 / (most > 0 ? most : first);
}

// lazer's BeatmapSetOnlineStatusPill of the title, which shows the status
// it does not know too. its colours and width go to those of another over
// 400 ms, the text it is masked with changing at once.
static void title_pill(song_select *s, const frame *f, float x, float y,
                       int32_t status, float alpha, double time) {
  const char *text = "UNKNOWN";
  uint32_t color = 0xbc8f8f;

  status_of(status, &text, &color);

  uint32_t ink = status == -2 ? BACKGROUND1 : BACKGROUND3;
  float wide = measure(s, f, text, 14, 700, FONT_TORUS) + 12;

  if (status != s->pill_status) {
    float mix = tween_at(&s->pill_mix, time);
    bool first = s->pill_status == INT32_MIN;

    s->pill_from = first ? color : lerp_hex(s->pill_from, s->pill_to, mix);
    s->pill_ink_from =
      first ? ink : lerp_hex(s->pill_ink_from, s->pill_ink_to, mix);
    s->pill_to = color;
    s->pill_ink_to = ink;
    s->pill_status = status;
    tween_set(&s->pill_mix, 0);
    tween_to(&s->pill_mix, time, 1, 0, first ? 0 : 400, EASE_OUT_QUINT);

    if (first) {
      tween_set(&s->pill_wide, wide);
    }
    else {
      tween_to(&s->pill_wide, time, wide, 0, 400, EASE_OUT_QUINT);
    }
  }

  float mix = tween_at(&s->pill_mix, time);
  float w = tween_at(&s->pill_wide, time);
  civue_rect r = box(f, x, y, x + w, y + 16);

  civue_dl_fill(&s->c->list, r, 8 * f->u,
                rgb(lerp_hex(s->pill_from, s->pill_to, mix), alpha));
  civue_dl_push_clip(&s->c->list, r);
  say(s, f, text, x + w / 2, y + 1, 14, 700, FONT_TORUS,
      rgb(lerp_hex(s->pill_ink_from, s->pill_ink_to, mix), alpha), 0.5f);
  civue_dl_pop_clip(&s->c->list);
}

static void draw_title(song_select *s, const frame *f, double time) {
  float alpha = tween_at(&s->wedge_a, time) * tween_at(&s->present, time);
  float dx = tween_at(&s->wedge_dx, time);
  float lw = f->lw;

  // lazer keeps the wheel from the list on its left side.
  add_hit(s, HIT_LEFT, box(f, -16, -20, lw - 36, SCREEN_HEIGHT - FOOTER),
          SHEAR);

  if (alpha <= 0) {
    return;
  }

  wedge(s, f, -16 + dx, -20, lw + 4 + dx, TITLE_BOTTOM, alpha, false);
  add_hit(s, HIT_BLOCK, box(f, -16 + dx, -20, lw + 4 + dx, TITLE_BOTTOM),
          SHEAR);
  // and the 4 units between it and the details, as lazer's
  // InputBlockingContainer there.
  add_hit(s, HIT_BLOCK,
          box(f, -16 + dx, TITLE_BOTTOM, lw + 4 + dx, TITLE_BOTTOM + 4), SHEAR);

  const library_map *m = s->current >= 0 ? &s->l->maps[s->current] : nullptr;
  float x = 16 + dx;
  double since = time - s->current_at;
  float title_hover = tween_at(&s->hovers[HIT_TITLE], time);
  float artist_hover = tween_at(&s->hovers[HIT_ARTIST], time);
  civue_color title_color = rgb(lerp_hex(0xffffff, YELLOW, title_hover), alpha);
  civue_color artist_color =
    rgb(lerp_hex(0xffffff, YELLOW, artist_hover), alpha);
  // lazer's dummy beatmap without one.
  const char *title = m ? (m->title ? m->title : "") : "no beatmap selected!";
  const char *artist =
    m ? (m->artist ? m->artist : "") : "please select or load a beatmap!";

  title_pill(s, f, x, 12, m ? m->status : -3, alpha, time);
  marquee(s, f, title, x, 32, lw - 22.4f, 32, 400, FONT_ALTERNATE, title_color,
          since, -16 + dx, lw + 4 + dx);
  marquee(s, f, artist, x + 1, 64, lw - 28.8f, 18, 600, FONT_TORUS,
          artist_color, since, -16 + dx, lw + 4 + dx);

  // lazer's links take their whole row.
  if (m) {
    add_hit(s, HIT_TITLE, box(f, x, 32, x + lw - 22.4f, 64), 0);
    add_hit(s, HIT_ARTIST, box(f, x + 1, 64, x + 1 + lw - 28.8f, 82), 0);
  }

  // the statistics: plays and favourites are lazer's online, aoku asks for
  // none and shows lazer's "-".
  char text[64];
  float sx = title_statistic(s, f, ICON_PLAY, "-", -16 + dx, 86, 32, 50, true,
                             -1, alpha, time);

  sx = title_statistic(s, f, ICON_HEART_LINE, "-", sx, 86, 10, 25, true,
                       HIT_FAVOURITE, alpha, time);

  // lazer's length and tempos at the rate of the mods, its TimeSpan
  // flooring the seconds.
  double rate = aoku_mods_rate(&s->mods);
  int64_t seconds = m ? (int64_t)floor(round(m->length / rate) / 1000) : 0;

  if (seconds >= 3600) {
    snprintf(text, sizeof text, "%02lld:%02lld:%02lld",
             (long long)(seconds / 3600), (long long)(seconds / 60 % 60),
             (long long)(seconds % 60));
  }
  else {
    snprintf(text, sizeof text, "%02lld:%02lld", (long long)(seconds / 60),
             (long long)(seconds % 60));
  }

  float lx = sx;

  sx = title_statistic(s, f, ICON_CLOCK, text, sx, 86, 0, 0, false, -1, alpha,
                       time);
  add_tip(s, HIT_BLOCK, box(f, lx, 86, sx - 2, 116), 0, TIP_LENGTH, 0);

  int32_t lo = (int32_t)rint(s->bpm_min * rate);
  int32_t hi = (int32_t)rint(s->bpm_max * rate);

  if (!m) {
    // the default tempo of a beatmap without any.
    snprintf(text, sizeof text, "%d", (int32_t)rint(60 * rate));
  }
  else if (lo == hi) {
    snprintf(text, sizeof text, "%d", hi ? hi : (int32_t)rint(m->bpm * rate));
  }
  else {
    snprintf(text, sizeof text, "%d-%d (mostly %d)", lo, hi,
             (int32_t)rint(s->bpm_most * rate));
  }

  float bx = title_statistic(s, f, ICON_METRONOME, text, sx + 5, 86, 0, 0,
                             false, -1, alpha, time);

  add_tip(s, HIT_BLOCK, box(f, sx + 5, 86, bx - 2, 116), 0, TIP_BPM, 0);

  // the difficulty, a wedge of its own in the title, with the numbers on a
  // darker box inside it by its border.
  float dy = DIFFICULTY_TOP;
  float py0 = dy + 30;

  wedge(s, f, -16 + dx, dy, lw - 24 + dx, TITLE_BOTTOM, alpha, false);

  if (!m) {
    shape_lean(s->c, box(f, -16 + dx, py0, lw - 32 + dx, py0 + 49), SHEAR,
               8 * f->u, SHAPE_BOTH, rgb(BACKGROUND5, 0.8f * alpha));
    return;
  }

  // a beatmap shown anew starts from the stars lazer keeps for it.
  if (s->wedge_stars_of != s->current) {
    s->wedge_stars_of = s->current;

    if (isnan(stars_of(s->rated, (uint32_t)s->current))) {
      stars_to(&s->wedge_stars, m->stars, time);
    }
  }

  float rated = shown_stars(s, &s->wedge_stars, (uint32_t)s->current, time);
  civue_color color = select_star_color(rated);
  civue_color accent = rated < 6.5f ? color : select_star_text(rated);
  // lazer's rating is under the status. its ShearAligningWrapper lines it
  // up by the top of its margin, 5 over it, so it ends the lean of those 5
  // further right.
  float rx = x + SHEAR * 5;
  float pill = star_pill(s, f, rx, dy + 5, 1, 8, 2, rated, alpha, true);
  float nx = rx + pill + 6;
  const char *mapper = m->mapper ? m->mapper : "";
  float by = measure(s, f, " mapped by ", 16, 400, FONT_TORUS);
  float who = measure(s, f, mapper, 16, 600, FONT_TORUS);
  float most = fmaxf(lw - 25 + dx - nx - by - who - 20, 0);
  float ty = dy + 5.95f;
  char cut[256];

  const char *named_as = m->difficulty ? m->difficulty : "";
  const char *shown = truncated(s, f, named_as, 16, 600, most, cut, sizeof cut);
  float named_wide =
    say(s, f, shown, nx, ty, 16, 600, FONT_TORUS, fade(accent, alpha), 0);

  if (shown != named_as) {
    add_tip(s, HIT_BLOCK, box(f, nx, ty, nx + named_wide, ty + 16), 0, TIP_FULL,
            0);
  }

  nx += named_wide;
  nx += say(s, f, " mapped by ", nx, ty, 16, 400, FONT_TORUS,
            fade(accent, alpha), 0);

  float mapper_lit = tween_at(&s->hovers[HIT_MAPPER], time);
  float named = say(s, f, mapper, nx, ty, 16, 600, FONT_TORUS,
                    rgb(lerp_hex(LIGHT2, YELLOW, mapper_lit), alpha), 0);

  add_hit(s, HIT_MAPPER, box(f, nx, ty, nx + named, ty + 16), 0);
  add_tip(s, HIT_MAPPER, box(f, nx, ty, nx + named, ty + 16), 0, TIP_MAPPER, 0);

  shape_lean(s->c, box(f, -16 + dx, py0, lw - 32 + dx, py0 + 49), SHEAR,
             8 * f->u, SHAPE_BOTH, rgb(BACKGROUND5, 0.8f * alpha));

  float gy = py0 + 7.5f;
  uint32_t hits = s->circles + s->sliders;
  float sum = (float)(hits ? hits : 1);
  stat counts[3] = {
    {.label = "Circles", .fill = (float)s->circles / sum},
    {.label = "Sliders", .fill = (float)s->sliders / sum},
    {.label = "Spinners", .fill = fminf((float)s->spinners / 10, 1)},
  };

  snprintf(counts[0].value, sizeof counts[0].value, "%u", s->circles);
  snprintf(counts[1].value, sizeof counts[1].value, "%u", s->sliders);
  snprintf(counts[2].value, sizeof counts[2].value, "%u", s->spinners);

  static const char *const NAMES[] = {"Circle Size", "Approach Rate",
                                      "Accuracy", "HP Drain"};
  aoku_stats base = {m->circle_size, m->approach_rate, m->overall, m->drain};
  aoku_stats felt = aoku_mods_felt(&s->mods, base);
  float values[] = {base.cs, base.ar, base.od, base.hp};
  float adjusted[] = {felt.cs, felt.ar, felt.od, felt.hp};
  stat difficulty[4];

  for (uint32_t i = 0; i < 4; i++) {
    int8_t change = (adjusted[i] > values[i]) - (adjusted[i] < values[i]);

    difficulty[i] = (stat){.label = NAMES[i],
                           .fill = values[i] / 10,
                           .adjusted = adjusted[i] / 10,
                           .change = change,
                           .attribute = (uint8_t)(i + 1)};
    snprintf(difficulty[i].value, sizeof difficulty[i].value, "%g",
             roundf(adjusted[i] * 100) / 100);
  }

  for (uint32_t i = 0; i < 3; i++) {
    animate_stat(s, i, &counts[i], time);
  }

  for (uint32_t i = 0; i < 4; i++) {
    animate_stat(s, 3 + i, &difficulty[i], time);
  }

  // lazer's grid: the counts take what the others leave them, 30 apart.
  float right = lw - 52 + dx;
  float others = statistics(s, f, difficulty, 4, 0, gy, -1, accent, 0);
  float in = alpha * tween_at(&s->stats_in, time);

  statistics(s, f, difficulty, 4, right - others, gy, -1, accent, in);
  statistics(s, f, counts, 3, x, gy, right - others - 30 - x, accent, in);
}

/* ========================================================================== */
/* dropdowns.                                                                 */
/* ========================================================================== */

static int32_t drop_value(const song_select *s, drop which) {
  switch (which) {
    case DROP_SCOPE:
      return s->scope;
    case DROP_ORDER:
      return s->scope == 0 ? s->order_by : 0;
    case DROP_SORT:
      return s->sort;
    case DROP_GROUP:
      return s->group_by;
    case DROP_COLLECTION:
      return s->collection + 1;
    default:
      return 0;
  }
}

// how many choices a dropdown has. lazer's collections are all beatmaps,
// those of the library by their names, then managing them.
static uint32_t drop_count(const song_select *s, drop which) {
  return which == DROP_COLLECTION ? s->l->ncollections + 2 : DROPS[which].count;
}

static const char *drop_text(const song_select *s, drop which, uint32_t i) {
  if (which != DROP_COLLECTION) {
    return DROPS[which].shown[i];
  }

  if (!i) {
    return "All beatmaps";
  }

  if (i <= s->l->ncollections) {
    const char *name = s->l->collections[i - 1].name;

    return name ? name : "";
  }

  return "Manage collections...";
}

static bool drop_enabled(const song_select *s, drop which) {
  return which != DROP_ORDER || s->scope == 0;
}

// lazer's Lighten: brighter by `by`, as bright as white at most.
static civue_color lighter(uint32_t hex, float by, float alpha) {
  civue_color c = rgb(hex, alpha);

  return (civue_color){fminf(c.r * by, 1), fminf(c.g * by, 1),
                       fminf(c.b * by, 1), alpha};
}

// how large what is pressed is: lazer's buttons shrink while held.
static float squeezed(const song_select *s, int32_t id, double time) {
  return id == s->squeezing ? tween_at(&s->squeeze, time) : 1;
}

// lazer's ShearedToggleButton, 30 high, the top of its lean from `x`: dark
// inside a border going down from dark to light, its text upright in its
// middle. returns how wide it is.
static float toggle_button(song_select *s, const frame *f, int32_t id,
                           const char *text, float x, float y, bool on,
                           float alpha, double time) {
  float wide = measure(s, f, text, 17, 400, FONT_ALTERNATE) + 33.4f;

  if (alpha <= 0) {
    return wide;
  }

  float by = lerp(1, 1.2f, tween_at(&s->hovers[id], time));
  float lit = tween_at(&s->flashes[id], time);
  float k = squeezed(s, id, time);
  civue_color dark = lighter(on ? HIGHLIGHT : BACKGROUND3, by, alpha);
  civue_color light = lighter(on ? COLOUR0 : BACKGROUND1, by, alpha);
  float cx = x + wide / 2 - SHEAR * 15;
  float cy = y + 15;
  float w = wide * k, h = 30 * k;
  float x0 = cx - w / 2 + SHEAR * h / 2;
  civue_rect r = box(f, x0, cy - h / 2, x0 + w, cy + h / 2);

  shape_lean(s->c, r, SHEAR, 7 * k * f->u, SHAPE_BOTH, light);
  shape_lean_fade(s->c, r, SHEAR, 7 * k * f->u, SHAPE_BOTH, dark, 1, 0);
  shape_lean(s->c, shape_inset(r, SHEAR, 2 * k * f->u), SHEAR, 5 * k * f->u,
             SHAPE_BOTH, dark);
  say(s, f, text, cx, cy - 8.5f * k, 17 * k, 400, FONT_ALTERNATE,
      on ? rgb(BACKGROUND6, alpha) : fade(WHITE, alpha), 0.5f);

  if (lit > 0) {
    uint32_t first = s->c->list.quads.len;

    shape_lean(s->c, r, SHEAR, 7 * k * f->u, SHAPE_BOTH,
               fade(WHITE, 0.9f * lit * alpha));
    canvas_added_since(s->c, first);
  }

  add_hit(s, id, r, SHEAR);
  return wide;
}

// lazer's ShearedDropdown, 30 high, the top of its lean from `x`: what it
// is about on the left, then what it is set to.
static void draw_drop(song_select *s, const frame *f, drop which, float x,
                      float y, float width, float alpha, double time) {
  const drop_kind *k = &DROPS[which];
  int32_t id = HIT_SCOPE + which;
  bool enabled = drop_enabled(s, which);
  // lazer greys the whole of it when it can't be used.
  float dim = enabled ? 1 : 0.6f;
  bool hovered = enabled && tween_at(&s->hovers[id], time) > 0.5f;
  civue_rect r = box(f, x, y, x + width, y + 30);
  float label = measure(s, f, k->label, 16, 600, FONT_TORUS) + 26;
  civue_color tint = {dim, dim, dim, alpha};

  shape_lean(s->c, r, SHEAR, 7 * f->u, SHAPE_BOTH,
             darken(rgb(hovered ? LIGHT4 : BACKGROUND5, alpha), dim));
  shape_lean(s->c, box(f, x, y, x + label, y + 30), SHEAR, 7 * f->u, SHAPE_BOTH,
             darken(rgb(BACKGROUND3, alpha), dim));
  say(s, f, k->label, x + 10, y + 7, 16, 600, FONT_TORUS, tint, 0);

  char cut[128];
  const char *full = drop_text(s, which, (uint32_t)drop_value(s, which));
  const char *value =
    truncated(s, f, full, 16, 400, width - label - 35, cut, sizeof cut);
  float wide =
    say(s, f, value, x + label + 7, y + 7, 16, 400, FONT_TORUS, tint, 0);

  icon(s, f, ICON_DOWN, x + width - 18, y + 16, 10, tint);
  add_hit(s, id, r, SHEAR);

  if (value != full) {
    add_tip(s, id, box(f, x + label + 7, y + 7, x + label + 7 + wide, y + 23),
            0, TIP_FULL, 1 + (uint32_t)which);
  }
}

// whether the beatmap shown is in collection `i` of the library.
static bool holds_current(const song_select *s, uint32_t i) {
  return s->current >= 0 && i < s->l->ncollections &&
         library_collection_has(&s->l->collections[i],
                                s->l->maps[s->current].md5);
}

// the most a menu shows before it scrolls: 200 for the collections, all
// for the others.
static float menu_most(drop which) {
  return which == DROP_COLLECTION ? 200 : 10000;
}

// lazer's OsuDropdownMenu, under the dropdown open: its choices 20 high,
// 5 in from its sides. a collection has the button to put the beatmap
// shown in it or take it out on its right.
static void draw_menu(song_select *s, const frame *f, double time) {
  if (s->open == DROP_NONE) {
    return;
  }

  float shown = tween_at(&s->drop_open, time);
  const hit *head = hit_of(s, HIT_SCOPE + s->open);

  if (!head || shown <= 0) {
    return;
  }

  uint32_t count = drop_count(s, s->open);
  float x = ((float)head->r.x0 - f->ox) / f->u - 6;
  float y = ((float)head->r.y0 - f->top) / f->u + 35;
  float width = ((float)head->r.x1 - (float)head->r.x0) / f->u;
  float row = 20;
  float full = row * (float)count + 10;
  float most = menu_most(s->open);
  float tall = fminf(full, most) * shown;

  s->menu_extent = fmaxf(full - most, 0);
  scroll_step(&s->menu_motion, &s->menu_scroll, &s->menu_scroll_to,
              s->menu_extent, s->grabbed == GRAB_MENU, s->dt);
  shape_lean(s->c, box(f, x, y, x + width, y + tall), SHEAR, 5 * f->u,
             SHAPE_BOTH, rgb(BACKGROUND5, shown));
  add_hit(s, HIT_MENU, box(f, x, y, x + width, y + tall), SHEAR);
  civue_dl_push_clip(&s->c->list,
                     box(f, x - SHEAR * tall, y, x + width, y + tall));

  for (uint32_t i = 0; i < count; i++) {
    float iy = y + 5 + row * (float)i - s->menu_scroll;

    if (iy + row < y || iy > y + tall) {
      continue;
    }

    float ix = x + 5 - SHEAR * (iy - y);
    int32_t id = HIT_ITEM + (int32_t)i;
    bool chosen = (int32_t)i == drop_value(s, s->open);
    float hover = tween_at(&s->hovers[id], time);
    civue_rect line = box(f, ix, iy, ix + width - 10, iy + row);

    if (chosen || hover > 0) {
      civue_color back = rgb(chosen && hover <= 0 ? BACKGROUND3 : LIGHT4, 1);

      shape_lean(s->c, line, SHEAR, 5 * f->u, SHAPE_BOTH,
                 fade(back, shown * (chosen ? 1 : hover)));
    }

    if (hover > 0) {
      icon(s, f, ICON_RIGHT, ix + 2 + 3 + 4 - 3 * (1 - hover), iy + row / 2 + 1,
           8, rgb(BACKGROUND5, shown * hover));
    }

    say(s, f, drop_text(s, s->open, i), ix + 2 + 15, iy + 2, 16, 400,
        FONT_TORUS, fade(WHITE, shown), 0);
    add_hit(s, id, line, SHEAR);

    // lazer's IconButton at 0.65, 10 from the right.
    bool collection =
      s->open == DROP_COLLECTION && i >= 1 && i <= s->l->ncollections;
    bool in = collection && holds_current(s, i - 1);
    int32_t button = HIT_HOLD + (int32_t)i - 1;

    if (collection && (hover > 0.5f || chosen || in || s->over == button) &&
        s->current >= 0) {
      float bx = ix + width - 10 - 10 - 15 * 0.65f;
      float by = iy + row / 2;
      float lit = s->over == button ? 1 : 0.8f;

      icon(s, f, in ? ICON_MINUS_SQUARE : ICON_PLUS_SQUARE, bx, by, 18 * 0.65f,
           fade(WHITE, lit * shown));
      civue_rect r = box(f, bx - 15 * 0.65f, by - 15 * 0.65f, bx + 15 * 0.65f,
                         by + 15 * 0.65f);

      add_hit(s, button, r, 0);
      add_tip(s, button, r, 0, TIP_HOLD, i - 1);
    }
  }

  civue_dl_pop_clip(&s->c->list);
}

/* ========================================================================== */
/* the scores.                                                                */
/* ========================================================================== */

static const char *const MOD_NAMES[][2] = {
  {"EZ", "easy"},
  {"NF", "no-fail"},
  {"HT", "half-time"},
  {"DC", "daycore"},
  {"HR", "hard-rock"},
  {"SD", "sudden-death"},
  {"PF", "perfect"},
  {"DT", "double-time"},
  {"NC", "nightcore"},
  {"HD", "hidden"},
  {"FL", "flashlight"},
  {"BL", "blinds"},
  {"ST", "strict-tracking"},
  {"AC", "accuracy-challenge"},
  {"TP", "target-practice"},
  {"DA", "difficulty-adjust"},
  {"CL", "classic"},
  {"RD", "random"},
  {"MR", "mirror"},
  {"AL", "alternate"},
  {"SG", "single-tap"},
  {"AT", "autoplay"},
  {"CN", "cinema"},
  {"RX", "relax"},
  {"AP", "autopilot"},
  {"SO", "spun-out"},
  {"TD", "touch-device"},
  {"SV2", "score-v2"},
  {"WU", "wind-up"},
  {"WD", "wind-down"},
  {"TR", "transform"},
  {"WG", "wiggle"},
  {"GR", "grow"},
  {"DF", "deflate"},
  {"TC", "traceable"},
  {"BR", "barrel-roll"},
  {"AD", "approach-different"},
  {"MU", "muted"},
  {"NS", "no-scope"},
  {"MG", "magnetised"},
  {"RP", "repel"},
  {"AS", "adaptive-speed"},
  {"FR", "freeze-frame"},
  {"BU", "bubbles"},
  {"SY", "synesthesia"},
  {"DP", "depth"},
  {"BM", "bloom"},
};

// how lazer's ModType orders a mod, as AsOrdered does: what makes it
// easier, harder, converts it, plays it, is fun, then the system's.
static int32_t mod_kind(const char *acronym) {
  static const char *const KINDS[] = {
    " EZ NF HT DC NR ",
    " HR SD PF DT NC HD FL BL ST AC ",
    " TP DA CL RD MR AL SG ",
    " AT CN RX AP SO ",
    "",
    " TD SV2 ",
  };
  char key[8];

  snprintf(key, sizeof key, " %s ", acronym);

  for (int32_t k = 0; k < (int32_t)countof(KINDS); k++) {
    if (strstr(KINDS[k], key)) {
      return k;
    }
  }

  return 4;
}

static uint32_t mod_color(const char *acronym) {
  static const uint32_t COLORS[] = {LIME,      RED,      PURPLE,
                                    HIGHLIGHT, 0xff66ab, YELLOW};

  return COLORS[mod_kind(acronym)];
}

// the icons of the mods, past those of the canvas, in the order of
// MOD_NAMES, then what lazer puts beside one with more to tell.
enum {
  ICON_MOD_BACK = ICON_COUNT,
  ICON_MOD,
  ICON_MOD_EXTENDER = ICON_MOD + countof(MOD_NAMES),
};

static_assert(ICON_MOD_EXTENDER < ICON_COUNT + 64,
              "the mod select numbers its icons from there");

// the mods of play `p` with their settings.
static void play_mods(const library_play *p, aoku_mods *out);

// what lazer writes beside a mod, empty for nothing.
static void mod_extended(const char *acronym, const aoku_mods *with, char *out,
                         size_t size) {
  aoku_mod mod = aoku_mod_of(acronym, strnlen(acronym, 4));

  out[0] = 0;

  if (mod != AOKU_MOD_COUNT && with) {
    mod_icon_extended(mod, with, out, size);
  }
}

// how wide a ModIcon at `scale` is: 80, or to the end of what is beside
// it.
static float mod_width(const char *acronym, const aoku_mods *with,
                       float scale) {
  char extended[32];

  mod_extended(acronym, with, extended, sizeof extended);
  return (extended[0] ? 58 + 116 : 80) * scale;
}

// lazer's ModIcon of a mod at `scale`, its left at `x` and the middle of
// its height at `y`, wider with what its settings in `with` tell. returns
// how wide it is.
static float draw_mod(song_select *s, const frame *f, const char *acronym,
                      const aoku_mods *with, float x, float y, float scale,
                      float alpha) {
  civue_color color = rgb(mod_color(acronym), alpha);
  civue_color dark = {color.r * 0.1f, color.g * 0.1f, color.b * 0.1f, alpha};
  aoku_mod mod = aoku_mod_of(acronym, strnlen(acronym, 4));
  int32_t which = -1;
  char extended[32];
  float side = 80 * scale;

  for (uint32_t n = 0; n < countof(MOD_NAMES) && which < 0; n++) {
    if (!strcmp(MOD_NAMES[n][0], acronym)) {
      which = (int32_t)n;
    }
  }

  mod_extended(acronym, with, extended, sizeof extended);

  // 116 by 80 from 58, its picture of 194 by 100 fitted in, darkened by
  // 2.8 under the text at 6 right of its middle.
  if (extended[0]) {
    float ex = x + 58 * scale;
    float eh = 116 * scale * 100 / 194;
    float high;
    float lead =
      ink_top(s, f, extended, 34 * scale, 700, FONT_TORUS, false, 0, &high);

    if (s->mod_icons[countof(MOD_NAMES)] == 0) {
      s->mod_icons[countof(MOD_NAMES)] =
        canvas_icon_load(s->c, ICON_MOD_EXTENDER,
                         "Textures/Icons/BeatmapDetails/mod-icon-extender.png")
          ? 1
          : 2;
    }

    if (s->mod_icons[countof(MOD_NAMES)] == 1) {
      canvas_icon_in(
        s->c, (canvas_icon_kind)ICON_MOD_EXTENDER,
        box(f, ex, y - eh / 2, ex + 116 * scale, y + eh / 2),
        (civue_color){color.r / 3.8f, color.g / 3.8f, color.b / 3.8f, alpha});
    }

    plain(s, f, extended, ex + (58 + 6) * scale, y - high / 2 - lead,
          34 * scale, 700, FONT_TORUS, color, 0.5f, false, 0);
  }

  // the picture behind is 135 by 100, fitted in its square.
  float h = side * 100.0f / 135;

  canvas_icon_in(s->c, (canvas_icon_kind)ICON_MOD_BACK,
                 box(f, x, y - h / 2, x + side, y + h / 2), color);

  if (which >= 0 && s->mod_icons[which] == 0) {
    char name[96];

    snprintf(name, sizeof name, "Textures/Icons/Mods/mod-%s.png",
             MOD_NAMES[which][1]);
    s->mod_icons[which] =
      canvas_icon_load(s->c, ICON_MOD + (uint32_t)which, name) ? 1 : 2;
  }

  if (which >= 0 && s->mod_icons[which] == 1) {
    float iw = side * 131.0f / 135;
    float ih = side * 92.0f / 135;
    float mx = x + side / 2;

    canvas_icon_in(s->c, (canvas_icon_kind)(ICON_MOD + which),
                   box(f, mx - iw / 2, y - ih / 2, mx + iw / 2, y + ih / 2),
                   dark);
  }
  else {
    // lazer's acronym, Numeric at 22 black, its glyphs about the middle.
    float high;
    float lead =
      ink_top(s, f, acronym, 22 * scale, 900, FONT_VENERA, false, 0, &high);

    plain(s, f, acronym, x + side / 2, y - high / 2 - lead, 22 * scale, 900,
          FONT_VENERA, dark, 0.5f, false, 0);
  }

  // the cog of a mod set otherwise than by default, 20 about 64, 14 of the
  // square of 80: a circle as dark as the icon, the cog at 0.6 of it.
  if (mod != AOKU_MOD_COUNT && with && aoku_mod_customised(with, mod)) {
    aoku_vec2 at = {px(f, x + 64 * scale), py(f, y + (14 - 40) * scale)};

    canvas_icon(s->c, ICON_CIRCLE, at, 20 * scale * f->u, dark);
    canvas_icon(s->c, ICON_COG, at, 12 * scale * f->u, color);
  }

  return mod_width(acronym, with, scale);
}

// osu!framework's Lighten.
static civue_color lighten_by(civue_color c, float by) {
  float k = fmaxf(1, 1 + by);

  return (civue_color){fminf(c.r * k, 1), fminf(c.g * k, 1), fminf(c.b * k, 1),
                       c.a};
}

// lazer's FormatRank, Humanizer's ToMetric of it.
static void metric(char *out, size_t size, uint32_t n) {
  if (!n) {
    snprintf(out, size, "-");
  }
  else if (n < 1000) {
    snprintf(out, size, "#%u", n);
  }
  else if (n < 1000000) {
    double k =
      round((double)n / (n < 10000 ? 100 : 1000)) / (n < 10000 ? 10 : 1);

    snprintf(out, size, "#%gk", k);
  }
  else {
    snprintf(out, size, "#%.0fM", round((double)n / 1000000));
  }
}

// lazer's IsPerfect: as long a combo as the most results that count for it
// allow.
static bool full_combo(const library_play *p) {
  static const library_hit COMBO[] = {
    LIBRARY_HIT_MISS,
    LIBRARY_HIT_MEH,
    LIBRARY_HIT_OK,
    LIBRARY_HIT_GOOD,
    LIBRARY_HIT_GREAT,
    LIBRARY_HIT_PERFECT,
    LIBRARY_HIT_LARGE_TICK_MISS,
    LIBRARY_HIT_LARGE_TICK_HIT,
    LIBRARY_HIT_COMBO_BREAK,
    LIBRARY_HIT_SLIDER_TAIL_HIT,
  };
  uint64_t most = 0;

  for (uint32_t k = 0; k < countof(COMBO); k++) {
    most += p->maximum[COMBO[k]];
  }

  return p->max_combo == most;
}

// lazer's GetDisplayScore: the classic one grows with the square of how
// many basic judgements there are, rounded to even.
static uint64_t shown_total(const song_select *s, const library_play *p) {
  if (!s->set.classic) {
    return p->total;
  }

  double basic = 0;

  for (uint32_t k = LIBRARY_HIT_MISS; k <= LIBRARY_HIT_PERFECT; k++) {
    basic += p->maximum[k];
  }

  return (uint64_t)rint((basic * basic * 32.57 + 100000) * (double)p->total /
                        1000000);
}

// lazer's DisplayMode of a score, from the narrowest: its statistics go,
// are stacked, then its place gets a column of its own.
enum {
  ROW_MINIMAL,
  ROW_COMPACT,
  ROW_REGULAR,
  ROW_FULL,
};

// its updateDisplayMode as wide as the scores are, at once the first time.
static void row_mode_to(song_select *s, float width, float stats, double time) {
  int32_t mode = width >= 120 + 165 + 200 + 40 ? ROW_FULL
                 : width >= 120 + 165 + 200    ? ROW_REGULAR
                 : width >= 120 + 90 + 200     ? ROW_COMPACT
                                               : ROW_MINIMAL;

  if (mode == s->row_mode) {
    return;
  }

  double length = s->row_mode < 0 ? 0 : 200;
  bool full = mode >= ROW_FULL;

  s->row_mode = mode;
  tween_to(&s->rank_w, time, full ? 40 : 0, 0, length, EASE_OUT_QUINT);
  tween_to(&s->rank_a, time, full ? 1 : 0, 0, length, EASE_OUT_QUINT);
  tween_to(&s->stats_a, time, mode >= ROW_COMPACT ? 1 : 0, 0, length,
           EASE_OUT_QUINT);
  tween_to(&s->stats_dx, time, mode >= ROW_COMPACT ? 0 : stats, 0, length,
           EASE_OUT_QUINT);

  if (mode >= ROW_COMPACT) {
    s->stats_down = mode == ROW_COMPACT;
    tween_to(&s->stats_k, time, s->stats_down ? 0.8f : 1, 0, length,
             EASE_OUT_QUINT);
  }
}

// text as plain writes it over a shadow of `shadow` black, `drop` of its
// size down.
static void shadowed(song_select *s, const frame *f, const char *text, float x,
                     float y, float size, float weight, canvas_font font,
                     civue_color color, float anchor, bool fixed, float spacing,
                     float shadow, float drop) {
  plain(s, f, text, x, y + drop * size, size, weight, font,
        rgb(0x000000, shadow * color.a), anchor, fixed, spacing);
  plain(s, f, text, x, y, size, weight, font, color, anchor, fixed, spacing);
}

// lazer's rank letter of a score, its glyphs about `x` and `y`: Numeric at
// 14, going down from white or light gold for the S ones.
static void rank_letter(song_select *s, const frame *f, int32_t rank, float x,
                        float y, float alpha) {
  static constexpr float SIZE = 14;
  static constexpr uint32_t BANDS = 16;
  const char *letters = rank_letters(rank);
  float high;
  float lead = ink_top(s, f, letters, SIZE, 700, FONT_VENERA, false, -2, &high);
  float upper = y - high / 2;
  float top = upper - lead;
  uint32_t first = rank == 4 || rank == 6   ? 0xffe7a8
                   : rank == 5 || rank == 7 ? 0xffffff
                                            : 0;

  shadowed(s, f, letters, x, top, SIZE, 700, FONT_VENERA,
           rgb(rank_letter_color(rank), alpha), 0.5f, false, -2, 0.3f, 0.08f);

  if (!first) {
    return;
  }

  // the colour of its top over it in bands, less of it each further down.
  for (uint32_t k = 0; k < BANDS; k++) {
    float y0 = k ? upper + high * (float)k / BANDS : top - SIZE;
    float y1 =
      k + 1 < BANDS ? upper + high * (float)(k + 1) / BANDS : top + SIZE;

    civue_dl_push_clip(&s->c->list, box(f, x - SIZE * 2, y0, x + SIZE * 2, y1));
    plain(s, f, letters, x, top, SIZE, 700, FONT_VENERA,
          rgb(first, alpha * (1 - ((float)k + 0.5f) / BANDS)), 0.5f, false, -2);
    civue_dl_pop_clip(&s->c->list);
  }
}

// an upright picture over `pic`, seen through what leans from x0 to x1 of
// its top edge at `y`, `h` high with corners of `radius`, as lazer masks
// one: a row of pixels at a time, each cut where the shape is.
static void lean_picture(song_select *s, const frame *f, civue_texture t,
                         civue_rect pic, float x0, float x1, float y, float h,
                         float radius, float alpha) {
  float u = f->u;
  float top = py(f, y);
  float bottom = py(f, y + h);
  float pw = (float)(pic.x1 - pic.x0);
  float ph = (float)(pic.y1 - pic.y0);

  for (float j = floorf(top); j < bottom; j++) {
    float ya = fmaxf(j, top);
    float yb = fminf(j + 1, bottom);
    float v = ((ya + yb) / 2 - top) / u;
    float in = 0;

    if (v < radius || v > h - radius) {
      float off = v < radius ? radius - v : v - (h - radius);

      in = radius - sqrtf(fmaxf(radius * radius - off * off, 0));
    }

    float xa = fmaxf(px(f, x0 + in - SHEAR * v), (float)pic.x0);
    float xb = fminf(px(f, x1 - in - SHEAR * v), (float)pic.x1);

    if (xb <= xa) {
      continue;
    }

    float uv[4] = {
      (xa - (float)pic.x0) / pw,
      (ya - (float)pic.y0) / ph,
      (xb - (float)pic.x0) / pw,
      (yb - (float)pic.y0) / ph,
    };

    civue_dl_image(&s->c->list, t, (civue_rect){xa, ya, xb, yb}, uv, alpha, 0,
                   false);
  }
}

// lazer's gradient under the score of a row, from Background3 at nothing at
// x0 of its top edge to the colour of its rank at x1, and that colour on to
// `cut`. it blends straight, as two layers do going along curves:
// Background3 at t / (1 + t), the rank over it at t squared. in bands, each
// layer in pieces along which it goes straight.
static void rank_fade(song_select *s, const frame *f, float x0, float x1,
                      float cut, float y, uint32_t rank, float alpha) {
  static constexpr uint32_t BANDS = 10;
  static constexpr float UNDER[] = {0, 0.5f, 1};
  static constexpr float OVER[] = {0, 1 / 3.0f, 2 / 3.0f, 1};
  float top = py(f, y);
  float bottom = py(f, y + ROW);
  civue_color under = rgb(BACKGROUND3, alpha);
  civue_color over = rgb(rank, alpha);

  for (uint32_t k = 0; k < BANDS; k++) {
    float y0 = k ? roundf(lerp(top, bottom, (float)k / BANDS)) : top;
    float y1 = k + 1 < BANDS ? roundf(lerp(top, bottom, (float)(k + 1) / BANDS))
                             : bottom;
    float lean = -SHEAR * ((y0 + y1) / 2 - top) / f->u;

    for (uint32_t i = 0; i + 1 < countof(UNDER); i++) {
      float a = UNDER[i], b = UNDER[i + 1];

      shape_fade(s->c,
                 (civue_rect){roundf(px(f, lerp(x0, x1, a) + lean)), y0,
                              roundf(px(f, lerp(x0, x1, b) + lean)), y1},
                 under, a / (1 + a), b / (1 + b), false);
    }

    for (uint32_t i = 0; i + 1 < countof(OVER); i++) {
      float a = OVER[i], b = OVER[i + 1];

      shape_fade(s->c,
                 (civue_rect){roundf(px(f, lerp(x0, x1, a) + lean)), y0,
                              roundf(px(f, lerp(x0, x1, b) + lean)), y1},
                 over, a * a, b * b, false);
    }

    civue_dl_fill(
      &s->c->list,
      (civue_rect){roundf(px(f, x1 + lean)), y0, roundf(px(f, cut)), y1}, 0,
      over);
  }
}

// a part of a line from `a` to `b` that is left of `edge` at the top, `y`,
// leaning as the row does. false when none is.
static bool left_of_lean(aoku_vec2 *a, aoku_vec2 *b, float edge, float y) {
  float ga = edge - SHEAR * (a->y - y) - a->x;
  float gb = edge - SHEAR * (b->y - y) - b->x;

  if (ga < 0 && gb < 0) {
    return false;
  }

  if (ga < 0 || gb < 0) {
    float t = ga / (ga - gb);
    aoku_vec2 at = {a->x + (b->x - a->x) * t, a->y + (b->y - a->y) * t};

    *(ga < 0 ? a : b) = at;
  }

  return true;
}

// lazer's TrianglesV2 of a row: SpawnRatio 2 and Velocity 0.7 over the
// right part, `wide` units, upright from the top right `x` and `y`, their
// colour going from nothing to the rank darkened. each is an outline 0.02
// of it thick, 100 wide, rising from under the row while the row is.
static void row_triangles(song_select *s, const frame *f, row_state *st,
                          float x, float y, float wide, uint32_t rank,
                          float alpha, double time) {
  static constexpr float HIGH = 100 * 0.866f;
  civue_draw_list *d = &s->c->list;
  uint32_t count = (uint32_t)fmaxf(floorf(wide * 0.02f * 2), 1);
  float dt = st->moved > 0 ? (float)fmin(time - st->moved, 1000) : 0;
  float reach = HIGH / ROW;

  count = count < countof(st->tx) ? count : countof(st->tx);

  for (uint32_t i = 0; i < count; i++) {
    bool fresh = st->moved <= 0;

    if (!fresh) {
      st->ty[i] -= dt / 1000 * 0.7f * fmaxf(0.5f, st->speed[i]);
    }

    if (fresh || st->ty[i] + reach < 0) {
      // lazer's speeds, normal about 0.5 with a deviation of 0.16.
      float u1 = 1 - row_random(st), u2 = 1 - row_random(st);
      float normal = sqrtf(-2 * logf(u1)) * sinf(2 * (float)M_PI * u2);

      st->tx[i] = row_random(st);
      st->ty[i] = fresh ? lerp(-reach, 1, row_random(st)) : 1;
      st->speed[i] = fmaxf(0.5f + 0.16f * normal, 0.1f);
    }
  }

  st->moved = time;

  if (alpha <= 0) {
    return;
  }

  civue_color dark = darken_by(rgb(rank, 1), 0.2f);
  civue_color back = rgb(BACKGROUND3, 1);
  float left = x - wide;
  float thick = 1.85f;
  // its border is inside it.
  float shrink = 1 - thick / 2 / (100 / (2 * sqrtf(3)));

  civue_dl_push_clip(d, box(f, left, y, x, y + ROW));

  for (uint32_t i = 0; i < count; i++) {
    float cx = left + st->tx[i] * wide;
    float cy = y + st->ty[i] * ROW + HIGH * 2 / 3;
    aoku_vec2 corners[3] = {
      {cx, cy - HIGH * 2 / 3 * shrink},
      {cx + 50 * shrink, cy + HIGH / 3 * shrink},
      {cx - 50 * shrink, cy + HIGH / 3 * shrink},
    };

    for (uint32_t e = 0; e < 3; e++) {
      aoku_vec2 a = corners[e], b = corners[(e + 1) % 3];
      uint32_t pieces = (uint32_t)ceilf(fabsf(b.x - a.x) / 20);

      for (uint32_t k = 0; k < pieces; k++) {
        aoku_vec2 pa = {lerp(a.x, b.x, (float)k / (float)pieces),
                        lerp(a.y, b.y, (float)k / (float)pieces)};
        aoku_vec2 pb = {lerp(a.x, b.x, (float)(k + 1) / (float)pieces),
                        lerp(a.y, b.y, (float)(k + 1) / (float)pieces)};
        float t = clampf(((pa.x + pb.x) / 2 - left) / wide, 0, 1);

        if (!left_of_lean(&pa, &pb, x - 1, y)) {
          continue;
        }

        civue_color color = {lerp(back.r, dark.r, t), lerp(back.g, dark.g, t),
                             lerp(back.b, dark.b, t), t * alpha};

        civue_dl_line(d, (civue_vec2){px(f, pa.x), py(f, pa.y)},
                      (civue_vec2){px(f, pb.x), py(f, pb.y)}, thick * f->u,
                      color, false);
      }
    }
  }

  civue_dl_pop_clip(d);
}

// how wide lazer's statistics of a score are with their padding, before
// they are scaled: the combo and the accuracy at least 60 and 55, side by
// side 20 apart or stacked.
static float stats_wide(song_select *s, const frame *f) {
  float combo = fmaxf(measure(s, f, "MAX COMBO", 12, 600, FONT_TORUS), 60);
  float accuracy = fmaxf(measure(s, f, "ACCURACY", 12, 600, FONT_TORUS), 55);

  return (s->stats_down ? fmaxf(combo, accuracy) : combo + 20 + accuracy) + 10;
}

// lazer's fade of a score `at` down its scroll, past the bottom of what
// shows or the top once scrolled: from what it is at its top to what it is
// at its bottom, as a gradient over all of it.
static void row_fade(song_select *s, const frame *f, uint32_t first, float top,
                     float scroll, float at, float fade_top,
                     float fade_bottom) {
  float under = at + ROW;
  float a, b;

  if (under >= fade_bottom) {
    a = fminf(1 - (at - fade_bottom) / ROW, 1);
    b = fminf(1 - (under - fade_bottom) / ROW, 1);
  }
  else if (at < fade_top) {
    a = fminf(1 - (fade_top - at) / ROW, 1);
    b = fminf(1 - (fade_top - under) / ROW, 1);
  }
  else {
    return;
  }

  civue_dl_fade_down(&s->c->list, first, py(f, top + at - scroll), a,
                     py(f, top + under - scroll), b, 3);
}

// lazer's AsOrdered of the first eight mods of `p`, by their kind then by
// their acronym, as indices into them.
static void ordered_mods(const library_play *p, uint8_t order[8]) {
  uint32_t n = p->nmods < 8 ? p->nmods : 8;

  for (uint32_t m = 0; m < n; m++) {
    order[m] = (uint8_t)m;
  }

  for (uint32_t m = 1; m < n; m++) {
    for (uint32_t j = m; j > 0; j--) {
      const char *a = p->mods[order[j - 1]], *b = p->mods[order[j]];
      int32_t ka = mod_kind(a), kb = mod_kind(b);

      if (ka < kb || (ka == kb && strcmp(a, b) <= 0)) {
        break;
      }

      uint8_t was = order[j];

      order[j] = order[j - 1];
      order[j - 1] = was;
    }
  }
}

// the flag of the country `code`, read the first time. the one drawn the
// longest ago gives its place when there is none left.
static const canvas_image *flag_image(song_select *s, const char *code) {
  uint32_t oldest = 0;
  char name[64];

  for (uint32_t i = 0; i < FLAGS; i++) {
    if (s->flags[i].texture && !strcmp(s->flag_of[i], code)) {
      s->flag_used[i] = s->frame_count;
      return &s->flags[i];
    }

    if (s->flag_used[i] < s->flag_used[oldest]) {
      oldest = i;
    }
  }

  canvas_image_free(s->c, &s->flags[oldest]);
  snprintf(name, sizeof name, "Textures/Flags/%s.png", code);
  s->flags[oldest] = canvas_image_built(s->c, name);

  if (!s->flags[oldest].texture) {
    s->flags[oldest] = canvas_image_built(s->c, "Textures/Flags/__.png");
  }

  snprintf(s->flag_of[oldest], sizeof s->flag_of[oldest], "%s", code);
  s->flag_used[oldest] = s->frame_count;
  return &s->flags[oldest];
}

// lazer's BeatmapLeaderboardScore of `p`, the `i`th, the top left of its
// lean at `x` and `y`, `width` wide. `net` is what it has more when it is
// of the internet. it was added at `added`, and takes the pointer when
// `live`.
static void draw_row(song_select *s, const frame *f, const library_play *p,
                     const net_score *net, uint32_t i, row_state *st, float x,
                     float y, float width, float alpha, double added, bool live,
                     double time) {
  civue_draw_list *d = &s->c->list;
  float corner = CORNER * f->u;
  float lit = tween_at(&st->lit, time);
  float right = s->set.classic ? 200 : 170;
  float label = tween_at(&s->rank_w, time);
  uint32_t rank = rank_color(p->rank);
  char place[16], text[64], cut[96];

  uint32_t ranked = net ? net->place : i + 1;
  light_kind light = net ? net->light : LIGHT_NONE;

  metric(place, sizeof place, ranked);
  shape_lean(s->c, box(f, x, y, x + width, y + ROW), SHEAR, corner, SHAPE_BOTH,
             fade(lighten_by(rgb(BACKGROUND3, 1), 0.2f * lit), 0.4f * alpha));

  // its place, in a column of its own when there is room.
  float placed = tween_at(&s->rank_a, time) * alpha;

  // lazer's highlight under it and 10 under what follows: the best of the
  // player from one green to another, a score of who they follow from one
  // pink to another, both lighter under the pointer.
  if (placed > 0 && light != LIGHT_NONE) {
    bool own = light == LIGHT_OWN;
    civue_rect lit_box = box(f, x, y, x + label + 10, y + ROW);
    civue_color from =
      lighten_by(rgb(own ? 0x66ffcc : 0xff66ab, 1), 0.2f * lit);
    civue_color to = lighten_by(rgb(own ? 0x51a388 : 0xcc3378, 1), 0.2f * lit);

    shape_lean(s->c, lit_box, SHEAR, corner, SHAPE_LEFT, fade(from, placed));
    shape_lean_ramp(s->c, lit_box, SHEAR, corner, fade(to, placed), 0, 1, 0,
                    2.5f * f->u);
  }

  if (placed > 0 && light == LIGHT_OWN) {
    plain(s, f, place, x + label / 2 - SHEAR * ROW / 2, y + 16, 18, 600,
          FONT_TORUS, rgb(BACKGROUND3, placed), 0.5f, false, 0);
  }
  else if (placed > 0) {
    say(s, f, place, x + label / 2 - SHEAR * ROW / 2, y + 16, 18, 600,
        FONT_TORUS, fade(WHITE, placed), 0.5f);
  }

  // the middle, from past that column to the right part.
  float c0 = x + label;
  float c1 = x + width - right;
  float cw = c1 - c0;

  shape_lean(s->c, box(f, c0, y, c1, y + ROW), SHEAR, corner, SHAPE_BOTH,
             fade(lighten_by(rgb(BACKGROUND5, 1), 0.2f * lit), 0.4f * alpha));

  // lazer's CoverBackground of a player without a cover, a dark going down,
  // never shows in its rows, so there is none here.

  // its avatar, upright 1.1 times as large inside the lean. lazer asks for
  // it half a second after the row is added and fades it in over 200 ms,
  // then the picture over 300 once it came.
  double came = 0;
  double asked = added + 500;
  const canvas_image *face =
    time >= asked ? avatar_of(s, p->user_id, time, &came) : nullptr;
  float coming = clampf((float)((time - fmax(came, asked)) / 300), 0, 1);
  float seen = clampf((float)((time - asked) / 200), 0, 1) *
               eased(EASE_OUT_QUINT, coming) * alpha;
  float ax = c0 + 25 - SHEAR * 25;

  if (face && face->texture && seen > 0) {
    lean_picture(s, f, face->texture,
                 box(f, ax - 27.5f, y + 25 - 27.5f, ax + 27.5f, y + 25 + 27.5f),
                 c0, c0 + ROW, y, ROW, CORNER, seen);
  }

  // its place over it under the pointer, when it has no column.
  float over = tween_at(&st->overlay, time) * alpha;

  if (over > 0) {
    shape_lean(s->c, box(f, c0, y, c0 + ROW, y + ROW), SHEAR, corner,
               SHAPE_BOTH, rgb(0x000000, 0.5f * over));
    say(s, f, place, ax, y + 16, 18, 600, FONT_TORUS, fade(WHITE, over), 0.5f);
  }

  // its statistics, upright from the middle of the right of the middle 10
  // in, stacked and smaller when there is less room.
  float combo_w = fmaxf(measure(s, f, "MAX COMBO", 12, 600, FONT_TORUS), 60);
  float accuracy_w = fmaxf(measure(s, f, "ACCURACY", 12, 600, FONT_TORUS), 55);
  bool down = s->stats_down;
  float stats_w = stats_wide(s, f);
  float stats = tween_at(&s->stats_a, time);
  float k = tween_at(&s->stats_k, time);

  if (stats * alpha > 0) {
    float ox = c1 - SHEAR * 25 + tween_at(&s->stats_dx, time);
    float oy = y + 25;
    float accuracy = floorf((float)p->accuracy * 10000) / 100;
    float lefts[2] = {
      down ? -10 - fmaxf(combo_w, accuracy_w) : -10 - accuracy_w - 20 - combo_w,
      down ? -10 - fmaxf(combo_w, accuracy_w) : -10 - accuracy_w,
    };
    float tops[2] = {down ? -28 : -14, down ? 0 : -14};
    char values[2][32];
    bool best[2] = {full_combo(p), p->accuracy >= 1};
    const char *names[2] = {"MAX COMBO", "ACCURACY"};
    float a = stats * alpha;

    snprintf(values[0], sizeof values[0], "%ux", p->max_combo);
    snprintf(values[1], sizeof values[1], "%.2f%%", accuracy);

    for (uint32_t n = 0; n < 2; n++) {
      float lx = ox + lefts[n] * k;

      say(s, f, names[n], lx, oy + tops[n] * k, 12 * k, 600, FONT_TORUS,
          rgb(CONTENT2, a), 0);
      say(s, f, values[n], lx, oy + (tops[n] + 12) * k, 16 * k, 400, FONT_TORUS,
          best[n] ? rgb(LIME, a) : fade(WHITE, a), 0);
    }
  }

  // who and when, past the avatar and 10 more: the flag, the date and the
  // name over each other about the middle, upright from where they start.
  float sx = c0 + ROW + 10;
  float fx = sx - SHEAR * 9;
  const char *code = s->set.flagless || !p->country[0] ? "__" : p->country;

  const canvas_image *flag = flag_image(s, code);

  if (flag->texture && flag->height > 0) {
    float aspect = (float)flag->width / (float)flag->height;
    float fw = fminf(20, 14 * aspect);
    float fh = fw / aspect;

    civue_dl_image(d, flag->texture,
                   box(f, fx + 10 - fw / 2, y + 16 - fh / 2, fx + 10 + fw / 2,
                       y + 16 + fh / 2),
                   (float[4]){0, 0, 1, 1}, alpha, 0, false);
  }

  // lazer's UpdateableTeamFlag past it, for who is in a team: 30 by 15 on
  // a grey of its own, its corners an eighth of that, asked for 200 ms
  // after the score came.
  float dx = fx + 25;
  bool teamed = net && net->team_id > 0;

  if (teamed) {
    civue_rect r = box(f, dx, y + 8.5f, dx + 30, y + 23.5f);
    double came = 0;
    const canvas_image *banner =
      net->team[0] && time >= added + 200
        ? picture_of(s, s->teams, &s->nteams, &s->team_next, TEAMS,
                     net->team_id, net->team, time, &came)
        : nullptr;

    float round = 15.0f / 8 * f->u;

    civue_dl_push_clip(d, r);
    civue_dl_push_round(d, r, (float[4]){round, round, round, round});
    civue_dl_fill(d, r, 0, rgb(0x333333, alpha));

    // the picture fits in it, about its middle.
    if (banner && banner->texture && banner->width && banner->height) {
      float fit = fminf((float)(r.x1 - r.x0) / (float)banner->width,
                        (float)(r.y1 - r.y0) / (float)banner->height);
      float hw = (float)banner->width * fit / 2;
      float hh = (float)banner->height * fit / 2;
      double cx = (r.x0 + r.x1) / 2, cy = (r.y0 + r.y1) / 2;

      civue_dl_image(d, banner->texture,
                     (civue_rect){cx - hw, cy - hh, cx + hw, cy + hh},
                     (float[4]){0, 0, 1, 1}, alpha, 0, false);
    }

    civue_dl_pop_round(d);
    civue_dl_pop_clip(d);
    dx += 35;
  }

  ago(text, sizeof text, p->date);

  float date_high;
  float date_lead =
    ink_top(s, f, text, 14, 600, FONT_TORUS, false, 0, &date_high);
  float dated = say(s, f, text, dx, y + 16 - date_high / 2 - date_lead, 14, 600,
                    FONT_TORUS, rgb(CONTENT2, alpha), 0);
  int32_t owner = HIT_SCORE + (int32_t)i;

  // under the tooltip of the whole score, those of its place past a
  // thousand, of its flag when it is of a country and of its date.
  if (live && i < (uint32_t)(HIT_PANEL - HIT_SCORE)) {
    add_tip(s, owner,
            box(f, x + SHEAR * 2, y - 2, x + width + SHEAR * 2, y + ROW + 2),
            SHEAR, TIP_SCORE, i);

    if (ranked >= 1000 && placed > 0) {
      add_tip(s, owner, box(f, x, y, x + label, y + ROW), SHEAR, TIP_PLACE, i);
    }

    if (!s->set.flagless && country_name(p->country)) {
      add_tip(s, owner, box(f, fx, y + 9, fx + 20, y + 23), 0, TIP_FLAG, i);
    }

    if (teamed) {
      add_tip(s, owner, box(f, dx - 35, y + 8.5f, dx - 5, y + 23.5f), 0,
              TIP_TEAM, i);
    }

    add_tip(
      s, owner,
      box(f, dx, y + 16 - date_high / 2, dx + dated, y + 16 + date_high / 2), 0,
      TIP_DATE, i);
  }

  float room = cw - ROW - 20 - (stats > 0 ? stats_w * k : 0);

  const char *player = p->user[0] ? p->user : "Guest";
  const char *shown = truncated(s, f, player, 18, 600, room, cut, sizeof cut);
  float shown_wide = say(s, f, shown, sx - SHEAR * 23, y + 23, 18, 600,
                         FONT_TORUS, fade(WHITE, alpha), 0);

  if (live && i < (uint32_t)(HIT_PANEL - HIT_SCORE) && shown != player) {
    add_tip(
      s, owner,
      box(f, sx - SHEAR * 23, y + 23, sx - SHEAR * 23 + shown_wide, y + 41), 0,
      TIP_FULL, 1024 + i);
  }

  // the right part: the colour of the rank down its end and toward it,
  // lazer's triangles over that, and its letters.
  float r0 = x + width - right;
  float r1 = x + width;

  rank_fade(s, f, r0, r1 - 35, r1 - 35, y, rank, alpha);
  shape_lean(s->c, box(f, r1 - 35, y, r1, y + ROW), SHEAR, corner, SHAPE_RIGHT,
             rgb(rank, alpha));
  row_triangles(s, f, st, r1, y, right, rank, alpha, time);
  rank_letter(s, f, p->rank, r1 - 17.5f - SHEAR * 25, y + 25, alpha);

  // the block of its score, round at both ends: Background3 coming in, then
  // a fade to the rank at half that comes in too. that one is Background3 at
  // about 0.59 times t times 1 - t, under the rank at half of t squared.
  civue_rect block = box(f, r0, y, r1 - 35, y + ROW);
  float band = 2.5f * f->u;

  shape_lean_ramp(s->c, block, SHEAR, corner,
                  lighten_by(rgb(BACKGROUND3, alpha), 0.2f * lit), 0, 1, 0,
                  band);
  shape_lean_ramp(s->c, block, SHEAR, corner, rgb(BACKGROUND3, alpha), 0, 0,
                  0.59f, band);
  shape_lean_ramp(s->c, block, SHEAR, corner, rgb(rank, alpha), 0, 0.5f, -0.5f,
                  band);

  // its score over its mods, upright from 10 in from the block's right, about
  // its middle: the mods 2 up into the score's glyphs, 4 under them and 18
  // high.
  thousands(text, sizeof text, shown_total(s, p), ",");

  float score_high;
  float score_lead =
    ink_top(s, f, text, 28, 300, FONT_TORUS, true, -1.5f, &score_high);
  float top = 25 - (score_high + (p->nmods ? 20 : 0)) / 2;

  shadowed(s, f, text, r1 - 45 - SHEAR * top, y + top - score_lead, 28, 300,
           FONT_TORUS, fade(WHITE, alpha), 1, true, -1.5f, 0.2f, 0.06f);

  if (p->nmods) {
    uint8_t order[8];
    uint32_t n = p->nmods < 8 ? p->nmods : 8;
    float mods_top = top + score_high - 2;
    float edge = r1 - 45 - SHEAR * mods_top;

    aoku_mods with;
    float wide = 0;

    ordered_mods(p, order);
    play_mods(p, &with);

    // ModIcons at 0.3, their height cut to 60 of 80, 4 down and over each
    // other by 10, from the right.
    for (uint32_t m = 0; m < n; m++) {
      wide += mod_width(p->mods[order[m]], &with, 0.3f) - 10;
    }

    float mx = edge - wide - 10;

    // each its ModTooltip, over the score's and those before it.
    for (uint32_t m = 0; m < n; m++) {
      const char *acronym = p->mods[order[m]];
      float my = y + mods_top + 4 + 9;
      float w = draw_mod(s, f, acronym, &with, mx, my, 0.3f, alpha);

      if (live && i < (uint32_t)(HIT_PANEL - HIT_SCORE) &&
          aoku_mod_of(acronym, strnlen(acronym, 4)) != AOKU_MOD_COUNT) {
        add_tip(s, owner, box(f, mx, my - 9, mx + w, my + 9), 0, TIP_MOD,
                i * 8 + order[m]);
      }

      mx += w - 10;
    }
  }

  // lazer takes the pointer 2 over and under it, so none falls between two.
  if (live && i < (uint32_t)(HIT_PANEL - HIT_SCORE)) {
    add_hit(s, owner,
            box(f, x + SHEAR * 2, y - 2, x + width + SHEAR * 2, y + ROW + 2),
            SHEAR);
  }
}

// lazer's Humanizer, which says how long ago its dates are.
static void counted(char *out, size_t size, int64_t n, const char *one,
                    const char *unit) {
  if (n == 1) {
    snprintf(out, size, "%s", one);
  }
  else {
    snprintf(out, size, "%lld %s ago", (long long)n, unit);
  }
}

static void humanized(char *out, size_t size, int64_t when) {
  int64_t now = (int64_t)time(nullptr);
  int64_t gone = now > when ? now - when : 0;
  double days = (double)gone / 86400;

  if (gone < 1) {
    snprintf(out, size, "now");
  }
  else if (gone < 60) {
    counted(out, size, gone, "one second ago", "seconds");
  }
  else if (gone < 120) {
    snprintf(out, size, "a minute ago");
  }
  else if (gone < 3600) {
    counted(out, size, gone / 60, "a minute ago", "minutes");
  }
  else if (gone < 5400) {
    snprintf(out, size, "an hour ago");
  }
  else if (gone < 86400) {
    counted(out, size, gone / 3600, "an hour ago", "hours");
  }
  else if (gone < 2 * 86400) {
    // by the days of the calendar, in utc.
    counted(out, size, now / 86400 - when / 86400, "yesterday", "days");
  }
  else if (days >= 28 && days < 30) {
    // a month to the day, the last of a shorter month, or as many days.
    struct tm a, b;
    time_t tn = (time_t)now, tw = (time_t)when;

    gmtime_r(&tn, &a);
    gmtime_r(&tw, &b);

    struct tm last = {.tm_year = a.tm_year, .tm_mon = a.tm_mon};

    timegm(&last);

    if (b.tm_year == last.tm_year && b.tm_mon == last.tm_mon &&
        b.tm_mday == (a.tm_mday < last.tm_mday ? a.tm_mday : last.tm_mday)) {
      snprintf(out, size, "one month ago");
    }
    else {
      counted(out, size, gone / 86400, "yesterday", "days");
    }
  }
  else if (days < 30) {
    counted(out, size, gone / 86400, "yesterday", "days");
  }
  else if (days < 345) {
    counted(out, size, (int64_t)floor(days / 29.5), "one month ago", "months");
  }
  else {
    int64_t years = (int64_t)floor(days / 365);

    counted(out, size, years > 0 ? years : 1, "one year ago", "years");
  }
}

// a link of lazer's metadata, Light2 going yellow under the pointer.
static float meta_link(song_select *s, const frame *f, int32_t id,
                       const char *text, float x, float y, float alpha,
                       double time) {
  float lit = tween_at(&s->hovers[id], time);
  float wide = say(s, f, text, x, y, 14, 400, FONT_TORUS,
                   rgb(lerp_hex(LIGHT2, YELLOW, lit), alpha), 0);

  add_hit(s, id, box(f, x, y, x + wide, y + 14), 0);
  return wide;
}

// the `k`th of `tags` apart by `sep`, false past the last.
static bool nth_tag(const char *tags, char sep, int32_t k, char *out,
                    size_t size) {
  const char *c = tags ? tags : "";

  for (; k > 0 && c; k--) {
    c = strchr(c, sep);
    c = c ? c + 1 : nullptr;
  }

  if (!c || !*c) {
    return false;
  }

  const char *end = strchr(c, sep);

  snprintf(out, size, "%.*s", (int)(end ? end - c : (ptrdiff_t)strlen(c)), c);
  return true;
}

// lazer's TagsLine: links 4 apart, `room` wide. those not ending before its
// button are left to it, which lists them.
static void tags_line(song_select *s, const frame *f, const char *tags,
                      char sep, int32_t first, int32_t more, float x, float y,
                      float room, float alpha, double time) {
  float limit = room - 14 - 5;
  float at = 0;
  char tag[256];
  int32_t k = 0;
  bool cut = false;

  for (; nth_tag(tags, sep, k, tag, sizeof tag); k++) {
    float wide = measure(s, f, tag, 14, 400, FONT_TORUS);

    if (at + wide >= limit || k >= HIT_USER_TAG - HIT_TAG) {
      cut = true;
      break;
    }

    meta_link(s, f, first + k, tag, x + at, y, alpha, time);
    at += wide + 4;
  }

  if (!cut) {
    return;
  }

  float lit = tween_at(&s->hovers[more], time);
  float flash = tween_at(&s->flashes[more], time);
  uint32_t hex = lerp_hex(lerp_hex(LIGHT1, CONTENT2, lit), 0xffffff, flash);
  civue_rect r = box(f, x + at, y, x + at + 14, y + 14);

  civue_dl_fill(&s->c->list, r, 1.5f * f->u, rgb(hex, alpha));
  say(s, f, "...", x + at + 7, y - 2, 14, 700, FONT_TORUS,
      rgb(BACKGROUND4, alpha), 0.5f);
  add_hit(s, more, r, 0);
}

// lazer's BeatmapMetadataWedge, from `x0` to `x1` at its top `y`: three
// columns of what it knows, then the tags. what it asks the website stays
// "-" here.
static void draw_metadata(song_select *s, const frame *f, float x0, float x1,
                          float y, float alpha, double time) {
  const library_map *m = s->current >= 0 ? &s->l->maps[s->current] : nullptr;
  bool tall =
    m && m->user_tags && m->user_tags[0] && tween_at(&s->user_tags, time) > 0;

  if (tall != s->meta_tall) {
    s->meta_tall = tall;
    tween_to(&s->meta_h, time, tall ? 174 : 136, 0, 100, EASE_OUT_QUINT);
  }

  float high = tween_at(&s->meta_h, time);

  wedge(s, f, x0, y, x1, y + high, alpha, false);
  add_hit(s, HIT_BLOCK, box(f, x0, y, x1, y + high), SHEAR);

  // its inside is upright from the corner of its padding.
  float x = x0 + 32;
  float top = y + 16;
  float c = (x1 - x0 - 67) / 3;
  civue_color label = fade(WHITE, alpha);
  civue_color none = rgb(CONTENT2, alpha);
  static const char *const LABELS[] = {"Creator",  "Genre",     "Source",
                                       "Language", "Submitted", "Ranked"};

  for (uint32_t i = 0; i < 6; i++) {
    say(s, f, LABELS[i], x + c * (float)(i / 2), top + 38 * (float)(i % 2), 14,
        600, FONT_TORUS, label, 0);
  }

  char cut[256], text[64];
  float vy = top + 14;

  if (m) {
    const char *creator = m->mapper ? m->mapper : "";
    const char *shown =
      truncated(s, f, creator, 14, 400, c - 10, cut, sizeof cut);

    meta_link(s, f, HIT_CREATOR, shown, x, vy, alpha, time);

    if (shown != creator) {
      add_tip(
        s, HIT_CREATOR,
        box(f, x, vy, x + measure(s, f, shown, 14, 400, FONT_TORUS), vy + 14),
        0, TIP_FULL, 64);
    }
  }

  say(s, f, "-", x, vy + 38, 14, 400, FONT_TORUS, none, 0);

  if (m && m->source && m->source[0]) {
    const char *shown =
      truncated(s, f, m->source, 14, 400, c - 10, cut, sizeof cut);

    meta_link(s, f, HIT_SOURCE, shown, x + c, vy, alpha, time);

    if (shown != m->source) {
      add_tip(s, HIT_SOURCE,
              box(f, x + c, vy,
                  x + c + measure(s, f, shown, 14, 400, FONT_TORUS), vy + 14),
              0, TIP_FULL, 65);
    }
  }
  else {
    say(s, f, "-", x + c, vy, 14, 400, FONT_TORUS, none, 0);
  }

  say(s, f, "-", x + c, vy + 38, 14, 400, FONT_TORUS, none, 0);

  int64_t dates[2] = {m ? m->submitted : 0, m ? m->ranked : 0};

  for (uint32_t i = 0; i < 2; i++) {
    if (dates[i] > 0) {
      humanized(text, sizeof text, dates[i]);
      say(s, f, text, x + 2 * c, vy + 38 * (float)i, 14, 400, FONT_TORUS,
          fade(WHITE, alpha), 0);
    }
    else {
      say(s, f, "-", x + 2 * c, vy + 38 * (float)i, 14, 400, FONT_TORUS, none,
          0);
    }
  }

  // the tags span the columns.
  float ty = top + 76;
  float room = 3 * c - 10;

  if (tall) {
    float a = alpha * tween_at(&s->user_tags, time);

    say(s, f, "User Tags", x, ty, 14, 600, FONT_TORUS, fade(WHITE, a), 0);
    tags_line(s, f, m->user_tags, '\n', HIT_USER_TAG, HIT_MORE_USER_TAGS, x,
              ty + 14, room, a, time);
    ty += 38;
  }

  say(s, f, "Mapper Tags", x, ty, 14, 600, FONT_TORUS, label, 0);

  if (m) {
    tags_line(s, f, m->tags, ' ', HIT_TAG, HIT_MORE_TAGS, x, ty + 14, room,
              alpha, time);
  }
}

// lazer's personal best display at the bottom left of its leaderboard,
// `wide` from `left`: the best of the player in a wedge of its own, come
// from 100 to the left over 600 ms.
static void draw_best(song_select *s, const frame *f, float left, float bottom,
                      float wide, float board, double time) {
  float in = tween_at(&s->best_in, time);
  bool gone = !s->own && s->gone_own;
  uint32_t row = gone ? s->ngone : s->nrows;
  const net_score *net = nullptr;

  if (s->own) {
    net = row_net(s, row);
  }
  else if (gone && s->gone_online && s->ngone < s->ngone_net) {
    net = &s->gone_net[s->ngone];
  }

  if (!net || in <= 0 || board <= 0) {
    return;
  }

  // it leans from its bottom left, 40 to the left of the wedge and a unit
  // under it.
  float y0 = bottom + 1 - BEST;
  float x0 = left - 40 - 100 * (1 - in) + SHEAR * BEST;
  float alpha = in * board;
  uint32_t total = gone ? s->gone_total : s->board_total;
  char text[96], place[32], most[32];

  civue_dl_push_clip(&s->c->list, box(f, x0 - SHEAR * BEST - 10, y0,
                                      x0 + wide + 10, SCREEN_HEIGHT - FOOTER));
  wedge(s, f, x0, y0, x0 + wide, y0 + BEST, alpha, false);
  add_hit(s, HIT_BLOCK, box(f, x0, y0, x0 + wide, y0 + BEST), SHEAR);

  if (net->place) {
    thousands(place, sizeof place, net->place, ",");
    thousands(most, sizeof most, total, ",");
    snprintf(text, sizeof text, "Personal Best (#%s of %s)", place, most);
  }
  else {
    snprintf(text, sizeof text, "Personal Best");
  }

  say(s, f, text, x0 + 70, y0 + 5, 14, 600, FONT_TORUS, rgb(CONTENT2, alpha),
      0);
  draw_row(s, f, &net->play, net, row,
           gone ? &s->gone_states[row] : &s->states[row], x0 + 70, y0 + 25,
           wide - 80, alpha, gone ? s->gone_rows_at : s->rows_at, !gone, time);
  civue_dl_pop_clip(&s->c->list);
}

static void draw_details(song_select *s, const frame *f, double time) {
  float alpha = tween_at(&s->wedge_a, time) * tween_at(&s->present, time);
  float dx = tween_at(&s->wedge_dx, time);
  float lw = f->lw;
  // lazer's header: its content from `x` to `right`, 35 high under the
  // title.
  float y = TITLE_BOTTOM + 4;
  float x = 16 + dx;
  float right = lw - 46.4f + dx;

  if (alpha <= 0) {
    return;
  }

  // the header takes the presses on it.
  add_hit(s, HIT_BLOCK, box(f, -16 + dx, y, lw - 41.4f + dx, y + 35), 0);

  // the tabs, their strip under the one chosen.
  float strip = tween_at(&s->strip, time);
  float tabs[2], wides[2];
  float tx = x;

  for (uint32_t i = 0; i < 2; i++) {
    const char *name = i ? "Ranking" : "Details";
    bool on = s->ranking == (i == 1);
    int32_t id = HIT_DETAILS + (int32_t)i;
    bool lit = on || s->over == id;

    if (lit != s->tab_on[i]) {
      s->tab_on[i] = lit;
      tween_to(&s->tab_lit[i], time, lit ? 1 : 0, 0, 300, EASE_OUT_QUINT);
    }

    civue_color color =
      rgb(lerp_hex(CONTENT2, 0xffffff, tween_at(&s->tab_lit[i], time)), alpha);

    tabs[i] = tx;
    wides[i] =
      say(s, f, name, tx, y + 7.5f, 16, on ? 600 : 400, FONT_TORUS, color, 0);
    add_hit(s, id, box(f, tx, y + 7.5f, tx + wides[i], y + 23.5f), 0);
    tx += wides[i] + 20;
  }

  float sx = lerp(tabs[0], tabs[1], strip);
  float sw = wides[s->ranking ? 1 : 0];

  civue_dl_fill(&s->c->list, box(f, sx, y + 27.5f, sx + sw, y + 29.5f), f->u,
                rgb(HIGHLIGHT, alpha));

  // the metadata, 0.9 of the area wide under the header.
  float meta = tween_at(&s->meta, time) * alpha;

  if (meta > 0) {
    float mx = -16 + dx + tween_at(&s->meta_dx, time);

    draw_metadata(s, f, mx, mx + 0.9f * (lw - 25.4f), y + 39, meta, time);
  }

  // the controls of the leaderboard, from the right: lazer's flow puts the
  // toggle 3.2 less than its width left of the end, the dropdowns 5 apart
  // before it, each 0.4 of what the 258 on their left leaves.
  float controls = tween_at(&s->controls, time) * alpha;

  if (controls > 0) {
    float cy = y + 2.5f;
    float wd = 0.4f * (right - x - 258);
    float toggle =
      measure(s, f, "Selected Mods", 17, 400, FONT_ALTERNATE) + 33.4f;
    float sort = right - toggle + 3.2f - 5 - wd;
    float scope = sort - 5 - wd;

    draw_drop(s, f, DROP_SCOPE, scope, cy, wd, controls, time);
    draw_drop(s, f, DROP_ORDER, sort, cy, wd, controls, time);
    toggle_button(s, f, HIT_MOD_FILTER, "Selected Mods", right - toggle + 3, cy,
                  s->mod_filter, controls, time);
  }

  float board = tween_at(&s->board, time) * alpha;

  if (board <= 0) {
    return;
  }

  // the scores, or why there are none, in the rest of the wedges: lazer's
  // OsuScrollContainer leaning with them, its scores 80 in and 5 down, 150
  // more under the last so that it leans in whole.
  float top = y + 35;
  float bottom = SCREEN_HEIGHT - FOOTER;
  float width = lw - 105.4f;
  float high = bottom - top;
  float left = -16 + dx;

  // lazer's scroll leaves its personal best the room it takes.
  float room = BEST * tween_at(&s->best_room, time);
  float shown_bottom = bottom - room;

  high -= room;
  s->board_area =
    (hit){HIT_NONE, box(f, left, top, lw - 41.4f + dx, shown_bottom), SHEAR};
  s->board_extent =
    fmaxf(5 + ROW_PITCH * (float)s->nrows - (ROW_PITCH - ROW) + 150 - high, 0);
  scroll_step(&s->board_motion, &s->board_scroll, &s->board_scroll_to,
              s->board_extent, s->grabbed == GRAB_BOARD, s->dt);
  row_mode_to(s, width, stats_wide(s, f), time);

  // lazer's placeholder grows from 0.8 over 900 ms as it fades in over 300,
  // and the one before fades out over 150.
  const char *whys[2] = {s->gone_why, s->why};
  double whens[2] = {s->gone_rows_at, s->rows_at};

  for (uint32_t k = 0; k < 2; k++) {
    if (!whys[k] || (k == 0 && time - s->gone_at > 150)) {
      continue;
    }

    // its ClickablePlaceholder is a button: signing in, or asking again.
    bool signing = whys[k] == WHY_SIGN_IN;
    bool button = signing || whys[k] == WHY_FAILED;
    float came =
      eased(EASE_OUT_QUINT, clampf((float)((time - whens[k]) / 300), 0, 1));
    float grow = lerp(
      0.8f, 1,
      eased(EASE_OUT_QUINT, clampf((float)((time - whens[k]) / 900), 0, 1)));
    float went =
      k ? 1
        : 1 - eased(EASE_OUT_QUINT,
                    clampf((float)((time - s->gone_at) / 150), 0, 1));
    float held = button && k ? squeezed(s, HIT_WHY, time) : 1;
    float scale = grow * held;
    float size = 22 * scale;
    float wide =
      (measure(s, f, whys[k], 22, 400, FONT_TORUS) + 22 + 10) * scale;
    float centre = (-16 + lw - 41.4f) / 2 + dx;
    float x0 = centre - wide / 2;
    float middle = (top + bottom) / 2;
    float a = board * came * went;

    if (button && k) {
      civue_rect r = box(f, x0 - 5 * scale, middle - size / 2 - 5 * scale,
                         x0 + wide + 5 * scale, middle + size / 2 + 5 * scale);
      float lit = 0.1f * tween_at(&s->hovers[HIT_WHY], time) +
                  0.3f * tween_at(&s->flashes[HIT_WHY], time);

      civue_dl_fill(&s->c->list, r, 10 * f->u * scale, fade(WHITE, lit * a));
      add_hit(s, HIT_WHY, r, 0);
    }

    icon(s, f,
         signing  ? ICON_USER_LOCK
         : button ? ICON_SYNC
                  : ICON_WARNING,
         x0 + size / 2, middle, size, fade(WHITE, a));
    say(s, f, whys[k], x0 + size + 10 * scale, middle - size / 2, size, 400,
        FONT_TORUS, fade(WHITE, a), 0);
  }

  civue_dl_push_clip(&s->c->list, box(f, -150, top, lw + 100, shown_bottom));

  // lazer's scroll fades the scores going past its bottom, and past its
  // top once scrolled, each down its height.
  float scroll = s->board_scroll;
  float fade_top = scroll + fminf(ROW, log10f(fmaxf(scroll, 0) + 1) * ROW);
  float fade_bottom = scroll + high;

  // lazer's clearScores: each slides 10 left and fades over 120 ms, 20 ms
  // after the one over it that shows.
  float delay = 0;

  for (uint32_t i = 0; i < s->ngone && board > 0; i++) {
    float at = 5 + ROW_PITCH * (float)i;
    float ry = top + at - scroll;
    double born = s->gone_rows_at + 200 + 30 * i;
    double leaves = s->gone_at + delay;
    float was =
      eased(EASE_OUT_QUINT, clampf((float)((leaves - born) / 300), 0, 1));
    float going = eased(EASE_OUT, clampf((float)((time - leaves) / 120), 0, 1));
    float shift = lerp(-20 * (1 - was), -10, going);
    const library_play *p = gone_play(s, i);

    if (ry < shown_bottom && ry + ROW > top) {
      delay += 20;
    }

    if (going >= 1 || ry >= shown_bottom || ry + ROW <= top || !p) {
      continue;
    }

    uint32_t first = s->c->list.quads.len;

    draw_row(s, f, p, gone_net(s, i), i, &s->gone_states[i],
             left + 80 - SHEAR * (ry - top) + shift, ry, width,
             board * was * (1 - going), s->gone_rows_at, false, time);
    row_fade(s, f, first, top, scroll, at, fade_top, fade_bottom);
  }

  // lazer blocks presses from the top of its list to the bottom of its last
  // score, which the scroll takes.
  if (s->nrows && board > 0) {
    float last = top + 5 + ROW_PITCH * (float)(s->nrows - 1) + ROW - scroll;

    add_hit(s, HIT_BLOCK,
            box(f, left, top, lw - 41.4f + dx, fminf(last, shown_bottom)),
            SHEAR);
  }

  for (uint32_t i = 0; i < s->nrows; i++) {
    float at = 5 + ROW_PITCH * (float)i;
    float ry = top + at - scroll;
    double born = s->rows_at + 200 + 30 * i;
    float come =
      eased(EASE_OUT_QUINT, clampf((float)((time - born) / 300), 0, 1));
    const library_play *p = row_play(s, i);

    // lazer's swish for each that starts over the bottom.
    if (time >= born && i >= s->sounded) {
      s->sounded = i + 1;

      if (ry < shown_bottom) {
        s->sounds |= SELECT_SOUND_SCORE;
      }
    }

    if (ry >= shown_bottom || ry + ROW <= top || !p) {
      continue;
    }

    uint32_t first = s->c->list.quads.len;

    draw_row(s, f, p, row_net(s, i), i, &s->states[i],
             left + 80 - SHEAR * (ry - top) - 20 * (1 - come), ry, width,
             board * come, s->rows_at, true, time);
    row_fade(s, f, first, top, scroll, at, fade_top, fade_bottom);
  }

  civue_dl_pop_clip(&s->c->list);
  draw_best(s, f, left, bottom, lw - 25.4f, board, time);

  // lazer's LoadingLayer, which takes what is pressed under it.
  float loading = tween_at(&s->loading, time) * board;

  if (loading > 0) {
    add_hit(s, HIT_BLOCK, box(f, left, top, lw - 41.4f + dx, bottom), SHEAR);
    spinner_draw(&s->spin, s->c,
                 (aoku_vec2){px(f, (-16 + lw - 41.4f) / 2 + dx),
                             py(f, (top + bottom) / 2)},
                 clampf(fminf(lw - 25.4f, bottom - top) * 0.25f, 20, 80), f->u,
                 true, loading, time);
  }
}

/* ========================================================================== */
/* the filter, the footer.                                                    */
/* ========================================================================== */

// lazer's spectrum as its star slider has it, from 0 with its first colour.
static const stop SLIDER_SPECTRUM[] = {
  {0.0f, 0x4290fb}, {0.1f, 0xaaaaaa},  {0.1f, 0x4290fb}, {1.25f, 0x4fc0ff},
  {2.0f, 0x4fffd5}, {2.5f, 0x7cff4f},  {3.3f, 0xf6f05c}, {4.2f, 0xff8068},
  {4.9f, 0xff4e6f}, {5.8f, 0xc645b8},  {6.7f, 0x6563de}, {7.7f, 0x18158e},
  {9.0f, 0x000000}, {10.0f, 0x000000},
};

static constexpr uint32_t SPECTRUM_TEXELS = 1024;
static constexpr float SLIDER_HEIGHT = 30;
static constexpr float SLIDER_CORNER = 5;

// that spectrum from 0 to 10, a texel each step of it: lazer's boxes going
// from a colour to the next one.
static void make_spectrum(song_select *s) {
  uint8_t *pixels = malloc(SPECTRUM_TEXELS * 2 * 4);

  if (!pixels) {
    return;
  }

  for (uint32_t i = 0; i < SPECTRUM_TEXELS; i++) {
    float at = 10 * (float)i / (float)(SPECTRUM_TEXELS - 1);
    uint32_t k = 0;

    while (k + 2 < countof(SLIDER_SPECTRUM) &&
           at >= SLIDER_SPECTRUM[k + 1].at) {
      k++;
    }

    const stop *a = &SLIDER_SPECTRUM[k];
    const stop *b = &SLIDER_SPECTRUM[k + 1];
    float t = b->at > a->at ? clampf((at - a->at) / (b->at - a->at), 0, 1) : 1;
    civue_color from = rgb(a->rgb, 1);
    civue_color to = rgb(b->rgb, 1);
    uint8_t *p = &pixels[i * 4];

    p[0] = (uint8_t)lroundf(lerp(from.r, to.r, t) * 255);
    p[1] = (uint8_t)lroundf(lerp(from.g, to.g, t) * 255);
    p[2] = (uint8_t)lroundf(lerp(from.b, to.b, t) * 255);
    p[3] = 255;
  }

  memcpy(&pixels[SPECTRUM_TEXELS * 4], pixels, SPECTRUM_TEXELS * 4);
  s->spectrum = canvas_image_of(s->c, pixels, SPECTRUM_TEXELS, 2);
  free(pixels);
}

// the spectrum in the slider, `w` wide from `x` at its top: a row of
// pixels at a time, for its colours to lean with it and its ends to be
// round.
static void draw_spectrum(song_select *s, const frame *f, float x, float y,
                          float w, float alpha) {
  if (!s->spectrum.texture) {
    make_spectrum(s);
  }

  if (!s->spectrum.texture || alpha <= 0 || w <= 0) {
    return;
  }

  float top = py(f, y);
  float bottom = py(f, y + SLIDER_HEIGHT);
  float n = (float)SPECTRUM_TEXELS;
  float r = SLIDER_CORNER;

  for (float at = floorf(top); at < bottom; at++) {
    float y0 = fmaxf(at, top);
    float y1 = fminf(at + 1, bottom);
    float down = ((y0 + y1) / 2 - top) / f->u;
    float off = fminf(down, SLIDER_HEIGHT - down);
    float in = off < r ? r - sqrtf(fmaxf(0, r * r - (r - off) * (r - off))) : 0;
    float left = x - SHEAR * down;
    float a = in / w;
    float b = 1 - in / w;

    civue_dl_image(&s->c->list, s->spectrum.texture,
                   (civue_rect){px(f, left + in), y0, px(f, left + w - in), y1},
                   (float[4]){(0.5f + a * (n - 1)) / n, 0.5f,
                              (0.5f + b * (n - 1)) / n, 0.5f},
                   alpha, 0, false);
  }
}

// lazer's colour of a nub of the star slider at `value`, grey from 8 up.
static civue_color nub_color(double value) {
  civue_color grey = rgb(0x444444, 1);

  if (value >= 8) {
    return grey;
  }

  civue_color c = sample(SLIDER_SPECTRUM, countof(SLIDER_SPECTRUM),
                         roundf((float)value * 100) / 100);

  if (value < 7.5) {
    return c;
  }

  float t = (float)(value - 7.5) / 0.5f;

  return (civue_color){
    to_srgb(lerp(to_linear(c.r), to_linear(grey.r), t)),
    to_srgb(lerp(to_linear(c.g), to_linear(grey.g), t)),
    to_srgb(lerp(to_linear(c.b), to_linear(grey.b), t)),
    1,
  };
}

// lazer's ShearedNub of the star slider, the top of its lean from `x`:
// its shadow, its glow while it is hovered, what it is set to over it.
static void draw_nub(song_select *s, const frame *f, float x, float y,
                     double value, bool endless, float glowing, float alpha) {
  civue_rect r = box(f, x, y, x + NUB, y + SLIDER_HEIGHT);
  civue_color accent = nub_color(value);
  float by = lerp(1, 1.1f, glowing);
  civue_color lit = {fminf(accent.r * by, 1), fminf(accent.g * by, 1),
                     fminf(accent.b * by, 1), alpha};

  shape_shadow(s->c, r, SHEAR, SLIDER_CORNER * f->u, 20 * f->u, false,
               rgb(0x000000, 0.2f * alpha));

  if (glowing > 0) {
    uint32_t first = s->c->list.quads.len;

    shape_shadow(s->c, r, SHEAR, SLIDER_CORNER * f->u, 8 * f->u, false,
                 rgb(HIGHLIGHT, 0.1f * glowing * alpha));
    canvas_added_since(s->c, first);
  }

  shape_lean(s->c, r, SHEAR, SLIDER_CORNER * f->u, SHAPE_BOTH, lit);

  char text[16];
  civue_color ink = endless ? rgb(0xe6e6e6, 1) : select_star_text(value);

  if (endless) {
    snprintf(text, sizeof text, "\xe2\x88\x9e");
  }
  else {
    snprintf(text, sizeof text, "%.1f", value);
  }

  // lazer centres what its glyphs cover, from the top of a digit of Torus
  // 28 hundredths down its line to its base 84 down.
  say(s, f, text, x + NUB / 2 - 3, y + SLIDER_HEIGHT / 2 - 0.56f * 16, 16, 600,
      FONT_TORUS, fade(ink, ink.a * alpha), 0.5f);
}

// lazer's ShearedRangeSlider of the stars, the top of its lean from `x`,
// `w` wide: the label, the spectrum, the bars of both nubs dimming what is
// outside them, the nubs and the border around what is between.
static void draw_stars(song_select *s, const frame *f, float x, float y,
                       float w, float alpha, double time) {
  float label = measure(s, f, "Star Rating", 16, 600, FONT_TORUS) + 29.2f;

  shape_lean(s->c, box(f, x, y, x + label, y + SLIDER_HEIGHT), SHEAR,
             SLIDER_CORNER * f->u, SHAPE_BOTH, rgb(BACKGROUND3, alpha));
  say(s, f, "Star Rating", x + label / 2 - SHEAR * SLIDER_HEIGHT / 2, y + 7, 16,
      600, FONT_TORUS, fade(WHITE, alpha), 0.5f);

  // past the label as its grid has it, 10 back under it.
  float start = x + label + SHEAR * SLIDER_HEIGHT - 10;
  float room = w - (start - x) - NUB;
  float end = start + room + NUB;
  float corner = SLIDER_CORNER * f->u;

  tween_toward(&s->lower, time, clampf(s->stars_min / 10, 0, 1), 250,
               EASE_OUT_QUINT, false);
  tween_toward(&s->upper, time, clampf(s->stars_max / 10.1f, 0, 1), 250,
               EASE_OUT_QUINT, false);

  float lo = start + room * tween_at(&s->lower, time);
  float hi = start + room * tween_at(&s->upper, time);
  float bottom = y + SLIDER_HEIGHT;

  draw_spectrum(s, f, start, y, end - start, alpha);

  // the bar of the upper nub, then the one of the lower over it.
  if (hi + 4.5f > lo + NUB / 2) {
    shape_lean(s->c, box(f, lo + NUB / 2, y, hi + 4.5f, bottom), SHEAR, 0,
               SHAPE_BOTH, rgb(0x666666, 0.2f * alpha));
  }

  shape_lean_cut(s->c, box(f, hi + NUB - 4.5f, y, end, bottom), SHEAR, corner,
                 SHAPE_RIGHT, rgb(0x0d0d0d, 0.7f * alpha));
  shape_lean_cut(s->c, box(f, start, y, lo + 4.5f, bottom), SHEAR, corner,
                 SHAPE_LEFT, rgb(0x0d0d0d, 0.7f * alpha));
  shape_lean_cut(s->c, box(f, lo + NUB - 4.5f, y, end, bottom), SHEAR, corner,
                 SHAPE_RIGHT, rgb(0x666666, 0.2f * alpha));

  // only the nub of the half the pointer is on glows.
  bool on = s->over == HIT_SLIDER || s->pressed == HIT_SLIDER;
  bool upper = s->pressed == HIT_SLIDER ? s->slider == 1
                                        : s->pointer.x > px(f, (lo + hi) / 2);

  for (uint32_t k = 0; k < 2; k++) {
    bool glowing = on && upper == (k == 1);

    tween_toward(&s->glows[k], time, glowing ? 1 : 0, glowing ? 40 : 800,
                 EASE_OUT_QUINT, false);
  }

  // each BoundSliderBar its tooltip on its half, while hovered or held.
  if (on) {
    int32_t owner = s->pressed == HIT_SLIDER ? s->over : HIT_SLIDER;

    add_tip(s, owner, box(f, -1e4f, -1e4f, 1e4f, 1e4f), 0, TIP_STARS,
            upper ? 1 : 0);
  }

  draw_nub(s, f, hi, y, s->stars_max, s->stars_max > 10,
           tween_at(&s->glows[1], time), alpha);
  draw_nub(s, f, lo, y, s->stars_min, false, tween_at(&s->glows[0], time),
           alpha);
  shape_lean_border(s->c, box(f, lo, y, hi + NUB, bottom), SHEAR, corner,
                    2 * f->u, rgb(HIGHLIGHT, alpha));
  add_hit(s, HIT_SLIDER, box(f, start, y, end, bottom), SHEAR);
}

// lazer's FilterControl, on the top right over its WedgeBackground turned
// round: the search box, the star slider and the dropdowns, each row
// upright from where the lean of the control is at its top. the control
// is 40 past the column and leans about the top of the screen.
static void draw_filter(song_select *s, const frame *f, double time,
                        const select_beat *b) {
  float alpha = tween_at(&s->filter_a, time) * tween_at(&s->present, time);
  float ox = f->sw - f->rw + tween_at(&s->filter_dx, time);
  float row = f->rw - 42;

  if (alpha <= 0) {
    return;
  }

  wedge(s, f, ox + 42, -10, ox + f->rw + 42, 131, alpha, true);
  add_hit(s, HIT_BLOCK, box(f, ox + 42, -10, ox + f->rw + 42, 131), SHEAR);

  // sort, group and collection, the first two 180 wide at most. lazer
  // draws the rows the other way round, the first over the others.
  float y = 99;
  float x = ox + 42 - SHEAR * y;
  float share = fminf((row - 10) / 3, 180);

  draw_drop(s, f, DROP_SORT, x, y, share, alpha, time);
  draw_drop(s, f, DROP_GROUP, x + share + 5, y, share, alpha, time);
  draw_drop(s, f, DROP_COLLECTION, x + 2 * share + 10, y, row - 10 - 2 * share,
            alpha, time);

  // the stars, then show converts in what its grid leaves of the row.
  y = 64;
  x = ox + 42 - SHEAR * y;

  float converts = toggle_button(s, f, HIT_CONVERTS, "Show converts", 0, y,
                                 s->converts, 0, time);

  draw_stars(s, f, x, y, row - converts - SHEAR * SLIDER_HEIGHT, alpha, time);
  toggle_button(s, f, HIT_CONVERTS, "Show converts", x + row - converts, y,
                s->converts, alpha, time);

  // the search box, 50 of it left for its icon.
  y = 5;
  x = ox + 42 - SHEAR * y;

  float tall = 54;
  civue_rect search = box(f, x, y, x + row, y + tall);

  shape_lean(s->c, search, SHEAR, 7 * f->u, SHAPE_BOTH,
             rgb(BACKGROUND3, alpha));
  shape_lean(s->c, box(f, x, y, x + row - 50, y + tall), SHEAR, 7 * f->u,
             SHAPE_BOTH, rgb(BACKGROUND4, alpha));
  icon(s, f, ICON_SEARCH, x + row - 25 - SHEAR * 27, y + 27, 16,
       fade(WHITE, alpha));
  add_hit(s, HIT_SEARCH, search, SHEAR);

  // its text upright 10 in, about the middle of what is over the status.
  float tx = x + 10 - SHEAR * 27;
  float wide = 0;

  if (s->query[0]) {
    wide = say(s, f, s->query, tx, y + 11, 20, 600, FONT_TORUS,
               fade(WHITE, alpha), 0);
  }
  else {
    plain(s, f, "search...", tx, y + 10.5f, 21, 600, FONT_TORUS,
          rgb(FOREGROUND, alpha), 0, false, 0);
  }

  // lazer's caret, 0.7 on each beat of 300ms or more fading to 0.4 over
  // one.
  double into, length;
  double beat = b->index >= 0 && b->length > 0 ? b->length : 1000;

  beat_of(b, time, 0, 300, &into, &length);

  float caret = lerp(
    0.7f, 0.4f, eased(EASE_IN_OUT_SINE, clampf((float)(into / beat), 0, 1)));

  civue_dl_fill(
    &s->c->list,
    box(f, tx + wide - 1.5f, y + 21 - 9.45f, tx + wide + 1.5f, y + 21 + 9.45f),
    f->u, fade(WHITE, caret * alpha));

  char matches[64];
  char count[32];

  thousands(count, sizeof count, s->matches, ",");
  snprintf(matches, sizeof matches, "%s match%s", count,
           s->matches == 1 ? "" : "es");
  say(s, f, matches, tx - 1, y + 10.5f + 21 + 2, 12, 600, FONT_TORUS,
      rgb(YELLOW, alpha), 0);
}

// how far the footer is into the scheme of the mod select, over 150ms.
static float footer_scheme(const song_select *s, double time) {
  float k =
    eased(EASE_OUT_QUINT, clampf((float)((time - s->overlaid_at) / 150), 0, 1));

  return s->overlaid ? k : 1 - k;
}

// the colour of the footer itself: its buttons keep the Blue of the screen.
static civue_color footer_color(const song_select *s, double time) {
  return mix(rgb(aquamarine ? FOOTER5 : BACKGROUND5, 1), rgb(OVERLAY5, 1),
             footer_scheme(s, time));
}

// how much a button of the footer looks open, over 150ms.
static float footer_active(const song_select *s, uint32_t i, double time) {
  if (i == 0) {
    return footer_scheme(s, time);
  }

  if (i != 2) {
    return 0;
  }

  float k =
    eased(EASE_OUT_QUINT, clampf((float)((time - s->options_at) / 150), 0, 1));

  return s->options ? k : 1 - k;
}

// what the beatmap heard is set to, for what the mods make of it.
static aoku_stats current_stats(const song_select *s) {
  if (s->current < 0) {
    return (aoku_stats){5, 5, 5, 5};
  }

  const library_map *m = &s->l->maps[s->current];

  return (aoku_stats){m->circle_size, m->approach_rate, m->overall, m->drain};
}

// how wide lazer's UnrankedBadge is: its word with 15 on each side.
static float badge_width(song_select *s, const frame *f) {
  return measure(s, f, "UNRANKED", 14, 700, FONT_TORUS) + 30;
}

// lazer's FooterButtonMods.updateDisplay, once the mods on are others: the
// bar comes over the button with them, the badge beside it when one is
// unranked, and the button widens for it.
static void follow_mods_button(song_select *s, const frame *f, double time) {
  bool any = s->mods.on != 0;
  bool unranked = any && !aoku_mods_ranked(&s->mods);
  double by = aoku_mods_multiplier(&s->mods, current_stats(s));
  uint32_t tint = by > 1 ? RED : by < 1 ? LIME : 0xffffff;

  // lazer makes the buttons anew when the screen comes, with the mods as
  // they are.
  if (s->snap_mods) {
    s->snap_mods = false;
    s->had_mods = any;
    s->had_unranked = unranked;
    s->tint_from = s->tint_to = tint;
    tween_set(&s->tint, 1);
    tween_set(&s->bar, any ? 1 : 0);
    tween_set(&s->badge, unranked ? 1 : 0);
    tween_set(&s->badge_in, unranked ? 1 : 0);
    tween_set(&s->wide, unranked ? 116 + 5 + badge_width(s, f) : 116);
    return;
  }

  // from the colour it has to the next.
  if (s->tint_to != tint) {
    s->tint_from = lerp_hex(s->tint_from, s->tint_to, tween_at(&s->tint, time));
    s->tint_to = tint;
    tween_set(&s->tint, 0);
    tween_to(&s->tint, time, 1, 0, 240, EASE_OUT_QUINT);
  }

  if (any == s->had_mods && unranked == s->had_unranked) {
    return;
  }

  s->had_mods = any;
  s->had_unranked = unranked;

  if (!any) {
    tween_to(&s->bar, time, 0, 0, 240, EASE_OUT_QUINT);
    tween_to(&s->badge, time, 0, 0, 240, EASE_OUT_QUINT);
    // the badge hides before the button is as wide as it was.
    tween_to(&s->wide, time, 116, 240, 240, EASE_OUT_QUINT);
    return;
  }

  tween_to(&s->bar, time, 1, 0, 240, EASE_OUT_QUINT);
  tween_to(&s->badge, time, unranked ? 1 : 0, 0, 240, EASE_OUT_QUINT);
  tween_to(&s->badge_in, time, unranked ? 1 : 0, 0, 240, EASE_OUT_QUINT);
  tween_to(&s->wide, time, unranked ? 116 + 5 + badge_width(s, f) : 116, 0, 240,
           EASE_OUT_QUINT);
}

// lazer's ModUtils.FormatScoreMultiplier: two digits, away from 1.
static void multiplier_text(char *out, size_t size, double by) {
  double hundred = round(by * 100 * 1e4) / 1e4;

  snprintf(out, size, "%.2fx", (by > 1 ? ceil(hundred) : floor(hundred)) / 100);
}

// what lazer's FooterButtonMods has over its button at `x`, `y`: the mods
// on beside what they multiply a score by, 116 by 30 leaning about its
// bottom left, and the badge of the unranked ones after it.
static void mods_bar(song_select *s, const frame *f, float x, float y,
                     float alpha, double time) {
  float shown = tween_at(&s->bar, time);

  if (shown * alpha <= 0) {
    return;
  }

  civue_draw_list *d = &s->c->list;
  float radius = CORNER * f->u;
  float bottom = y + lerp(20, -5, shown);
  // its top is further right than its bottom by its lean.
  float left = x + SHEAR * 30;
  float a = shown * alpha;
  float badge = tween_at(&s->badge, time) * alpha;

  if (badge > 0) {
    float wide = badge_width(s, f);
    float bx = left + 116 + 5 - wide * (1 - tween_at(&s->badge_in, time));
    civue_rect r = box(f, bx, bottom - 30, bx + wide, bottom);

    shape_lean(s->c, r, SHEAR, radius, SHAPE_BOTH, rgb(ORANGE2, badge));
    shape_lean_border(s->c, r, SHEAR, radius, 2 * f->u, fade(WHITE, badge));
    add_hit(s, HIT_BLOCK, r, SHEAR);
    add_tip(s, HIT_BLOCK, r, SHEAR, TIP_UNRANKED, 0);
    // lazer centres it by its ink, which is 0.555 of its size down.
    say(s, f, "UNRANKED", bx + wide / 2 - SHEAR * 15, bottom - 15 - 7.77f, 14,
        700, FONT_TORUS, rgb(0, badge), 0.5f);
  }

  civue_rect r = box(f, left, bottom - 30, left + 116, bottom);
  float split = 116 * 0.65f;
  civue_rect held = box(f, left, bottom - 30, left + split, bottom);

  add_hit(s, HIT_BLOCK, r, SHEAR);

  shape_shadow(s->c, box(f, left, bottom - 28, left + 116, bottom + 2), SHEAR,
               radius, 4 * f->u, false, rgb(0, 0.25f * a));
  shape_lean(s->c, r, SHEAR, radius, SHAPE_BOTH, rgb(BACKGROUND4, a));
  shape_lean(s->c, held, SHEAR, radius, SHAPE_BOTH, rgb(BACKGROUND3, a));

  // what is upright is moved by the lean of the middle of the bar.
  float middle = left - SHEAR * 15;
  char text[16];
  civue_color colour =
    rgb(lerp_hex(s->tint_from, s->tint_to, tween_at(&s->tint, time)), 1);

  multiplier_text(text, sizeof text,
                  aoku_mods_multiplier(&s->mods, current_stats(s)));
  say(s, f, text, middle + split + (116 - split) / 2, bottom - 15 - 7.77f, 14,
      700, FONT_TORUS, fade(colour, a), 0.5f);

  // lazer's ModDisplay at half its size, cut where its room ends. the count
  // of the mods covers it when it does not fit.
  float unit = f->u * 0.5f;
  float wide =
    mod_display_draw(s->overlay, &s->mods, (aoku_vec2){0, 0}, unit, 0, 0);
  aoku_vec2 at = {px(f, middle + split / 2) - wide / 2,
                  py(f, bottom - 15) - 24 * unit};
  bool over = wide > split * f->u;

  // lazer masks them with the lean of their half, in bands here.
  for (float b = bottom - 30; b < bottom; b += 2) {
    float lean = SHEAR * (b + 1 - (bottom - 30));

    civue_dl_push_clip(d, box(f, left - lean, b, left + split - lean, b + 2));
    mod_display_draw(s->overlay, &s->mods, at, unit, 0, a);
    civue_dl_pop_clip(d);
  }

  // the count of them fades over what does not fit.
  if (over != s->mods_over) {
    s->mods_over = over;
    tween_to(&s->mods_count, time, over ? 1 : 0, 0, 300, EASE_OUT_EXPO);
  }

  float counted = tween_at(&s->mods_count, time) * a;

  if (counted > 0) {
    uint32_t count = (uint32_t)__builtin_popcountll(s->mods.on);

    shape_lean(s->c, held, SHEAR, radius, SHAPE_BOTH,
               rgb(BACKGROUND3, 0.8f * counted));
    snprintf(text, sizeof text, "%u MODS", count);
    say(s, f, text, middle + split / 2, bottom - 15 - 7, 14, 700, FONT_TORUS,
        fade(WHITE, counted), 0.5f);
    add_tip(s, HIT_BLOCK, held, SHEAR, TIP_MODS, 0);
  }
  // or each mod its ModTooltip where its half shows, the first over the
  // others.
  else {
    aoku_mod list[AOKU_MOD_COUNT];
    civue_rect places[AOKU_MOD_COUNT];
    uint32_t count =
      mod_display_icons(s->overlay, &s->mods, at, unit, 0, list, places);
    float lean = SHEAR * 15 * f->u;

    for (uint32_t i = count; i-- > 0;) {
      civue_rect r = places[i];

      r.x0 = fmaxf(r.x0, held.x0 - lean);
      r.x1 = fminf(r.x1, held.x1 - lean);
      r.y0 = fmaxf(r.y0, held.y0);
      r.y1 = fminf(r.y1, held.y1);

      if (r.x0 < r.x1 && r.y0 < r.y1) {
        add_tip(s, HIT_BLOCK, r, 0, TIP_MOD_ON, list[i]);
      }
    }
  }
}

// lazer's ScreenFooterButton, `wide` by 75 from its top left at `x`, `y`:
// leaning about its top, the icon and the text upright over it. one that is
// `hidden` takes no presses.
static void footer_button(song_select *s, const frame *f, uint32_t i, float x,
                          float y, float wide, float alpha, bool hidden,
                          double time) {
  const footer_kind *k = &FOOTERS[i];
  int32_t id = HIT_MODS + (int32_t)i;
  float hover = tween_at(&s->hovers[id], time);
  float lit = tween_at(&s->flashes[id], time);
  civue_rect r = box(f, x, y, x + wide, y + 75);
  float radius = CORNER * f->u;
  // lazer's look while what it opens is shown: the accent behind, the
  // darkest over it.
  float on = footer_active(s, i, time);
  civue_color accent = rgb(k->color, 1);
  civue_color dark = rgb(BACKGROUND6, 1);
  civue_color back = mix(rgb(BACKGROUND3, 1), accent, on);
  civue_color over = mix(accent, dark, on);
  civue_color word = mix(WHITE, dark, on);

  // the bar of the mods is behind their button.
  if (i == 0) {
    mods_bar(s, f, x, y, alpha, time);
  }

  shape_shadow(s->c, box(f, x, y + 2, x + wide, y + 77), SHEAR, radius,
               4 * f->u, false, rgb(0, 0.25f * alpha));
  shape_lean(s->c, r, SHEAR, radius, SHAPE_BOTH,
             fade(darken(back, lerp(1, 1.2f, hover)), alpha));
  shape_lean_fade(s->c, r, SHEAR, radius, SHAPE_BOTH, rgb(k->color, alpha), 0,
                  0.2f);

  // what is upright is moved by the lean of the middle of the button.
  float mx = x + wide / 2 - SHEAR * 75 / 2;
  const char *text = i == 1 && s->shift ? "Rewind" : k->text;

  float fall = i == 1 ? clampf((float)((time - s->rewound_at) / 500), 0, 1) : 1;
  float in = fall * fall;

  icon(s, f, k->icon, mx, y + 10 + 8, 16, fade(over, alpha));
  say(s, f, text, mx, y + 35, 16, 400, FONT_ALTERNATE, fade(word, alpha * in),
      0.5f);

  if (in < 1) {
    say(s, f, "Rewind", mx, y + 35 + 10 * in, 16, 400, FONT_ALTERNATE,
        fade(word, alpha * (1 - in)), 0.5f);
  }

  // the bar is in the lean, its middle 10 over the bottom.
  float bar = x + wide / 2 - SHEAR * 65;

  civue_dl_fill(&s->c->list, box(f, bar - 50, y + 62.5f, bar + 50, y + 67.5f),
                3 * f->u, fade(over, alpha));

  if (lit > 0) {
    uint32_t first = s->c->list.quads.len;

    shape_lean(s->c, r, SHEAR, radius, SHAPE_BOTH,
               fade(WHITE, 0.9f * lit * alpha));
    canvas_added_since(s->c, first);
  }

  if (!hidden) {
    add_hit(s, id, r, SHEAR);
  }
}

// lazer's ScreenBackButton, 240 by 50, 12 off the bottom left: leaning
// about its bottom left, shrinking about its middle while pressed.
static void back_button(song_select *s, const frame *f, float down,
                        double time) {
  float hover = tween_at(&s->hovers[HIT_BACK], time);
  float lit = tween_at(&s->flashes[HIT_BACK], time);
  float k = squeezed(s, HIT_BACK, time);
  float w = 240 * k, h = 50 * k;
  float cx = 12 + 120 + SHEAR * 25;
  float cy = SCREEN_HEIGHT - 12 - 25 + down;
  float x = cx - w / 2 + SHEAR * h / 2;
  civue_rect r = box(f, x, cy - h / 2, x + w, cy + h / 2);
  civue_color dark = rgb(0xde31ae, 1);
  civue_color light = rgb(0xff86dd, 1);

  dark = (civue_color){lerp(dark.r, 0xff / 255.0f, hover),
                       lerp(dark.g, 0x3b / 255.0f, hover),
                       lerp(dark.b, 0xd1 / 255.0f, hover), 1};
  light = (civue_color){lerp(light.r, 0xff / 255.0f, hover),
                        lerp(light.g, 0xa1 / 255.0f, hover),
                        lerp(light.b, 0xff / 255.0f, hover), 1};

  // its border goes from the dark at its top to the light at its bottom.
  shape_lean(s->c, r, SHEAR, 7 * k * f->u, SHAPE_BOTH, light);
  shape_lean_fade(s->c, r, SHEAR, 7 * k * f->u, SHAPE_BOTH, dark, 1, 0);
  shape_lean(s->c, shape_inset(r, SHEAR, 2 * k * f->u), SHEAR, 5 * k * f->u,
             SHAPE_BOTH, dark);

  // the chevron and the word, 20 apart, 10 left of its middle.
  float word = measure(s, f, "Back", 17, 400, FONT_ALTERNATE);
  float left = cx - (10 + (17 + 20 + word) / 2) * k;

  icon(s, f, ICON_LEFT, left + 8.5f * k, cy, 17 * k, WHITE);
  // centred by its ink, 0.54 of its size down.
  say(s, f, "Back", left + 37 * k, cy - 9.18f * k, 17 * k, 400, FONT_ALTERNATE,
      WHITE, 0);

  if (lit > 0) {
    uint32_t first = s->c->list.quads.len;

    shape_lean(s->c, r, SHEAR, 7 * k * f->u, SHAPE_BOTH,
               fade(WHITE, 0.9f * lit));
    canvas_added_since(s->c, first);
  }

  // lazer takes presses up to 24 past its left and its bottom too.
  r.x0 -= 24 * f->u;
  r.y1 += 24 * f->u;
  add_hit(s, HIT_BACK, r, SHEAR);
}

static void draw_footer(song_select *s, const frame *f, double time) {
  float down = tween_at(&s->footer, time);

  civue_dl_fill(
    &s->c->list,
    box(f, 0, SCREEN_HEIGHT - FOOTER + down, f->sw, SCREEN_HEIGHT + 1), 0,
    footer_color(s, time));
  back_button(s, f, down, time);

  // the flow of the buttons fades in as the footer comes and out as it
  // goes, each button comes up after the one before it and goes down
  // before it.
  float flow = tween_at(&s->flow, time);
  float x = 312;
  uint32_t count = countof(FOOTERS);

  for (uint32_t i = 0; i < count; i++) {
    double at = s->opened + 30.0 * i;
    float come =
      eased(EASE_OUT_CUBIC, clampf((float)((time - at) / 240), 0, 1));
    float go = 0;

    if (s->leaving) {
      double away = s->left + 30.0 * (count - i);

      go = eased(EASE_IN_OUT_CUBIC, clampf((float)((time - away) / 240), 0, 1));
    }

    float y = SCREEN_HEIGHT - 75 + 10 + 100 * (1 - come) + 100 * go + down;
    // those after the mods go under the footer while their select is
    // shown, for what it puts there.
    float under = i ? tween_at(&s->others, time) : 0;
    float wide = i ? 116 : tween_at(&s->wide, time);

    if (under < 1) {
      footer_button(s, f, i, x, y + 100 * under, wide,
                    flow * come * (1 - go) * (1 - under), s->overlaid && i,
                    time);
    }

    x += wide + 7;
  }
}

/* ========================================================================== */
/* the options of the footer and the menus of the panels.                     */
/* ========================================================================== */

typedef enum : uint8_t {
  DO_NOTHING,
  // lazer's OsuMenuItemSpacer, and a header of the options.
  DO_SPACE,
  DO_HEADER,
  DO_PLAY,
  DO_EXPAND,
  DO_COPY_MAP,
  DO_COPY_SET,
  // the submenu of the collections, and a collection of it.
  DO_COLLECTIONS,
  DO_HOLD,
  DO_MANAGE,
  DO_PLAYED,
  DO_CLEAR,
  DO_HIDE,
  DO_RESTORE,
  DO_DELETE,
  // what the menu of a score does with play `arg`.
  DO_USE_MODS,
  DO_COPY_SCORE,
  DO_EXPORT_SCORE,
  DO_DELETE_SCORE,
} doing;

// lazer's MenuItemType.
typedef enum : uint8_t {
  ENTRY_STANDARD,
  ENTRY_DESTRUCTIVE,
  ENTRY_HIGHLIGHTED,
} entry_kind;

typedef struct {
  doing does;
  entry_kind kind;
  // lazer's TernaryState of a collection: 0 out, 1 partly in, 2 in. -1 for
  // what has no state.
  int8_t state;
  // the icon of the options, ICON_COUNT for none.
  canvas_icon_kind icon;
  uint32_t arg;
  const char *text, *context;
} entry;

static void put_entry(entry *out, uint32_t *n, uint32_t room, entry e) {
  if (*n < room) {
    out[(*n)++] = e;
  }
}

static entry plain_entry(doing does, entry_kind kind, canvas_icon_kind with,
                         const char *text) {
  return (entry){
    .does = does, .kind = kind, .state = -1, .icon = with, .text = text};
}

static const entry SPACE = {.does = DO_SPACE, .state = -1, .icon = ICON_COUNT};

// lazer's CanHide: a beatmap is hidden only while its set has another.
static bool can_hide(const song_select *s, uint32_t map) {
  const set_info *range = &s->sets[s->l->maps[map].set];
  uint32_t shown = 0;

  for (uint32_t i = 0; i < range->count; i++) {
    shown += !s->l->maps[s->order[range->first + i]].hidden;
  }

  return shown > 1;
}

// lazer's GetForwardActions of a beatmap, without the editor aoku does not
// have nor the details only lazer's beatmap overlay shows. the options
// leave the submenu of the collections out.
static void forward_actions(const song_select *s, uint32_t map, bool menu,
                            entry *out, uint32_t *n, uint32_t room) {
  const library_map *m = &s->l->maps[map];
  entry e = plain_entry(DO_PLAY, ENTRY_HIGHLIGHTED, ICON_CHECK, "Play");

  e.arg = map;
  put_entry(out, n, room, e);
  put_entry(out, n, room, SPACE);

  if (m->online_id > 0) {
    e = plain_entry(DO_COPY_MAP, ENTRY_STANDARD, ICON_COUNT, "Copy link");
    e.arg = map;
    put_entry(out, n, room, e);
    put_entry(out, n, room, SPACE);
  }

  if (menu) {
    e = plain_entry(DO_COLLECTIONS, ENTRY_STANDARD, ICON_COUNT, "Collections");
    e.arg = map;
    put_entry(out, n, room, e);
  }

  e = plain_entry(DO_PLAYED, ENTRY_STANDARD, ICON_TIMES_CIRCLE,
                  m->played ? "Remove from played" : "Mark as played");
  e.arg = map;
  put_entry(out, n, room, e);
  e = plain_entry(DO_CLEAR, ENTRY_DESTRUCTIVE, ICON_ERASER,
                  "Clear all local scores");
  e.arg = map;
  put_entry(out, n, room, e);

  if (can_hide(s, map)) {
    e = plain_entry(DO_HIDE, ENTRY_STANDARD, ICON_COUNT, "Hide");
    e.arg = map;
    put_entry(out, n, room, e);
  }
}

// lazer's ContextMenuItems of the panel of item `index`.
static uint32_t menu_entries(const song_select *s, const item *it, entry *out,
                             uint32_t room) {
  uint32_t n = 0;

  switch (it->kind) {
    case ITEM_GROUP:
      put_entry(out, &n, room,
                plain_entry(DO_EXPAND, ENTRY_HIGHLIGHTED, ICON_COUNT,
                            it->expanded ? "Collapse" : "Expand"));
      break;

    case ITEM_SET: {
      const set_info *range = &s->sets[it->set];
      const library_map *m = first_of(s, it->set);
      bool hidden = false;
      entry e;

      if (!it->expanded) {
        put_entry(
          out, &n, room,
          plain_entry(DO_EXPAND, ENTRY_HIGHLIGHTED, ICON_COUNT, "Expand"));
        put_entry(out, &n, room, SPACE);
      }

      if (m->set_online_id > 0) {
        e = plain_entry(DO_COPY_SET, ENTRY_STANDARD, ICON_COUNT, "Copy link");
        e.arg = it->set;
        put_entry(out, &n, room, e);
        put_entry(out, &n, room, SPACE);
      }

      e =
        plain_entry(DO_COLLECTIONS, ENTRY_STANDARD, ICON_COUNT, "Collections");
      e.arg = it->set;
      put_entry(out, &n, room, e);

      for (uint32_t i = 0; i < range->count; i++) {
        hidden = hidden || s->l->maps[s->order[range->first + i]].hidden;
      }

      if (hidden) {
        e = plain_entry(DO_RESTORE, ENTRY_STANDARD, ICON_COUNT,
                        "Restore all hidden");
        e.arg = it->set;
        put_entry(out, &n, room, e);
      }

      e = plain_entry(DO_DELETE, ENTRY_DESTRUCTIVE, ICON_COUNT, "Delete");
      e.arg = it->set;
      put_entry(out, &n, room, e);
      break;
    }

    default:
      forward_actions(s, it->map, true, out, &n, room);
      break;
  }

  return n;
}

// the mods of play `p` that may be used again: none of the system.
static void copyable_mods(const library_play *p, aoku_mods *out) {
  play_mods(p, out);

  for (uint32_t i = 0; i < AOKU_MOD_COUNT; i++) {
    if (aoku_mod_infos[i].type == AOKU_MOD_SYSTEM) {
      aoku_mod_toggle(out, (aoku_mod)i, false);
    }
  }
}

// what an entry of a score is of: a play of the library by its place, or
// with OF_NET the row of a score of the internet.
static constexpr uint32_t OF_NET = 1u << 31;

static const library_play *entry_play(const song_select *s, uint32_t arg) {
  if (arg & OF_NET) {
    return s->online ? row_play(s, arg & ~OF_NET) : nullptr;
  }

  return arg < s->l->nplays ? &s->l->plays[arg] : nullptr;
}

// lazer's ContextMenuItems of the score of row `row`, but for watching its
// replay, which aoku cannot do yet.
static uint32_t score_entries(const song_select *s, uint32_t row, entry *out,
                              uint32_t room) {
  const library_play *p = row_play(s, row);
  uint32_t play = s->online ? OF_NET | row : s->rows[row];
  uint32_t n = 0;
  aoku_mods mods;
  entry e;

  if (!p) {
    return 0;
  }

  copyable_mods(p, &mods);

  if (mods.on) {
    e =
      plain_entry(DO_USE_MODS, ENTRY_HIGHLIGHTED, ICON_COUNT, "Use these mods");
    e.arg = play;
    put_entry(out, &n, room, e);
  }

  if (p->online_id > 0) {
    e = plain_entry(DO_COPY_SCORE, ENTRY_STANDARD, ICON_COUNT, "Copy link");
    e.arg = play;
    put_entry(out, &n, room, e);
  }

  // a score without its replay has nothing more.
  if (!p->replay[0]) {
    return n;
  }

  if (n) {
    put_entry(out, &n, room, SPACE);
  }

  e = plain_entry(DO_EXPORT_SCORE, ENTRY_STANDARD, ICON_COUNT, "Export");
  e.arg = play;
  put_entry(out, &n, room, e);
  e = plain_entry(DO_DELETE_SCORE, ENTRY_DESTRUCTIVE, ICON_COUNT, "Delete");
  e.arg = play;
  put_entry(out, &n, room, e);
  return n;
}

// the menu open: of a score, or of a panel.
static uint32_t context_entries(const song_select *s, entry *out,
                                uint32_t room) {
  if (s->context_score >= 0) {
    return score_entries(s, (uint32_t)s->context_score, out, room);
  }

  return menu_entries(s, &s->items[s->context_item], out, room);
}

// the collections a beatmap or a set is in, then managing them.
static uint32_t collection_entries(const song_select *s, item_kind kind,
                                   uint32_t id, entry *out, uint32_t room) {
  uint32_t n = 0;

  for (uint32_t c = 0; c < s->l->ncollections; c++) {
    const library_collection *held = &s->l->collections[c];
    entry e = plain_entry(DO_HOLD, ENTRY_STANDARD, ICON_COUNT,
                          held->name ? held->name : "");

    e.arg = c;

    if (kind == ITEM_SET) {
      const set_info *range = &s->sets[id];
      uint32_t in = 0;

      for (uint32_t i = 0; i < range->count; i++) {
        uint32_t map = s->order[range->first + i];

        in += library_collection_has(held, s->l->maps[map].md5);
      }

      e.state = (int8_t)(in == range->count ? 2 : in ? 1 : 0);
    }
    else {
      e.state =
        (int8_t)(library_collection_has(held, s->l->maps[id].md5) ? 2 : 0);
    }

    put_entry(out, &n, room, e);
  }

  put_entry(out, &n, room,
            plain_entry(DO_MANAGE, ENTRY_STANDARD, ICON_COUNT, "Manage..."));
  return n;
}

// lazer's FooterButtonOptions.Popover of beatmap `map`.
static uint32_t option_entries(const song_select *s, uint32_t map, entry *out,
                               uint32_t room) {
  const library_map *m = &s->l->maps[map];
  uint32_t n = 0;
  entry e = plain_entry(DO_HEADER, ENTRY_STANDARD, ICON_COUNT, "General");

  put_entry(out, &n, room, e);
  put_entry(out, &n, room,
            plain_entry(DO_MANAGE, ENTRY_STANDARD, ICON_BOOK_SOLID,
                        "Manage collections..."));
  e.text = "For all difficulties";
  e.context = s->set_title;
  put_entry(out, &n, room, e);
  e = plain_entry(DO_DELETE, ENTRY_DESTRUCTIVE, ICON_TRASH, "Delete");
  e.arg = m->set;
  put_entry(out, &n, room, e);
  e = plain_entry(DO_HEADER, ENTRY_STANDARD, ICON_COUNT,
                  "For selected difficulty");
  e.context = m->difficulty ? m->difficulty : "";
  put_entry(out, &n, room, e);
  forward_actions(s, map, false, out, &n, room);
  return n;
}

// lazer's GetDisplayTitle of a set: artist - title, then who mapped it.
static void set_title(const library_map *m, bool mapper, char *out,
                      size_t size) {
  const char *artist = m->artist && *m->artist ? m->artist : "unknown artist";
  const char *title = m->title && *m->title ? m->title : "unknown title";

  if (mapper && m->mapper && *m->mapper) {
    snprintf(out, size, "%s - %s (%s)", artist, title, m->mapper);
  }
  else {
    snprintf(out, size, "%s - %s", artist, title);
  }
}

static void ensure_valid(song_select *s, double time);

// the mods on are those of the mod select: the stars follow them, and the
// scores when only those with them are shown.
static void take_mods(song_select *s, double time);

static void preset_deleted(void *ctx, uint32_t button) {
  song_select *s = ctx;

  if (button == 0) {
    mod_select_delete_preset(s->overlay, s->asked_preset, s->drawn);
  }
}

static void deleted(void *ctx, uint32_t button) {
  song_select *s = ctx;

  if (button == 0 && s->asked_set >= 0) {
    library_delete_set(s->l, s->store, (uint32_t)s->asked_set);
    refilter(s, s->drawn);
    ensure_valid(s, s->drawn);
  }

  s->asked_set = -1;
}

static void cleared(void *ctx, uint32_t button) {
  song_select *s = ctx;

  if (button == 0 && s->asked_map >= 0) {
    library_clear_scores(s->l, s->store, (uint32_t)s->asked_map);
    read_rows(s, s->drawn);
    refilter(s, s->drawn);
  }

  s->asked_map = -1;
}

static void score_deleted(void *ctx, uint32_t button) {
  song_select *s = ctx;

  for (uint32_t i = 0; button == 0 && i < s->l->nplays; i++) {
    if (!memcmp(s->l->plays[i].id, s->asked_play, sizeof s->asked_play)) {
      library_delete_score(s->l, s->store, i);
      read_rows(s, s->drawn);
      break;
    }
  }

  memset(s->asked_play, 0, sizeof s->asked_play);
}

// lazer's DangerousActionDialog with what it asks about.
static void ask(song_select *s, canvas_icon_kind with, const char *header,
                const char *body, dialog_done *done, double time) {
  static const dialog_button BUTTONS[] = {
    {"Yes. Go for it.", DIALOG_DANGEROUS},
    {"No! Abort mission", DIALOG_CANCEL},
  };

  dialog_push(s->dialog,
              &(dialog_spec){.icon = with,
                             .header = header,
                             .body = body,
                             .buttons = BUTTONS,
                             .nbuttons = countof(BUTTONS),
                             .done = done,
                             .ctx = s},
              time);
}

static void left(void *ctx, uint32_t button) {
  song_select *s = ctx;

  if (button == 0) {
    online_open(s->link);
  }
  else if (button == 1) {
    clipboard_set(s->link);
  }
}

// lazer's ExternalLinkDialog, for the links it always asks about.
static void ask_to_leave(song_select *s, const char *url, double time) {
  static const dialog_button BUTTONS[] = {
    {"Open in browser", DIALOG_OK},
    {"Copy link", DIALOG_CANCEL},
    {"Cancel", DIALOG_CANCEL},
  };
  char body[sizeof s->link + 80];

  snprintf(s->link, sizeof s->link, "%s", url);
  snprintf(body, sizeof body,
           "Are you sure you want to open the following link in a web "
           "browser?\n\n%s",
           s->link);
  dialog_push(s->dialog,
              &(dialog_spec){.icon = ICON_EXCLAMATION,
                             .header = "Caution",
                             .body = body,
                             .buttons = BUTTONS,
                             .nbuttons = countof(BUTTONS),
                             .done = left,
                             .ctx = s},
              time);
}

static void open_manage(song_select *s, double time) {
  collections_show(s->manage, true, time);
}

// the beatmaps of a set or one beatmap go in collection `which`, or out of
// it when all are in it.
static void hold_entry(song_select *s, const entry *e, item_kind kind,
                       uint32_t id, double time) {
  const set_info *range = kind == ITEM_SET ? &s->sets[id] : nullptr;
  uint32_t count = range ? range->count : 1;
  bool in = e->state != 2;

  for (uint32_t i = 0; i < count; i++) {
    uint32_t map = range ? s->order[range->first + i] : id;

    library_collection_hold(s->l, s->store, e->arg, s->l->maps[map].md5, in);
  }

  if (s->collection == (int32_t)e->arg || s->group_by == GROUPING_COLLECTIONS) {
    refilter(s, time);
  }
}

// what an entry does, for the beatmap of `map`, the set of `set` or the
// item `index` of the list.
static void run_entry(song_select *s, const entry *e, int32_t index,
                      double time) {
  char text[512];

  switch (e->does) {
    case DO_PLAY: {
      int32_t at = -1;

      for (uint32_t i = 0; i < s->nitems && at < 0; i++) {
        if (s->items[i].kind == ITEM_MAP && s->items[i].map == e->arg) {
          at = (int32_t)i;
        }
      }

      s->sounds |= SELECT_SOUND_CONFIRM;
      choose(s, (int32_t)e->arg, at >= 0 ? group_key(s, &s->items[at]) : 0,
             time);
      request(s, SELECT_START, e->arg);
      break;
    }

    case DO_EXPAND:
      if (index >= 0 && (uint32_t)index < s->nitems) {
        activate(s, (uint32_t)index, time);
      }

      break;

    case DO_COPY_MAP: {
      const library_map *m = &s->l->maps[e->arg];

      snprintf(text, sizeof text, "https://osu.ppy.sh/beatmapsets/%d#osu/%d",
               m->set_online_id, m->online_id);
      clipboard_set(text);
      break;
    }

    case DO_COPY_SET:
      snprintf(text, sizeof text, "https://osu.ppy.sh/beatmapsets/%d#osu",
               first_of(s, e->arg)->set_online_id);
      clipboard_set(text);
      break;

    case DO_MANAGE:
      open_manage(s, time);
      break;

    case DO_PLAYED:
      library_mark_played(s->l, s->store, e->arg, !s->l->maps[e->arg].played);
      refilter(s, time);
      break;

    case DO_CLEAR: {
      const library_map *m = &s->l->maps[e->arg];
      char title[400];

      set_title(m, true, title, sizeof title);
      snprintf(text, sizeof text, "All local scores on %s%s%s%s", title,
               m->difficulty && *m->difficulty ? " [" : "",
               m->difficulty ? m->difficulty : "",
               m->difficulty && *m->difficulty ? "]" : "");
      s->asked_map = (int32_t)e->arg;
      ask(s, ICON_EXCLAMATION, "Caution", text, cleared, time);
      break;
    }

    case DO_HIDE:
      library_hide(s->l, s->store, e->arg, true);
      refilter(s, time);
      ensure_valid(s, time);
      break;

    case DO_RESTORE:
      library_restore(s->l, s->store, e->arg);
      refilter(s, time);
      break;

    case DO_DELETE:
      set_title(first_of(s, e->arg), false, text, sizeof text);
      s->asked_set = (int32_t)e->arg;
      ask(s, ICON_TRASH, "Are you sure you want to delete the following:", text,
          deleted, time);
      break;

    case DO_USE_MODS: {
      const library_play *p = entry_play(s, e->arg);
      aoku_mods mods;

      if (p) {
        copyable_mods(p, &mods);
        select_set_mods(s, &mods, time);
      }

      break;
    }

    case DO_COPY_SCORE: {
      const library_play *p = entry_play(s, e->arg);

      if (p) {
        snprintf(text, sizeof text, "https://osu.ppy.sh/scores/%lld",
                 (long long)p->online_id);
        clipboard_set(text);
      }

      break;
    }

    // lazer notifies where the replay went once it is written.
    case DO_EXPORT_SCORE:
      if (library_export_play(s->l, s->store, e->arg, text, sizeof text)) {
        printf("the replay was exported to %s\n", text);
      }
      else {
        fputs("aoku: the replay could not be exported\n", stderr);
      }

      break;

    // lazer's LocalScoreDeleteDialog: who played it, how accurately and
    // the rank lazer describes.
    case DO_DELETE_SCORE: {
      static const char *const RANKS[] = {
        "D", "C", "B", "A", "S", "Silver S", "SS", "Silver SS",
      };
      const library_play *p = entry_play(s, e->arg);

      if (!p || e->arg & OF_NET) {
        break;
      }

      snprintf(text, sizeof text, "%s (%.2f%%, %s)", p->user,
               floor(p->accuracy * 10000) / 100,
               p->rank >= 0 && p->rank < (int32_t)countof(RANKS)
                 ? RANKS[p->rank]
                 : "F");
      memcpy(s->asked_play, p->id, sizeof s->asked_play);
      ask(s, ICON_TRASH, "Are you sure you want to delete the following:", text,
          score_deleted, time);
      break;
    }

    default:
      break;
  }
}

// lazer's ensureGlobalBeatmapValid: a beatmap hidden or deleted gives its
// place to another of its set, or to one at random.
static void ensure_valid(song_select *s, double time) {
  if (s->selected < 0) {
    return;
  }

  const library_map *m = &s->l->maps[s->selected];

  if (!m->hidden && !m->deleted) {
    return;
  }

  const set_info *range = &s->sets[m->set];

  for (uint32_t i = 0; i < range->count; i++) {
    uint32_t map = s->order[range->first + i];
    const library_map *other = &s->l->maps[map];

    if (!other->hidden && !other->deleted) {
      choose(s, (int32_t)map, s->selected_group, time);
      return;
    }
  }

  random_pick(s, time);
}

/* lazer's OsuContextMenu. */

static constexpr float MENU_ROW = 25;
static constexpr uint32_t MENU_MOST = 32;
static constexpr uint32_t SUB_MOST = 128;

// how wide an entry of a menu is, `checks` when its menu has states.
static float entry_width(song_select *s, const frame *f, const entry *e,
                         bool checks) {
  if (e->does == DO_SPACE) {
    return 0;
  }

  return 10 + (checks ? 20 : 0) + measure(s, f, e->text, 17, 700, FONT_TORUS) +
         10 + (e->does == DO_COLLECTIONS ? 15 : 0);
}

static float entry_height(const entry *e) {
  return e->does == DO_SPACE ? MENU_ROW * 0.6f : MENU_ROW;
}

static float menu_size(song_select *s, const frame *f, const entry *entries,
                       uint32_t n, float *height) {
  bool checks = false;
  float wide = 0;

  for (uint32_t i = 0; i < n; i++) {
    checks = checks || entries[i].state >= 0;
  }

  *height = 8;

  for (uint32_t i = 0; i < n; i++) {
    wide = fmaxf(wide, entry_width(s, f, &entries[i], checks));
    *height += entry_height(&entries[i]);
  }

  return wide;
}

// a menu at `x`, `y` of the screen: its entries 25 high, those with a
// state having their check, the one with a submenu its chevron. `first` is
// the hit of its first entry.
static void draw_entries(song_select *s, const frame *f, const entry *entries,
                         uint32_t n, float x, float y, float shown, float grown,
                         int32_t first, int32_t open) {
  civue_draw_list *d = &s->c->list;
  float height;
  float wide = menu_size(s, f, entries, n, &height);
  float tall = fminf(height, 250) * grown;
  bool checks = false;

  for (uint32_t i = 0; i < n; i++) {
    checks = checks || entries[i].state >= 0;
  }

  civue_rect r = box(f, x, y, x + wide, y + tall);

  shape_shadow(s->c, r, 0, 5 * f->u, 4 * f->u, false, rgb(0, 0.1f * shown));
  civue_dl_fill(d, r, 5 * f->u, rgb(0x223034, shown));
  add_hit(s, HIT_CONTEXT, r, 0);
  civue_dl_push_clip(d, r);

  float at = y + 4 - (first >= HIT_SUB ? s->sub_scroll : 0);

  for (uint32_t i = 0; i < n; i++) {
    const entry *e = &entries[i];
    float h = entry_height(e);
    int32_t id = first + (int32_t)i;
    bool over = s->over == id || open == (int32_t)i;
    civue_rect row = box(f, x, at, x + wide, at + h);

    if (e->does == DO_SPACE) {
      civue_dl_fill(d,
                    box(f, x + wide * 0.05f, at + h / 2 - 1, x + wide * 0.95f,
                        at + h / 2 + 1),
                    0, rgb(0x172023, shown));
      at += h;
      continue;
    }

    if (over) {
      civue_dl_fill(d, row, 0, rgb(0x172023, shown));
    }

    uint32_t ink = e->kind == ENTRY_DESTRUCTIVE   ? RED
                   : e->kind == ENTRY_HIGHLIGHTED ? YELLOW
                                                  : 0xffffff;
    float tx = x + 10 + (checks ? 20 : 0);

    if (e->state > 0) {
      icon(s, f, e->state == 2 ? ICON_CHECK : ICON_DOT_CIRCLE, x + 15,
           at + h / 2, 10, fade(WHITE, shown));
    }

    say(s, f, e->text, tx, at + 4, 17, over ? 700 : 400, FONT_TORUS,
        rgb(ink, shown), 0);

    if (e->does == DO_COLLECTIONS) {
      icon(s, f, ICON_RIGHT, x + wide - 10 - 4, at + h / 2, 8,
           fade(WHITE, shown));
    }

    add_hit(s, id, row, 0);
    at += h;
  }

  civue_dl_pop_clip(d);
}

// where the menu of an item opens, kept on the screen.
static void place_menu(song_select *s, const frame *f, const entry *entries,
                       uint32_t n, float *x, float *y) {
  float height;
  float wide = menu_size(s, f, entries, n, &height);

  // lazer keeps it in its OsuContextMenuContainer, which ends above the
  // footer.
  *x = fminf(*x, f->sw - wide);
  *y = fminf(*y, SCREEN_HEIGHT - FOOTER - fminf(height, 250));
}

static void draw_context(song_select *s, const frame *f, double time) {
  float since = (float)(time - s->context_at);
  float shown = s->context
                  ? eased(EASE_OUT_QUINT, clampf(since / 280, 0, 1))
                  : 1 - eased(EASE_OUT_QUINT, clampf((since - 50) / 280, 0, 1));

  bool scored =
    s->context_score >= 0 && (uint32_t)s->context_score < scores_shown(s);

  if (shown <= 0 || (!scored && (s->context_item < 0 ||
                                 (uint32_t)s->context_item >= s->nitems))) {
    return;
  }

  const hit *panel = scored ? hit_of(s, HIT_SCORE + s->context_score)
                            : hit_of(s, HIT_PANEL + s->context_item);

  // gone with its panel or its score.
  if (!panel) {
    s->context = false;
    s->context_item = -1;
    s->context_score = -1;
    return;
  }

  entry entries[MENU_MOST];
  uint32_t n = context_entries(s, entries, MENU_MOST);
  float grown =
    s->context ? eased(EASE_OUT_QUINT, clampf(since / 300, 0, 1)) : 1;
  float x = ((float)panel->r.x0 - f->ox) / f->u + s->context_x;
  float y = ((float)panel->r.y0 - f->top) / f->u + s->context_y;

  place_menu(s, f, entries, n, &x, &y);
  draw_entries(s, f, entries, n, x, y, shown, grown, HIT_ENTRY, s->sub);

  if (!s->context || s->sub < 0 || (uint32_t)s->sub >= n) {
    return;
  }

  // the submenu opens at the right of its entry.
  float height;
  float wide = menu_size(s, f, entries, n, &height);
  float sy = y + 4;

  for (int32_t i = 0; i < s->sub; i++) {
    sy += entry_height(&entries[i]);
  }

  entry subs[SUB_MOST];
  item_kind kind =
    s->items[s->context_item].kind == ITEM_SET ? ITEM_SET : ITEM_MAP;
  uint32_t ns =
    collection_entries(s, kind, entries[s->sub].arg, subs, SUB_MOST);
  float sub_shown =
    eased(EASE_OUT_QUINT, clampf((float)(time - s->sub_at) / 280, 0, 1));
  float sx = x + wide;
  float sub_height;
  float sub_wide = menu_size(s, f, subs, ns, &sub_height);

  if (sx + sub_wide > f->sw) {
    sx = x - sub_wide;
  }

  sy = fminf(sy, SCREEN_HEIGHT - fminf(sub_height, 250));
  s->sub_extent = fmaxf(sub_height - 250, 0);
  scroll_step(&s->sub_motion, &s->sub_scroll, &s->sub_scroll_to, s->sub_extent,
              s->grabbed == GRAB_SUB, s->dt);
  draw_entries(
    s, f, subs, ns, sx, sy, sub_shown,
    eased(EASE_OUT_QUINT, clampf((float)(time - s->sub_at) / 300, 0, 1)),
    HIT_SUB, -1);
}

// lazer's context menu stays where it opened on its panel, or on its score:
// one of `score` when it is not under 0. none opens without entries.
static void open_context(song_select *s, int32_t index, int32_t score,
                         double time) {
  const hit *panel =
    score >= 0 ? hit_of(s, HIT_SCORE + score) : hit_of(s, HIT_PANEL + index);
  entry entries[MENU_MOST];

  if (!panel ||
      (score >= 0 && !score_entries(s, (uint32_t)score, entries, MENU_MOST))) {
    return;
  }

  s->context = true;
  s->context_at = time;
  s->context_item = score >= 0 ? -1 : index;
  s->context_score = score;
  s->context_x = (s->pointer.x - (float)panel->r.x0) / s->view.u;
  s->context_y = (s->pointer.y - (float)panel->r.y0) / s->view.u;
  s->sub = -1;
  s->sub_scroll = s->sub_scroll_to = 0;
  s->sounds |= SELECT_SOUND_MENU_OPEN;
}

static void close_context(song_select *s, double time) {
  if (!s->context) {
    return;
  }

  s->context = false;
  s->context_at = time;
  s->sub = -1;
  s->sounds |= SELECT_SOUND_MENU_CLOSE;
}

// the pointer goes over an entry of the menu: one with a submenu opens it.
static void hover_context(song_select *s, double time) {
  if (!s->context || s->over < HIT_ENTRY || s->over >= HIT_SUB) {
    return;
  }

  entry entries[MENU_MOST];
  uint32_t n = context_entries(s, entries, MENU_MOST);
  int32_t i = s->over - HIT_ENTRY;
  int32_t sub =
    i < (int32_t)n && entries[i].does == DO_COLLECTIONS ? i : s->sub;

  if (i < (int32_t)n && entries[i].does != DO_COLLECTIONS &&
      entries[i].does != DO_SPACE) {
    sub = -1;
  }

  if (sub != s->sub) {
    s->sub = sub;
    s->sub_at = time;
    s->sub_scroll = s->sub_scroll_to = 0;
    s->sounds |= sub >= 0 ? SELECT_SOUND_MENU_SUB : 0;
  }
}

// a click on the menu. false when it was not on it.
static bool click_context(song_select *s, int32_t on, double time) {
  if (!s->context) {
    return false;
  }

  int32_t index = s->context_item;
  entry entries[MENU_MOST];
  uint32_t n = context_entries(s, entries, MENU_MOST);

  if (on >= HIT_SUB && on < HIT_OPTION && s->sub >= 0 && index >= 0) {
    entry subs[SUB_MOST];
    item_kind kind = s->items[index].kind == ITEM_SET ? ITEM_SET : ITEM_MAP;
    uint32_t id = entries[s->sub].arg;
    uint32_t ns = collection_entries(s, kind, id, subs, SUB_MOST);
    uint32_t i = (uint32_t)(on - HIT_SUB);

    if (i < ns) {
      close_context(s, time);
      s->sounds |= SELECT_SOUND_MENU_CLICK;

      if (subs[i].does == DO_HOLD) {
        hold_entry(s, &subs[i], kind, id, time);
      }
      else {
        run_entry(s, &subs[i], index, time);
      }
    }

    return true;
  }

  if (on >= HIT_ENTRY && on < HIT_SUB) {
    uint32_t i = (uint32_t)(on - HIT_ENTRY);

    if (i < n && entries[i].does != DO_SPACE &&
        entries[i].does != DO_COLLECTIONS) {
      entry chosen = entries[i];

      close_context(s, time);
      s->sounds |= SELECT_SOUND_MENU_CLICK;
      run_entry(s, &chosen, index, time);
    }

    return true;
  }

  if (on == HIT_CONTEXT) {
    return true;
  }

  close_context(s, time);
  return true;
}

// lazer's flow of words: `text` broken between words into lines at most
// `width` wide, drawn from `x`, `y` when `color` is seen. how many lines it
// takes.
static uint32_t flow(song_select *s, const frame *f, const char *text, float x,
                     float y, float size, float width, civue_color color) {
  char line[256];
  uint32_t lines = 0;

  while (*text) {
    size_t fit = 0;

    // as many words as fit, one at least.
    for (size_t end = 0;;) {
      while (text[end] == ' ') {
        end++;
      }

      while (text[end] && text[end] != ' ') {
        end++;
      }

      if (end == fit || end >= sizeof line) {
        break;
      }

      memcpy(line, text, end);
      line[end] = 0;

      if (fit > 0 && measure(s, f, line, size, 400, FONT_TORUS) > width) {
        break;
      }

      fit = end;
    }

    if (fit == 0) {
      fit = strnlen(text, sizeof line - 1);
    }

    memcpy(line, text, fit);
    line[fit] = 0;

    if (color.a > 0) {
      say(s, f, line, x, y + (float)lines * size, size, 400, FONT_TORUS, color,
          0);
    }

    text += fit;
    lines++;

    while (*text == ' ') {
      text++;
    }
  }

  return lines;
}

/* lazer's FooterButtonOptions.Popover. */

// how high an entry is: a header has its words in lines 245 wide.
static float option_height(song_select *s, const frame *f, const entry *e) {
  switch (e->does) {
    case DO_HEADER: {
      float context = e->context ? 13.0f * (float)flow(s, f, e->context, 0, 0,
                                                       13, 245, (civue_color){})
                                 : 0;

      return 10 + 16 + context + 10;
    }
    case DO_SPACE:
      return 10;
    default:
      return 50;
  }
}

static void open_options(song_select *s, bool open, double time) {
  if (open == s->options || (open && s->selected < 0)) {
    return;
  }

  s->options = open;
  s->options_at = time;
  s->options_map = s->selected;
  s->sounds |= open ? SELECT_SOUND_POP_IN : SELECT_SOUND_POP_OUT;

  if (open) {
    set_title(&s->l->maps[s->selected], true, s->set_title,
              sizeof s->set_title);
  }
}

static void draw_options(song_select *s, const frame *f, double time) {
  float since = (float)(time - s->options_at);
  float shown = s->options
                  ? eased(EASE_OUT_QUINT, clampf(since / 250, 0, 1))
                  : 1 - eased(EASE_OUT_QUINT, clampf(since / 250, 0, 1));
  const hit *button = hit_of(s, HIT_OPTIONS);

  if (shown <= 0 || !button || s->options_map < 0) {
    return;
  }

  float k =
    s->options
      ? lerp(0.7f, 1, eased(EASE_OUT_ELASTIC_HALF, clampf(since / 500, 0, 1)))
      : lerp(1, 0.7f, eased(EASE_OUT_QUINT, clampf(since / 500, 0, 1)));
  entry entries[MENU_MOST];
  uint32_t n = option_entries(s, (uint32_t)s->options_map, entries, MENU_MOST);
  float tall = 10 - 3;

  for (uint32_t i = 0; i < n; i++) {
    tall += option_height(s, f, &entries[i]) + 3;
  }

  // its bottom 10 over the top of the button, about the middle of it, kept
  // on the screen.
  float ax = (float)button->r.x0 / f->u + 58;
  float ay = ((float)button->r.y0 - f->top) / f->u;
  float wide = 265 + 10;
  float x0 = fminf(fmaxf(ax - wide / 2, 0), f->sw - wide);
  float y0 = fmaxf(ay - 10 - tall, 0);

  // what it grows from.
  float pivot_x = ax, pivot_y = ay;
  float bx = pivot_x + (x0 - pivot_x) * k;
  float by = pivot_y + (y0 - pivot_y) * k;
  civue_rect r = box(f, bx, by, bx + wide * k, by + tall * k);

  // its shadow grows with it. lazer gives it no colours of the screen, so
  // it is GreySeaFoamDarker.
  shape_shadow(
    s->c, (civue_rect){r.x0, r.y0 + 2 * k * f->u, r.x1, r.y1 + 2 * k * f->u}, 0,
    10 * k * f->u, 5 * k * f->u, false, rgb(0, 0.3f * shown));
  civue_dl_fill(&s->c->list, r, 10 * k * f->u, rgb(0x1e2422, shown));
  add_hit(s, HIT_POPOVER, r, 0);

  // the pointer on a button lights it at 0.2 at once, settling at 0.1. a
  // press shrinks it slowly, a release springs it back.
  if (s->over != s->option_over) {
    int32_t was = s->option_over - HIT_OPTION;
    int32_t now = s->over - HIT_OPTION;

    if (was >= 0 && was < 16) {
      tween *t = s->option_hover[was];
      float from = chain_at(t, time);

      t[0] = (tween){from, 0, time, 800, EASE_OUT_QUINT};
      t[1] = (tween){};
    }

    if (now >= 0 && now < 16) {
      tween *t = s->option_hover[now];
      float from = chain_at(t, time);

      t[0] = (tween){from, 0.2f, time, 40, EASE_OUT_QUINT};
      t[1] = (tween){0.2f, 0.1f, time + 40, 800, EASE_OUT_QUINT};
    }

    s->option_over = s->over;
  }

  if (s->pressed != s->option_pressed) {
    int32_t was = s->option_pressed - HIT_OPTION;
    int32_t now = s->pressed - HIT_OPTION;

    if (was >= 0 && was < 16) {
      tween_to(&s->option_size[was], time, 1, 0, 1000, EASE_OUT_ELASTIC);
    }

    if (now >= 0 && now < 16) {
      tween_to(&s->option_size[now], time, 0.9f, 0, 4000, EASE_OUT_QUINT);
    }

    s->option_pressed = s->pressed;
  }

  float at = by + 5 * k;
  int32_t number = 0;

  for (uint32_t i = 0; i < n; i++) {
    const entry *e = &entries[i];
    float h = option_height(s, f, e) * k;
    float x = bx + 5 * k;

    if (e->does == DO_HEADER) {
      say(s, f, e->text, x + 10 * k, at + 10 * k, 16 * k, 600, FONT_TORUS,
          fade(WHITE, shown), 0);

      if (e->context) {
        flow(s, f, e->context, x + 10 * k, at + 26 * k, 13 * k, 245 * k,
             rgb(CONTENT2, shown));
      }
    }
    else if (e->does != DO_SPACE) {
      int32_t n = number++;
      int32_t id = HIT_OPTION + n;
      uint32_t ink = e->kind == ENTRY_DESTRUCTIVE ? RED : 0xffffff;
      // its inside is sized about its middle.
      float in = n < 16 ? tween_at(&s->option_size[n], time) : 1;
      float lit = n < 16 ? chain_at(s->option_hover[n], time) : 0;
      float flash = n < 16 ? tween_at(&s->option_flash[n], time) : 0;
      float cx = x + 265 * k / 2, cy = at + h / 2;
      float kk = k * in;
      float hw = 265 * kk / 2, hh = 50 * kk / 2;
      civue_rect b = box(f, cx - hw, cy - hh, cx + hw, cy + hh);
      float left = cx - hw;

      civue_dl_fill(&s->c->list, b, 10 * kk * f->u, rgb(BACKGROUND3, shown));

      if (e->icon != ICON_COUNT) {
        icon(s, f, e->icon, left + (15 + 8.5f) * kk, cy, 17 * kk,
             rgb(ink, shown));
      }

      say(s, f, e->text, left + 40 * kk, cy - 8 * kk, 16 * kk, 500, FONT_TORUS,
          rgb(ink, shown), 0);

      if (lit + 0.5f * flash > 0) {
        uint32_t quads = s->c->list.quads.len;

        civue_dl_fill(&s->c->list, b, 10 * kk * f->u,
                      fade(WHITE, fminf(lit + 0.5f * flash, 1) * shown));
        canvas_added_since(s->c, quads);
      }

      add_hit(s, id, box(f, x, at, x + 265 * k, at + h), 0);
    }

    at += h + 3 * k;
  }
}

// the button `number` of the options: it closes them 50ms later and does
// what it says.
static void press_option(song_select *s, int32_t number, double time) {
  if (!s->options || s->options_map < 0) {
    return;
  }

  entry entries[MENU_MOST];
  uint32_t n = option_entries(s, (uint32_t)s->options_map, entries, MENU_MOST);
  int32_t seen = 0;

  for (uint32_t i = 0; i < n; i++) {
    if (entries[i].does == DO_HEADER || entries[i].does == DO_SPACE) {
      continue;
    }

    if (seen++ == number) {
      entry chosen = entries[i];

      if (number < 16) {
        tween_set(&s->option_flash[number], 1);
        tween_to(&s->option_flash[number], time, 0, 0, 500, EASE_OUT_QUINT);
      }

      s->sounds |= SELECT_SOUND_CLICK;
      s->options_close = time + 50;
      run_entry(s, &chosen, -1, time);
      return;
    }
  }
}

/* ========================================================================== */
/* the screen.                                                                */
/* ========================================================================== */

// the columns of SongSelect's grid for a screen `sw` units wide. lazer
// gives wide screens a little more of both, by the shape of the screen
// itself.
static void columns(frame *f, float sw, float screen) {
  float bonus = fmaxf(0, screen / SCREEN_HEIGHT - 2);

  f->sw = sw;
  f->lw = fminf(sw * 0.5f, 700 + 100 * bonus);
  f->rw = clampf(sw * 0.5f, 500, 700 + 300 * bonus);
}

static frame frame_of(const song_select *s, float top) {
  frame f = {.top = top, .w = (float)s->c->width, .h = (float)s->c->height};

  f.u = fminf(f.w / SCREEN_WIDTH, (f.h - top) / SCREEN_HEIGHT);
  columns(&f, f.w / f.u, f.w / f.u);
  return f;
}

// lazer's mainContent `k` times as wide about its middle, laid out again.
static frame spread_of(const frame *f, float k) {
  frame m = *f;

  columns(&m, f->sw * k, f->sw);
  m.ox = f->ox + (f->sw - m.sw) / 2 * f->u;
  return m;
}

// how long lazer takes to light what the pointer goes on or off: its
// buttons 150 ms both ways, its links 500, its dropdowns at once.
static double hover_length(int32_t id, bool on) {
  if (id >= HIT_ITEM) {
    return 100;
  }

  if (id >= HIT_SCOPE && id <= HIT_COLLECTION) {
    return 0;
  }

  if (id == HIT_MORE_TAGS || id == HIT_MORE_USER_TAGS) {
    return 300;
  }

  if ((id >= HIT_TITLE && id < HIT_MENU) || id == HIT_WHY) {
    return 500;
  }

  return on || id <= HIT_OPTIONS || id == HIT_MOD_FILTER || id == HIT_CONVERTS
           ? 150
           : 500;
}

// the choice of the menu a button of a collection is on. lazer's hover
// goes through the button to it, which stays lit.
static int32_t item_of(int32_t id) {
  return id >= HIT_HOLD && id < HIT_SCORE ? HIT_ITEM + (id - HIT_HOLD) + 1 : id;
}

static void hover_to(song_select *s, int32_t over, double time) {
  if (over == s->over) {
    return;
  }

  int32_t was = s->over;
  bool same_item = item_of(was) == item_of(over);

  s->over = over;

  if (was != item_of(was) && !same_item) {
    tween_to(&s->hovers[item_of(was)], time, 0, 0,
             hover_length(item_of(was), false), EASE_OUT_QUINT);
  }

  if (was >= 0 && was < HIT_CONTROLS && !same_item) {
    tween_to(&s->hovers[was], time, 0, 0, hover_length(was, false),
             EASE_OUT_QUINT);
  }

  // lazer's scores light up over 200 ms, their place over their avatar
  // when it has no column, and sound as they do.
  if (was >= HIT_SCORE && was < HIT_SCORE + (int32_t)scores_shown(s)) {
    row_state *st = &s->states[was - HIT_SCORE];

    tween_to(&st->lit, time, 0, 0, 200, EASE_OUT_QUINT);
    tween_to(&st->overlay, time, 0, 0, 200, EASE_OUT_QUINT);
  }

  if (over >= HIT_SCORE && over < HIT_SCORE + (int32_t)scores_shown(s)) {
    row_state *st = &s->states[over - HIT_SCORE];

    tween_to(&st->lit, time, 1, 0, 200, EASE_OUT_QUINT);
    tween_to(&st->overlay, time, s->row_mode != ROW_FULL ? 1 : 0, 0, 200,
             EASE_OUT_QUINT);

    if (time - s->hovered_at > 20) {
      s->sounds |= SELECT_SOUND_HOVER;
      s->hovered_at = time;
    }
  }

  if (over != item_of(over) && !same_item) {
    tween_to(&s->hovers[item_of(over)], time, 1, 0,
             hover_length(item_of(over), true), EASE_OUT_QUINT);
  }

  // the button sounds as it is hovered, as its HoverClickSounds do.
  if (over != item_of(over) && time - s->hovered_at > 20) {
    s->sounds |= SELECT_SOUND_HOVER;
    s->hovered_at = time;
  }

  if (over >= 0 && over < HIT_CONTROLS && over != HIT_LIST &&
      over != HIT_LEFT && over != HIT_BLOCK && over != HIT_MENU &&
      over != HIT_SEARCH && over != HIT_SLIDER && over != HIT_FAVOURITE &&
      !same_item) {
    tween_to(&s->hovers[over], time, 1, 0, hover_length(over, true),
             EASE_OUT_QUINT);

    if (time - s->hovered_at > 20) {
      s->sounds |= SELECT_SOUND_HOVER;
      s->hovered_at = time;
    }
  }
}

// what the pointer is on in the list, the panel its item is.
static int32_t list_item(const song_select *s, int32_t over) {
  return over >= HIT_PANEL && over < HIT_PANEL + (int32_t)s->nitems
           ? over - HIT_PANEL
           : -1;
}

static void hover_panels(song_select *s, double time) {
  int32_t on = list_item(s, s->over);

  for (uint32_t i = 0; i < s->nitems; i++) {
    panel *p = panel_of(s, &s->items[i]);
    float to = (int32_t)i == on ? 1 : 0;

    if (p->hover.to != to) {
      tween_to(&p->hover, time, to, 0, to > 0 ? 100 : 1000, EASE_OUT_QUINT);

      if (to > 0 && time - s->hovered_at > 20) {
        s->sounds |= SELECT_SOUND_HOVER;
        s->hovered_at = time;
      }
    }
  }
}

// lazer's ScreenFooter PopIn and PopOut.
static void show_footer(song_select *s, double time) {
  tween_to(&s->flow, time, 1, 0, 125, EASE_OUT_QUINT);
  tween_to(&s->footer, time, 0, 0, 500, EASE_OUT_QUINT);
}

// the buttons stay when the screen leaves: lazer takes them out of what
// fades, for them to go down on their own.
static void hide_footer(song_select *s, double time, bool buttons) {
  if (buttons) {
    tween_to(&s->flow, time, 0, 0, 500, EASE_OUT_QUINT);
  }

  tween_to(&s->footer, time, 75, 0, 500, EASE_OUT_QUINT);
}

// lazer's PopIn and PopOut of the title, details and filter: they move
// over 600 ms and fade over 200, from where they are.
static void show_wedges(song_select *s, bool shown, double time) {
  tween_to(&s->wedge_dx, time, shown ? 0 : -150, 0, 600, EASE_OUT_QUINT);
  tween_to(&s->wedge_a, time, shown ? 1 : 0, 0, 200, EASE_IN);
  tween_to(&s->filter_dx, time, shown ? 0 : 150, 0, 600, EASE_OUT_QUINT);
  tween_to(&s->filter_a, time, shown ? 1 : 0, 0, 200, EASE_IN);
}

// how much the tags players gave to the beatmap shown are there: lazer
// fades them in once it read them.
static void show_user_tags(song_select *s, double time) {
  const library_map *m = s->current >= 0 ? &s->l->maps[s->current] : nullptr;
  bool any = m && m->user_tags && m->user_tags[0];

  tween_to(&s->user_tags, time, any ? 1 : 0, 0, 300, EASE_OUT_QUINT);
}

// lazer makes the content of the tab chosen anew: the metadata comes from
// 100 to its left, the leaderboard fades in, the other leaves.
static void show_tab(song_select *s, double time) {
  tween_to(&s->controls, time, s->ranking ? 1 : 0, 0, 300, EASE_OUT_QUINT);

  if (s->ranking) {
    tween_to(&s->meta, time, 0, 0, 300, EASE_OUT_QUINT);
    tween_to(&s->meta_dx, time, -100, 0, 300, EASE_OUT_QUINT);
    tween_set(&s->board, 0);
    tween_to(&s->board, time, 1, 0, 300, EASE_OUT_QUINT);
    return;
  }

  tween_set(&s->meta, 0);
  tween_set(&s->meta_dx, -100);
  tween_to(&s->meta, time, 1, 0, 300, EASE_OUT_QUINT);
  tween_to(&s->meta_dx, time, 0, 0, 300, EASE_OUT_QUINT);
  tween_to(&s->board, time, 0, 0, 300, EASE_OUT_QUINT);
  tween_set(&s->user_tags, 0);
  show_user_tags(s, time);
}

// the press that armed the reveal is still held: unless it drags the list,
// everything but the background goes away.
static void reveal(song_select *s) {
  double at = s->reveal_at;

  s->reveal_at = INFINITY;

  if (s->grabbed == GRAB_LIST && s->scrolled) {
    return;
  }

  s->revealed = true;
  tween_to(&s->spread, at, 1.2f, 0, 600, EASE_OUT_QUINT);
  tween_to(&s->content, at, 0, 0, 200, EASE_OUT_QUINT);
  hide_footer(s, at, true);
}

static void restore(song_select *s, double time) {
  s->reveal_at = INFINITY;

  if (!s->revealed) {
    return;
  }

  s->revealed = false;
  tween_to(&s->spread, time, 1, 0, 500, EASE_OUT_QUINT);
  tween_to(&s->content, time, 1, 0, 500, EASE_OUT_QUINT);
  show_footer(s, time);
}

// lazer's OnExiting, and its OnSuspending with `played`, for which the
// wedges go too.
static void leave(song_select *s, bool played, double time) {
  if (s->leaving) {
    return;
  }

  restore(s, time);
  open_options(s, false, time);
  s->leaving = true;
  s->left = time;
  tween_to(&s->present, time, 0, 0, 300, EASE_OUT_QUINT);
  hide_footer(s, time, false);

  if (played) {
    s->focused = true;
    show_wedges(s, false, time);
  }
}

void select_suspend(song_select *s, double time) {
  leave(s, true, time);
}

static void go_back(song_select *s, double time) {
  if (s->leaving) {
    return;
  }

  leave(s, false, time);
  s->sounds |= SELECT_SOUND_BACK;
  request(s, SELECT_BACK, 0);
}

void select_back(song_select *s, double time) {
  go_back(s, time);
}

double select_stars(const song_select *s, uint32_t map) {
  return stars_of(s->rated, map);
}

// lazer's setKeyboardSelection: the keys go to item `i`, the list scrolls
// to it.
static void key_to(song_select *s, uint32_t i, double time) {
  if (time - s->traversed_at >= 20) {
    s->sounds |= SELECT_SOUND_DIFFICULTY;
    s->traversed_at = time;
  }

  s->key = model_of(s, &s->items[i]);
  restyle(s, time);
  scroll_to_key(s, false);
}

// lazer's traverseKeyboardSelection: the keys go to the next item shown, a
// beatmap of a set kept together being selected at once.
static void move_key(song_select *s, int32_t way, double time) {
  int32_t n = (int32_t)s->nitems;

  if (!n) {
    return;
  }

  int32_t at = find(s, s->key);
  int32_t from = at >= 0 ? at : way > 0 ? n - 1 : 0;
  int32_t i = from;

  do {
    i = (i + way + n) % n;

    const item *it = &s->items[i];

    if (!it->visible) {
      continue;
    }

    if (!same_model(selection_of(s), model_of(s, it)) && s->together &&
        it->kind == ITEM_MAP) {
      activate(s, (uint32_t)i, time);
    }
    else {
      key_to(s, (uint32_t)i, time);
    }

    return;
  } while (i != from);
}

// lazer's traverseKeyboardPage: half as many items as there are panels on
// screen, or the end.
static void page_key(song_select *s, int32_t way, double time) {
  int32_t n = (int32_t)s->nitems;

  if (!n) {
    return;
  }

  int32_t panels = 0;

  for (int32_t i = 0; i < n; i++) {
    panels += s->panels[i].placed;
  }

  int32_t at = find(s, s->key);
  int32_t page = panels / 2 > 1 ? panels / 2 : 1;
  int32_t seen = 0;

  for (int32_t i = (at >= 0   ? at
                    : way > 0 ? n - 1
                              : 0) +
                   way;
       i >= 0 && i < n; i += way) {
    if (s->items[i].visible && ++seen >= page) {
      key_to(s, (uint32_t)i, time);
      return;
    }
  }

  for (int32_t i = way > 0 ? n - 1 : 0; i >= 0 && i < n; i -= way) {
    if (s->items[i].visible) {
      if (i != at) {
        key_to(s, (uint32_t)i, time);
      }

      return;
    }
  }
}

// lazer's traverseKeyboardEdge: the first or the last item shown.
static void edge_key(song_select *s, int32_t way, double time) {
  int32_t n = (int32_t)s->nitems;

  for (int32_t i = way > 0 ? n - 1 : 0; i >= 0 && i < n; i -= way) {
    if (s->items[i].visible) {
      if (i != find(s, s->key)) {
        key_to(s, (uint32_t)i, time);
      }

      return;
    }
  }
}

// lazer's CheckValidForSetSelection and CheckValidForGroupSelection.
static bool traversable(const song_select *s, const item *it, bool groups) {
  return groups
           ? it->kind == ITEM_GROUP
           : it->kind == ITEM_SET || (it->kind == ITEM_MAP && !s->together);
}

// lazer's traverseSelection: the next set or group not expanded is
// activated, shown or not.
static void traverse(song_select *s, int32_t way, bool groups, double time) {
  int32_t n = (int32_t)s->nitems;

  if (!n) {
    return;
  }

  int32_t at = find(s, s->key);
  int32_t from = at >= 0 ? at : way > 0 ? n - 1 : 0;
  int32_t i = from;

  // going back from inside a set, from its own panel.
  if (at >= 0 && way < 0) {
    while (i > 0 && !traversable(s, &s->items[i], groups)) {
      i--;
    }
  }

  while (true) {
    i = (i + way + n) % n;

    if (i == from) {
      return;
    }

    const item *it = &s->items[i];

    if (!it->expanded && traversable(s, it, groups)) {
      activate(s, (uint32_t)i, time);
      return;
    }
  }
}

// lazer's traverseSetSelection: what the keys are on is activated first
// when it is not the selection.
static void next_set(song_select *s, int32_t way, double time) {
  int32_t at = find(s, s->key);

  if (at >= 0 && at != find(s, selection_of(s))) {
    activate(s, (uint32_t)at, time);
    return;
  }

  traverse(s, way, false, time);
}

// lazer's ToggleCurrentGroup: the group the keys are on or in.
static void toggle_group(song_select *s, double time) {
  for (int32_t i = find(s, s->key); i >= 0; i--) {
    if (s->items[i].kind == ITEM_GROUP) {
      activate(s, (uint32_t)i, time);
      return;
    }
  }
}

// lazer's activateSelection: what the keys are on.
static void activate_key(song_select *s, double time) {
  int32_t at = find(s, s->key);

  if (at >= 0) {
    activate(s, (uint32_t)at, time);
  }
}

static void type(song_select *s, const char *text, double time) {
  size_t len = strlen(s->query);
  size_t add = strlen(text);

  if (len + add + 1 >= QUERY) {
    return;
  }

  memcpy(s->query + len, text, add + 1);
  s->sounds |= SELECT_SOUND_TYPE;
  refilter(s, time);
}

// lazer's AddToSearch: `text` after what is searched, once.
static void add_to_search(song_select *s, const char *text, double time) {
  if (!text || !text[0] || strstr(s->query, text)) {
    return;
  }

  char was[QUERY];
  size_t len = strlen(s->query);

  // what is searched loses the spaces around it.
  while (len > 0 && s->query[len - 1] == ' ') {
    len--;
  }

  const char *from = s->query;

  while (len > 0 && *from == ' ') {
    from++;
    len--;
  }

  snprintf(was, sizeof was, "%.*s", (int)len, from);
  snprintf(s->query, sizeof s->query, "%s%s%s", was, was[0] ? " " : "", text);
  refilter(s, time);
}

static void erase(song_select *s, double time) {
  size_t len = strlen(s->query);

  if (!len) {
    return;
  }

  // a whole character, however many bytes it is.
  while (len > 0 && ((uint8_t)s->query[len - 1] & 0xc0) == 0x80) {
    len--;
  }

  s->query[len ? len - 1 : 0] = 0;
  s->sounds |= SELECT_SOUND_ERASE;
  refilter(s, time);
}

// a collection's id as .net writes a guid.
static void id_text(const uint8_t id[16], char out[37]) {
  char *at = out;

  for (uint32_t i = 0; i < 16; i++) {
    at += snprintf(at, 3, "%02x", id[i]);

    if (i == 3 || i == 5 || i == 7 || i == 9) {
      *at++ = '-';
    }
  }

  *at = 0;
}

static void choose_drop(song_select *s, drop which, uint32_t value,
                        double time) {
  switch (which) {
    case DROP_SCOPE:
      s->scope = (int32_t)value;
      storage_set(s->store, "game.ini", "BeatmapDetailTab", SCOPES[value]);
      read_rows(s, time);
      break;

    case DROP_ORDER:
      s->order_by = (int32_t)value;
      storage_set(s->store, "game.ini", "BeatmapLeaderboardSortMode",
                  ORDERS[value]);
      read_rows(s, time);
      break;

    case DROP_SORT:
      s->sort = (int32_t)value;
      storage_set(s->store, "game.ini", "SongSelectSortingMode", SORTS[value]);
      refilter(s, time);
      break;

    case DROP_GROUP:
      s->group_by = (int32_t)value;
      storage_set(s->store, "game.ini", "SongSelectGroupMode", GROUPS[value]);
      refilter(s, time);
      break;

    case DROP_COLLECTION: {
      // the last is no collection, lazer opens their dialog instead.
      if (value > s->l->ncollections) {
        open_manage(s, time);
        break;
      }

      char id[37] = "";

      s->by_collection = value > 0;

      if (value > 0) {
        memcpy(s->collection_id, s->l->collections[value - 1].id, 16);
        id_text(s->collection_id, id);
      }

      storage_set(s->store, "game.ini", "SongSelectCollectionFilter", id);
      refilter(s, time);
      break;
    }

    default:
      break;
  }
}

// lazer's DrawableCollectionMenuItem: the beatmap shown is put in the
// collection, or taken out.
static void hold_current(song_select *s, uint32_t which, double time) {
  if (s->current < 0 || which >= s->l->ncollections) {
    return;
  }

  bool in = holds_current(s, which);

  s->sounds |= SELECT_SOUND_CLICK;

  if (library_collection_hold(s->l, s->store, which, s->l->maps[s->current].md5,
                              !in) &&
      (s->collection == (int32_t)which ||
       s->group_by == GROUPING_COLLECTIONS)) {
    refilter(s, time);
  }
}

static void open_drop(song_select *s, drop which, double time) {
  if (s->open == which || which == DROP_NONE) {
    s->sounds |= s->open != DROP_NONE ? SELECT_SOUND_CLOSE : 0;
    s->open = DROP_NONE;
    tween_set(&s->drop_open, 0);
    return;
  }

  if (!drop_enabled(s, which)) {
    return;
  }

  s->open = which;
  s->menu_scroll = s->menu_scroll_to = 0;
  s->sounds |= SELECT_SOUND_OPEN;
  tween_set(&s->drop_open, 0);
  tween_to(&s->drop_open, time, 1, 0, 300, EASE_OUT_QUINT);
}

// where the pointer is along the star slider, 0 and 1 where the middle of
// a nub is at its ends, as lazer's SliderBar has it.
static bool along_slider(const song_select *s, float *at) {
  const hit *h = hit_of(s, HIT_SLIDER);

  if (!h) {
    return false;
  }

  float u = s->view.u;
  float top = s->pointer.x + SHEAR * (s->pointer.y - (float)h->r.y0);
  float room = (float)(h->r.x1 - h->r.x0) - NUB * u;

  *at = (top - (float)h->r.x0 - NUB / 2 * u) / room;
  return room > 0;
}

// lazer's bounds push each other to stay a tenth apart.
static void set_stars(song_select *s, bool upper, float value) {
  if (upper) {
    s->stars_max = clampf(value, 0, 10.1f);
    s->stars_min = fmaxf(fminf(s->stars_max - 0.1f, s->stars_min), 0);
  }
  else {
    s->stars_min = clampf(value, 0, 10);
  }

  s->stars_max = fmaxf(s->stars_min + 0.1f, s->stars_max);
}

// lazer's BindableDouble in its game.ini: a tenth at least, four at most.
static void keep_number(const song_select *s, const char *key, double value) {
  char text[32];
  size_t n = (size_t)snprintf(text, sizeof text, "%.4f", value);

  while (n > 1 && text[n - 1] == '0' && text[n - 2] != '.') {
    text[--n] = 0;
  }

  storage_set(s->store, "game.ini", key, text);
}

static void slide(song_select *s, double time) {
  float at;

  if (!along_slider(s, &at)) {
    return;
  }

  if (s->slide_relative) {
    at = s->slide_value + at - s->slide_from;
  }

  // lazer's steps of a tenth, the upper bound up to 10.1 for no end at all.
  float most = s->slider ? 10.1f : 10;

  set_stars(s, s->slider == 1, roundf(clampf(at, 0, 1) * most * 10) / 10);
  refilter(s, time);
}

// shows lazer's mod select or hides it. what else is open closes first.
static void show_mods(song_select *s, bool shown, double time) {
  if (shown) {
    open_drop(s, DROP_NONE, time);
    close_context(s, time);

    if (s->options) {
      open_options(s, false, time);
    }
  }

  mod_select_show(s->overlay, shown, time);
}

static void take_mods(song_select *s, double time) {
  mod_select_request r;

  while (mod_select_asked(s->overlay, &r)) {
    switch (r.ask) {
      case MOD_SELECT_CHANGED:
        s->mods = *mod_select_mods(s->overlay);
        s->mods_changed = true;
        stars_mods(s->rated, &s->mods);
        s->overlay_stars = INFINITY;

        if (s->mod_filter) {
          read_rows(s, time);
        }

        break;

      case MOD_SELECT_DELETE:
        if (r.preset < s->l->npresets) {
          s->asked_preset = r.preset;
          ask(s, ICON_TRASH, "Are you sure you want to delete the following:",
              s->l->presets[r.preset].name, preset_deleted, time);
        }

        break;

      default:
        break;
    }
  }
}

// what is pointed at. only the back button and the one of the mods are
// over lazer's mod select.
static int32_t pointed_at(const song_select *s) {
  int32_t over = hit_at(s, s->pointer);

  if (mod_select_shown(s->overlay) && over != HIT_BACK && over != HIT_MODS) {
    return HIT_NONE;
  }

  return over;
}

static void click(song_select *s, int32_t on, double time) {
  if (on >= HIT_OPTION && on < HIT_CONTEXT) {
    press_option(s, on - HIT_OPTION, time);
    return;
  }

  if (on >= HIT_ENTRY && on <= HIT_POPOVER) {
    click_context(s, on, time);
    return;
  }

  if (on >= HIT_HOLD && on < HIT_SCORE && s->open == DROP_COLLECTION) {
    hold_current(s, (uint32_t)(on - HIT_HOLD), time);
    return;
  }

  if (on >= HIT_ITEM && on < HIT_LEFT && s->open != DROP_NONE) {
    s->sounds |= SELECT_SOUND_CLICK;
    choose_drop(s, s->open, (uint32_t)(on - HIT_ITEM), time);
    open_drop(s, DROP_NONE, time);
    return;
  }

  if (s->open != DROP_NONE && on != HIT_MENU) {
    open_drop(s, DROP_NONE, time);

    if (on >= HIT_SCOPE && on <= HIT_COLLECTION) {
      return;
    }
  }

  if (on >= 0 && on < HIT_CONTROLS) {
    tween_set(&s->flashes[on], 1);
    tween_to(&s->flashes[on], time, 0, 0, 800, EASE_OUT_QUINT);
  }

  if (on >= HIT_SCORE && on < HIT_SCORE + (int32_t)scores_shown(s)) {
    uint32_t row = (uint32_t)(on - HIT_SCORE);
    const net_score *net = row_net(s, row);

    // lazer's ClickableTeamFlag takes the click on it, for the page of the
    // team.
    for (uint32_t i = 0; net && i < s->ntips; i++) {
      const tip_spot *spot = &s->tips[i];

      if (spot->what.kind == TIP_TEAM && spot->at.id == on &&
          inside(&spot->at, s->pointer)) {
        char url[64];

        snprintf(url, sizeof url, "https://osu.ppy.sh/teams/%lld",
                 (long long)net->team_id);
        ask_to_leave(s, url, time);
        return;
      }
    }

    s->sounds |= SELECT_SOUND_CLICK;

    if (s->nasks < ASKS && row_play(s, row)) {
      s->asks[s->nasks++] = (select_request){
        .ask = SELECT_SCORE,
        .map = s->current >= 0 ? (uint32_t)s->current : 0,
        .play = s->online ? 0 : s->rows[row],
        .score = s->online ? row_play(s, row) : nullptr,
      };
    }

    return;
  }

  // lazer's ClickablePlaceholder: who is not signed in is shown how to,
  // and scores that did not come are asked for again.
  if (on == HIT_WHY) {
    s->sounds |= SELECT_SOUND_CLICK;

    if (s->why == WHY_SIGN_IN) {
      request(s, SELECT_LOGIN, 0);
    }
    else if (s->why == WHY_FAILED) {
      read_rows(s, time);
    }

    return;
  }

  if (on >= HIT_TAG && on < HIT_MENU && s->current >= 0) {
    const library_map *m = &s->l->maps[s->current];
    bool user = on >= HIT_USER_TAG;
    char tag[256], search[300];

    if (nth_tag(user ? m->user_tags : m->tags, user ? '\n' : ' ',
                on - (user ? HIT_USER_TAG : HIT_TAG), tag, sizeof tag)) {
      // lazer looks for one the players gave as such.
      snprintf(search, sizeof search, user ? "tag=\"%s\"!" : "%s", tag);
      s->sounds |= SELECT_SOUND_CLICK;
      add_to_search(s, search, time);
    }

    return;
  }

  switch (on) {
    case HIT_BACK:
      s->sounds |= SELECT_SOUND_CLICK;

      // lazer's footer hides what it shows before it goes back.
      if (mod_select_shown(s->overlay)) {
        mod_select_show(s->overlay, false, time);
      }
      else {
        go_back(s, time);
      }

      break;

    case HIT_MODS:
      s->sounds |= SELECT_SOUND_CLICK;
      show_mods(s, !mod_select_shown(s->overlay), time);
      break;

    case HIT_OPTIONS:
      s->sounds |= SELECT_SOUND_CLICK;
      open_options(s, !s->options, time);
      break;

    case HIT_RANDOM:
      s->sounds |= SELECT_SOUND_CLICK;

      if (s->shift) {
        rewind_random(s, time);
      }
      else {
        random_set(s, time);
      }

      break;

    case HIT_DETAILS:
    case HIT_RANKING:
      if (s->ranking != (on == HIT_RANKING)) {
        s->ranking = on == HIT_RANKING;
        tween_to(&s->strip, time, s->ranking ? 1 : 0, 0, 300, EASE_OUT_QUINT);
        show_tab(s, time);
        storage_set(s->store, "game.ini", "BeatmapDetailTab",
                    s->ranking ? SCOPES[s->scope] : "Details");
        s->sounds |= SELECT_SOUND_TAB;

        // lazer makes its wedge anew, which asks at once.
        if (s->ranking) {
          s->fetched = false;
          read_rows(s, time);
        }
      }

      break;

    case HIT_MAPPER:
    case HIT_CREATOR:
      s->sounds |= SELECT_SOUND_CLICK;

      if (s->current >= 0 && s->l->maps[s->current].author_id > 0) {
        char url[64];

        snprintf(url, sizeof url, "https://osu.ppy.sh/users/%lld",
                 (long long)s->l->maps[s->current].author_id);
        online_open(url);
      }

      break;

    case HIT_SOURCE:
      if (s->current >= 0) {
        s->sounds |= SELECT_SOUND_CLICK;
        add_to_search(s, s->l->maps[s->current].source, time);
      }

      break;

    case HIT_MORE_TAGS:
    case HIT_MORE_USER_TAGS:
      s->sounds |= SELECT_SOUND_CLICK;
      tween_to(&s->flashes[on], time, 0, 0, 300, EASE_OUT_QUINT);
      break;

    case HIT_SCOPE:
    case HIT_ORDER:
    case HIT_SORT:
    case HIT_GROUP:
    case HIT_COLLECTION:
      open_drop(s, (drop)(on - HIT_SCOPE), time);
      break;

    case HIT_MOD_FILTER:
      s->mod_filter = !s->mod_filter;
      storage_set(s->store, "game.ini", "BeatmapDetailModsFilter",
                  s->mod_filter ? "True" : "False");
      s->sounds |=
        s->mod_filter ? SELECT_SOUND_CHECK_ON : SELECT_SOUND_CHECK_OFF;
      read_rows(s, time);
      break;

    case HIT_TITLE:
    case HIT_ARTIST:
      if (s->current >= 0) {
        const library_map *m = &s->l->maps[s->current];

        s->sounds |= SELECT_SOUND_CLICK;
        add_to_search(s, on == HIT_TITLE ? m->title : m->artist, time);
      }

      break;

    case HIT_CONVERTS:
      s->converts = !s->converts;
      storage_set(s->store, "game.ini", "ShowConvertedBeatmaps",
                  s->converts ? "True" : "False");
      s->sounds |= s->converts ? SELECT_SOUND_CHECK_ON : SELECT_SOUND_CHECK_OFF;
      break;

    default: {
      int32_t i = list_item(s, on);

      if (i >= 0) {
        activate(s, (uint32_t)i, time);
      }

      break;
    }
  }
}

static void click(song_select *s, int32_t on, double time);

// the input while lazer's mod select is shown: the buttons the footer keeps
// over it take theirs, the rest is its own.
static void overlay_event(song_select *s, const cirface_event *e, double time) {
  mod_select_place at = {.unit = s->view.u, .top = s->view.top};

  if (e->kind == CIRFACE_EVENT_POINTER) {
    s->pointer = (aoku_vec2){e->x, e->y};
  }

  int32_t over = pointed_at(s);
  bool left = e->button == 0;

  switch (e->kind) {
    case CIRFACE_EVENT_POINTER:
      hover_to(s, over, time);
      mod_select_event(s->overlay, e, &at, time);
      break;

    case CIRFACE_EVENT_BUTTON_DOWN:
      if (over == HIT_NONE) {
        mod_select_event(s->overlay, e, &at, time);
      }
      else if (left) {
        s->pressed = over;

        if (over == HIT_BACK) {
          s->squeezing = over;
          tween_to(&s->squeeze, time, 0.9f, 0, 2000, EASE_OUT_QUINT);
        }
      }
      else if (e->button == 1 && over == HIT_MODS) {
        mod_select_clear(s->overlay, time);
      }

      break;

    case CIRFACE_EVENT_BUTTON_UP:
      if (left && s->pressed != HIT_NONE) {
        int32_t pressed = s->pressed;

        s->pressed = HIT_NONE;

        if (pressed == s->squeezing) {
          tween_to(&s->squeeze, time, 1, 0, 1000, EASE_OUT_ELASTIC);
        }

        if (pressed == over) {
          click(s, pressed, time);
        }
      }
      else {
        mod_select_event(s->overlay, e, &at, time);
      }

      break;

    default:
      mod_select_event(s->overlay, e, &at, time);
      break;
  }

  take_mods(s, time);
}

// what is on the menu of a dropdown open, which takes the wheel and drags.
static bool in_menu(int32_t id) {
  return id == HIT_MENU || (id >= HIT_ITEM && id < HIT_LEFT) ||
         (id >= HIT_HOLD && id < HIT_SCORE);
}

// the scroll a press holds: where it is and heads for, how far it goes and
// how it moves.
typedef struct {
  float *at, *to, most;
  scroll_motion *motion;
} scroll_held;

static scroll_held held_scroll(song_select *s) {
  switch (s->grabbed) {
    case GRAB_LIST:
      return (scroll_held){&s->scroll, &s->scroll_to,
                           fmaxf(s->extent - LIST_HEIGHT, 0), &s->motion};

    case GRAB_MENU:
      return (scroll_held){&s->menu_scroll, &s->menu_scroll_to, s->menu_extent,
                           &s->menu_motion};

    case GRAB_SUB:
      return (scroll_held){&s->sub_scroll, &s->sub_scroll_to, s->sub_extent,
                           &s->sub_motion};

    case GRAB_BOARD:
      return (scroll_held){&s->board_scroll, &s->board_scroll_to,
                           s->board_extent, &s->board_motion};

    default:
      return (scroll_held){};
  }
}

static void grab_scroll(song_select *s, grab which, double time) {
  s->grabbed = which;
  s->scrolled = false;
  s->drag_from = s->pointer.y;

  scroll_held h = held_scroll(s);

  s->drag_scroll = *h.at;
  scroll_grab(h.motion, *h.at, h.to, s->pointer.y / s->view.u, time);
}

void select_event(song_select *s, const cirface_event *e, double time) {
  if (e->kind == CIRFACE_EVENT_KEY_DOWN || e->kind == CIRFACE_EVENT_KEY_UP) {
    bool own =
      e->key == CIRFACE_KEY_LEFT_SHIFT || e->key == CIRFACE_KEY_RIGHT_SHIFT;

    s->shift = own ? e->kind == CIRFACE_EVENT_KEY_DOWN
                   : (e->mods & CIRFACE_MOD_SHIFT) != 0;
  }

  // any button let go brings everything back, whatever is over the screen.
  if (e->kind == CIRFACE_EVENT_BUTTON_UP) {
    restore(s, time);
  }

  if (s->leaving) {
    return;
  }

  dialog_place at = {.unit = s->view.u, .top = s->view.top};

  // what is over the screen takes the input first.
  if (dialog_shown(s->dialog)) {
    dialog_event(s->dialog, e, &at, time);
    return;
  }

  if (collections_shown(s->manage)) {
    collections_event(s->manage, e, &at, time);
    return;
  }

  if (mod_select_shown(s->overlay)) {
    overlay_event(s, e, time);
    return;
  }

  switch (e->kind) {
    case CIRFACE_EVENT_POINTER: {
      s->pointer = (aoku_vec2){e->x, e->y};

      // lazer's LeftSideInteractionContainer: the list goes back to what is
      // selected each time the pointer comes on the left side.
      const hit *left = hit_of(s, HIT_LEFT);
      bool on_left = left && inside(left, s->pointer);

      if (on_left && !s->on_left && !s->leaving) {
        scroll_to_key(s, false);
      }

      s->on_left = on_left;

      if (s->grabbed != GRAB_NONE) {
        scroll_held h = held_scroll(s);
        float moved = (s->pointer.y - s->drag_from) / s->view.u;

        scroll_follow(h.motion, s->pointer.y / s->view.u, time);
        s->scrolled = s->scrolled || fabsf(moved) > 10;

        if (s->scrolled) {
          *h.at = *h.to =
            scroll_dragged(h.motion, s->drag_scroll - moved, h.most);
        }
      }

      if (s->pressed == HIT_SLIDER) {
        slide(s, time);
      }

      hover_to(s, hit_at(s, s->pointer), time);
      hover_panels(s, time);
      hover_context(s, time);
      break;
    }

    case CIRFACE_EVENT_BUTTON_DOWN: {
      bool on_menu =
        s->context && s->over >= HIT_ENTRY && s->over <= HIT_CONTEXT;
      bool on_options = s->over >= HIT_OPTION && s->over < HIT_CONTEXT;

      // the menu of a panel takes its own presses, any other closes it, as
      // the options do but for their button.
      if (on_menu && !on_options) {
        s->pressed = e->button == 0 ? s->over : HIT_NONE;

        if (e->button == 0 && s->over >= HIT_SUB && s->over < HIT_OPTION) {
          grab_scroll(s, GRAB_SUB, time);
        }

        break;
      }

      close_context(s, time);

      if (s->options && !on_options && s->over != HIT_POPOVER &&
          s->over != HIT_OPTIONS) {
        open_options(s, false, time);
      }

      // lazer's song select is pressed itself where nothing it shows takes
      // the pointer, and its footer is not. the right button scrolls the
      // list there instead.
      bool screen =
        (s->over == HIT_NONE || s->over == HIT_LEFT || s->over == HIT_LIST) &&
        s->pointer.y < py(&s->view, SCREEN_HEIGHT - FOOTER);

      if (screen && e->button != 1 && !s->revealed && !isfinite(s->reveal_at)) {
        s->reveal_at = time + REVEAL;
      }

      if (e->button != 0) {
        int32_t i = list_item(s, s->over);

        if (e->button == 1 && i >= 0) {
          open_context(s, i, -1, time);
        }

        if (e->button == 1 && s->over >= HIT_SCORE && s->over < HIT_PANEL &&
            (uint32_t)(s->over - HIT_SCORE) < scores_shown(s)) {
          open_context(s, -1, s->over - HIT_SCORE, time);
        }

        // the button of the mods lets go of them all when right clicked.
        if (e->button == 1 && s->over == HIT_MODS) {
          mod_select_clear(s->overlay, time);
          take_mods(s, time);
        }

        break;
      }

      s->pressed = s->over;

      if (s->over == HIT_BACK || s->over == HIT_MOD_FILTER ||
          s->over == HIT_CONVERTS) {
        s->squeezing = s->over;
        tween_to(&s->squeeze, time, 0.9f, 0, 2000, EASE_OUT_QUINT);
      }
      // lazer's OsuAnimatedButton shrinks further.
      else if (s->over == HIT_WHY) {
        s->squeezing = s->over;
        tween_to(&s->squeeze, time, 0.75f, 0, 2000, EASE_OUT_QUINT);
      }

      if (s->over == HIT_SLIDER) {
        const hit *h = hit_of(s, HIT_SLIDER);
        float u = s->view.u;
        float room = (float)(h->r.x1 - h->r.x0) - NUB * u;
        float lo = (float)h->r.x0 + room * tween_at(&s->lower, time);
        float hi = (float)h->r.x0 + room * tween_at(&s->upper, time);

        // lazer splits the slider halfway between its nubs, and a nub
        // pressed goes as far as the pointer does.
        s->slider = s->pointer.x > (lo + hi) / 2 ? 1 : 0;

        float nub = s->slider ? hi : lo;

        s->slide_relative = s->pointer.x >= nub && s->pointer.x < nub + NUB * u;
        s->slide_value = s->slider ? s->stars_max / 10.1f : s->stars_min / 10;
        along_slider(s, &s->slide_from);

        if (!s->slide_relative) {
          slide(s, time);
        }
      }

      bool on_board =
        (s->over >= HIT_SCORE && s->over < HIT_PANEL) ||
        (s->over == HIT_BLOCK && inside(&s->board_area, s->pointer));

      if (s->open != DROP_NONE && in_menu(s->over)) {
        grab_scroll(s, GRAB_MENU, time);
      }
      else if (on_board) {
        grab_scroll(s, GRAB_BOARD, time);
      }
      // lazer's carousel scrolls from anywhere on the screen.
      else if (screen || list_item(s, s->over) >= 0) {
        grab_scroll(s, GRAB_LIST, time);
      }

      break;
    }

    case CIRFACE_EVENT_BUTTON_UP: {
      // the random button rewinds when the right button lets go over it.
      if (e->button == 1 && s->over == HIT_RANDOM && !s->leaving) {
        rewind_random(s, time);
      }

      if (e->button != 0) {
        break;
      }

      int32_t pressed = s->pressed;
      bool scrolled = s->scrolled;
      scroll_held h = held_scroll(s);

      s->pressed = HIT_NONE;
      s->grabbed = GRAB_NONE;
      s->scrolled = false;

      if (pressed == HIT_SLIDER) {
        keep_number(s, "DisplayStarsMinimum", s->stars_min);
        keep_number(s, "DisplayStarsMaximum", s->stars_max);
      }

      if (pressed == s->squeezing) {
        tween_to(&s->squeeze, time, 1, 0, 1000, EASE_OUT_ELASTIC);
      }

      if (scrolled) {
        scroll_fling(h.motion, *h.at, h.to, h.most, time);
        break;
      }

      if (pressed == s->over && pressed != HIT_NONE) {
        click(s, pressed, time);
      }
      else if (s->open != DROP_NONE && s->over != HIT_MENU) {
        open_drop(s, DROP_NONE, time);
      }

      break;
    }

    case CIRFACE_EVENT_SCROLL: {
      float lines = scroll_lines(s->c, e->dy);

      if (s->context && s->over >= HIT_SUB && s->over < HIT_OPTION) {
        scroll_wheel(&s->sub_motion, &s->sub_scroll_to, s->sub_extent, lines,
                     e->precise);
        break;
      }

      if (s->open != DROP_NONE && in_menu(s->over)) {
        scroll_wheel(&s->menu_motion, &s->menu_scroll_to, s->menu_extent, lines,
                     e->precise);
        break;
      }

      // the scores scroll under it.
      if (s->ranking && tween_at(&s->board, time) > 0 &&
          inside(&s->board_area, s->pointer)) {
        scroll_wheel(&s->board_motion, &s->board_scroll_to, s->board_extent,
                     lines, e->precise);
        break;
      }

      // lazer's left side keeps the wheel whatever is over it, unless keys
      // are held with it. it scrolls the list elsewhere.
      const hit *left = hit_of(s, HIT_LEFT);
      bool plain = !(e->mods & (CIRFACE_MOD_CONTROL | CIRFACE_MOD_ALT |
                                CIRFACE_MOD_SHIFT | CIRFACE_MOD_SUPER));

      if (left && inside(left, s->pointer) && plain) {
        break;
      }

      float most = fmaxf(s->extent - LIST_HEIGHT, 0);

      scroll_wheel(&s->motion, &s->scroll_to, most, lines, e->precise);
      break;
    }

    case CIRFACE_EVENT_KEY_DOWN: {
      bool shift = e->mods & CIRFACE_MOD_SHIFT;

      // lazer's mod speed keys.
      if (e->mods & CIRFACE_MOD_CONTROL &&
          (e->key == CIRFACE_KEY_UP || e->key == CIRFACE_KEY_DOWN)) {
        mod_select_speed(s->overlay, e->key == CIRFACE_KEY_UP ? 1 : -1, time);
        take_mods(s, time);
        return;
      }

      if (e->mods & (CIRFACE_MOD_CONTROL | CIRFACE_MOD_SUPER)) {
        // lazer's autoplay, started with ctrl.
        if ((e->key == CIRFACE_KEY_ENTER || e->key == CIRFACE_KEY_PAD_ENTER) &&
            (e->mods & CIRFACE_MOD_CONTROL) && s->selected >= 0) {
          s->sounds |= SELECT_SOUND_CONFIRM;
          request_start(s, (uint32_t)s->selected, true);
        }

        break;
      }

      // the options take their numbers.
      if (s->options && e->text[0] >= '1' && e->text[0] <= '9' && !e->repeat) {
        press_option(s, e->text[0] - '1', time);
        return;
      }

      switch (e->key) {
        // the keys of the footer click its buttons, which flash.
        case CIRFACE_KEY_F1:
          if (!e->repeat) {
            flash_button(s, HIT_MODS, time);
            show_mods(s, true, time);
          }

          return;

        case CIRFACE_KEY_F3:
          if (!e->repeat && s->selected >= 0) {
            flash_button(s, HIT_OPTIONS, time);
            open_options(s, !s->options, time);
          }

          return;

        case CIRFACE_KEY_ESCAPE:
          if (s->context) {
            close_context(s, time);
          }
          else if (s->options) {
            open_options(s, false, time);
          }
          else if (s->open != DROP_NONE) {
            open_drop(s, DROP_NONE, time);
          }
          else if (s->query[0]) {
            s->query[0] = 0;
            refilter(s, time);
          }
          else {
            flash_button(s, HIT_BACK, time);
            go_back(s, time);
          }

          return;

        case CIRFACE_KEY_UP:
          move_key(s, -1, time);
          return;

        case CIRFACE_KEY_DOWN:
          move_key(s, 1, time);
          return;

        case CIRFACE_KEY_LEFT:
        case CIRFACE_KEY_RIGHT: {
          int32_t way = e->key == CIRFACE_KEY_LEFT ? -1 : 1;

          if (shift) {
            traverse(s, way, true, time);
          }
          else {
            next_set(s, way, time);
          }

          return;
        }

        case CIRFACE_KEY_PAGE_UP:
        case CIRFACE_KEY_PAGE_DOWN:
          page_key(s, e->key == CIRFACE_KEY_PAGE_UP ? -1 : 1, time);
          return;

        case CIRFACE_KEY_HOME:
        case CIRFACE_KEY_END:
          edge_key(s, e->key == CIRFACE_KEY_HOME ? -1 : 1, time);
          return;

        case CIRFACE_KEY_ENTER:
        case CIRFACE_KEY_PAD_ENTER:
          if (shift) {
            toggle_group(s, time);
          }
          else {
            activate_key(s, time);
          }

          return;

        case CIRFACE_KEY_F2:
          if (e->repeat) {
            return;
          }

          if (shift) {
            rewind_random(s, time);
          }
          else {
            flash_button(s, HIT_RANDOM, time);
            random_set(s, time);
          }

          return;

        case CIRFACE_KEY_BACKSPACE:
          erase(s, time);
          return;

        default:
          break;
      }

      if (e->text[0] && (uint8_t)e->text[0] >= 0x20 && e->text[0] != 0x7f) {
        // space selects when there is nothing to type it into.
        if (e->text[0] == ' ' && !s->query[0]) {
          activate_key(s, time);
          return;
        }

        type(s, e->text, time);
      }

      break;
    }

    default:
      break;
  }
}

void select_logo(song_select *s) {
  if (s->selected >= 0 && !s->leaving) {
    s->sounds |= SELECT_SOUND_CONFIRM;
    request(s, SELECT_START, (uint32_t)s->selected);
  }
}

// lazer's mod select is told of the beatmap heard and of its stars with
// the mods, and the footer follows whether it is shown.
static void follow_overlay(song_select *s, const frame *f, double time) {
  take_mods(s, time);

  if (s->overlay_map != s->current) {
    s->overlay_map = s->current;
    s->overlay_stars = INFINITY;

    if (s->current >= 0) {
      const library_map *m = &s->l->maps[s->current];

      mod_select_beatmap(s->overlay,
                         &(mod_select_map){.stars = m->stars,
                                           .bpm = m->bpm,
                                           .cs = m->circle_size,
                                           .ar = m->approach_rate,
                                           .od = m->overall,
                                           .hp = m->drain},
                         time);
    }
    else {
      mod_select_beatmap(s->overlay, nullptr, time);
    }
  }

  if (s->current >= 0) {
    double stars = stars_of(s->rated, (uint32_t)s->current);

    // NAN while they are worked out, which is no stars it was told of.
    if (isnan(stars) ? !isnan(s->overlay_stars) : stars != s->overlay_stars) {
      s->overlay_stars = stars;
      mod_select_stars(s->overlay, stars, time);
    }
  }

  bool shown = mod_select_shown(s->overlay);

  if (shown != s->overlaid) {
    s->overlaid = shown;
    s->overlaid_at = time;
    aquamarine |= !shown;
    // lazer's DisappearToBottom and AppearFromBottom.
    tween_to(&s->others, time, shown ? 1 : 0, 0, 240,
             shown ? EASE_IN_OUT_CUBIC : EASE_OUT_CUBIC);
    tween_to(&s->logo, time, shown ? 0 : 1, 0, 200, EASE_OUT_QUINT);
  }

  follow_mods_button(s, f, time);
}

// what was drawn of lazer's mainContent since `quads`, and pointed at since
// `hits`: `k` times as large about its middle and faded to `alpha`. once
// nearly gone it is pointed at no more, as lazer's drawables stop being
// present.
static void content_since(song_select *s, const frame *f, uint32_t quads,
                          uint32_t hits, float k, float alpha) {
  aoku_vec2 middle = {px(f, f->sw / 2), py(f, SCREEN_HEIGHT / 2)};

  if (k != 1) {
    canvas_scale_since(s->c, quads, middle, k);

    for (uint32_t i = hits; i < s->nhits; i++) {
      civue_rect *r = &s->hits[i].r;

      r->x0 = middle.x + (r->x0 - middle.x) * k;
      r->y0 = middle.y + (r->y0 - middle.y) * k;
      r->x1 = middle.x + (r->x1 - middle.x) * k;
      r->y1 = middle.y + (r->y1 - middle.y) * k;
    }
  }

  if (alpha < 1) {
    canvas_fade_since(s->c, quads, alpha);
  }

  if (alpha <= 0.0001f) {
    s->nhits = hits;
  }
}

/* ========================================================================== */
/* tooltips.                                                                  */
/* ========================================================================== */

static bool same_tip(tip a, tip b) {
  return a.kind == b.kind && a.arg == b.arg;
}

// which of lazer's tooltips shows it: a score, a mod, the mods that do not
// fit and the difficulty their own, a date DateTooltip, the rest
// OsuTooltip, as TIP_NONE.
static tip_kind tip_look(tip t) {
  switch (t.kind) {
    case TIP_SCORE:
    case TIP_DATE:
    case TIP_MOD:
    case TIP_MODS:
    case TIP_ATTRIBUTE:
      return t.kind;

    case TIP_MOD_ON:
      return TIP_MOD;

    default:
      return TIP_NONE;
  }
}

static tip tip_under(const song_select *s) {
  if (s->leaving || s->grabbed != GRAB_NONE || s->revealed ||
      dialog_shown(s->dialog) || collections_shown(s->manage) ||
      mod_select_shown(s->overlay)) {
    return (tip){};
  }

  for (uint32_t i = s->ntips; i-- > 0;) {
    const tip_spot *t = &s->tips[i];

    if (t->at.id == s->over && inside(&t->at, s->pointer)) {
      return t->what;
    }
  }

  return (tip){};
}

// what was shown faded while the screen was away.
static void forget_tip(song_select *s) {
  s->tip_on = false;
  s->tip_over = (tip){};
  s->nseen = 0;
  tween_set(&s->tip_alpha, 0);
}

static const library_play *tip_play(const song_select *s, tip t) {
  uint32_t row = t.kind == TIP_MOD ? t.arg / 8 : t.arg;
  bool scored = t.kind >= TIP_PLACE && t.kind <= TIP_MOD;

  return scored ? row_play(s, row) : nullptr;
}

// lazer's ToFormattedDuration of `ms` milliseconds.
static void duration(char *out, size_t size, double ms) {
  int64_t all = (int64_t)floor(fmax(ms, 0) / 1000);
  long long days = all / 86400, hours = all / 3600 % 24;
  long long minutes = all / 60 % 60, seconds = all % 60;

  if (days) {
    snprintf(out, size, "%02lld:%02lld:%02lld:%02lld", days, hours, minutes,
             seconds);
  }
  else if (hours) {
    snprintf(out, size, "%02lld:%02lld:%02lld", hours, minutes, seconds);
  }
  else {
    snprintf(out, size, "%02lld:%02lld", minutes, seconds);
  }
}

// lazer's CalculateDrainLength: from the first object to the end of the
// last, its breaks left out.
static double drain_length(const aoku_beatmap *b) {
  if (!b || !b->nobjects) {
    return 0;
  }

  double first = b->objects[0].time, last = 0, breaks = 0;

  for (uint32_t i = 0; i < b->nobjects; i++) {
    first = fmin(first, b->objects[i].time);
    last = fmax(last, b->objects[i].end_time);
  }

  for (uint32_t i = 0; i < b->nbreaks; i++) {
    breaks += b->breaks[i].end - b->breaks[i].start;
  }

  return fmax(last - first - breaks, 0);
}

// .NET's format of `v` with up to `most` digits after the point, those
// that are zeros at its end left out.
static void up_to(char *out, size_t size, double v, int most) {
  snprintf(out, size, "%.*f", most, v);

  char *dot = strchr(out, '.');

  if (dot) {
    char *end = out + strlen(out);

    while (end > dot + 1 && end[-1] == '0') {
      *--end = 0;
    }

    if (end == dot + 1) {
      *dot = 0;
    }
  }
}

// what an OsuTooltip writes, empty for none.
static void tip_text(const song_select *s, tip t, char *out, size_t size) {
  const library_play *p = tip_play(s, t);
  const char *name = p ? country_name(p->country) : nullptr;
  char text[64];

  *out = 0;

  switch (t.kind) {
    case TIP_LENGTH:
      duration(text, sizeof text,
               round(drain_length(s->map) / aoku_mods_rate(&s->mods)));
      snprintf(out, size, "Length (Drain length: %s)", text);
      break;

    case TIP_BPM:
      snprintf(out, size, "BPM");
      break;

    case TIP_MAPPER:
      snprintf(out, size, "View profile");
      break;

    case TIP_PLACE:
      thousands(text, sizeof text, row_place(s, t.arg), ",");
      snprintf(out, size, "#%s", text);
      break;

    case TIP_TEAM: {
      const net_score *net = row_net(s, t.arg);

      snprintf(out, size, "%s", net ? net->team_name : "");
      break;
    }

    case TIP_FLAG:
      snprintf(out, size, "%s", name ? name : "");
      break;

    case TIP_UNRANKED:
      snprintf(out, size,
               "Performance points will not be granted due to active mods.");
      break;

    case TIP_FULL: {
      const library_map *m =
        s->current >= 0 ? &s->l->maps[s->current] : nullptr;
      const char *full = "";

      if (t.arg >= 1024) {
        const library_play *row = row_play(s, t.arg - 1024);

        full = row ? (row->user[0] ? row->user : "Guest") : "";
      }
      else if (t.arg >= 1 && t.arg <= DROP_COUNT) {
        drop which = (drop)(t.arg - 1);

        full = drop_text(s, which, (uint32_t)drop_value(s, which));
      }
      else if (m && t.arg == 0) {
        full = m->difficulty;
      }
      else if (m && t.arg == 64) {
        full = m->mapper;
      }
      else if (m && t.arg == 65) {
        full = m->source;
      }

      snprintf(out, size, "%s", full ? full : "");
      break;
    }

    // DifficultyBoundSliderBar's: the stars to 0.##, none past the top.
    case TIP_STARS:
      if (t.arg && s->stars_max > 10) {
        snprintf(out, size, "no limit");
      }
      else {
        up_to(text, sizeof text, t.arg ? s->stars_max : s->stars_min, 2);
        snprintf(out, size, "%s stars", text);
      }

      break;

    case TIP_HOLD:
      snprintf(out, size, "%s selected beatmap",
               t.arg < s->l->ncollections && holds_current(s, t.arg) ? "Remove"
                                                                     : "Add");
      break;

    default:
      break;
  }
}

static const char *const MONTHS[] = {
  "January", "February", "March",     "April",   "May",      "June",
  "July",    "August",   "September", "October", "November", "December",
};

// the date of a score, `d MMMM yyyy` then its time in 24 hours or in 12,
// in the time of the system.
static void score_date(char *out, size_t size, int64_t when, bool clock24) {
  time_t at = (time_t)when;
  struct tm t;

  localtime_r(&at, &t);

  if (clock24) {
    snprintf(out, size, "%d %s %d %02d:%02d", t.tm_mday, MONTHS[t.tm_mon],
             t.tm_year + 1900, t.tm_hour, t.tm_min);
  }
  else {
    snprintf(out, size, "%d %s %d %d:%02d %s", t.tm_mday, MONTHS[t.tm_mon],
             t.tm_year + 1900, t.tm_hour % 12 ? t.tm_hour % 12 : 12, t.tm_min,
             t.tm_hour < 12 ? "AM" : "PM");
  }
}

// lazer's DateTooltip: `d MMMM yyyy ` and `HH:mm:ss "UTC"z`.
static void tooltip_date(char *day, char *hour, size_t size, int64_t when) {
  time_t at = (time_t)when;
  struct tm t;

  localtime_r(&at, &t);
  snprintf(day, size, "%d %s %d ", t.tm_mday, MONTHS[t.tm_mon],
           t.tm_year + 1900);
  snprintf(hour, size, "%02d:%02d:%02d UTC%+ld", t.tm_hour, t.tm_min, t.tm_sec,
           t.tm_gmtoff / 3600);
}

// the mods of a play, from their json or their acronyms.
static void play_mods(const library_play *p, aoku_mods *out) {
  aoku_mods_init(out);

  if (p->mods_json &&
      aoku_mods_parse(out, p->mods_json, strlen(p->mods_json))) {
    return;
  }

  aoku_mods_init(out);

  for (uint32_t i = 0; i < p->nmods; i++) {
    aoku_mod mod = aoku_mod_of(p->mods[i], strnlen(p->mods[i], 4));

    if (mod != AOKU_MOD_COUNT) {
      aoku_mod_toggle(out, mod, true);
    }
  }
}

// a value as .NET writes it, as short as reads back the same, as a float
// when `single`.
static void shortest(char *out, size_t size, double v, bool single) {
  for (int digits = 1; digits <= 17; digits++) {
    snprintf(out, size, "%.*g", digits, single ? (double)(float)v : v);

    double back = strtod(out, nullptr);

    if (single ? (float)back == (float)v : back == v) {
      return;
    }
  }
}

// one line of what a ModTooltip says of the settings of a mod.
typedef struct {
  char label[48], value[48];
} mod_line;

static void put_line(mod_line *lines, uint32_t *n, const char *label,
                     const char *value) {
  if (*n < AOKU_MOD_SETTINGS) {
    snprintf(lines[*n].label, sizeof lines[*n].label, "%s", label);
    snprintf(lines[*n].value, sizeof lines[*n].value, "%s", value);
    (*n)++;
  }
}

static bool set_otherwise(const aoku_setting *st, double v) {
  return isnan(st->fallback) ? !isnan(v) : fabs(v - st->fallback) > 1e-9;
}

// lazer's SettingDescription of `mod`: the settings not at their default,
// as each mod writes them. returns how many.
static uint32_t mod_lines(aoku_mod mod, const aoku_mods *with,
                          mod_line lines[AOKU_MOD_SETTINGS]) {
  const aoku_mod_info *info = &aoku_mod_infos[mod];
  const double *v = with->values[mod];
  uint32_t n = 0;
  char text[48];

  for (uint8_t i = 0; i < info->nsettings; i++) {
    const aoku_setting *st = &info->settings[i];
    double at = v[i];

    if (!set_otherwise(st, at)) {
      continue;
    }

    switch (mod) {
      // ModRateAdjust, and the pitch of ModHalfTime and ModDoubleTime.
      case AOKU_MOD_HT:
      case AOKU_MOD_DC:
      case AOKU_MOD_DT:
      case AOKU_MOD_NC:
        if (i == 0) {
          snprintf(text, sizeof text, "%.2fx", at);
          put_line(lines, &n, "Speed change", text);
        }
        else {
          put_line(lines, &n, "Adjust pitch", at ? "On" : "Off");
        }

        continue;

      // Humanizer's "lives".ToQuantity.
      case AOKU_MOD_EZ:
        snprintf(text, sizeof text, "%.0f %s", at, at == 1 ? "life" : "lives");
        put_line(lines, &n, "Extra lives", text);
        continue;

      case AOKU_MOD_AC:
        if (i == AOKU_AC_MINIMUM) {
          snprintf(text, sizeof text, "%.1f%%", at * 100);
          put_line(lines, &n, "Minimum accuracy", text);
        }
        else if (i == AOKU_AC_MODE) {
          static const char *const MODES[] = {"MaximumAchievable", "Standard"};

          put_line(lines, &n, "Accuracy mode", MODES[(uint32_t)at & 1]);
        }
        else {
          put_line(lines, &n, "Restart on fail", "On");
        }

        continue;

      case AOKU_MOD_BR:
        if (i == AOKU_BR_SPEED) {
          snprintf(text, sizeof text, "%.2f rpm", at);
          put_line(lines, &n, "Roll speed", text);
          continue;
        }

        break;

      case AOKU_MOD_WU:
      case AOKU_MOD_WD:
        if (i == AOKU_WU_PITCH) {
          put_line(lines, &n, "Adjust pitch", at ? "On" : "Off");
        }
        else if (i == AOKU_WU_INITIAL ||
                 !set_otherwise(&info->settings[AOKU_WU_INITIAL],
                                v[AOKU_WU_INITIAL])) {
          snprintf(text, sizeof text, "%.2fx to %.2fx", v[AOKU_WU_INITIAL],
                   v[AOKU_WU_FINAL]);
          put_line(lines, &n, "Speed change", text);
        }

        continue;

      // its own order and names, the limits left out.
      case AOKU_MOD_DA:
        continue;

      case AOKU_MOD_NS:
      case AOKU_MOD_MU:
        if (st->type == AOKU_VALUE_INT && at == 0) {
          put_line(lines, &n, st->label,
                   mod == AOKU_MOD_NS ? "always hidden" : "always muted");
          continue;
        }

        break;

      default:
        break;
    }

    // Mod's own: on or off, the name of what is chosen, or the value.
    if (st->kind == AOKU_SETTING_TOGGLE) {
      snprintf(text, sizeof text, "%s", at ? "On" : "Off");
    }
    else if (st->kind == AOKU_SETTING_CHOICE) {
      snprintf(text, sizeof text, "%s", st->choices[(uint32_t)at]);
    }
    else if (st->type == AOKU_VALUE_INT || st->kind == AOKU_SETTING_NUMBER) {
      snprintf(text, sizeof text, "%.0f", at);
    }
    else {
      shortest(text, sizeof text, at, st->type == AOKU_VALUE_FLOAT);
    }

    put_line(lines, &n, st->label, text);
  }

  // OsuModDifficultyAdjust: its size, then those of every ruleset, then
  // how soon they come, to a tenth.
  if (mod == AOKU_MOD_DA) {
    static const struct {
      uint8_t setting;
      const char *label;
    } SAID[] = {
      {AOKU_DA_CS, "Circle size"},
      {AOKU_DA_HP, "HP drain"},
      {AOKU_DA_OD, "Accuracy"},
      {AOKU_DA_AR, "Approach rate"},
    };

    for (uint32_t i = 0; i < countof(SAID); i++) {
      if (!isnan(v[SAID[i].setting])) {
        snprintf(text, sizeof text, "%.1f", v[SAID[i].setting]);
        put_line(lines, &n, SAID[i].label, text);
      }
    }
  }

  return n;
}

// lazer's GetHitResultsForDisplay of osu!: the basic ones always, the
// others when there were any to get. their names and OsuColour's.
static const struct {
  const char *name;
  library_hit hit;
  uint32_t color;
} TIP_RESULTS[] = {
  {"GREAT", LIBRARY_HIT_GREAT, 0x66ccff},
  {"OK", LIBRARY_HIT_OK, 0x88b300},
  {"MEH", LIBRARY_HIT_MEH, 0xffcc22},
  {"MISS", LIBRARY_HIT_MISS, 0xed1121},
  {"SLIDER TICK", LIBRARY_HIT_LARGE_TICK_HIT, 0x66ccff},
  {"SLIDER END", LIBRARY_HIT_SMALL_TICK_HIT, 0x66ccff},
  {"SLIDER END", LIBRARY_HIT_SLIDER_TAIL_HIT, 0x66ccff},
  {"SPINNER BONUS", LIBRARY_HIT_LARGE_BONUS, 0x99eeff},
  {"SPINNER SPIN", LIBRARY_HIT_SMALL_BONUS, 0x99eeff},
};

static void *rate_play(void *ctx) {
  pp_job *j = ctx;
  aoku_beatmap b = {};
  aoku_difficulty_attributes a;
  aoku_performance out;

  j->pp = NAN;

  if (aoku_beatmap_load(&b, j->path) == AOKU_OK) {
    if (aoku_difficulty(&b, &j->mods, &a)) {
      aoku_performance_of(&b, &j->mods, &a, &j->state, &out);
      j->pp = out.total;
    }

    aoku_beatmap_free(&b);
  }

  atomic_store(&j->done, true);
  return nullptr;
}

// the pp of `p`, NAN while they are being worked out or could not be. one
// asked while another is still worked out waits for it.
static double play_pp(song_select *s, const library_play *p) {
  pp_job *j = &s->rating;

  if (isfinite(p->pp)) {
    return p->pp;
  }

  if (j->running && atomic_load(&j->done)) {
    pthread_join(j->thread, nullptr);
    j->running = false;
    j->ready = true;
  }

  if (j->ready && !memcmp(j->id, p->id, sizeof j->id)) {
    return j->pp;
  }

  if (j->running) {
    return NAN;
  }

  const uint32_t *st = p->statistics;

  memcpy(j->id, p->id, sizeof j->id);
  play_mods(p, &j->mods);
  j->state = (aoku_score_state){
    .accuracy = p->accuracy,
    .max_combo = p->max_combo,
    .great = st[LIBRARY_HIT_GREAT],
    .ok = st[LIBRARY_HIT_OK],
    .meh = st[LIBRARY_HIT_MEH],
    .miss = st[LIBRARY_HIT_MISS],
    .slider_tail_hit = st[LIBRARY_HIT_SLIDER_TAIL_HIT],
    .large_tick_miss = st[LIBRARY_HIT_LARGE_TICK_MISS],
    .legacy_total_score = p->legacy_total,
  };
  j->pp = NAN;
  j->ready = true;
  atomic_store(&j->done, false);

  if (storage_file(s->store, s->l->maps[p->map].map, j->path, sizeof j->path) &&
      !pthread_create(&j->thread, nullptr, rate_play, j)) {
    j->running = true;
    j->ready = false;
  }

  return NAN;
}

// a line of the statistics of the tooltip, 12 high, or a gap of 20. lazer
// flows them in rows, so a gap shares the row of the line before it and
// makes it 20 high.
typedef struct {
  const char *label;
  char value[32];
  uint32_t color;
  float alpha;
  bool gap;
} tip_line;

static uint32_t tip_lines(song_select *s, const library_play *p,
                          tip_line *out) {
  const library_map *m = &s->l->maps[p->map];
  uint32_t n = 0;
  aoku_mods mods;

  play_mods(p, &mods);

  for (uint32_t k = 0; k < countof(TIP_RESULTS); k++) {
    if (k < 4 || p->maximum[TIP_RESULTS[k].hit] > 0) {
      tip_line *l = &out[n++];

      *l = (tip_line){.label = TIP_RESULTS[k].name,
                      .color = TIP_RESULTS[k].color,
                      .alpha = 1};
      thousands(l->value, sizeof l->value, p->statistics[TIP_RESULTS[k].hit],
                ",");
    }
  }

  out[n++] = (tip_line){.gap = true};
  out[n] = (tip_line){.label = "Max Combo", .alpha = 1};
  snprintf(out[n++].value, sizeof out->value, "%ux", p->max_combo);
  out[n] = (tip_line){.label = "Accuracy", .alpha = 1};
  snprintf(out[n++].value, sizeof out->value, "%.2f%%",
           floor(p->accuracy * 10000) / 100);

  // lazer's pp go dim on a beatmap that grants none, or with a mod that is
  // not ranked, the classic one of a score of the first game aside.
  aoku_mods counted = mods;

  if (p->legacy) {
    aoku_mod_toggle(&counted, AOKU_MOD_CL, false);
  }

  bool granted =
    (m->status == 1 || m->status == 2) && aoku_mods_ranked(&counted);
  double rated = play_pp(s, p);
  char pp[32];

  thousands(pp, sizeof pp, isfinite(rated) ? (uint64_t)round(rated) : 0, ",");
  out[n] =
    (tip_line){.label = "PP", .alpha = !isfinite(rated) || granted ? 1 : 0.5f};
  snprintf(out[n++].value, sizeof out->value, "%spp", pp);
  out[n++] = (tip_line){.gap = true};

  // lazer's FormatScoreMultiplier: away from 1 to two places.
  aoku_stats base = {m->circle_size, m->approach_rate, m->overall, m->drain};
  double k = round(aoku_mods_multiplier(&mods, base) * 1000000) / 10000;

  k = (k > 100 ? ceil(k) : floor(k)) / 100;
  out[n] = (tip_line){.label = "Score Multiplier", .alpha = 1};
  snprintf(out[n++].value, sizeof out->value, "%.2fx", k);
  return n;
}

static float pill_random(void) {
  return (float)arc4random() / 4294967296.0f;
}

// lazer's Triangles of a DrawableRank: 64 by 32 of them about 0.002 a unit,
// each 100 times a size normal about 0.5 wide, of a shade between its
// colour darkened and lightened by 0.1. they rise a quarter of 50 units a
// second, those under half as large as fast as those of half, and the one
// gone over the top comes again under it. the largest is drawn first.
static void pill_triangles(song_select *s, tip t, uint32_t color, double time) {
  static constexpr float RATIO = 0.866f;

  if (!same_tip(s->pill_of, t)) {
    s->pill_of = t;
    s->pill_moved = time;
    s->npill = (uint32_t)(64 * 32 * 0.002f);

    civue_color dark = darken_by(rgb(color, 1), 0.1f);
    civue_color bright = lighten_by(rgb(color, 1), 0.1f);

    for (uint32_t i = 0; i < s->npill; i++) {
      pill_triangle *p = &s->pill[i];
      float u1 = 1 - pill_random(), u2 = 1 - pill_random();
      float normal = sqrtf(-2 * logf(u1)) * sinf(2 * (float)M_PI * u2);

      p->scale = fmaxf(0.5f + 0.16f * normal, 0.1f);
      p->y = lerp(-100 * p->scale * RATIO / 32, 1, pill_random());
      p->x = pill_random();
      p->color = mix(dark, bright, pill_random());
    }

    for (uint32_t i = 1; i < s->npill; i++) {
      pill_triangle p = s->pill[i];
      uint32_t j = i;

      for (; j > 0 && s->pill[j - 1].scale < p.scale; j--) {
        s->pill[j] = s->pill[j - 1];
      }

      s->pill[j] = p;
    }
  }

  float moved = -(float)fmax(time - s->pill_moved, 0) / 1000 * 0.25f * 50 / 32;

  s->pill_moved = fmax(time, s->pill_moved);

  for (uint32_t i = 0; i < s->npill; i++) {
    pill_triangle *p = &s->pill[i];

    p->y += fmaxf(0.5f, p->scale) * moved;

    if (p->y + 100 * p->scale * RATIO / 32 <= 0) {
      p->x = pill_random();
      p->y = 1;
    }
  }
}

// lazer's DrawableRank `w` by half that from `x`, `y`: its letters on its
// colour and its triangles, 64 by 32 at its own size.
static void rank_pill(song_select *s, const frame *f, int32_t rank, float x,
                      float y, float w, float alpha) {
  static constexpr uint32_t BANDS = 8;
  civue_draw_list *d = &s->c->list;
  float k = w / 64;
  float cx = x + w / 2;
  // the line of its letters starts 6 under its top, their shadow 2 lower.
  float top = y + 6 * k;
  const char *letters = rank_letters(rank);
  uint32_t first = rank == 4 || rank == 6   ? 0xffe7a8
                   : rank == 5 || rank == 7 ? 0xffffff
                                            : 0;
  civue_rect r = box(f, x, y, x + w, y + w / 2);
  float corner = w / 4 * f->u;

  civue_dl_fill(d, r, corner, rgb(rank_color(rank), alpha));
  civue_dl_push_round(d, r, (float[4]){corner, corner, corner, corner});
  civue_dl_push_clip(d, r);

  // they fade as the cube of what they are in does, in it.
  for (uint32_t i = 0; i < s->npill; i++) {
    const pill_triangle *p = &s->pill[i];
    float half = 50 * p->scale * k;
    float tx = x + p->x * 64 * k, ty = y + p->y * 32 * k;

    shape_triangle(
      s->c, box(f, tx - half, ty, tx + half, ty + 100 * p->scale * 0.866f * k),
      fade(p->color, alpha * alpha * alpha * alpha));
  }

  civue_dl_pop_clip(d);
  civue_dl_pop_round(d);
  shadowed(s, f, letters, cx, top, 25 * k, 700, FONT_VENERA,
           rgb(rank_letter_color(rank), alpha), 0.5f, false, -3 * k, 0.3f,
           0.08f);

  for (uint32_t i = 0; first && i < BANDS; i++) {
    float y0 = top + 25 * k * (float)i / BANDS;
    float y1 = top + 25 * k * (float)(i + 1) / BANDS;

    civue_dl_push_clip(&s->c->list, box(f, x, y0, x + w, y1));
    plain(s, f, letters, cx, top, 25 * k, 700, FONT_VENERA,
          rgb(first, alpha * (1 - ((float)i + 0.5f) / BANDS)), 0.5f, false,
          -3 * k);
    civue_dl_pop_clip(&s->c->list);
  }
}

// a panel of the tooltip of a score: rounded by 10 over a shadow.
static void tip_panel(song_select *s, const frame *f, civue_rect r,
                      uint32_t color, float alpha) {
  shape_shadow(s->c, r, 0, 10 * f->u, 4 * f->u, false, rgb(0, 0.25f * alpha));
  civue_dl_fill(&s->c->list, r, 10 * f->u, rgb(color, alpha));
}

// lazer's LeaderboardScoreTooltip, 170 wide from `x`, `y`: the date and
// the statistics of the score over its mods over its total, each 20 into
// the one under it. returns how high it is.
static float score_tip(song_select *s, const frame *f, const library_play *p,
                       float x, float y, float alpha, bool draw) {
  static constexpr float WIDE = 170;
  tip_line lines[16];
  uint32_t n = tip_lines(s, p, lines);
  char when[64], since[64], total[32];
  float when_high, since_high, total_high;

  score_date(when, sizeof when, p->date, s->tip_24h);
  humanized(since, sizeof since, p->date);
  thousands(total, sizeof total, shown_total(s, p), ",");

  float when_lead =
    ink_top(s, f, when, 14, 600, FONT_TORUS, false, 0, &when_high);
  float since_lead =
    ink_top(s, f, since, 14, 400, FONT_TORUS, false, 0, &since_high);
  float total_lead =
    ink_top(s, f, total, 28, 300, FONT_TORUS, true, -1.5f, &total_high);
  float stats_top = y + 8 + when_high + 4 + since_high + 4 + 4;
  float stats_high = 16 - 2;

  for (uint32_t i = 0; i < n; i++) {
    stats_high += lines[i].gap ? 20 - 12 : 12 + 2;
  }

  float y1 = stats_top + stats_high;
  uint32_t mods = p->nmods < 8 ? p->nmods : 8;
  uint8_t order[8], row_of[8];
  float row_wide[8];
  aoku_mods with;
  uint32_t rows = 0;

  ordered_mods(p, order);
  play_mods(p, &with);

  // a FillFlowContainer 138 wide, 2 between them and 4 over each other.
  for (uint32_t i = 0; i < mods; i++) {
    float w = mod_width(p->mods[order[i]], &with, 0.3f);

    if (rows == 0 || row_wide[rows - 1] + 2 + w > WIDE - 32) {
      row_wide[rows++] = w;
    }
    else {
      row_wide[rows - 1] += 2 + w;
    }

    row_of[i] = (uint8_t)(rows - 1);
  }

  float y2 = mods ? y1 - 20 + 26 + (float)(rows - 1) * 20 + 24 + 6 : y1;
  float y3 = y2 - 20 + 30 + total_high + 25;

  if (!draw) {
    return y3 - y;
  }

  // the total, on the colour of the rank coming down it.
  civue_rect r3 = box(f, x, y2 - 20, x + WIDE, y3);
  uint32_t rank = rank_color(p->rank);

  tip_panel(s, f, r3, 0x353535, alpha);
  shape_lean_fade(s->c, r3, 0, 10 * f->u, SHAPE_BOTH, rgb(rank, alpha), 0,
                  0.5f);
  shadowed(s, f, total, x + WIDE / 2, y3 - 25 - total_high - total_lead, 28,
           300, FONT_TORUS, fade(WHITE, alpha), 0.5f, true, -1.5f, 0.2f, 0.06f);
  rank_pill(s, f, p->rank, x + WIDE / 2 - 12.5f, y3 - 19, 25, alpha);

  // the mods at 0.3, each row about the middle.
  if (mods) {
    tip_panel(s, f, box(f, x, y1 - 20, x + WIDE, y2), BACKGROUND4, alpha);

    float mx = 0;

    for (uint32_t i = 0, line = UINT32_MAX; i < mods; i++) {
      if (row_of[i] != line) {
        line = row_of[i];
        mx = x + WIDE / 2 - row_wide[line] / 2;
      }

      mx += draw_mod(s, f, p->mods[order[i]], &with, mx,
                     y1 + 6 + (float)line * 20 + 12, 0.3f, alpha) +
            2;
    }
  }

  // the date, how long ago, and the statistics on a lighter box at the
  // bottom.
  civue_rect r1 = box(f, x, y, x + WIDE, y1);

  tip_panel(s, f, r1, BACKGROUND4, alpha);
  say(s, f, when, x + WIDE / 2, y + 8 - when_lead, 14, 600, FONT_TORUS,
      fade(WHITE, alpha), 0.5f);
  say(s, f, since, x + WIDE / 2, y + 8 + when_high + 4 - since_lead, 14, 400,
      FONT_TORUS, rgb(CONTENT2, alpha), 0.5f);
  civue_dl_fill(&s->c->list, box(f, x, stats_top, x + WIDE, y1), 10 * f->u,
                rgb(BACKGROUND3, alpha));

  float ly = stats_top + 8;

  for (uint32_t i = 0; i < n; i++) {
    const tip_line *l = &lines[i];

    if (l->gap) {
      ly += 20 - 12;
      continue;
    }

    float a = alpha * l->alpha;
    uint32_t value = l->color ? lerp_hex(0xffffff, l->color, 0.85f) : 0xffffff;

    say(s, f, l->label, x + 8, ly, 12, 600, FONT_TORUS,
        rgb(l->color ? l->color : CONTENT2, a), 0);
    say(s, f, l->value, x + WIDE - 8, ly, 12, 400, FONT_TORUS, rgb(value, a),
        1);
    ly += 12 + 2;
  }

  return y3 - y;
}

// the mod a ModTooltip is of and its settings, false for none.
static bool tip_mod(const song_select *s, tip t, aoku_mod *mod,
                    aoku_mods *with) {
  const library_play *p = tip_play(s, t);

  if (t.kind == TIP_MOD_ON) {
    *mod = (aoku_mod)t.arg;
    *with = s->mods;
    return t.arg < AOKU_MOD_COUNT;
  }

  if (t.kind != TIP_MOD || !p || t.arg % 8 >= p->nmods) {
    return false;
  }

  *mod = aoku_mod_of(p->mods[t.arg % 8], strnlen(p->mods[t.arg % 8], 4));
  play_mods(p, with);
  return *mod != AOKU_MOD_COUNT;
}

// lazer's ModTooltip at `x`, `y`: the name of the mod over what of its
// settings is set, and their values right of those. returns its size.
static aoku_vec2 mod_tip(song_select *s, const frame *f, aoku_mod mod,
                         const aoku_mods *with, float x, float y, float alpha,
                         bool draw) {
  const char *name = aoku_mod_infos[mod].name;
  mod_line lines[AOKU_MOD_SETTINGS];
  float name_high, labels = 0, values = 0;
  uint32_t n = mod_lines(mod, with, lines);
  float name_lead =
    ink_top(s, f, name, 16, 600, FONT_TORUS, false, 0, &name_high);
  float left = measure(s, f, name, 16, 600, FONT_TORUS);

  for (uint32_t i = 0; i < n; i++) {
    labels = fmaxf(labels, measure(s, f, lines[i].label, 12, 600, FONT_TORUS));
    values = fmaxf(values, measure(s, f, lines[i].value, 12, 600, FONT_TORUS));
  }

  left = fmaxf(left, labels);

  // padded by 10, the columns 20 apart, the name 5 over the labels.
  float w = 10 + left + (n ? 20 + values : 0) + 10;
  float h = 10 + name_high + (n ? 5 + 12 * (float)n : 0) + 10;

  if (!draw) {
    return (aoku_vec2){w, h};
  }

  civue_rect r = box(f, x, y, x + w, y + h);
  float ly = y + 10 + name_high + 5;

  shape_shadow(s->c, r, 0, 7 * f->u, 10 * f->u, false, rgb(0, 0.2f * alpha));
  civue_dl_fill(&s->c->list, r, 7 * f->u, rgb(BACKGROUND6, alpha));
  plain(s, f, name, x + 10, y + 10 - name_lead, 16, 600, FONT_TORUS,
        fade(WHITE, alpha), 0, false, 0);

  for (uint32_t i = 0; i < n; i++) {
    say(s, f, lines[i].label, x + 10, ly + 12 * (float)i, 12, 600, FONT_TORUS,
        rgb(CONTENT2, alpha), 0);
    say(s, f, lines[i].value, x + w - 10, ly + 12 * (float)i, 12, 600,
        FONT_TORUS, fade(WHITE, alpha), 1);
  }

  return (aoku_vec2){w, h};
}

// lazer's ModOverflowTooltip at `x`, `y`: every mod on in a ModFlowDisplay
// at 0.6 of icons at 0.6, 400 of its own wide at most and 12 over each
// other, on a box padded by 10 across and 2 down. the icons are `shown` of
// what they are. returns its size.
static aoku_vec2 mods_tip(song_select *s, const frame *f, float x, float y,
                          float alpha, float shown, bool draw) {
  static constexpr float SCALE = 0.6f;
  const char *list[AOKU_MOD_COUNT];
  float wides[AOKU_MOD_COUNT], row_wide[AOKU_MOD_COUNT];
  uint8_t row_of[AOKU_MOD_COUNT];
  uint32_t count = 0, rows = 0;
  float most = 0;

  for (uint32_t i = 0; i < AOKU_MOD_COUNT; i++) {
    if (s->mods.on & AOKU_MOD_BIT(i)) {
      list[count++] = aoku_mod_infos[i].acronym;
    }
  }

  // AsOrdered: by their type, then their acronym.
  for (uint32_t i = 1; i < count; i++) {
    for (uint32_t j = i; j > 0; j--) {
      const char *a = list[j - 1], *b = list[j];
      int32_t ka = mod_kind(a), kb = mod_kind(b);

      if (ka < kb || (ka == kb && strcmp(a, b) <= 0)) {
        break;
      }

      list[j] = a;
      list[j - 1] = b;
    }
  }

  for (uint32_t i = 0; i < count; i++) {
    wides[i] = mod_width(list[i], &s->mods, SCALE);

    if (rows == 0 || row_wide[rows - 1] + wides[i] > 400) {
      row_wide[rows++] = wides[i];
    }
    else {
      row_wide[rows - 1] += wides[i];
    }

    row_of[i] = (uint8_t)(rows - 1);
    most = fmaxf(most, row_wide[rows - 1]);
  }

  float high = rows ? 80 * SCALE + (float)(rows - 1) * (80 * SCALE - 12) : 0;
  aoku_vec2 size = {most * SCALE + 20, high * SCALE + 4};

  if (!draw) {
    return size;
  }

  civue_dl_fill(&s->c->list, box(f, x, y, x + size.x, y + size.y),
                CORNER * f->u, rgb(BACKGROUND5, alpha));

  // each row about the middle, the first over the others.
  float left[AOKU_MOD_COUNT];

  for (uint32_t i = 0, line = UINT32_MAX; i < count; i++) {
    if (row_of[i] != line) {
      line = row_of[i];
      left[i] = (most - row_wide[line]) / 2;
    }
    else {
      left[i] = left[i - 1] + wides[i - 1];
    }
  }

  for (uint32_t i = count; i-- > 0;) {
    float top = (float)row_of[i] * (80 * SCALE - 12);

    draw_mod(s, f, list[i], &s->mods, x + 10 + left[i] * SCALE,
             y + 2 + (top + 40 * SCALE) * SCALE, SCALE * SCALE, alpha * shown);
  }

  return size;
}

// lazer's DifficultyRange: `low` at 0, `mid` at 5 and `high` at 10.
static double difficulty_range(double at, double low, double mid, double high) {
  if (at > 5) {
    return mid + (high - mid) * (at - 5) / 5;
  }

  if (at < 5) {
    return mid + (mid - low) * (at - 5) / 5;
  }

  return mid;
}

// .NET's N0 of a positive number: rounded, its thousands apart.
static void whole(char *out, size_t size, double v) {
  thousands(out, size, (uint64_t)round(fmax(v, 0)), ",");
}

// a metric of a RulesetBeatmapAttribute: its name, its value, and the
// colour of both, 0 for none.
typedef struct {
  char name[48], value[32];
  uint32_t color;
} attribute_metric;

// a RulesetBeatmapAttribute of osu!, as its GetBeatmapAttributesForDisplay
// makes it: its description, its metrics, and what it is with and without
// the mods. returns how many metrics.
static uint32_t attribute_of(const song_select *s, uint32_t which,
                             const char **description, attribute_metric out[5],
                             float *original, float *adjusted) {
  static const char *const DESCRIPTIONS[] = {
    "Affects the size of hit circles and sliders.",
    "Affects how early objects appear on screen relative to their hit time.",
    "Affects timing requirements for hit circles and spin speed requirements "
    "for spinners.",
    "Affects the harshness of health drain and the health penalties for "
    "missing.",
  };
  const library_map *m = s->current >= 0 ? &s->l->maps[s->current] : nullptr;
  aoku_stats base =
    m ? (aoku_stats){m->circle_size, m->approach_rate, m->overall, m->drain}
      : (aoku_stats){5, 5, 5, 5};
  aoku_stats direct = aoku_mods_stats(&s->mods, base);
  aoku_stats felt = aoku_mods_felt(&s->mods, base);
  float originals[] = {base.cs, base.ar, base.od, base.hp};
  float adjusteds[] = {felt.cs, felt.ar, felt.od, felt.hp};
  uint32_t n = 0;

  which = which < 4 ? which : 3;
  *description = DESCRIPTIONS[which];
  *original = originals[which];
  *adjusted = adjusteds[which];

  if (which == 0) {
    // CalculateScaleFromCircleSize, with stable's allowance.
    float scale = (1.0f - 0.7f * (felt.cs - 5) / 5) / 2 * 1.00041f;

    out[n] = (attribute_metric){.name = "Hit circle radius"};
    up_to(out[n++].value, sizeof out->value, 64 * scale, 1);
  }
  else if (which == 1) {
    char ms[32];
    int32_t preempt = (int32_t)difficulty_range(felt.ar, 1800, 1200, 450);

    thousands(ms, sizeof ms, (uint64_t)preempt, ",");
    out[n] = (attribute_metric){.name = "Approach time"};
    snprintf(out[n++].value, sizeof out->value, "%s ms", ms);
  }
  else if (which == 2) {
    // OsuHitWindows of the overall difficulty the mods set, taken by the
    // rate after their floor.
    static const struct {
      double low, mid, high;
    } WINDOWS[] = {{80, 50, 20}, {140, 100, 60}, {200, 150, 100}};

    double rate = aoku_mods_rate(&s->mods);
    char rpm[32];

    for (uint32_t i = 0; i < countof(WINDOWS); i++) {
      double window = floor(difficulty_range(direct.od, WINDOWS[i].low,
                                             WINDOWS[i].mid, WINDOWS[i].high)) -
                      0.5;
      char ms[32];

      // GREAT, OK and MEH, in the colours of OsuColour.
      out[n] = (attribute_metric){.color = TIP_RESULTS[i].color};
      snprintf(out[n].name, sizeof out->name, "%s hit window",
               TIP_RESULTS[i].name);
      up_to(ms, sizeof ms, window / rate, 2);
      snprintf(out[n++].value, sizeof out->value, "\u00b1%s ms", ms);
    }

    whole(rpm, sizeof rpm, difficulty_range(direct.od, 90, 150, 225));
    out[n] = (attribute_metric){.name = "RPM required to clear spinners"};
    snprintf(out[n++].value, sizeof out->value, "%s RPM", rpm);
    whole(rpm, sizeof rpm, difficulty_range(direct.od, 250, 380, 430));
    out[n] =
      (attribute_metric){.name = "RPM required to get full spinner bonus"};
    snprintf(out[n++].value, sizeof out->value, "%s RPM", rpm);
  }

  return n;
}

// the words of `text` as osu!framework's TextFlowContainer lays them, each
// with the space after it, in lines at most `most` wide. writes where each
// line starts in `starts` and returns how many lines, and how wide the
// widest is in `widest`.
static uint32_t wrap_words(song_select *s, const frame *f, const char *text,
                           float size, float weight, float most,
                           size_t starts[8], size_t ends[8], float *widest) {
  uint32_t lines = 0;
  float x = 0;
  size_t at = 0, len = strlen(text);

  *widest = 0;

  while (at < len && lines <= 8) {
    size_t end = at;
    char word[128];

    while (end < len && text[end] != ' ') {
      end++;
    }

    while (end < len && text[end] == ' ') {
      end++;
    }

    snprintf(word, sizeof word, "%.*s", (int)(end - at), text + at);

    float w = measure(s, f, word, size, weight, FONT_TORUS);

    if (lines == 0 || (x > 0 && x + w > most + 1e-3f)) {
      if (lines == 8) {
        break;
      }

      starts[lines++] = at;
      x = 0;
    }

    x += w;
    ends[lines - 1] = end;
    *widest = fmaxf(*widest, x);
    at = end;
  }

  return lines;
}

// lazer's BeatmapAttributeTooltip at `x`, `y`, without a colour provider:
// on its grey, padded 10 down and 15 across, the description in lines
// at most 380 wide over the metrics and what the mods made of it, 10 apart.
// returns its size.
static aoku_vec2 attribute_tip(song_select *s, const frame *f, uint32_t which,
                               float x, float y, float alpha, bool draw) {
  const char *description;
  attribute_metric metrics[5];
  float original, adjusted, widest, names = 0, values = 0;
  size_t starts[8], ends[8];
  uint32_t n =
    attribute_of(s, which, &description, metrics, &original, &adjusted);
  uint32_t lines =
    wrap_words(s, f, description, 16, 500, 380, starts, ends, &widest);
  char moved[96] = "";

  for (uint32_t i = 0; i < n; i++) {
    names = fmaxf(names, measure(s, f, metrics[i].name, 14, 600, FONT_TORUS));
    values =
      fmaxf(values, measure(s, f, metrics[i].value, 14, 400, FONT_TORUS));
  }

  // "{0:0.0#} → {1:0.0#}".
  if (fabsf(original - adjusted) > 1e-3f) {
    char from[16], to[16];

    up_to(from, sizeof from, original, 2);
    up_to(to, sizeof to, adjusted, 2);
    snprintf(moved, sizeof moved,
             "This value is being adjusted by mods (%s%s \u2192 %s%s).", from,
             strchr(from, '.') ? "" : ".0", to, strchr(to, '.') ? "" : ".0");
  }

  float grid = n ? names + 10 + values : 0;
  float said = *moved ? measure(s, f, moved, 14, 700, FONT_TORUS) : 0;
  float inner = fmaxf(widest, fmaxf(grid, said));
  float h = 10 + 16 * (float)lines + (n ? 10 + 14 * (float)n : 0) +
            (*moved ? 10 + 14 : 0) + 10;
  aoku_vec2 size = {15 + inner + 15, h};

  if (!draw) {
    return size;
  }

  civue_draw_list *d = &s->c->list;
  float ly = y + 10;

  civue_dl_fill(d, box(f, x, y, x + size.x, y + size.y), 5 * f->u,
                rgb(0x333333, alpha));

  for (uint32_t i = 0; i < lines; i++) {
    char line[256];

    snprintf(line, sizeof line, "%.*s", (int)(ends[i] - starts[i]),
             description + starts[i]);
    say(s, f, line, x + 15, ly, 16, 500, FONT_TORUS, fade(WHITE, alpha), 0);
    ly += 16;
  }

  if (n) {
    ly += 10;

    for (uint32_t i = 0; i < n; i++) {
      uint32_t color = metrics[i].color;
      uint32_t value = color ? lerp_hex(0xffffff, color, 0.85f) : 0xffffff;

      say(s, f, metrics[i].name, x + 15, ly, 14, 600, FONT_TORUS,
          rgb(color ? color : 0xffffff, alpha), 0);
      say(s, f, metrics[i].value, x + 15 + grid, ly, 14, 400, FONT_TORUS,
          rgb(value, alpha), 1);
      ly += 14;
    }
  }

  if (*moved) {
    say(s, f, moved, x + 15, ly + 10, 14, 700, FONT_TORUS, fade(WHITE, alpha),
        0);
  }

  return size;
}

// lazer's tooltips are over the whole window, out of the screen and its
// toolbar: their units are the window's, 1024 by 768 at least.
static frame tip_frame(const song_select *s) {
  float w = (float)s->c->width, h = (float)s->c->height;

  return (frame){
    .u = fminf(w / SCREEN_WIDTH, h / SCREEN_HEIGHT), .w = w, .h = h};
}

// how large the tooltip of `t` is, in units.
static aoku_vec2 tip_size(song_select *s, tip t) {
  frame tf = tip_frame(s);
  const frame *f = &tf;
  const library_play *p = tip_play(s, t);
  char day[48], hour[48], text[512];
  aoku_mods with;
  aoku_mod mod;

  switch (tip_look(t)) {
    case TIP_SCORE:
      return (aoku_vec2){170, p ? score_tip(s, f, p, 0, 0, 0, false) : 0};

    case TIP_MOD:
      return tip_mod(s, t, &mod, &with)
               ? mod_tip(s, f, mod, &with, 0, 0, 0, false)
               : (aoku_vec2){};

    case TIP_MODS:
      return mods_tip(s, f, 0, 0, 0, 0, false);

    case TIP_ATTRIBUTE:
      return attribute_tip(s, f, t.arg, 0, 0, 0, false);

    case TIP_DATE:
      tooltip_date(day, hour, sizeof day, p ? p->date : 0);
      return (aoku_vec2){measure(s, f, day, 12, 700, FONT_TORUS) +
                           measure(s, f, hour, 12, 400, FONT_TORUS) + 20,
                         32};

    default:
      tip_text(s, t, text, sizeof text);
      return (aoku_vec2){measure(s, f, text, 16, 400, FONT_TORUS) + 10, 26};
  }
}

// lazer's TooltipContainer shows a tooltip once the pointer stood still on
// what has one, and hides it as the pointer leaves that. it keeps where the
// pointer was every tenth of the delay, the delay being 220 ms less what of
// the tooltip is still there. the pointer stood still when it was on that
// thing that long, and the last of those as much shorter again stayed within
// 20 of the first.
static bool tip_settled(song_select *s, double time) {
  double appear = (1 - tween_at(&s->tip_alpha, time)) * 220;
  double every = appear / 10;
  float u = tip_frame(s).u;
  aoku_vec2 at = {s->pointer.x / u, s->pointer.y / u};

  if (time - s->tip_recorded >= every) {
    if (s->nseen == countof(s->seen)) {
      memmove(s->seen, s->seen + 1, sizeof *s->seen * (s->nseen - 1));
      s->nseen--;
    }

    s->tip_recorded = time;
    s->seen[s->nseen++] = (tip_seen){time, at};
  }

  if (appear > 0 &&
      (!s->nseen || s->tip_recorded - s->seen[0].time < appear - every)) {
    return false;
  }

  uint32_t kept = 0;

  for (uint32_t i = 0; i < s->nseen; i++) {
    if (time - s->seen[i].time <= appear) {
      s->seen[kept++] = s->seen[i];
    }
  }

  s->nseen = kept;

  double shorter = (1 - tween_at(&s->tip_alpha, time)) * appear;
  const aoku_vec2 *first = nullptr;

  for (uint32_t i = 0; i < s->nseen; i++) {
    const aoku_vec2 *p = &s->seen[i].at;

    if (time - s->seen[i].time > shorter) {
      continue;
    }

    first = first ? first : p;

    float dx = p->x - first->x, dy = p->y - first->y;

    if (dx * dx + dy * dy > 20 * 20) {
      return false;
    }
  }

  return true;
}

// how long a tooltip takes to fade in or out.
static double tip_fade(tip_kind look) {
  switch (look) {
    case TIP_DATE:
    case TIP_ATTRIBUTE:
      return 200;

    case TIP_MODS:
      return 240;

    default:
      return 300;
  }
}

// what a tooltip shows: an OsuTooltip writes another, lit a moment and
// growing to it while it is there, and one of another kind takes its place
// at once.
static void show_tip(song_select *s, tip t, double time) {
  tip_kind look = tip_look(t);
  bool present = tween_at(&s->tip_alpha, time) > 0;
  bool same = s->tip_shown.kind != TIP_NONE && look == tip_look(s->tip_shown);
  aoku_vec2 size;
  char text[512] = "";

  if (look == TIP_NONE) {
    tip_text(s, t, text, sizeof text);
  }

  s->tip_24h = storage_flag(s->store, "game.ini", "Prefer24HourTime", false);
  s->tip_cursor =
    (float)storage_number(s->store, "game.ini", "MenuCursorSize", 1);
  size = tip_size(s, t);

  // one of another kind is made anew.
  if (!same) {
    s->tip_flash = -INFINITY;
    s->tip_made = time;
    tween_set(&s->tip_alpha, 0);
    tween_set(&s->tip_w, size.x);
    tween_set(&s->tip_h, size.y);
    present = false;
  }
  else if (look != TIP_NONE) {
    tween_set(&s->tip_w, size.x);
    tween_set(&s->tip_h, size.y);
  }
  else if (strcmp(text, s->tip_said)) {
    if (present) {
      s->tip_flash = time;
      tween_to(&s->tip_w, time, size.x, 0, 250, EASE_OUT_QUINT);
      tween_to(&s->tip_h, time, size.y, 0, 250, EASE_OUT_QUINT);
    }
    else {
      tween_set(&s->tip_w, size.x);
      tween_set(&s->tip_h, size.y);
    }
  }

  snprintf(s->tip_said, sizeof s->tip_said, "%s", text);

  // an OsuTooltip that was gone appears where it is, and follows after.
  if (!present) {
    s->tip_placed = false;
  }

  s->tip_shown = t;
  s->tip_on = true;
  tween_to(&s->tip_alpha, time, 1, 0, tip_fade(look), EASE_OUT_QUINT);
}

static void follow_tip(song_select *s, double time) {
  tip under = tip_under(s);
  tip_kind look = tip_look(s->tip_shown);
  char text[512] = "";

  if (under.kind != TIP_NONE && tip_look(under) == TIP_NONE) {
    tip_text(s, under, text, sizeof text);

    if (!*text) {
      under = (tip){};
    }
  }

  if (!same_tip(under, s->tip_over)) {
    s->tip_over = under;
    s->nseen = 0;
  }

  if (under.kind != TIP_NONE && tip_settled(s, time) &&
      !(s->tip_on && same_tip(under, s->tip_shown))) {
    show_tip(s, under, time);
  }
  // lazer gives the tooltip what it shows again each frame, an OsuTooltip
  // lighting up as what it writes changes.
  else if (s->tip_on && same_tip(under, s->tip_shown) &&
           tip_look(under) == TIP_NONE && strcmp(text, s->tip_said)) {
    show_tip(s, under, time);
  }

  if (s->tip_on && !same_tip(under, s->tip_shown)) {
    s->tip_on = false;
    tween_to(&s->tip_alpha, time, 0, look == TIP_NONE ? 150 : 0, tip_fade(look),
             EASE_OUT_QUINT);
  }
}

static void draw_tip(song_select *s, double time) {
  frame tf = tip_frame(s);
  const frame *f = &tf;
  float alpha = tween_at(&s->tip_alpha, time);
  tip t = s->tip_shown;
  tip_kind look = tip_look(t);
  const library_play *p = tip_play(s, t);
  float w = tween_at(&s->tip_w, time);
  float h = tween_at(&s->tip_h, time);

  if (alpha <= 0 || t.kind == TIP_NONE ||
      ((look == TIP_SCORE || look == TIP_DATE) && !p)) {
    return;
  }

  // south east of the circle around lazer's pointer, its texture of 312 by
  // 442 at half and at 0.15 of its size, its tip where it points. above it
  // when there is no room under, and never past the right of the window.
  float u = f->u;
  float pw = 312.0f / 2 * 0.15f * s->tip_cursor * u;
  float ph = 442.0f / 2 * 0.15f * s->tip_cursor * u;
  float r = hypotf(pw, ph) / 2;
  aoku_vec2 c = {s->pointer.x + pw / 2, s->pointer.y + ph / 2};
  float tx = fminf(c.x + r * 0.7071f, f->w - (w + 5) * u);
  float rx = fmaxf(0, tx - c.x);
  float ry = sqrtf(fmaxf(0, r * r - rx * rx));
  float ty =
    c.y + r * 0.7071f > f->h - (h + 5) * u ? c.y - ry - h * u : c.y + ry;

  // an OsuTooltip follows it over 120 ms once there.
  if (look == TIP_NONE && s->tip_placed) {
    float k = eased(EASE_OUT_QUINT, clampf(s->dt / 120, 0, 1));

    s->tip_at.x += (tx - s->tip_at.x) * k;
    s->tip_at.y += (ty - s->tip_at.y) * k;
  }
  else {
    s->tip_at = (aoku_vec2){tx, ty};
    s->tip_placed = true;
  }

  float x = (s->tip_at.x - f->ox) / u;
  float y = (s->tip_at.y - f->top) / u;
  civue_draw_list *d = &s->c->list;
  char day[48], hour[48], text[512];
  aoku_mods with;
  aoku_mod mod;

  switch (look) {
    case TIP_SCORE:
      pill_triangles(s, t, rank_color(p->rank), time);
      score_tip(s, f, p, x, y, alpha, true);
      break;

    case TIP_MOD:
      if (tip_mod(s, t, &mod, &with)) {
        mod_tip(s, f, mod, &with, x, y, alpha, true);
      }

      break;

    case TIP_MODS:
      mods_tip(s, f, x, y, alpha,
               eased(EASE_OUT_QUINT,
                     clampf((float)((time - s->tip_made) / 1000), 0, 1)),
               true);
      break;

    case TIP_ATTRIBUTE:
      attribute_tip(s, f, t.arg, x, y, alpha, true);
      break;

    case TIP_DATE: {
      tooltip_date(day, hour, sizeof day, p->date);

      float at = x + 10 + measure(s, f, day, 12, 700, FONT_TORUS);

      civue_dl_fill(d, box(f, x, y, x + w, y + h), 5 * u, rgb(0x1e2422, alpha));
      say(s, f, day, x + 10, y + 10, 12, 700, FONT_TORUS, fade(WHITE, alpha),
          0);
      say(s, f, hour, at, y + 10, 12, 400, FONT_TORUS, rgb(0xddffff, alpha), 0);
      break;
    }

    default: {
      civue_rect box_at = box(f, x, y, x + w, y + h);
      float lit = eased(EASE_OUT_QUINT,
                        clampf((float)((time - s->tip_flash) / 1000), 0, 1));

      tip_text(s, t, text, sizeof text);
      shape_shadow(s->c, box_at, 0, 5 * u, 5 * u, false,
                   rgb(0, 40.0f / 255 * alpha));
      civue_dl_fill(d, box_at, 5 * u,
                    rgb(lerp_hex(0x666666, 0x333333, lit), 0.9f * alpha));
      civue_dl_push_clip(d, box_at);
      plain(s, f, text, x + 5, y + 5, 16, 400, FONT_TORUS, fade(WHITE, alpha),
            0, false, 0);
      civue_dl_pop_clip(d);
      break;
    }
  }
}

void select_draw(song_select *s, double time, float top, select_beat beat) {
  frame f = frame_of(s, top);
  float dt = clampf((float)(time - s->drawn), 0, 100);

  s->view = f;
  s->drawn = time;
  s->dt = dt;
  s->frame_count++;
  take_pictures(s, time);
  step_board(s, time);

  // the scroll heads for where it is asked to be.
  scroll_step(&s->motion, &s->scroll, &s->scroll_to,
              fmaxf(s->extent - LIST_HEIGHT, 0), s->grabbed == GRAB_LIST, dt);

  // lazer's global beatmap follows the selection after a moment.
  if (!s->previewed && s->selected >= 0 && time - s->changed >= DEBOUNCE) {
    s->previewed = true;

    if (s->selected != s->current) {
      request(s, SELECT_PREVIEW, (uint32_t)s->selected);
    }
  }

  s->nhits = 0;
  s->ntips = 0;

  if (time >= s->reveal_at) {
    reveal(s);
  }

  float present = tween_at(&s->present, time);
  float spread = tween_at(&s->spread, time);
  float shown = tween_at(&s->content, time);
  // lazer's mainContent: all but the footer, its overlays and the logo.
  frame m = spread_of(&f, spread);
  uint32_t quads = s->c->list.quads.len;

  // the dark lazer puts behind the left.
  shape_fade(s->c, box(&m, 0, 0, m.sw * 0.6f, SCREEN_HEIGHT - FOOTER),
             rgb(0, present), 0.3f, 0, false);

  draw_list(s, &m, time, &beat, dt);
  draw_title(s, &m, time);
  draw_details(s, &m, time);
  draw_filter(s, &m, time, &beat);
  draw_menu(s, &m, time);
  draw_context(s, &m, time);
  content_since(s, &f, quads, 0, spread, shown);
  follow_overlay(s, &f, time);

  // lazer's mod select is under the footer, and what it has there over
  // it, from where the button of the mods ends.
  mod_select_place place = {.unit = f.u, .top = f.top};

  mod_select_draw(s->overlay, &place, time);
  draw_footer(s, &f, time);
  mod_select_draw_footer(s->overlay, &place, 312 + tween_at(&s->wide, time),
                         time);

  if (s->options && s->options_close > 0 && time >= s->options_close) {
    s->options_close = 0;
    open_options(s, false, time);
  }

  draw_options(s, &f, time);

  dialog_place at = {.unit = f.u, .top = f.top};

  collections_draw(s->manage, &at, time);
  dialog_draw(s->dialog, &at, time);

  if (collections_changed(s->manage)) {
    refilter(s, time);
  }

  // what moved under a still pointer is hovered too.
  if (!dialog_shown(s->dialog) && !collections_shown(s->manage)) {
    hover_to(s, pointed_at(s), time);

    if (!mod_select_shown(s->overlay)) {
      hover_panels(s, time);
      hover_context(s, time);
    }
  }

  follow_tip(s, time);
  draw_tip(s, time);
}

dialog *select_dialog(song_select *s) {
  return s->dialog;
}

collections *select_collections(song_select *s) {
  return s->manage;
}

mod_select *select_overlay(song_select *s) {
  return s->overlay;
}

const aoku_mods *select_mods(const song_select *s) {
  return &s->mods;
}

void select_set_mods(song_select *s, const aoku_mods *mods, double time) {
  // the mod select asks nothing about mods it was given.
  mod_select_set_mods(s->overlay, mods, time);
  s->mods = *mod_select_mods(s->overlay);
  s->mods_changed = true;
  stars_mods(s->rated, &s->mods);
  s->overlay_stars = INFINITY;

  if (s->mod_filter) {
    read_rows(s, time);
  }
}

bool select_mods_changed(song_select *s) {
  bool changed = s->mods_changed;

  s->mods_changed = false;
  return changed;
}

float select_logo_alpha(const song_select *s, double time) {
  return tween_at(&s->logo, time);
}

float select_footer_down(const song_select *s, double time) {
  return tween_at(&s->footer, s->leaving ? fmin(time, s->left) : time);
}

bool select_revealed(const song_select *s) {
  return s->revealed;
}

/* ========================================================================== */
/* coming and going.                                                          */
/* ========================================================================== */

static int32_t named(const char *const *names, uint32_t count, const char *name,
                     int32_t otherwise) {
  for (uint32_t i = 0; name && i < count; i++) {
    if (!strcasecmp(names[i], name)) {
      return (int32_t)i;
    }
  }

  return otherwise;
}

// the bytes of a guid .net wrote, in the order realm keeps them.
static bool id_of(const char *text, uint8_t out[16]) {
  uint32_t n = 0;

  for (const char *c = text; *c; c++) {
    if (*c == '-') {
      continue;
    }

    if (!isxdigit((uint8_t)*c) || n >= 32) {
      return false;
    }

    uint8_t digit =
      (uint8_t)(isdigit((uint8_t)*c) ? *c - '0'
                                     : tolower((uint8_t)*c) - 'a' + 10);

    out[n / 2] = (uint8_t)(n & 1 ? out[n / 2] | digit : digit << 4);
    n++;
  }

  return n == 32;
}

void select_set(song_select *s, const select_settings *set) {
  s->set = *set;
  mod_select_set(s->overlay, &set->mods);
  s->group_by = named(GROUPS, countof(GROUPS), set->group, GROUPING_NONE);
  s->random_permutation =
    !set->random || strcasecmp(set->random, "Random") != 0;
  s->by_collection =
    set->collection && id_of(set->collection, s->collection_id);
  s->sort = named(SORTS, countof(SORTS), set->sort, SORT_TITLE);
  s->order_by = named(ORDERS, countof(ORDERS), set->order, ORDER_SCORE);
  s->ranking = !set->tab || strcasecmp(set->tab, "Details");
  s->scope = named(SCOPES, countof(SCOPES), set->tab, 1);
  s->stars_min = (float)set->stars_min;
  s->stars_max = set->stars_max > 0 ? (float)set->stars_max : 10.1f;
  s->converts = set->converts;
  s->mod_filter = set->mod_filter;
  refilter(s, s->drawn);
}

void select_set_account(song_select *s, const select_account *who) {
  int64_t *friends =
    who->nfriends ? malloc(who->nfriends * sizeof *friends) : nullptr;

  if (friends) {
    memcpy(friends, who->friends, who->nfriends * sizeof *friends);
  }

  free(s->friends);
  s->friends = friends;
  s->who = *who;
  s->who.friends = friends;
  s->who.nfriends = friends ? who->nfriends : 0;
}

void select_open(song_select *s, double time, int32_t map) {
  s->focused = false;
  s->focus_dx = 0;
  s->opened = time;
  s->leaving = false;
  s->nasks = 0;
  s->over = HIT_NONE;
  s->pressed = HIT_NONE;
  s->open = DROP_NONE;
  s->grabbed = GRAB_NONE;
  forget_tip(s);
  tween_set(&s->squeeze, 1);
  tween_set(&s->strip, s->ranking ? 1 : 0);
  tween_set(&s->present, 1);
  tween_set(&s->wedge_dx, -150);
  tween_set(&s->wedge_a, 0);
  tween_set(&s->filter_dx, 150);
  tween_set(&s->filter_a, 0);
  // lazer's header is made anew: the controls and the tab not chosen fade
  // from how they are made, and so does the content of the tab.
  tween_set(&s->controls, 1);
  tween_set(&s->meta, 0);
  tween_set(&s->board, 0);
  // and so is its leaderboard.
  s->board_scroll = s->board_scroll_to = 0;
  s->ngone = 0;
  s->gone_why = nullptr;
  s->gone_own = false;
  s->fetched = false;
  tween_set(&s->loading, 0);
  tween_set(&s->meta_h, 136);
  s->meta_tall = false;

  for (uint32_t i = 0; i < 2; i++) {
    tween_set(&s->tab_lit[i], 1);
    s->tab_on[i] = true;
  }

  show_tab(s, time);

  // the title is made anew too: its pill takes its first status at once,
  // its bars grow from nothing and fade in.
  s->pill_status = INT32_MIN;
  s->wedge_stars_of = -2;
  s->tiny = false;
  tween_set(&s->tiny_in, 1);
  tween_set(&s->stats_in, 0);
  tween_to(&s->stats_in, time, 1, 0, 200, EASE_IN_QUINT);

  for (uint32_t i = 0; i < 7; i++) {
    tween_set(&s->bar_fill[i], 0);
    tween_set(&s->bar_adjusted[i], 0);
    tween_set(&s->bar_alpha[i], 1);
    tween_set(&s->bar_red[i], 0);
    tween_set(&s->bar_lime[i], 0);
    s->bar_goal[i][0] = NAN;
  }
  tween_set(&s->lower, clampf(s->stars_min / 10, 0, 1));
  tween_set(&s->upper, clampf(s->stars_max / 10.1f, 0, 1));
  tween_set(&s->footer, 75);
  tween_set(&s->flow, 0);
  s->snap_mods = true;
  tween_set(&s->spread, 1);
  tween_set(&s->content, 1);
  s->reveal_at = INFINITY;
  s->revealed = false;
  show_wedges(s, true, time);
  show_footer(s, time);

  for (uint32_t i = 0; i < s->nitems; i++) {
    s->panels[i].placed = false;
    s->panels[i].gone = 0;
  }

  // the beatmap asked for in the group it is first in, or the first one.
  int32_t at = -1;

  for (uint32_t i = 0; i < s->nitems && map >= 0 && at < 0; i++) {
    if (s->items[i].kind == ITEM_MAP && (int32_t)s->items[i].map == map) {
      at = (int32_t)i;
    }
  }

  for (uint32_t i = 0; i < s->nitems && at < 0; i++) {
    if (s->items[i].kind == ITEM_MAP) {
      at = (int32_t)i;
    }
  }

  if (at >= 0) {
    const item *it = &s->items[at];

    s->selected = -1;
    choose(s, (int32_t)it->map, group_key(s, it), time);
    s->previewed = (int32_t)it->map == s->current;
  }
  else if (map >= 0) {
    // lazer keeps a selection that is filtered out.
    s->selected = map;
    s->selected_group = 0;
    s->previewed = map == s->current;
  }

  scroll_to_key(s, true);
  read_rows(s, time);
}

void select_resume(song_select *s, double time, int32_t map) {
  // the panels went on going aside while the screen was away.
  if (s->focused) {
    s->focus_dx = 300 * (1 - powf(0.5f, (float)fmax(time - s->left, 0) / 100));
  }

  s->focused = false;
  s->opened = time;
  s->leaving = false;
  s->nasks = 0;
  s->over = HIT_NONE;
  s->pressed = HIT_NONE;
  s->open = DROP_NONE;
  s->grabbed = GRAB_NONE;
  forget_tip(s);
  tween_set(&s->squeeze, 1);
  tween_to(&s->present, time, 1, 0, 300, EASE_OUT_QUINT);
  tween_set(&s->spread, 1);
  tween_set(&s->content, 1);
  s->reveal_at = INFINITY;
  s->revealed = false;
  show_wedges(s, true, time);
  show_footer(s, time);

  // the beatmap played stays chosen, the list where it was.
  if (map >= 0 && map != s->selected) {
    for (uint32_t i = 0; i < s->nitems; i++) {
      if (s->items[i].kind == ITEM_MAP && (int32_t)s->items[i].map == map) {
        choose(s, map, group_key(s, &s->items[i]), time);
        scroll_to_key(s, false);
        break;
      }
    }
  }

  s->previewed = s->selected == s->current;
  read_rows(s, time);
}

void select_current(song_select *s, int32_t map, const aoku_beatmap *b,
                    double time) {
  bool changed = map != s->current;

  s->current = map;
  s->map = b;
  s->circles = s->sliders = s->spinners = 0;

  for (uint32_t i = 0; b && i < b->nobjects; i++) {
    s->circles += b->objects[i].kind == AOKU_CIRCLE;
    s->sliders += b->objects[i].kind == AOKU_SLIDER;
    s->spinners += b->objects[i].kind == AOKU_SPINNER;
  }

  tempos(s, b);

  if (changed) {
    s->current_at = time;
    read_rows(s, time);
    show_user_tags(s, time);
    // lazer's options are of the beatmap they opened on.
    open_options(s, false, time);
  }
}

uint32_t select_board(const song_select *s, const library_play **out,
                      uint32_t max) {
  uint32_t n = 0;

  for (uint32_t i = 0; i < s->nrows && n < max; i++) {
    const library_play *p = row_play(s, i);

    if (p) {
      out[n++] = p;
    }
  }

  return n;
}

void select_collections_changed(song_select *s, double time) {
  refilter(s, time);
}

void select_plays_changed(song_select *s) {
  read_rows(s, s->drawn);
}

bool select_asked(song_select *s, select_request *out) {
  if (!s->nasks) {
    return false;
  }

  *out = s->asks[0];
  memmove(s->asks, s->asks + 1, --s->nasks * sizeof *s->asks);
  return true;
}

uint32_t select_sounds(song_select *s) {
  uint32_t sounds = s->sounds;

  s->sounds = 0;
  return sounds;
}

float select_presence(const song_select *s, double time) {
  return tween_at(&s->present, time);
}

song_select *select_new(canvas *c, library *l, const storage *store) {
  song_select *s = calloc(1, sizeof *s);
  uint32_t sets = l->nsets ? l->nsets : 1;
  uint32_t maps = l->nmaps ? l->nmaps : 1;

  if (!s) {
    return nullptr;
  }

  s->c = c;
  s->l = l;
  s->store = store;
  spinner_init(&s->spin, c);
  s->reveal_at = INFINITY;
  tween_set(&s->spread, 1);
  tween_set(&s->content, 1);
  s->order = calloc(maps, sizeof *s->order);
  s->sets = calloc(sets, sizeof *s->sets);
  s->matched = calloc(maps, sizeof *s->matched);
  s->ranks = calloc(maps, sizeof *s->ranks);
  s->best = calloc(maps, sizeof *s->best);
  s->visited = calloc(maps, sizeof *s->visited);
  s->panels = calloc(1, sizeof *s->panels);
  s->selected = -1;
  s->current = -1;
  s->expanded = -1;
  s->row_mode = -1;
  s->over = HIT_NONE;
  s->pressed = HIT_NONE;
  s->open = DROP_NONE;
  s->sort = SORT_TITLE;
  s->scope = 1;
  s->ranking = true;
  s->stars_max = 10.1f;
  s->converts = true;
  s->collection = -1;
  s->scoped = -1;
  s->random_permutation = true;
  s->asked_set = -1;
  s->asked_map = -1;
  s->context_item = -1;
  s->context_score = -1;
  s->sub = -1;
  s->options_map = -1;
  s->option_over = HIT_NONE;
  s->option_pressed = HIT_NONE;
  s->rewound_at = -1e9;
  s->dialog = dialog_new(c);
  s->manage = s->dialog ? collections_new(c, l, store, s->dialog) : nullptr;
  s->rated = stars_new(l, store);
  aoku_mods_init(&s->mods);
  s->overlay = mod_select_new(c, l, store);
  s->overlay_map = -1;
  s->overlay_stars = INFINITY;
  s->overlaid_at = -1e9;
  tween_set(&s->logo, 1);
  tween_set(&s->wide, 116);

  if (!s->order || !s->sets || !s->matched || !s->ranks || !s->best ||
      !s->visited || !s->panels || !s->dialog || !s->manage || !s->rated ||
      !s->overlay) {
    select_free(s);
    return nullptr;
  }

  // the maps of a set are together, from the easiest.
  for (uint32_t i = 0; i < l->nmaps; i++) {
    s->order[i] = i;

    if (!i || l->maps[i].set != l->maps[i - 1].set) {
      s->sets[l->maps[i].set].first = i;
    }

    s->sets[l->maps[i].set].count++;
  }

  sorting = s;

  for (uint32_t i = 0; i < l->nsets; i++) {
    qsort(s->order + s->sets[i].first, s->sets[i].count, sizeof *s->order,
          by_stars);
  }

  canvas_icon_load(c, ICON_MOD_BACK,
                   "Textures/Icons/BeatmapDetails/mod-icon.png");
  s->guest = canvas_image_built(c, "Textures/Online/avatar-guest.png");
  refilter(s, 0);
  pthread_mutex_init(&s->lock, nullptr);
  pthread_cond_init(&s->wake, nullptr);
  s->started = !pthread_create(&s->loader, nullptr, read_pictures, s);
  return s;
}

void select_free(song_select *s) {
  if (!s) {
    return;
  }

  if (s->started) {
    pthread_mutex_lock(&s->lock);
    s->quit = true;
    pthread_cond_signal(&s->wake);
    pthread_mutex_unlock(&s->lock);
    pthread_join(s->loader, nullptr);
    pthread_mutex_destroy(&s->lock);
    pthread_cond_destroy(&s->wake);
  }

  for (uint32_t i = 0; i < s->ndone; i++) {
    free(s->done[i].rgba);
  }

  for (uint32_t i = 0; i < THUMBS; i++) {
    canvas_image_free(s->c, &s->thumbs[i].image);
  }

  for (uint32_t i = 0; i < s->nlights; i++) {
    canvas_image_free(s->c, &s->lights[i]);
  }

  if (s->rating.running) {
    pthread_join(s->rating.thread, nullptr);
  }

  collections_free(s->manage);
  dialog_free(s->dialog);
  stars_free(s->rated);
  mod_select_free(s->overlay);
  canvas_image_free(s->c, &s->spectrum);
  canvas_image_free(s->c, &s->guest);

  for (uint32_t i = 0; i < FLAGS; i++) {
    canvas_image_free(s->c, &s->flags[i]);
  }

  for (uint32_t i = 0; i < s->navatars; i++) {
    forget_avatar(s, &s->avatars[i]);
  }

  for (uint32_t i = 0; i < s->nteams; i++) {
    forget_avatar(s, &s->teams[i]);
  }

  drop_ask(s);
  free_net(s->net, s->nnet);
  free_net(s->gone_net, s->ngone_net);
  free(s->friends);
  spinner_free(&s->spin, s->c);
  free(s->order);
  free(s->sets);
  free(s->matched);
  free(s->ranks);
  free(s->best);
  free(s->visited);
  free(s->groups);
  free(s->pairs);
  free(s->held);
  free(s->kept);
  free(s->panels);
  free(s->items);
  free(s->rows);
  free(s->gone);
  free(s->states);
  free(s->gone_states);
  free(s);
}

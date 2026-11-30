#ifndef AOKU_HUD_PARTS_H
#define AOKU_HUD_PARTS_H

#include "hud.h"
#include "tween.h"

#include <aoku/performance.h>

#include <pthread.h>
#include <stdatomic.h>

// what the files of the hud share: the pieces of the layouts of lazer, the
// state each kind of them keeps, and how one is placed on the surface.

// lazer's LegacySkin.STABLE_MAGIC_SCALE_FACTOR.
static constexpr float MAGIC = 1.6f;
// the bits of an Anchor of osu!framework that start its height and its
// width. the middle is the next bit and the end the one after.
static constexpr uint32_t Y0 = 1, X0 = 8;
static constexpr uint32_t TOP_LEFT = 9, TOP_CENTRE = 17, TOP_RIGHT = 33;
static constexpr uint32_t CENTRE_LEFT = 10, CENTRE_RIGHT = 34;
static constexpr uint32_t BOTTOM_LEFT = 12, BOTTOM_CENTRE = 20;
static constexpr uint32_t BOTTOM_RIGHT = 36;
// the keys lazer counts for osu!: its two buttons and smoke.
static constexpr uint32_t KEYS = 3;
// the icons of the hit error meter, past those of the other screens.
static constexpr uint32_t ICON_HARE = 254, ICON_TORTOISE = 255;
// the most pieces a layout has.
static constexpr uint32_t PLACED_MOST = 64;
// lazer's OsuColour.Blue0, the color of argon's labels.
static constexpr uint32_t BLUE0 = 0x99ddff;

typedef enum : uint8_t {
  PIECE_LEGACY_SCORE,
  PIECE_LEGACY_ACCURACY,
  PIECE_LEGACY_PROGRESS,
  PIECE_LEGACY_HEALTH,
  PIECE_LEGACY_COMBO,
  PIECE_LEGACY_KEYS,
  PIECE_LEGACY_ERRORS,
  PIECE_ARGON_WEDGE,
  PIECE_ARGON_SCORE,
  PIECE_ARGON_ACCURACY,
  PIECE_ARGON_COMBO,
  PIECE_ARGON_PP,
  PIECE_ARGON_HEALTH,
  PIECE_ARGON_PROGRESS,
  PIECE_ARGON_KEYS,
  PIECE_DEFAULT_SCORE,
  PIECE_DEFAULT_ACCURACY,
  PIECE_DEFAULT_COMBO,
  PIECE_DEFAULT_HEALTH,
  PIECE_DEFAULT_PROGRESS,
  PIECE_DEFAULT_KEYS,
  PIECE_TRIANGLES_PP,
  PIECE_BOX,
  PIECE_ERRORS,
  PIECE_LEADERBOARD,
  PIECE_SPECTATORS,
  // what a layout may add beyond what lazer's skins put.
  PIECE_ARGON_UR,
  PIECE_ARGON_JUDGEMENTS,
  PIECE_TRIANGLES_UR,
  PIECE_LEGACY_PP,
  PIECE_LEGACY_RANK,
  PIECE_DEFAULT_RANK,
  PIECE_BPM,
  PIECE_CPS,
  PIECE_LONGEST_COMBO,
  PIECE_JUDGEMENTS,
  PIECE_COLOUR_ERRORS,
  PIECE_AIM_ERRORS,
  PIECE_TEXT,
  PIECE_BEATMAP_TEXT,
  PIECE_PLAYER_NAME,
  PIECE_BIG_BLACK_BOX,
  PIECE_SPRITE,
  PIECE_MODS,
  PIECE_AVATAR,
  PIECE_FLAG,
  PIECE_TEAM_FLAG,
  PIECE_NONE,
} piece;

// the settings of a piece, as lazer writes their names in a layout. its
// enums are their numbers.
typedef struct {
  float wireframe_opacity, bar_height, corner_radius;
  float judgement_line_thickness;
  civue_color accent_colour, text_colour;
  uint8_t centre_marker_style, label_style;
  bool show_label, use_relative_size, invert_shear;
  bool colour_bar_visibility, show_moving_average, show_graph, show_time;
  bool collapse_during_gameplay;
  // GameplayAccuracyCounter's AccuracyDisplayMode: what it is, the most it
  // can still end at, or the least.
  uint8_t accuracy_display;
  // FontAdjustableSkinComponent's Typeface and FontWeight.
  uint8_t font;
  float text_weight;
  float opacity;
  // BeatmapAttributeText's BeatmapAttribute.
  uint8_t attribute;
  // the judgement counters: which show, flowing across or down.
  uint8_t mode, flow_direction;
  bool show_judgement_names, show_max_judgement;
  // ColourHitErrorMeter.
  float judgement_count, judgement_spacing;
  uint8_t judgement_shape;
  // AimErrorMeter.
  float hit_marker_size, average_marker_size;
  uint8_t hit_marker_style, average_marker_style, position_display_style;
  bool play_samples, text_spin;
  // SkinnableModDisplay.
  bool show_extended_information;
  uint8_t expansion_mode_setting, direction;
  // what a TextElement writes, the template of a BeatmapAttributeText or
  // the name of the picture of a SkinnableSprite.
  char text[256];
} piece_settings;

// lazer's SerialisedDrawableInfo.
typedef struct {
  piece kind;
  float x, y, sx, sy;
  // degrees, clockwise.
  float turn;
  // what the layout sizes it to, 0 where the piece keeps its own.
  float width, height;
  uint32_t anchor, origin;
  piece_settings set;
} placed;

// a number rolling to another, as lazer's RollingCounter.
typedef struct {
  double from, to, start, length;
  ease kind;
} roll;

// what one piece of the layout keeps from a frame to the next.
typedef struct {
  // a number it rolls to, from where it first was, once it was.
  roll roll;
  bool rolled;
  // lazer's ModDisplay apart, from 0 to 1, and whether it was hovered.
  tween expanded;
  bool hovered;
} piece_live;

// where the top left of a piece is on the surface before it turns, and the
// pixels a unit of its own is, under 0 when it is mirrored.
typedef struct {
  float x, y, kx, ky;
} spot;

// the rolling counters of argon and triangles.
enum {
  ROLL_ARGON_SCORE,
  ROLL_ARGON_COMBO,
  ROLL_ARGON_PP,
  ROLL_DEFAULT_SCORE,
  ROLL_DEFAULT_COMBO,
  ROLL_TRIANGLES_PP,
  ROLLS,
};

// a color on its way to another.
typedef struct {
  civue_color from, to;
  double start, length;
  ease kind;
} paint;

typedef struct {
  bool down, once;
  uint32_t presses;
  // the legacy key: how small a press makes it and its count over its name.
  tween size, counted;
  // argon's: its name lit, its line and how far the line goes down.
  tween lit, line, drop;
  // triangles': its glow.
  tween glow;
} key;

// a hit, for the meters of hit errors.
typedef struct {
  double offset, time;
  // when it fades out quickly, too many being shown.
  double gone;
  uint32_t rgb;
} line;

// a press of a circle for the aim error meter: where it is shown, as lazer
// puts it on its own and from the circle before, the color of each and
// when it was. it fades out quickly from `gone`, too many being shown.
typedef struct {
  aoku_vec2 at[2];
  uint32_t rgb[2];
  double time, gone;
} aim;

// a result of the colour hit error meter: its color, when it came, and
// how many came after it as its flow moves it down.
typedef struct {
  uint32_t rgb;
  double time;
  tween below;
} colour_shape;

// what a rank display shows, and what it showed before.
typedef struct {
  aoku_rank shown, before;
  bool has, had;
  double changed;
} rank_shown;

// lazer's ArgonCounterTextComponent: a label over the digits, and the
// wireframes of as many digits behind them.
typedef struct {
  const char *label, *text, *wire;
  bool right, labelled;
  float wire_alpha;
  civue_color color;
  // the label's own color, lazer's Blue0 when clear.
  civue_color label_color;
  // how big its digits are, grown about their anchor.
  float grown;
} argon_counter;

// a score of the leaderboard.
typedef struct {
  char user[32];
  uint64_t total;
  double accuracy;
  uint32_t combo;
  int64_t date;
  bool tracked;
  // its place, 0 when unknown, and where it is in the list.
  uint32_t position, order;
  tween y, wide;
  bool widened;
} board_score;

struct hud {
  canvas *c;
  skin *s;
  const aoku_beatmap *map;

  placed placed[PLACED_MOST];
  piece_live live[PLACED_MOST];
  uint32_t nplaced;
  // the layout was read for the skin.
  bool laid;

  struct {
    skin_font score, combo, entry;
  } font;

  bool has_score, has_combo, has_entry;

  // the health bar of a legacy skin: lazer takes all of it from the skin
  // that has its back.
  const skin_texture *bar, *marker, *ki[3];
  skin_texture fill[64];
  uint32_t nfill;
  double fill_frame;
  bool marked;

  const skin_texture *keys_back, *key;
  civue_color key_text;

  // one white pixel, a white disc, and how far the song is as a pie.
  canvas_image white, disc, pie;
  uint32_t pie_size;
  float pie_shown;
  bool pie_mirrored;

  // the digits of argon's counters: 0 to 9, a dot, a percent, an x and the
  // wireframe behind them.
  canvas_image argon[14];
  bool argon_read;
  // triangles' keys.
  canvas_image key_up, key_glow;
  bool icons;

  // nothing was drawn of the play yet, and when it first is.
  bool fresh;
  double began;

  // where the transforms of the piece drawn turn it: `turn` radians about
  // `pivot`.
  float turn;
  aoku_vec2 pivot;

  double score_from, score_to, score_start;

  // lazer's LegacyDefaultComboCounter.
  uint32_t combo, combo_shown;
  bool combo_seen, rolling;
  double combo_gone, pop, bump, bumped, roll_start;
  uint32_t pop_value, roll_from;

  roll rolls[ROLLS];
  // argon's combo grows and shrinks with it, and flashes red as it breaks.
  uint32_t argon_combo;
  tween combo_scale;
  double combo_flash;

  // lazer's HealthDisplay: what it shows and its first fill.
  double health, health_last, health_first;
  bool filling;
  uint32_t fills;
  float filled;
  double bulge, flash;
  bool epic;

  // argon's health bar.
  struct {
    double bar, glow;
    float main_alpha, glow_alpha;
    double last, miss;
    bool pending;
    paint colour[2], light[2];
    // what is drawn on the gpu, and what for.
    void *pipeline, *targets[3];
    civue_texture textures[3];
    uint32_t width[3], height[3];
    float drawn[3][12];
  } argon_health;

  // triangles' health bar: its fill and how much its glow shows.
  float default_fill;
  tween default_glow[2];

  // the song progress: how far its bars went, and how busy each 200th of the
  // map is.
  float played, heard, default_heard;
  uint32_t busy[200];

  key keys[KEYS];

  // the hits shown by the meters, and where their arrows point.
  line lines[64];
  uint32_t nlines;
  tween arrow, bar_arrow;
  float floating;
  double bar_floating;

  // the leaderboard: how wide the right of its panels is, how much their
  // texts and the whole of it show, and when it next sorts itself.
  board_score *board;
  uint32_t nboard;
  bool partial, expanded, board_on;
  tween board_right, board_text, board_alpha;
  double sorted, scrolled;
  uint64_t sorted_total;
  // the guest's picture, and the way a panel of it shows it.
  uint8_t *guest;
  uint32_t guest_size;
  canvas_image face;
  float face_kx, face_ky;

  // the mods of the play, what lazer's library knows of its map, and what
  // draws the icons of mods.
  aoku_mods mods;
  const library_map *details;
  mod_select *mod_icons;
  // how fast the song went at the last frame.
  double rate;
  // the HUD_SOUND bits asked since the last call.
  uint32_t sounds;

  // the unstable rate as lazer works it out, Welford's way, and when it
  // first had a hit to count.
  uint32_t ur_count;
  double ur_mean, ur_squares, ur_valid_at;
  // when the buttons were pressed last, for the clicks a second.
  double clicks[128];
  uint32_t nclicks;
  // the results the colour hit error meter shows, newest last.
  colour_shape colours[64];
  uint32_t ncolours;
  // the presses the aim error meter shows, and its average marker for both
  // ways of putting them: where it was, where it goes and since when.
  aim aims[64];
  uint32_t naims;
  aoku_vec2 aim_average[2], aim_from[2];
  bool aim_averaged[2];
  double aim_moved[2];
  aoku_vec2 aim_last;
  bool aim_has_last;
  // the default rank display, then the legacy one, and when either was
  // last heard.
  rank_shown ranks[2];
  double rank_heard;
  // who plays and their country, empty when unknown, then their picture
  // and flag as their pieces show them.
  char player[64], country[8];
  canvas_image avatar, flag;
  char flag_of[8];

  // the performance of the play, worked out on a thread of its own.
  struct {
    pthread_t thread;
    bool running;
    volatile bool stop;
    atomic_bool done;
    aoku_beatmap map;
    aoku_mods mods;
    aoku_timed_attributes *timed;
    uint32_t ntimed;
    // the end of the last object judged, NAN before any.
    double judged;
    bool counted, valid;
    double valid_at;
    // the last worked out, and the most the map gives.
    double total, most;
    double stars;
  } pp;
};

/* ========================================================================== */
/* hud.c                                                                      */
/* ========================================================================== */

float hud_unit(const hud_frame *f);
// 0, a half or 1: where of a length an anchor is, `first` being its bit for
// the start of it.
float hud_along(uint32_t anchor, uint32_t first);
// a piece of `kind` as lazer makes it, and one more for the layout.
placed hud_made(piece kind);
void hud_add(hud *h, placed one);
// where a piece `w` by `h` of its units is drawn, with margins around it.
spot hud_put(const hud_frame *f, const placed *at, float w, float h, float left,
             float top, float right, float bottom);
// the width the piece takes when its width is relative to the surface.
float hud_wide(const hud_frame *f, const placed *at, float own);
// what is drawn next turns by `turn` radians about `pivot`, a point of the
// piece before it turns. the shift to add when the turns undo each other.
aoku_vec2 hud_turn(hud *h, float turn, aoku_vec2 pivot);
// the turns of the piece drawn again.
void hud_unturn(hud *h);
// where a point of the piece before it turns ends up.
aoku_vec2 hud_turned(const hud *h, aoku_vec2 at);

// a rectangle of the piece, in its units.
civue_rect hud_rect(spot s, float x, float y, float w, float tall);
// a color over what is under it, or added to it.
void hud_fill(hud *h, civue_rect r, civue_color c, bool added);
void hud_round(hud *h, civue_rect r, float radius, civue_color c);
// an image of the canvas over `r`, mirrored with it.
void hud_image(hud *h, const canvas_image *image, civue_rect r, civue_color c,
               bool added);
// text standing upright, its point `ax`, `ay` at `at` of the piece.
float hud_text(hud *h, const char *text, aoku_vec2 at, float ax, float ay,
               canvas_style style, civue_color color);
// text with the top left of its line at `x`, `y` of the piece, upright
// however the piece is mirrored.
void hud_text_in(hud *h, spot s, float x, float y, const char *text,
                 canvas_style style, civue_color color);

double hud_roll_at(const roll *r, double time);
void hud_roll_to(roll *r, double time, double to, double length, ease kind);
civue_color hud_paint_at(const paint pair[2], double time);
// heads for `to`, then for `then` when its length is over 0.
void hud_paint_to(paint pair[2], double time, civue_color to, double length,
                  ease kind, civue_color then, double then_length,
                  ease then_kind);

// lazer's OsuColour.ForHitResult.
uint32_t hud_result_rgb(aoku_result r);
// lazer's IsHit, which flashes the health.
bool hud_landed(aoku_result r);
// the score as it is shown, classic or not.
uint64_t hud_display(const hud *h, const hud_frame *f, uint64_t total);
// a number with its thousands apart.
void hud_grouped(char *out, size_t size, uint64_t n);
// how far the play is between the first and the last object: under 0 in
// the intro, its part of the intro.
double hud_progress(const hud *h, const hud_frame *f, bool *intro);
// lazer's HealthDisplay: the health it shows, filling as the play starts.
void hud_health(hud *h, const aoku_play *p, const hud_frame *f);
// the pp of the play so far and whether they are known yet.
void hud_pp(hud *h, const aoku_play *p, const hud_frame *f);
// what a piece keeps from a frame to the next.
piece_live *hud_live(hud *h, const placed *at);
// the number a piece rolls to `to` over `length`, from it at first.
double hud_rolled(hud *h, const placed *at, double time, double to,
                  double length, ease kind);
// the accuracy an accuracy counter shows, as it is set to.
double hud_accuracy(const aoku_play *p, const placed *at);
uint32_t hud_digit_count(uint64_t n);
// as many wireframes of digits.
void hud_wire(char *out, size_t size, uint32_t count);
// lazer's FontAdjustableSkinComponent: the style of its text at `size`.
canvas_style hud_font(const placed *at, float size);
// what the color of a hit is the same as, from lazer's results.
uint32_t hud_judgement_rgb(aoku_result r);
// the keys pressed and let go, for every kind of counter of them.
void hud_keys(hud *h, const aoku_play *p, double time);
// lazer's SongProgressInfo: the time played and the time left.
void hud_times(const hud *h, const hud_frame *f, char *played, char *left,
               size_t size);

/* ========================================================================== */
/* hud_legacy.c                                                               */
/* ========================================================================== */

void legacy_load(hud *h);
void legacy_layout(hud *h, bool global);
void legacy_restart(hud *h);
void legacy_judged(hud *h, const aoku_judgement *j);
void legacy_draw(hud *h, const aoku_play *p, const hud_frame *f,
                 const placed *at);

/* ========================================================================== */
/* hud_argon.c                                                                */
/* ========================================================================== */

// reads the digits of its counters, once: before a frame for a skin of
// lazer, when one is first written otherwise.
void argon_glyphs(hud *h);
void argon_layout(hud *h, bool global);
void argon_restart(hud *h);
void argon_judged(hud *h, const aoku_play *p, const aoku_judgement *j);
void argon_free(hud *h);
void argon_flash(hud *h, double time);
void argon_draw(hud *h, const aoku_play *p, const hud_frame *f,
                const placed *at);
aoku_vec2 argon_counter_size(hud *h, const argon_counter *c, float k);
void argon_counter_draw(hud *h, spot s, float x, float y, float wide,
                        const argon_counter *c);

/* ========================================================================== */
/* hud_triangles.c                                                            */
/* ========================================================================== */

void triangles_layout(hud *h, const hud_frame *f, bool global);
void triangles_restart(hud *h);
void triangles_judged(hud *h, const aoku_judgement *j);
void triangles_flash(hud *h, double time);
void triangles_draw(hud *h, const aoku_play *p, const hud_frame *f,
                    const placed *at);

/* ========================================================================== */
/* hud_shared.c                                                               */
/* ========================================================================== */

void box_draw(hud *h, const hud_frame *f, const placed *at);
void errors_judged(hud *h, const aoku_judgement *j);
void errors_draw(hud *h, const hud_frame *f, const placed *at);
void board_restart(hud *h, const hud_frame *f);
void board_draw(hud *h, const aoku_play *p, const hud_frame *f,
                const placed *at);

/* ========================================================================== */
/* hud_counters.c: the counters a layout may add.                             */
/* ========================================================================== */

void counters_restart(hud *h);
void counters_judged(hud *h, const aoku_play *p, const aoku_judgement *j);
void counters_draw(hud *h, const aoku_play *p, const hud_frame *f,
                   const placed *at);

/* ========================================================================== */
/* hud_meters.c: the colour and aim error meters.                             */
/* ========================================================================== */

void meters_restart(hud *h);
void meters_judged(hud *h, const aoku_play *p, const aoku_judgement *j);
void meters_draw(hud *h, const hud_frame *f, const placed *at);

/* ========================================================================== */
/* hud_texts.c: the texts, pictures and mods a layout may add.                */
/* ========================================================================== */

void texts_free(hud *h);
void texts_draw(hud *h, const hud_frame *f, const placed *at);

#endif

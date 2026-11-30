#ifndef AOKU_LIBRARY_H
#define AOKU_LIBRARY_H

#include "storage.h"

#include <stdint.h>

typedef struct {
  // what its files are named in the store, empty when it has none.
  char map[65], audio[65], background[65];
  // what lazer knows it by: its id, and the md5 a replay names it with.
  uint8_t id[16];
  char md5[33];
  // the set it is of, sets being numbered as they come.
  uint32_t set;
  char *title, *artist, *difficulty, *mapper;
  double stars;
  // lazer's BeatmapOnlineStatus: -4 is modified here, -3 unknown, -2 the
  // graveyard, -1 in progress, 0 pending, 1 ranked, 2 approved, 3
  // qualified, 4 loved.
  int32_t status;
  // milliseconds of it, and its most common beats a minute.
  double length, bpm;
  float circle_size, approach_rate, overall, drain;
  // when its set came to lazer, in seconds since 1970.
  int64_t added;
  // milliseconds the player moved it by, in lazer.
  double offset;
  // the id of its set, and what the website knows both by, -1 for nothing.
  uint8_t set_id[16];
  int32_t online_id, set_online_id;
  // who mapped it, by the website's id.
  int64_t author_id;
  char *source, *tags;
  // the tags players gave it on the website, one a line.
  char *user_tags;
  // seconds since 1970 it was last played, its set ranked and submitted, 0
  // for never.
  int64_t played, ranked, submitted;
  // lazer hides it, or deletes its set. both are kept to be undone.
  bool hidden, deleted;
} library_map;

// a collection of beatmaps, by the md5 of each.
typedef struct {
  uint8_t id[16];
  char *name;
  char (*md5s)[33];
  uint32_t count;
} library_collection;

// mods the player kept under a name.
typedef struct {
  uint8_t id[16];
  char *name, *description;
  // the json of lazer's mods.
  char *mods;
} library_preset;

// a file of the skin, its name in small letters with / between folders.
typedef struct {
  char *name;
  char hash[65];
} library_file;

// keys held together and what they do, as lazer keeps them: `keys` are of
// its InputKey, `action` of its GlobalAction, or of its OsuAction when
// `ruleset`.
typedef struct {
  uint16_t keys[4];
  uint8_t nkeys;
  bool ruleset;
  int32_t action;
} library_binding;

// a binding of the game or of any ruleset, as lazer keeps it: `keys` are of
// its InputKey, none when the action is bound to nothing. `action` is of its
// GlobalAction when `ruleset` is empty, else of the actions of the ruleset
// of that short name, in its layout `variant`.
typedef struct {
  uint8_t id[16];
  char ruleset[32];
  int32_t variant, action;
  uint16_t keys[8];
  uint8_t nkeys;
} library_key_binding;

// a setting of a ruleset, by its short name.
typedef struct {
  char *ruleset, *key, *value;
} library_setting;

// a skin of the list lazer chooses from. `builtin` is one of lazer's own,
// which are `protected` from being changed.
typedef struct {
  uint8_t id[16];
  char *name, *creator;
  bool protected, builtin;
} library_skin;

// which of lazer's skins the one in use is made as. one the player added is
// a legacy one unless it was copied from another of these.
typedef enum : uint8_t {
  LIBRARY_SKIN_ARGON,
  LIBRARY_SKIN_ARGON_PRO,
  LIBRARY_SKIN_TRIANGLES,
  LIBRARY_SKIN_CLASSIC,
  LIBRARY_SKIN_RETRO,
  LIBRARY_SKIN_LEGACY,
} library_skin_kind;

typedef struct {
  // in the order of their sets, then in the order a set has them.
  library_map *maps;
  uint32_t nmaps, nsets;
  // the files of the skin in use, none when it is one of lazer's own.
  library_file *skin;
  uint32_t nskin;
  // the skin in use is one the player added, not one of lazer's own.
  bool skin_added;
  library_skin_kind skin_kind;
  // those of the game and of the osu! ruleset in its first layout, that
  // bind keys. they are made again from key_bindings as those change.
  library_binding *bindings;
  uint32_t nbindings;
  // every binding of every ruleset, in the order lazer keeps them.
  library_key_binding *key_bindings;
  uint32_t nkey_bindings;
  // how the player set each ruleset, in its first layout.
  library_setting *settings;
  uint32_t nsettings;
  // lazer's own in the order it shows them, then the others by their names.
  library_skin *skins;
  uint32_t nskins;
  // who plays, as the last score of that name says. a guest when unknown.
  char user[64], country[8];
  int64_t user_id;
  // the plays lazer kept, in no order.
  struct library_play *plays;
  uint32_t nplays;
  // in the order realm sorts their names.
  library_collection *collections;
  uint32_t ncollections;
  // those of the osu! ruleset, by their names too.
  library_preset *presets;
  uint32_t npresets;
} library;

// lazer's HitResult, in its order, as its scores name them.
typedef enum : uint8_t {
  LIBRARY_HIT_NONE,
  LIBRARY_HIT_MISS,
  LIBRARY_HIT_MEH,
  LIBRARY_HIT_OK,
  LIBRARY_HIT_GOOD,
  LIBRARY_HIT_GREAT,
  LIBRARY_HIT_PERFECT,
  LIBRARY_HIT_SMALL_TICK_MISS,
  LIBRARY_HIT_SMALL_TICK_HIT,
  LIBRARY_HIT_LARGE_TICK_MISS,
  LIBRARY_HIT_LARGE_TICK_HIT,
  LIBRARY_HIT_SMALL_BONUS,
  LIBRARY_HIT_LARGE_BONUS,
  LIBRARY_HIT_IGNORE_MISS,
  LIBRARY_HIT_IGNORE_HIT,
  LIBRARY_HIT_COMBO_BREAK,
  LIBRARY_HIT_SLIDER_TAIL_HIT,
  LIBRARY_HIT_COUNT,
} library_hit;

// what lazer's json names each of them.
extern const char *const LIBRARY_HITS[LIBRARY_HIT_COUNT];

// a play lazer kept of a beatmap, as its leaderboard shows it.
typedef struct library_play {
  // which of the maps it is of.
  uint32_t map;
  uint64_t total;
  double accuracy;
  uint32_t max_combo;
  // lazer's ScoreRank: -1 is F, 0 is D, 4 is S, 5 SH, 6 X, 7 XH.
  int32_t rank;
  // seconds since 1970.
  int64_t date;
  uint32_t misses;
  char user[32], country[4];
  int64_t user_id;
  // the acronyms of its mods.
  char mods[8][4];
  uint8_t nmods;
  // every hit was the best there is.
  bool perfect;
  // what was judged and the most there was to get, by library_hit.
  uint32_t statistics[LIBRARY_HIT_COUNT], maximum[LIBRARY_HIT_COUNT];
  // its mods as lazer keeps them, a json list, nullptr for none. it goes
  // with the plays.
  char *mods_json;
  // the replay of it in the store, empty when it has none.
  char replay[65];
  // its pp, NAN when lazer kept none, and LegacyTotalScore, 0 for none.
  double pp;
  uint64_t legacy_total;
  // lazer's IsLegacyScore, and its ids on the website, -1 for none.
  bool legacy;
  int64_t online_id, legacy_online_id;
  uint8_t id[16];
} library_play;

// a play to keep, with what lazer counts of it.
typedef struct {
  const library_map *map;
  uint64_t total;
  double accuracy;
  uint32_t combo, max_combo;
  // lazer's ScoreRank: 0 is D, 4 is S, 5 SH, 6 X, 7 XH.
  int32_t rank;
  // seconds since 1970.
  int64_t date;
  // the score before the mods multiplied it, and the mods as lazer keeps
  // them: a json list, nullptr or empty for none, and their legacy bits.
  uint64_t total_without_mods;
  const char *mods;
  uint32_t legacy_mods;
  // what was judged and the most there was to get, by the names of lazer.
  uint32_t great, ok, meh, miss;
  uint32_t tick_hit, tick_miss, tail_hit, spin, spin_bonus;
  uint32_t small_tick_hit, small_tick_miss;
  uint32_t ignore_hit, ignore_miss;
  uint32_t max_great, max_tick, max_tail, max_spin, max_spin_bonus;
  uint32_t max_small_tick, max_ignore;
  // the replay, in the store already.
  char replay[65];
} library_score;

// what lazer keeps in its database: the beatmaps of the osu! ruleset of sets
// not being deleted, the skin, the keys, who plays, the collections and the
// presets of mods. false when it cannot be read. a library may be empty.
bool library_load(library *l, const storage *s);
// reads the plays again, after one was kept.
void library_read_plays(library *l, const storage *s);
void library_free(library *l);
// the map a set is known by, its first as for lazer.
[[gnu::pure]] const library_map *library_first(const library *l, uint32_t set);
// what a file of the skin is named in the store, nullptr when it has none.
// `name` in small letters.
[[gnu::pure]] const char *library_skin_file(const library *l, const char *name);
// the files of the set of `m`, to be freed with library_files_free. nullptr
// when it has none.
library_file *library_set_files(const storage *s, const library_map *m,
                                uint32_t *count);
void library_files_free(library_file *files, uint32_t count);
// what the file named `name`, in small letters, is in the store.
[[gnu::pure]] const char *library_file_named(const library_file *files,
                                             uint32_t count, const char *name);
// what `key` of the osu! ruleset is set to, nullptr when it is not set.
[[gnu::pure]] const char *library_setting_of(const library *l, const char *key);
// the same for the ruleset of the short name `ruleset`: osu, taiko, fruits
// or mania.
[[gnu::pure]] const char *
library_ruleset_setting(const library *l, const char *ruleset, const char *key);
// sets `key` of a ruleset to `value`, written as lazer writes it, and makes
// the setting when there is none yet.
bool library_set_ruleset_setting(library *l, const storage *s,
                                 const char *ruleset, const char *key,
                                 const char *value);

// an id as lazer writes it in game.ini, 8-4-4-4-12 small digits.
void library_id_text(const uint8_t id[16], char out[37]);
// reads an id written so, false when `text` is none.
bool library_id_parse(const char *text, uint8_t out[16]);

// the counts of a json of lazer's statistics, by library_hit, none of them
// without one.
void library_counts(const char *json, uint32_t out[LIBRARY_HIT_COUNT]);
// the acronyms of a json of lazer's mods, at most eight. returns how many.
uint8_t library_acronyms(const char *json, char out[8][4]);
// the json lazer keeps of what was judged, and of the most there was.
void library_statistics(const library_score *sc, bool maximum, char *out,
                        size_t size);
// the same as counts by library_hit.
void library_score_counts(const library_score *sc,
                          uint32_t statistics[LIBRARY_HIT_COUNT],
                          uint32_t maximum[LIBRARY_HIT_COUNT]);
// adds a score to the database, as lazer does after a play, and says the
// beatmap was played. false when nothing was written.
bool library_save_score(const library *l, const storage *s,
                        const library_score *sc);
// lazer's LegacyScoreExporter: the replay of a score kept already, copied
// into the exports of the folder as `<player> playing <beatmap> (<date>)`,
// as GetDisplayTitle names both. `out` is where it went. false when
// nothing was written.
bool library_export_score(const library *l, const storage *s,
                          const library_score *sc, char *out, size_t size);
// the same for play `play` of the library, named by who played it.
bool library_export_play(const library *l, const storage *s, uint32_t play,
                         char *out, size_t size);

// what lazer's song select changes, in the database and in `l` alike. each
// is false when nothing was written.

// hides a beatmap, or shows it again.
bool library_hide(library *l, const storage *s, uint32_t map, bool hidden);
// shows again every beatmap of a set that was hidden.
bool library_restore(library *l, const storage *s, uint32_t set);
// says a beatmap was played now, or never.
bool library_mark_played(library *l, const storage *s, uint32_t map,
                         bool played);
// moves a beatmap by `offset` milliseconds, and every beatmap of its set
// that has the same song with it, as lazer's BeatmapOffsetControl does.
bool library_set_offset(library *l, const storage *s, uint32_t map,
                        double offset);
// deletes a set the way lazer does, for lazer to clean once it starts.
bool library_delete_set(library *l, const storage *s, uint32_t set);
// deletes the plays kept of a beatmap.
bool library_clear_scores(library *l, const storage *s, uint32_t map);
// deletes play `play`, as lazer's ScoreManager does: for lazer to clean
// once it starts.
bool library_delete_score(library *l, const storage *s, uint32_t play);

// reads the collections again.
void library_read_collections(library *l, const storage *s);
bool library_collection_new(library *l, const storage *s, const char *name);
bool library_collection_rename(library *l, const storage *s, uint32_t which,
                               const char *name);
bool library_collection_delete(library *l, const storage *s, uint32_t which);
// puts a beatmap in a collection, or takes it out.
bool library_collection_hold(library *l, const storage *s, uint32_t which,
                             const char *md5, bool in);
[[gnu::pure]] bool library_collection_has(const library_collection *c,
                                          const char *md5);

void library_read_presets(library *l, const storage *s);
bool library_preset_new(library *l, const storage *s, const char *name,
                        const char *description, const char *mods);
// `mods` is left as it is when nullptr.
bool library_preset_edit(library *l, const storage *s, uint32_t which,
                         const char *name, const char *description,
                         const char *mods);
bool library_preset_delete(library *l, const storage *s, uint32_t which);

// the skins, read again. the one in use is the id of game.ini's `Skin`.
void library_read_skins(library *l, const storage *s);
// the files of the skin in use read again, of the id of game.ini's `Skin`.
void library_use_skin(library *l, const storage *s);
// which of the skins has the id written as `text`, UINT32_MAX for none.
[[gnu::pure]] uint32_t library_skin_of(const library *l, const char *text);
// renames a skin and its skin.ini, as lazer does. lazer's own are not.
bool library_skin_rename(library *l, const storage *s, uint32_t which,
                         const char *name);
// deletes a skin the way lazer does, for lazer to clean once it starts.
// lazer's own are not. the one in use is then argon, for the caller to set.
bool library_skin_delete(library *l, const storage *s, uint32_t which);
// deletes every skin but lazer's own.
bool library_skins_delete_all(library *l, const storage *s);
// writes a skin as an .osk into the exports of the folder, the way lazer
// does, and where it went into `out_path`. lazer's own are not.
bool library_skin_export(const library *l, const storage *s, uint32_t which,
                         char *out_path, size_t size);

// what lazer's maintenance does to all at once. each is false when nothing
// was written, and true too when there was nothing to change.

// deletes every set but lazer's own.
bool library_delete_all_sets(library *l, const storage *s);
// deletes the video of every set.
bool library_delete_all_videos(library *l, const storage *s);
// moves every beatmap back to an offset of 0.
bool library_reset_all_offsets(library *l, const storage *s);
// shows every beatmap that was hidden.
bool library_restore_all_hidden(library *l, const storage *s);
// brings back every set being deleted. the maps and the plays are read
// again, so what pointed into them points nowhere.
bool library_undelete_all_sets(library *l, const storage *s);
bool library_delete_all_scores(library *l, const storage *s);
bool library_delete_all_collections(library *l, const storage *s);
// deletes the presets of every ruleset, or brings them back.
bool library_delete_all_presets(library *l, const storage *s);
bool library_undelete_all_presets(library *l, const storage *s);

// binds an action of key_bindings to `keys` instead, none for nothing.
// lazer keeps them in order, each once. bindings is made again.
bool library_binding_set(library *l, const storage *s, uint32_t which,
                         const uint16_t *keys, uint8_t nkeys);
// binds an action once more. `ruleset` is nullptr or empty for the game
// itself, whose bindings have no variant.
bool library_binding_add(library *l, const storage *s, const char *ruleset,
                         int32_t variant, int32_t action, const uint16_t *keys,
                         uint8_t nkeys);
bool library_binding_remove(library *l, const storage *s, uint32_t which);

#endif

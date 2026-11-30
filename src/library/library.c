#include "library.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <realm.h>
#include <stdcountof.h>
#include <stddefer.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>

// the version of the scoring lazer says a score was counted with.
static constexpr int64_t SCORE_VERSION = 30000019;
static const char CLIENT[] = "aoku-0.0.0";

/* ========================================================================== */
/* the database. it is realm's own core that reads and writes it, an object   */
/* of it lives on the thread that opened it.                                  */
/* ========================================================================== */

static realm_t *open_db(const storage *s) {
  char path[1100];

  storage_path(s, "client.realm", path, sizeof path);

  // realm makes the file it is asked for when there is none.
  if (access(path, R_OK | W_OK)) {
    return nullptr;
  }

  realm_config_t *config = realm_config_new();

  realm_config_set_path(config, path);
  // a file of an older lazer stays readable by it, rather than made new.
  realm_config_set_disable_format_upgrade(config, true);
  realm_config_set_automatic_change_notifications(config, false);
  realm_config_set_cached(config, false);

  realm_t *r = realm_open(config);

  realm_release(config);

  if (!r) {
    realm_clear_last_error();
  }

  return r;
}

static void close_db(realm_t *r) {
  realm_close(r);
  realm_release(r);
}

static bool class_of(const realm_t *r, const char *name,
                     realm_class_key_t *key) {
  realm_class_info_t info;
  bool found = false;

  if (!realm_find_class(r, name, &found, &info) || !found) {
    realm_clear_last_error();
    return false;
  }

  *key = info.key;
  return true;
}

static realm_property_key_t prop(const realm_t *r, realm_class_key_t class,
                                 const char *name) {
  realm_property_info_t info;
  bool found = false;

  if (!realm_find_property(r, class, name, &found, &info) || !found) {
    realm_clear_last_error();
    return RLM_INVALID_PROPERTY_KEY;
  }

  return info.key;
}

// what an object has for a property, null when it has no such property.
static realm_value_t get(const realm_object_t *o, realm_property_key_t p) {
  realm_value_t v = {.type = RLM_TYPE_NULL};

  if (!o || p == RLM_INVALID_PROPERTY_KEY || !realm_get_value(o, p, &v)) {
    realm_clear_last_error();
    v.type = RLM_TYPE_NULL;
  }

  return v;
}

static bool flag(const realm_object_t *o, realm_property_key_t p) {
  realm_value_t v = get(o, p);

  return v.type == RLM_TYPE_BOOL && v.boolean;
}

static char *text(const realm_object_t *o, realm_property_key_t p) {
  realm_value_t v = get(o, p);

  return v.type == RLM_TYPE_STRING ? strndup(v.string.data, v.string.size)
                                   : strdup("");
}

// a list of texts, one a line.
static char *lines(realm_object_t *o, realm_property_key_t p) {
  realm_list_t *list = o ? realm_get_list(o, p) : nullptr;
  size_t n = 0, len = 0;
  char *out = nullptr;

  if (list) {
    realm_list_size(list, &n);
  }

  for (size_t i = 0; i < n; i++) {
    realm_value_t v;

    if (!realm_list_get(list, i, &v) || v.type != RLM_TYPE_STRING ||
        !v.string.size) {
      continue;
    }

    char *grown = realloc(out, len + v.string.size + 2);

    if (!grown) {
      break;
    }

    out = grown;

    if (len) {
      out[len++] = '\n';
    }

    memcpy(out + len, v.string.data, v.string.size);
    len += v.string.size;
    out[len] = 0;
  }

  realm_release(list);
  realm_clear_last_error();
  return out ? out : strdup("");
}

// a hash of `len` digits, empty when it is not one.
static void digits(const realm_object_t *o, realm_property_key_t p, char *out,
                   size_t len) {
  realm_value_t v = get(o, p);

  out[0] = 0;

  if (v.type == RLM_TYPE_STRING && v.string.size == len) {
    memcpy(out, v.string.data, len);
    out[len] = 0;
  }
}

// a number lazer keeps as a double or a float, 0 when it has none.
static double number(const realm_object_t *o, realm_property_key_t p) {
  realm_value_t v = get(o, p);

  return v.type == RLM_TYPE_DOUBLE  ? v.dnum
         : v.type == RLM_TYPE_FLOAT ? (double)v.fnum
         : v.type == RLM_TYPE_INT   ? (double)v.integer
                                    : 0;
}

static bool same(realm_value_t v, const char *text) {
  return v.type == RLM_TYPE_STRING && v.string.size == strlen(text) &&
         !memcmp(v.string.data, text, v.string.size);
}

static realm_value_t string_of(const char *text) {
  return (realm_value_t){.string = {text, strlen(text)},
                         .type = RLM_TYPE_STRING};
}

static realm_value_t int_of(int64_t n) {
  return (realm_value_t){.integer = n, .type = RLM_TYPE_INT};
}

/* ========================================================================== */
/* the beatmaps.                                                              */
/* ========================================================================== */

typedef struct {
  realm_t *r;
  library *l;
  realm_property_key_t set_deleted, set_protected, set_files, set_beatmaps;
  realm_property_key_t map_id, map_ruleset, map_metadata, map_difficulty;
  realm_property_key_t map_hash, map_md5, map_hidden, map_stars, map_settings;
  realm_property_key_t meta_title, meta_artist, meta_audio, meta_background;
  realm_property_key_t usage_file, usage_name, file_hash, offset;
  realm_property_key_t map_status, map_length, map_bpm, map_settings_of;
  realm_property_key_t meta_author, user_name, set_added;
  realm_property_key_t size, approach, overall, drain;
  realm_property_key_t map_online, map_played, set_id, set_online;
  realm_property_key_t set_ranked, set_submitted, meta_source, meta_tags;
  realm_property_key_t meta_user_tags;
  realm_property_key_t user_id;
  // what the set being read is: when it came to lazer, its ids, when it was
  // ranked and submitted.
  int64_t added, ranked, submitted;
  uint8_t id[16];
  int32_t online;
  // the object of the osu! ruleset.
  realm_object_key_t osu;
  bool failed;
} reader;

// names are kept as lazer compares them: whatever the case, and whichever
// way the slashes lean.
static void fold(char *name) {
  for (char *c = name; *c; c++) {
    *c = *c == '\\' ? '/' : (char)tolower((unsigned char)*c);
  }
}

// the files a list of usages names, to be freed with free_files. the names
// are folded unless `as_named`.
static library_file *named_files(reader *rd, realm_list_t *list,
                                 uint32_t *count, bool as_named) {
  size_t n = 0;

  *count = 0;

  if (!list || !realm_list_size(list, &n) || !n) {
    realm_clear_last_error();
    return nullptr;
  }

  library_file *files = calloc(n, sizeof *files);

  for (size_t i = 0; files && i < n; i++) {
    realm_object_t *usage = realm_list_get_linked_object(list, i);
    realm_object_t *file =
      usage ? realm_get_linked_object(usage, rd->usage_file) : nullptr;
    library_file *f = &files[*count];

    f->name = text(usage, rd->usage_name);
    digits(file, rd->file_hash, f->hash, 64);
    realm_release(file);
    realm_release(usage);

    if (f->name && f->hash[0]) {
      if (!as_named) {
        fold(f->name);
      }

      (*count)++;
    }
    else {
      free(f->name);
    }
  }

  realm_clear_last_error();
  return files;
}

static library_file *files_of(reader *rd, realm_list_t *list, uint32_t *count) {
  return named_files(rd, list, count, false);
}

static void free_files(library_file *files, uint32_t count) {
  for (uint32_t i = 0; i < count; i++) {
    free(files[i].name);
  }

  free(files);
}

static const char *hash_named(const library_file *files, uint32_t count,
                              const char *name) {
  for (uint32_t i = 0; i < count; i++) {
    if (!strcmp(files[i].name, name)) {
      return files[i].hash;
    }
  }

  return nullptr;
}

// the hash of the file a beatmap names, among those of its set.
static void find_file(const library_file *files, uint32_t count,
                      const realm_object_t *meta, realm_property_key_t p,
                      char out[65]) {
  char *name = text(meta, p);

  out[0] = 0;

  if (name && name[0]) {
    fold(name);

    const char *hash = hash_named(files, count, name);

    if (hash) {
      memcpy(out, hash, 65);
    }
  }

  free(name);
}

static bool add_map(reader *rd, realm_object_t *map, const library_file *files,
                    uint32_t nfiles) {
  library *l = rd->l;
  realm_value_t ruleset = get(map, rd->map_ruleset);
  realm_value_t id = get(map, rd->map_id);
  char hash[65];

  digits(map, rd->map_hash, hash, 64);

  if (ruleset.type != RLM_TYPE_LINK || ruleset.link.target != rd->osu ||
      id.type != RLM_TYPE_UUID || !hash[0]) {
    return false;
  }

  realm_object_t *meta = realm_get_linked_object(map, rd->map_metadata);

  if (!meta) {
    realm_clear_last_error();
    return false;
  }

  defer realm_release(meta);

  if (!(l->nmaps & (l->nmaps + 1))) {
    library_map *grown =
      realloc(l->maps, (size_t)(l->nmaps * 2 + 2) * sizeof *grown);

    if (!grown) {
      rd->failed = true;
      return false;
    }

    l->maps = grown;
  }

  library_map *m = &l->maps[l->nmaps];
  realm_object_t *settings = realm_get_linked_object(map, rd->map_settings);
  realm_value_t stars = get(map, rd->map_stars);
  realm_value_t offset = get(settings, rd->offset);

  realm_release(settings);
  realm_clear_last_error();

  realm_object_t *author = realm_get_linked_object(meta, rd->meta_author);
  realm_object_t *hard = realm_get_linked_object(map, rd->map_settings_of);
  realm_value_t status = get(map, rd->map_status);
  realm_value_t online = get(map, rd->map_online);
  realm_value_t played = get(map, rd->map_played);
  realm_value_t author_id = get(author, rd->user_id);

  *m = (library_map){
    .set = l->nsets,
    .title = text(meta, rd->meta_title),
    .artist = text(meta, rd->meta_artist),
    .difficulty = text(map, rd->map_difficulty),
    .mapper = text(author, rd->user_name),
    .stars = stars.type == RLM_TYPE_DOUBLE ? stars.dnum : 0,
    .offset = offset.type == RLM_TYPE_DOUBLE ? offset.dnum : 0,
    .status = status.type == RLM_TYPE_INT ? (int32_t)status.integer : -3,
    .length = number(map, rd->map_length),
    .bpm = number(map, rd->map_bpm),
    .circle_size = (float)number(hard, rd->size),
    .approach_rate = (float)number(hard, rd->approach),
    .overall = (float)number(hard, rd->overall),
    .drain = (float)number(hard, rd->drain),
    .added = rd->added,
    .online_id = online.type == RLM_TYPE_INT ? (int32_t)online.integer : -1,
    .set_online_id = rd->online,
    .author_id = author_id.type == RLM_TYPE_INT ? author_id.integer : 0,
    .source = text(meta, rd->meta_source),
    .tags = text(meta, rd->meta_tags),
    .user_tags = lines(meta, rd->meta_user_tags),
    .played = played.type == RLM_TYPE_TIMESTAMP ? played.timestamp.seconds : 0,
    .ranked = rd->ranked,
    .submitted = rd->submitted,
    .hidden = flag(map, rd->map_hidden),
  };
  memcpy(m->set_id, rd->id, 16);
  realm_release(author);
  realm_release(hard);
  realm_clear_last_error();
  memcpy(m->map, hash, 65);
  memcpy(m->id, id.uuid.bytes, 16);
  digits(map, rd->map_md5, m->md5, 32);
  find_file(files, nfiles, meta, rd->meta_audio, m->audio);
  find_file(files, nfiles, meta, rd->meta_background, m->background);
  l->nmaps++;
  return true;
}

static void add_set(reader *rd, realm_object_t *set) {
  // a protected set is lazer's own, the music of its opening.
  if (flag(set, rd->set_deleted) || flag(set, rd->set_protected)) {
    return;
  }

  realm_list_t *maps = realm_get_list(set, rd->set_beatmaps);
  realm_list_t *usages = realm_get_list(set, rd->set_files);
  realm_value_t added = get(set, rd->set_added);
  realm_value_t ranked = get(set, rd->set_ranked);
  realm_value_t submitted = get(set, rd->set_submitted);
  realm_value_t id = get(set, rd->set_id);
  realm_value_t online = get(set, rd->set_online);

  rd->added = added.type == RLM_TYPE_TIMESTAMP ? added.timestamp.seconds : 0;
  rd->ranked = ranked.type == RLM_TYPE_TIMESTAMP ? ranked.timestamp.seconds : 0;
  rd->submitted =
    submitted.type == RLM_TYPE_TIMESTAMP ? submitted.timestamp.seconds : 0;
  rd->online = online.type == RLM_TYPE_INT ? (int32_t)online.integer : -1;
  memset(rd->id, 0, sizeof rd->id);

  if (id.type == RLM_TYPE_UUID) {
    memcpy(rd->id, id.uuid.bytes, 16);
  }

  uint32_t nfiles;
  library_file *files = files_of(rd, usages, &nfiles);
  size_t n = 0;
  bool any = false;

  if (maps) {
    realm_list_size(maps, &n);
  }

  for (size_t i = 0; i < n && !rd->failed; i++) {
    realm_object_t *map = realm_list_get_linked_object(maps, i);

    if (map) {
      any = add_map(rd, map, files, nfiles) || any;
      realm_release(map);
    }
  }

  if (any) {
    rd->l->nsets++;
  }

  free_files(files, nfiles);
  realm_release(usages);
  realm_release(maps);
  realm_clear_last_error();
}

static bool read_maps(reader *rd) {
  realm_t *r = rd->r;
  realm_class_key_t sets, maps, metadata, rulesets, usages, files, settings;
  realm_class_key_t users, hard;

  if (!class_of(r, "BeatmapSet", &sets) || !class_of(r, "Beatmap", &maps) ||
      !class_of(r, "BeatmapMetadata", &metadata) ||
      !class_of(r, "Ruleset", &rulesets) ||
      !class_of(r, "RealmNamedFileUsage", &usages) ||
      !class_of(r, "File", &files)) {
    return false;
  }

  rd->set_deleted = prop(r, sets, "DeletePending");
  rd->set_protected = prop(r, sets, "Protected");
  rd->set_files = prop(r, sets, "Files");
  rd->set_beatmaps = prop(r, sets, "Beatmaps");
  rd->map_id = prop(r, maps, "ID");
  rd->map_ruleset = prop(r, maps, "Ruleset");
  rd->map_metadata = prop(r, maps, "Metadata");
  rd->map_difficulty = prop(r, maps, "DifficultyName");
  rd->map_hash = prop(r, maps, "Hash");
  rd->map_md5 = prop(r, maps, "MD5Hash");
  rd->map_hidden = prop(r, maps, "Hidden");
  rd->map_stars = prop(r, maps, "StarRating");
  rd->map_settings = prop(r, maps, "UserSettings");
  rd->meta_title = prop(r, metadata, "Title");
  rd->meta_artist = prop(r, metadata, "Artist");
  rd->meta_audio = prop(r, metadata, "AudioFile");
  rd->meta_background = prop(r, metadata, "BackgroundFile");
  rd->usage_file = prop(r, usages, "File");
  rd->usage_name = prop(r, usages, "Filename");
  rd->file_hash = prop(r, files, "Hash");
  rd->set_added = prop(r, sets, "DateAdded");
  rd->map_status = prop(r, maps, "Status");
  rd->map_length = prop(r, maps, "Length");
  rd->map_bpm = prop(r, maps, "BPM");
  rd->map_settings_of = prop(r, maps, "Difficulty");
  rd->meta_author = prop(r, metadata, "Author");
  rd->map_online = prop(r, maps, "OnlineID");
  rd->map_played = prop(r, maps, "LastPlayed");
  rd->set_id = prop(r, sets, "ID");
  rd->set_online = prop(r, sets, "OnlineID");
  rd->set_ranked = prop(r, sets, "DateRanked");
  rd->set_submitted = prop(r, sets, "DateSubmitted");
  rd->meta_source = prop(r, metadata, "Source");
  rd->meta_tags = prop(r, metadata, "Tags");
  rd->meta_user_tags = prop(r, metadata, "UserTags");
  rd->user_name = RLM_INVALID_PROPERTY_KEY;
  rd->user_id = RLM_INVALID_PROPERTY_KEY;

  if (class_of(r, "RealmUser", &users)) {
    rd->user_name = prop(r, users, "Username");
    rd->user_id = prop(r, users, "OnlineID");
  }

  if (class_of(r, "BeatmapDifficulty", &hard)) {
    rd->size = prop(r, hard, "CircleSize");
    rd->approach = prop(r, hard, "ApproachRate");
    rd->overall = prop(r, hard, "OverallDifficulty");
    rd->drain = prop(r, hard, "DrainRate");
  }

  rd->offset = class_of(r, "BeatmapUserSettings", &settings)
                 ? prop(r, settings, "Offset")
                 : RLM_INVALID_PROPERTY_KEY;

  bool found = false;
  realm_object_t *osu =
    realm_object_find_with_primary_key(r, rulesets, string_of("osu"), &found);

  if (!osu || !found) {
    realm_clear_last_error();
    return true;
  }

  rd->osu = realm_object_get_key(osu);
  realm_release(osu);

  realm_results_t *all = realm_object_find_all(r, sets);
  size_t n = 0;

  if (!all || !realm_results_count(all, &n)) {
    realm_clear_last_error();
    realm_release(all);
    return false;
  }

  for (size_t i = 0; i < n && !rd->failed; i++) {
    realm_object_t *set = realm_results_get_object(all, i);

    if (set) {
      add_set(rd, set);
      realm_release(set);
    }
  }

  realm_release(all);
  return !rd->failed;
}

/* ========================================================================== */
/* the skin, the keys, the settings of the ruleset and who plays.             */
/* ========================================================================== */

// the 16 bytes of an id written as 8-4-4-4-12 digits.
static bool parse_id(const char *text, uint8_t out[16]) {
  uint32_t n = 0;

  for (const char *c = text; *c; c++) {
    if (*c == '-') {
      continue;
    }

    if (!isxdigit((unsigned char)*c) || n >= 32) {
      return false;
    }

    uint8_t digit = (uint8_t)(isdigit((unsigned char)*c)
                                ? *c - '0'
                                : tolower((unsigned char)*c) - 'a' + 10);

    out[n / 2] = (uint8_t)(n & 1 ? out[n / 2] | digit : digit << 4);
    n++;
  }

  return n == 32;
}

static void read_skin(reader *rd, const storage *s) {
  // files written before realm kept ids as they read had .net's order: the
  // first three groups backwards.
  static const uint8_t OLD[16] = {3, 2, 1,  0,  5,  4,  7,  6,
                                  8, 9, 10, 11, 12, 13, 14, 15};
  realm_t *r = rd->r;
  realm_class_key_t skins;
  char id[64];
  uint8_t bytes[16];

  if (!storage_setting(s, "game.ini", "Skin", id, sizeof id) ||
      !parse_id(id, bytes) || !class_of(r, "Skin", &skins)) {
    return;
  }

  for (int order = 0; order < 2 && !rd->l->skin; order++) {
    realm_value_t pk = {.type = RLM_TYPE_UUID};
    bool found = false;

    for (uint32_t i = 0; i < 16; i++) {
      pk.uuid.bytes[i] = bytes[order ? OLD[i] : i];
    }

    realm_object_t *skin =
      realm_object_find_with_primary_key(r, skins, pk, &found);

    if (skin && found && !flag(skin, prop(r, skins, "DeletePending"))) {
      realm_list_t *files = realm_get_list(skin, prop(r, skins, "Files"));

      rd->l->skin = files_of(rd, files, &rd->l->nskin);
      rd->l->skin_added = !flag(skin, prop(r, skins, "Protected"));

      // the class lazer makes it with, as .net names it.
      static const struct {
        const char *class;
        library_skin_kind kind;
      } KINDS[] = {
        {".ArgonProSkin,", LIBRARY_SKIN_ARGON_PRO},
        {".ArgonSkin,", LIBRARY_SKIN_ARGON},
        {".TrianglesSkin,", LIBRARY_SKIN_TRIANGLES},
        {".DefaultLegacySkin,", LIBRARY_SKIN_CLASSIC},
        {".RetroSkin,", LIBRARY_SKIN_RETRO},
      };

      char *made = text(skin, prop(r, skins, "InstantiationInfo"));

      rd->l->skin_kind = LIBRARY_SKIN_LEGACY;

      for (size_t i = 0; made && i < countof(KINDS); i++) {
        if (strstr(made, KINDS[i].class)) {
          rd->l->skin_kind = KINDS[i].kind;
        }
      }

      free(made);
      realm_release(files);
    }

    realm_release(skin);
    realm_clear_last_error();
  }
}

// files written before realm kept ids as they read had .net's order: the
// first three groups backwards.
static bool same_id(const uint8_t a[16], const uint8_t b[16]) {
  static const uint8_t OLD[16] = {3, 2, 1,  0,  5,  4,  7,  6,
                                  8, 9, 10, 11, 12, 13, 14, 15};
  bool old = true;

  for (uint32_t i = 0; old && i < 16; i++) {
    old = a[i] == b[OLD[i]];
  }

  return old || !memcmp(a, b, 16);
}

void library_id_text(const uint8_t id[16], char out[37]) {
  static const char DIGITS[] = "0123456789abcdef";
  char *at = out;

  for (uint32_t i = 0; i < 16; i++) {
    if (i == 4 || i == 6 || i == 8 || i == 10) {
      *at++ = '-';
    }

    *at++ = DIGITS[id[i] >> 4];
    *at++ = DIGITS[id[i] & 15];
  }

  *at = 0;
}

bool library_id_parse(const char *text, uint8_t out[16]) {
  return parse_id(text, out);
}

static void free_skins(library *l) {
  for (uint32_t i = 0; i < l->nskins; i++) {
    free(l->skins[i].name);
    free(l->skins[i].creator);
  }

  free(l->skins);
  l->skins = nullptr;
  l->nskins = 0;
}

// lazer's own skins, in the order its list has them.
static const char *const BUILTIN[] = {
  "cffa69de-b3e3-4dee-8563-3c4f425c05d0",
  "9fc9cf5d-0f16-4c71-8256-98868321ac43",
  "2991cfd8-2140-469a-bcb9-2ec23fbce4ad",
  "81f02cd3-eec6-4865-ac23-fae26a386187",
  "0555c76a-cc6b-4bb4-9548-df76ba72ef25",
};

static uint32_t builtin_rank(const uint8_t id[16]) {
  for (uint32_t i = 0; i < countof(BUILTIN); i++) {
    uint8_t own[16];

    if (parse_id(BUILTIN[i], own) && same_id(id, own)) {
      return i;
    }
  }

  return UINT32_MAX;
}

// .net's OrdinalIgnoreCase: by the code units, made capitals.
static int ordinal_ignore_case(const char *a, const char *b) {
  for (;; a++, b++) {
    int x = toupper((unsigned char)*a);
    int y = toupper((unsigned char)*b);

    if (x != y || !x) {
      return x - y;
    }
  }
}

typedef struct {
  library_skin skin;
  uint32_t rank, at;
} ranked_skin;

static int skin_order(const void *a, const void *b) {
  const ranked_skin *x = a;
  const ranked_skin *y = b;

  if (x->rank != y->rank) {
    return x->rank < y->rank ? -1 : 1;
  }

  int by_name = ordinal_ignore_case(x->skin.name, y->skin.name);

  return by_name ? by_name : (x->at > y->at) - (x->at < y->at);
}

static void read_skins(realm_t *r, library *l) {
  realm_class_key_t class;
  size_t n = 0;

  free_skins(l);

  if (!class_of(r, "Skin", &class)) {
    return;
  }

  realm_property_key_t id = prop(r, class, "ID");
  realm_property_key_t name = prop(r, class, "Name");
  realm_property_key_t creator = prop(r, class, "Creator");
  realm_property_key_t locked = prop(r, class, "Protected");
  realm_property_key_t deleted = prop(r, class, "DeletePending");
  realm_results_t *all = realm_object_find_all(r, class);

  if (all) {
    realm_results_count(all, &n);
  }

  ranked_skin *found = n ? calloc(n, sizeof *found) : nullptr;
  uint32_t count = 0;

  for (size_t i = 0; found && i < n; i++) {
    realm_object_t *o = realm_results_get_object(all, i);
    realm_value_t key = get(o, id);
    ranked_skin *k = &found[count];

    if (key.type == RLM_TYPE_UUID) {
      memcpy(k->skin.id, key.uuid.bytes, 16);
      k->rank = builtin_rank(k->skin.id);
      k->at = (uint32_t)i;
      k->skin.builtin = k->rank != UINT32_MAX;
      k->skin.protected = flag(o, locked);

      // lazer finds its own whatever they are, and lists the others that
      // are neither deleted nor protected.
      if (k->skin.builtin || (!k->skin.protected && !flag(o, deleted))) {
        k->skin.name = text(o, name);
        k->skin.creator = text(o, creator);
        count++;
      }
    }

    realm_release(o);
  }

  realm_release(all);
  realm_clear_last_error();

  if (found) {
    qsort(found, count, sizeof *found, skin_order);
  }

  l->skins = count ? calloc(count, sizeof *l->skins) : nullptr;

  for (uint32_t i = 0; i < count; i++) {
    if (l->skins) {
      l->skins[l->nskins++] = found[i].skin;
    }
    else {
      free(found[i].skin.name);
      free(found[i].skin.creator);
    }
  }

  free(found);
}

void library_read_skins(library *l, const storage *s) {
  realm_t *r = open_db(s);

  if (r) {
    read_skins(r, l);
    close_db(r);
  }
}

void library_use_skin(library *l, const storage *s) {
  realm_t *r = open_db(s);
  realm_class_key_t usages, files;

  free_files(l->skin, l->nskin);
  l->skin = nullptr;
  l->nskin = 0;
  l->skin_added = false;
  l->skin_kind = LIBRARY_SKIN_ARGON;

  if (!r) {
    return;
  }

  if (class_of(r, "RealmNamedFileUsage", &usages) &&
      class_of(r, "File", &files)) {
    reader rd = {
      .r = r,
      .l = l,
      .usage_file = prop(r, usages, "File"),
      .usage_name = prop(r, usages, "Filename"),
      .file_hash = prop(r, files, "Hash"),
    };

    read_skin(&rd, s);
  }

  close_db(r);
}

uint32_t library_skin_of(const library *l, const char *text) {
  uint8_t id[16];

  for (uint32_t i = 0; parse_id(text, id) && i < l->nskins; i++) {
    if (same_id(l->skins[i].id, id)) {
      return i;
    }
  }

  return UINT32_MAX;
}

// a key combination as lazer writes it: InputKey numbers between commas, 0
// for none.
static void parse_keys(realm_value_t v, library_key_binding *b) {
  const char *at = v.string.data;
  const char *end = at + v.string.size;

  while (at < end && b->nkeys < countof(b->keys)) {
    uint32_t key = 0;

    while (at < end && isdigit((unsigned char)*at)) {
      key = key * 10 + (uint32_t)(*at++ - '0');
    }

    if (key && key < UINT16_MAX) {
      b->keys[b->nkeys++] = (uint16_t)key;
    }

    at++;
  }
}

// the bindings that are played: those of the game, and of osu! in its first
// layout. the other rulesets and the other layouts are not played.
static void played_bindings(library *l) {
  free(l->bindings);
  l->nbindings = 0;
  l->bindings =
    calloc(l->nkey_bindings ? l->nkey_bindings : 1, sizeof *l->bindings);

  for (uint32_t i = 0; l->bindings && i < l->nkey_bindings; i++) {
    const library_key_binding *k = &l->key_bindings[i];
    library_binding b = {.ruleset = k->ruleset[0] != 0, .action = k->action};

    if (k->nkeys &&
        (!b.ruleset || (!strcmp(k->ruleset, "osu") && !k->variant))) {
      b.nkeys = k->nkeys < countof(b.keys) ? k->nkeys : countof(b.keys);
      memcpy(b.keys, k->keys, b.nkeys * sizeof *b.keys);
      l->bindings[l->nbindings++] = b;
    }
  }
}

static void read_bindings(realm_t *r, library *l) {
  realm_class_key_t class;
  size_t n = 0;

  free(l->key_bindings);
  l->key_bindings = nullptr;
  l->nkey_bindings = 0;

  if (!class_of(r, "KeyBinding", &class)) {
    played_bindings(l);
    return;
  }

  realm_property_key_t id = prop(r, class, "ID");
  realm_property_key_t ruleset = prop(r, class, "RulesetName");
  realm_property_key_t variant = prop(r, class, "Variant");
  realm_property_key_t action = prop(r, class, "Action");
  realm_property_key_t keys = prop(r, class, "KeyCombination");
  realm_results_t *all = realm_object_find_all(r, class);

  if (all) {
    realm_results_count(all, &n);
  }

  l->key_bindings = n ? calloc(n, sizeof *l->key_bindings) : nullptr;

  for (size_t i = 0; l->key_bindings && i < n; i++) {
    realm_object_t *o = realm_results_get_object(all, i);
    realm_value_t key = get(o, id);
    realm_value_t name = get(o, ruleset);
    realm_value_t which = get(o, variant);
    realm_value_t what = get(o, action);
    realm_value_t combination = get(o, keys);

    if (key.type == RLM_TYPE_UUID && what.type == RLM_TYPE_INT &&
        combination.type == RLM_TYPE_STRING) {
      library_key_binding *b = &l->key_bindings[l->nkey_bindings++];

      *b = (library_key_binding){
        .variant = which.type == RLM_TYPE_INT ? (int32_t)which.integer : 0,
        .action = (int32_t)what.integer,
      };
      memcpy(b->id, key.uuid.bytes, 16);

      if (name.type == RLM_TYPE_STRING) {
        snprintf(b->ruleset, sizeof b->ruleset, "%.*s", (int)name.string.size,
                 name.string.data);
      }

      parse_keys(combination, b);
    }

    realm_release(o);
  }

  realm_release(all);
  realm_clear_last_error();
  played_bindings(l);
}

static void read_settings(reader *rd) {
  realm_t *r = rd->r;
  library *l = rd->l;
  realm_class_key_t class;
  size_t n = 0;

  if (!class_of(r, "RulesetSetting", &class)) {
    return;
  }

  realm_property_key_t ruleset = prop(r, class, "RulesetName");
  realm_property_key_t variant = prop(r, class, "Variant");
  realm_property_key_t key = prop(r, class, "Key");
  realm_property_key_t value = prop(r, class, "Value");
  realm_results_t *all = realm_object_find_all(r, class);

  if (!all || !realm_results_count(all, &n) ||
      !(l->settings = calloc(n ? n : 1, sizeof *l->settings))) {
    realm_clear_last_error();
    realm_release(all);
    return;
  }

  for (size_t i = 0; i < n; i++) {
    realm_object_t *o = realm_results_get_object(all, i);
    realm_value_t which = get(o, variant);

    if (get(o, ruleset).type == RLM_TYPE_STRING &&
        (which.type != RLM_TYPE_INT || which.integer == 0)) {
      l->settings[l->nsettings++] =
        (library_setting){text(o, ruleset), text(o, key), text(o, value)};
    }

    realm_release(o);
  }

  realm_release(all);
}

// who plays is who lazer was signed in as: its name is in game.ini, the rest
// is in the scores it made.
static void read_user(reader *rd, const storage *s) {
  realm_t *r = rd->r;
  library *l = rd->l;
  realm_class_key_t scores, users;
  size_t n = 0;

  snprintf(l->user, sizeof l->user, "Guest");
  snprintf(l->country, sizeof l->country, "Unknown");
  l->user_id = 1;

  if (!storage_setting(s, "game.ini", "Username", l->user, sizeof l->user) ||
      !l->user[0]) {
    snprintf(l->user, sizeof l->user, "Guest");
    return;
  }

  if (!class_of(r, "Score", &scores) || !class_of(r, "RealmUser", &users)) {
    return;
  }

  realm_property_key_t user = prop(r, scores, "User");
  realm_property_key_t name = prop(r, users, "Username");
  realm_property_key_t id = prop(r, users, "OnlineID");
  realm_property_key_t country = prop(r, users, "CountryCode");
  realm_results_t *all = realm_object_find_all(r, scores);

  if (all) {
    realm_results_count(all, &n);
  }

  // the latest first, a name may have been someone else's long ago.
  for (size_t i = n; i-- > 0;) {
    realm_object_t *score = realm_results_get_object(all, i);
    realm_object_t *who =
      score ? realm_get_linked_object(score, user) : nullptr;
    realm_value_t code = get(who, country);
    realm_value_t number = get(who, id);
    bool found = same(get(who, name), l->user) && number.type == RLM_TYPE_INT;

    if (found) {
      l->user_id = number.integer;

      if (code.type == RLM_TYPE_STRING) {
        snprintf(l->country, sizeof l->country, "%.*s", (int)code.string.size,
                 code.string.data);
      }
    }

    realm_release(who);
    realm_release(score);

    if (found) {
      break;
    }
  }

  realm_release(all);
  realm_clear_last_error();
}

const char *const LIBRARY_HITS[LIBRARY_HIT_COUNT] = {
  "none",
  "miss",
  "meh",
  "ok",
  "good",
  "great",
  "perfect",
  "small_tick_miss",
  "small_tick_hit",
  "large_tick_miss",
  "large_tick_hit",
  "small_bonus",
  "large_bonus",
  "ignore_miss",
  "ignore_hit",
  "combo_break",
  "slider_tail_hit",
};

static void free_plays(library *l) {
  for (uint32_t i = 0; i < l->nplays; i++) {
    free(l->plays[i].mods_json);
  }

  free(l->plays);
  l->plays = nullptr;
  l->nplays = 0;
}

void library_counts(const char *json, uint32_t out[LIBRARY_HIT_COUNT]) {
  char key[32];

  for (uint32_t i = 0; i < LIBRARY_HIT_COUNT; i++) {
    int len = snprintf(key, sizeof key, "\"%s\":", LIBRARY_HITS[i]);
    const char *at = json ? strstr(json, key) : nullptr;

    out[i] = at ? (uint32_t)strtoul(at + len, nullptr, 10) : 0;
  }
}

uint8_t library_acronyms(const char *json, char out[8][4]) {
  uint8_t count = 0;

  for (const char *at = json; at && count < 8;) {
    at = strstr(at, "\"acronym\":\"");

    if (!at) {
      break;
    }

    at += 11;
    size_t len = strcspn(at, "\"");

    snprintf(out[count++], 4, "%.*s", (int)(len < 3 ? len : 3), at);
    at += len;
  }

  return count;
}

// the hash of the replay among the files of a score.
static void replay_of(realm_t *r, realm_object_t *score,
                      realm_property_key_t files, char out[65]) {
  realm_class_key_t usages, kept;
  size_t n = 0;

  out[0] = 0;

  if (!class_of(r, "RealmNamedFileUsage", &usages) ||
      !class_of(r, "File", &kept)) {
    return;
  }

  realm_list_t *list = realm_get_list(score, files);

  if (list && realm_list_size(list, &n) && n) {
    realm_object_t *usage = realm_list_get_linked_object(list, 0);
    realm_object_t *file =
      usage ? realm_get_linked_object(usage, prop(r, usages, "File")) : nullptr;

    digits(file, prop(r, kept, "Hash"), out, 64);
    realm_release(file);
    realm_release(usage);
  }

  realm_release(list);
  realm_clear_last_error();
}

// the plays lazer kept: of the osu! ruleset, of a beatmap as it is now, and
// not being deleted.
static void read_plays(realm_t *r, library *l) {
  realm_class_key_t scores, users, rulesets;
  size_t n = 0;

  free_plays(l);

  if (!class_of(r, "Score", &scores) || !class_of(r, "RealmUser", &users) ||
      !class_of(r, "Ruleset", &rulesets)) {
    return;
  }

  realm_property_key_t map = prop(r, scores, "BeatmapInfo");
  realm_property_key_t hash = prop(r, scores, "BeatmapHash");
  realm_property_key_t deleted = prop(r, scores, "DeletePending");
  realm_property_key_t ruleset = prop(r, scores, "Ruleset");
  realm_property_key_t total = prop(r, scores, "TotalScore");
  realm_property_key_t accuracy = prop(r, scores, "Accuracy");
  realm_property_key_t combo = prop(r, scores, "MaxCombo");
  realm_property_key_t rank = prop(r, scores, "Rank");
  realm_property_key_t date = prop(r, scores, "Date");
  realm_property_key_t user = prop(r, scores, "User");
  realm_property_key_t name = prop(r, users, "Username");
  realm_property_key_t country = prop(r, users, "CountryCode");
  realm_property_key_t user_id = prop(r, users, "OnlineID");
  realm_property_key_t statistics = prop(r, scores, "Statistics");
  realm_property_key_t maximum = prop(r, scores, "MaximumStatistics");
  realm_property_key_t mods = prop(r, scores, "Mods");
  realm_property_key_t files = prop(r, scores, "Files");
  realm_property_key_t pp = prop(r, scores, "PP");
  realm_property_key_t legacy = prop(r, scores, "IsLegacyScore");
  realm_property_key_t legacy_total = prop(r, scores, "LegacyTotalScore");
  realm_property_key_t online = prop(r, scores, "OnlineID");
  realm_property_key_t legacy_online = prop(r, scores, "LegacyOnlineID");
  realm_property_key_t score_id = prop(r, scores, "ID");
  realm_class_key_t maps;
  realm_property_key_t map_id = RLM_INVALID_PROPERTY_KEY;

  if (class_of(r, "Beatmap", &maps)) {
    map_id = prop(r, maps, "ID");
  }

  realm_results_t *all = realm_object_find_all(r, scores);

  if (all) {
    realm_results_count(all, &n);
  }

  l->plays = n ? calloc(n, sizeof *l->plays) : nullptr;

  for (size_t i = 0; l->plays && i < n; i++) {
    realm_object_t *score = realm_results_get_object(all, i);
    realm_object_t *of = score ? realm_get_linked_object(score, map) : nullptr;
    realm_object_t *who =
      score ? realm_get_linked_object(score, user) : nullptr;
    realm_value_t id = get(of, map_id);
    realm_value_t in = get(score, ruleset);
    realm_value_t at = get(score, hash);
    library_play p = {.map = UINT32_MAX};

    for (uint32_t k = 0;
         id.type == RLM_TYPE_UUID && k < l->nmaps && p.map == UINT32_MAX; k++) {
      if (!memcmp(l->maps[k].id, id.uuid.bytes, 16) &&
          same(at, l->maps[k].map)) {
        p.map = k;
      }
    }

    if (p.map != UINT32_MAX && !flag(score, deleted) &&
        in.type == RLM_TYPE_LINK) {
      realm_value_t points = get(score, total);
      realm_value_t rated = get(score, rank);
      realm_value_t when = get(score, date);
      realm_value_t named = get(who, name);
      realm_value_t code = get(who, country);
      realm_value_t uid = get(who, user_id);

      p.total = points.type == RLM_TYPE_INT ? (uint64_t)points.integer : 0;
      p.accuracy = number(score, accuracy);
      p.max_combo = (uint32_t)number(score, combo);
      p.rank = rated.type == RLM_TYPE_INT ? (int32_t)rated.integer : 0;
      p.date = when.type == RLM_TYPE_TIMESTAMP ? when.timestamp.seconds : 0;
      p.perfect = p.accuracy >= 1;
      p.user_id = uid.type == RLM_TYPE_INT ? uid.integer : 0;

      if (named.type == RLM_TYPE_STRING) {
        snprintf(p.user, sizeof p.user, "%.*s", (int)named.string.size,
                 named.string.data);
      }

      if (code.type == RLM_TYPE_STRING) {
        snprintf(p.country, sizeof p.country, "%.*s", (int)code.string.size,
                 code.string.data);
      }

      char *judged = text(score, statistics);
      char *most = text(score, maximum);
      char *worn = text(score, mods);
      realm_value_t rated_pp = get(score, pp);
      realm_value_t old = get(score, legacy_total);
      realm_value_t number_online = get(score, online);
      realm_value_t number_legacy = get(score, legacy_online);
      realm_value_t own = get(score, score_id);

      library_counts(judged, p.statistics);
      library_counts(most, p.maximum);
      p.misses = p.statistics[LIBRARY_HIT_MISS];
      p.pp = rated_pp.type == RLM_TYPE_DOUBLE ? rated_pp.dnum : NAN;
      p.legacy_total =
        old.type == RLM_TYPE_INT && old.integer > 0 ? (uint64_t)old.integer : 0;
      p.legacy = flag(score, legacy);
      p.online_id =
        number_online.type == RLM_TYPE_INT ? number_online.integer : -1;
      p.legacy_online_id =
        number_legacy.type == RLM_TYPE_INT ? number_legacy.integer : -1;

      if (own.type == RLM_TYPE_UUID) {
        memcpy(p.id, own.uuid.bytes, sizeof p.id);
      }

      replay_of(r, score, files, p.replay);
      free(most);

      p.nmods = library_acronyms(worn, p.mods);
      free(judged);

      if (worn && *worn && strcmp(worn, "[]")) {
        p.mods_json = worn;
      }
      else {
        free(worn);
      }

      l->plays[l->nplays++] = p;
    }

    realm_release(who);
    realm_release(of);
    realm_release(score);
  }

  realm_release(all);
  realm_clear_last_error();
}

void library_read_plays(library *l, const storage *s) {
  realm_t *r = open_db(s);

  if (r) {
    read_plays(r, l);
    close_db(r);
  }
}

/* ========================================================================== */
/* collections and presets of mods.                                           */
/* ========================================================================== */

static void free_collections(library *l) {
  for (uint32_t i = 0; i < l->ncollections; i++) {
    free(l->collections[i].name);
    free(l->collections[i].md5s);
  }

  free(l->collections);
  l->collections = nullptr;
  l->ncollections = 0;
}

static void free_presets(library *l) {
  for (uint32_t i = 0; i < l->npresets; i++) {
    free(l->presets[i].name);
    free(l->presets[i].description);
    free(l->presets[i].mods);
  }

  free(l->presets);
  l->presets = nullptr;
  l->npresets = 0;
}

// what a query finds, in the order realm sorts it.
static realm_results_t *query(realm_t *r, realm_class_key_t class,
                              const char *text) {
  realm_query_t *q = realm_query_parse(r, class, text, 0, nullptr);
  realm_results_t *found = q ? realm_query_find_all(q) : nullptr;

  realm_release(q);

  if (!found) {
    realm_clear_last_error();
  }

  return found;
}

static void read_collections(realm_t *r, library *l) {
  realm_class_key_t class;
  size_t n = 0;

  free_collections(l);

  if (!class_of(r, "BeatmapCollection", &class)) {
    return;
  }

  realm_property_key_t id = prop(r, class, "ID");
  realm_property_key_t name = prop(r, class, "Name");
  realm_property_key_t hashes = prop(r, class, "BeatmapMD5Hashes");
  realm_results_t *all = query(r, class, "TRUEPREDICATE SORT(Name ASC)");

  if (all) {
    realm_results_count(all, &n);
  }

  l->collections = n ? calloc(n, sizeof *l->collections) : nullptr;

  for (size_t i = 0; l->collections && i < n; i++) {
    realm_object_t *o = realm_results_get_object(all, i);
    realm_list_t *list = o ? realm_get_list(o, hashes) : nullptr;
    library_collection *c = &l->collections[l->ncollections++];
    realm_value_t key = get(o, id);
    size_t count = 0;

    if (key.type == RLM_TYPE_UUID) {
      memcpy(c->id, key.uuid.bytes, 16);
    }

    c->name = text(o, name);

    if (list) {
      realm_list_size(list, &count);
    }

    c->md5s = count ? calloc(count, sizeof *c->md5s) : nullptr;

    for (size_t k = 0; c->md5s && k < count; k++) {
      realm_value_t v;

      if (realm_list_get(list, k, &v) && v.type == RLM_TYPE_STRING &&
          v.string.size == 32) {
        memcpy(c->md5s[c->count], v.string.data, 32);
        c->md5s[c->count++][32] = 0;
      }
    }

    realm_release(list);
    realm_release(o);
  }

  realm_release(all);
  realm_clear_last_error();
}

static void read_presets(realm_t *r, library *l) {
  realm_class_key_t class;
  size_t n = 0;

  free_presets(l);

  if (!class_of(r, "ModPreset", &class)) {
    return;
  }

  realm_property_key_t id = prop(r, class, "ID");
  realm_property_key_t name = prop(r, class, "Name");
  realm_property_key_t description = prop(r, class, "Description");
  realm_property_key_t mods = prop(r, class, "Mods");
  realm_results_t *all =
    query(r, class,
          "DeletePending == false && Ruleset.ShortName == 'osu' "
          "SORT(Name ASC)");

  if (all) {
    realm_results_count(all, &n);
  }

  l->presets = n ? calloc(n, sizeof *l->presets) : nullptr;

  for (size_t i = 0; l->presets && i < n; i++) {
    realm_object_t *o = realm_results_get_object(all, i);
    library_preset *p = &l->presets[l->npresets++];
    realm_value_t key = get(o, id);

    if (key.type == RLM_TYPE_UUID) {
      memcpy(p->id, key.uuid.bytes, 16);
    }

    p->name = text(o, name);
    p->description = text(o, description);
    p->mods = text(o, mods);
    realm_release(o);
  }

  realm_release(all);
  realm_clear_last_error();
}

/* ========================================================================== */
/* the library.                                                               */
/* ========================================================================== */

bool library_load(library *l, const storage *s) {
  reader rd = {.l = l};

  *l = (library){};
  rd.r = open_db(s);

  if (!rd.r) {
    return false;
  }

  bool read = read_maps(&rd);

  if (read) {
    read_skin(&rd, s);
    read_skins(rd.r, l);
    read_bindings(rd.r, l);
    read_settings(&rd);
    read_user(&rd, s);
    read_plays(rd.r, l);
    read_collections(rd.r, l);
    read_presets(rd.r, l);
  }

  close_db(rd.r);

  if (!read) {
    library_free(l);
  }

  return read;
}

static void free_maps(library *l);

void library_free(library *l) {
  free_maps(l);
  free_plays(l);
  free_collections(l);
  free_presets(l);
  free_skins(l);

  for (uint32_t i = 0; i < l->nsettings; i++) {
    free(l->settings[i].ruleset);
    free(l->settings[i].key);
    free(l->settings[i].value);
  }

  free_files(l->skin, l->nskin);
  free(l->bindings);
  free(l->key_bindings);
  free(l->settings);
  *l = (library){};
}

const library_map *library_first(const library *l, uint32_t set) {
  // sets come in order, each with a map or more.
  uint32_t lo = 0;
  uint32_t hi = l->nmaps;

  while (lo < hi) {
    uint32_t mid = lo + (hi - lo) / 2;

    if (l->maps[mid].set < set) {
      lo = mid + 1;
    }
    else {
      hi = mid;
    }
  }

  if (lo >= l->nmaps || l->maps[lo].set != set) {
    return nullptr;
  }

  // the first lazer shows, when one is.
  for (uint32_t i = lo; i < l->nmaps && l->maps[i].set == set; i++) {
    if (!l->maps[i].hidden) {
      return &l->maps[i];
    }
  }

  return &l->maps[lo];
}

const char *library_skin_file(const library *l, const char *name) {
  return hash_named(l->skin, l->nskin, name);
}

const char *library_ruleset_setting(const library *l, const char *ruleset,
                                    const char *key) {
  for (uint32_t i = 0; i < l->nsettings; i++) {
    if (!strcmp(l->settings[i].ruleset, ruleset) &&
        !strcmp(l->settings[i].key, key)) {
      return l->settings[i].value;
    }
  }

  return nullptr;
}

const char *library_setting_of(const library *l, const char *key) {
  return library_ruleset_setting(l, "osu", key);
}

/* ========================================================================== */
/* scores.                                                                    */
/* ========================================================================== */

void library_statistics(const library_score *sc, bool maximum, char *out,
                        size_t size) {
  // every result lazer has, in its order, the ones osu! never gives at 0.
  const struct {
    const char *name;
    uint32_t count, most;
  } results[] = {
    {"none", 0, 0},
    {"miss", sc->miss, 0},
    {"meh", sc->meh, 0},
    {"ok", sc->ok, 0},
    {"good", 0, 0},
    {"great", sc->great, sc->max_great},
    {"perfect", 0, 0},
    {"small_tick_miss", sc->small_tick_miss, 0},
    {"small_tick_hit", sc->small_tick_hit, sc->max_small_tick},
    {"large_tick_miss", sc->tick_miss, 0},
    {"large_tick_hit", sc->tick_hit, sc->max_tick},
    {"small_bonus", sc->spin, sc->max_spin},
    {"large_bonus", sc->spin_bonus, sc->max_spin_bonus},
    {"ignore_miss", sc->ignore_miss, 0},
    {"ignore_hit", sc->ignore_hit, sc->max_ignore},
    {"combo_break", 0, 0},
    {"slider_tail_hit", sc->tail_hit, sc->max_tail},
  };

  size_t at = 0;

  for (size_t i = 0; i < countof(results) && at < size; i++) {
    at += (size_t)snprintf(out + at, size - at, "%s\"%s\":%u", i ? "," : "{",
                           results[i].name,
                           maximum ? results[i].most : results[i].count);
  }

  if (at < size) {
    snprintf(out + at, size - at, "}");
  }
}

void library_score_counts(const library_score *sc,
                          uint32_t statistics[LIBRARY_HIT_COUNT],
                          uint32_t maximum[LIBRARY_HIT_COUNT]) {
  for (uint32_t i = 0; i < LIBRARY_HIT_COUNT; i++) {
    statistics[i] = maximum[i] = 0;
  }

  statistics[LIBRARY_HIT_MISS] = sc->miss;
  statistics[LIBRARY_HIT_MEH] = sc->meh;
  statistics[LIBRARY_HIT_OK] = sc->ok;
  statistics[LIBRARY_HIT_GREAT] = sc->great;
  statistics[LIBRARY_HIT_SMALL_TICK_MISS] = sc->small_tick_miss;
  statistics[LIBRARY_HIT_SMALL_TICK_HIT] = sc->small_tick_hit;
  statistics[LIBRARY_HIT_LARGE_TICK_MISS] = sc->tick_miss;
  statistics[LIBRARY_HIT_LARGE_TICK_HIT] = sc->tick_hit;
  statistics[LIBRARY_HIT_SMALL_BONUS] = sc->spin;
  statistics[LIBRARY_HIT_LARGE_BONUS] = sc->spin_bonus;
  statistics[LIBRARY_HIT_IGNORE_MISS] = sc->ignore_miss;
  statistics[LIBRARY_HIT_IGNORE_HIT] = sc->ignore_hit;
  statistics[LIBRARY_HIT_SLIDER_TAIL_HIT] = sc->tail_hit;
  maximum[LIBRARY_HIT_GREAT] = sc->max_great;
  maximum[LIBRARY_HIT_SMALL_TICK_HIT] = sc->max_small_tick;
  maximum[LIBRARY_HIT_LARGE_TICK_HIT] = sc->max_tick;
  maximum[LIBRARY_HIT_SMALL_BONUS] = sc->max_spin;
  maximum[LIBRARY_HIT_LARGE_BONUS] = sc->max_spin_bonus;
  maximum[LIBRARY_HIT_IGNORE_HIT] = sc->max_ignore;
  maximum[LIBRARY_HIT_SLIDER_TAIL_HIT] = sc->max_tail;
}

static bool set(realm_object_t *o, realm_property_key_t p, realm_value_t v) {
  return o && p != RLM_INVALID_PROPERTY_KEY && realm_set_value(o, p, v, false);
}

// a new id, as lazer makes them: sixteen bytes of chance marked as such.
static realm_value_t new_id(void) {
  realm_value_t id = {.type = RLM_TYPE_UUID};

  arc4random_buf(id.uuid.bytes, 16);
  id.uuid.bytes[6] = (uint8_t)((id.uuid.bytes[6] & 0x0f) | 0x40);
  id.uuid.bytes[8] = (uint8_t)((id.uuid.bytes[8] & 0x3f) | 0x80);
  return id;
}

// the replay among the files of a score: the file, made when the store has
// none of that hash yet, and what the score names it.
static bool attach_replay(realm_t *r, realm_object_t *score,
                          realm_property_key_t list, const char *hash) {
  realm_class_key_t files, usages;
  bool found = false;

  if (!class_of(r, "File", &files) ||
      !class_of(r, "RealmNamedFileUsage", &usages)) {
    return false;
  }

  realm_object_t *file =
    realm_object_find_with_primary_key(r, files, string_of(hash), &found);

  if (!file || !found) {
    realm_clear_last_error();
    file = realm_object_create_with_primary_key(r, files, string_of(hash));
  }

  realm_list_t *named = file ? realm_get_list(score, list) : nullptr;
  realm_object_t *usage =
    named ? realm_list_insert_embedded(named, 0) : nullptr;
  realm_value_t link = {.type = RLM_TYPE_LINK};

  if (file) {
    link.link = realm_object_as_link(file);
  }

  bool attached =
    set(usage, prop(r, usages, "File"), link) &&
    set(usage, prop(r, usages, "Filename"), string_of("replay.osr"));

  realm_release(usage);
  realm_release(named);
  realm_release(file);
  return attached;
}

static bool write_score(realm_t *r, const library *l, const library_score *sc) {
  realm_class_key_t scores, maps, rulesets, users;
  realm_value_t id = {.type = RLM_TYPE_UUID};
  char statistics[512];
  char most[512];
  bool found = false;

  if (!class_of(r, "Score", &scores) || !class_of(r, "Beatmap", &maps) ||
      !class_of(r, "Ruleset", &rulesets) || !class_of(r, "RealmUser", &users)) {
    return false;
  }

  memcpy(id.uuid.bytes, sc->map->id, 16);

  realm_object_t *map = realm_object_find_with_primary_key(r, maps, id, &found);

  defer realm_release(map);

  if (!map || !found) {
    return false;
  }

  realm_object_t *ruleset =
    realm_object_find_with_primary_key(r, rulesets, string_of("osu"), &found);

  defer realm_release(ruleset);

  if (!ruleset || !found) {
    return false;
  }

  realm_object_t *score =
    realm_object_create_with_primary_key(r, scores, new_id());

  defer realm_release(score);

  if (!score) {
    return false;
  }

  realm_value_t when = {.timestamp = {sc->date, 0}, .type = RLM_TYPE_TIMESTAMP};
  realm_value_t to_map = {.link = realm_object_as_link(map),
                          .type = RLM_TYPE_LINK};
  realm_value_t to_ruleset = {.link = realm_object_as_link(ruleset),
                              .type = RLM_TYPE_LINK};
  realm_value_t accuracy = {.dnum = sc->accuracy, .type = RLM_TYPE_DOUBLE};
  realm_value_t no = {.boolean = false, .type = RLM_TYPE_BOOL};

  library_statistics(sc, false, statistics, sizeof statistics);
  library_statistics(sc, true, most, sizeof most);

  bool written =
    set(score, prop(r, scores, "BeatmapInfo"), to_map) &&
    set(score, prop(r, scores, "Ruleset"), to_ruleset) &&
    set(score, prop(r, scores, "ClientVersion"), string_of(CLIENT)) &&
    set(score, prop(r, scores, "BeatmapHash"), string_of(sc->map->map)) &&
    set(score, prop(r, scores, "Hash"), string_of(sc->replay)) &&
    set(score, prop(r, scores, "DeletePending"), no) &&
    set(score, prop(r, scores, "TotalScore"), int_of((int64_t)sc->total)) &&
    set(score, prop(r, scores, "TotalScoreWithoutMods"),
        int_of((int64_t)sc->total_without_mods)) &&
    set(score, prop(r, scores, "TotalScoreVersion"), int_of(SCORE_VERSION)) &&
    set(score, prop(r, scores, "MaxCombo"), int_of(sc->max_combo)) &&
    set(score, prop(r, scores, "Combo"), int_of(sc->combo)) &&
    set(score, prop(r, scores, "Accuracy"), accuracy) &&
    set(score, prop(r, scores, "Date"), when) &&
    set(score, prop(r, scores, "OnlineID"), int_of(-1)) &&
    set(score, prop(r, scores, "LegacyOnlineID"), int_of(-1)) &&
    set(score, prop(r, scores, "Mods"), string_of(sc->mods ? sc->mods : "")) &&
    set(score, prop(r, scores, "Statistics"), string_of(statistics)) &&
    set(score, prop(r, scores, "MaximumStatistics"), string_of(most)) &&
    set(score, prop(r, scores, "Rank"), int_of(sc->rank)) &&
    set(score, prop(r, scores, "IsLegacyScore"), no) &&
    attach_replay(r, score, prop(r, scores, "Files"), sc->replay);

  if (!written) {
    return false;
  }

  realm_object_t *user = realm_set_embedded(score, prop(r, scores, "User"));

  defer realm_release(user);

  if (!set(user, prop(r, users, "OnlineID"), int_of(l->user_id)) ||
      !set(user, prop(r, users, "Username"), string_of(l->user)) ||
      !set(user, prop(r, users, "CountryCode"), string_of(l->country))) {
    return false;
  }

  // the beatmap was played, when it was not played since.
  realm_property_key_t played = prop(r, maps, "LastPlayed");
  realm_value_t last = get(map, played);

  if (last.type != RLM_TYPE_TIMESTAMP || last.timestamp.seconds < sc->date) {
    set(map, played, when);
  }

  return true;
}

bool library_save_score(const library *l, const storage *s,
                        const library_score *sc) {
  realm_t *r = open_db(s);

  if (!r) {
    return false;
  }

  defer close_db(r);

  if (!realm_begin_write(r)) {
    realm_clear_last_error();
    return false;
  }

  // all of it or none of it.
  if (!write_score(r, l, sc) || !realm_commit(r)) {
    realm_clear_last_error();
    realm_rollback(r);
    realm_clear_last_error();
    return false;
  }

  return true;
}

// .net's Trim, in place.
static char *trimmed(char *text) {
  char *end = text + strlen(text);

  while (end > text && isspace((unsigned char)end[-1])) {
    *--end = 0;
  }

  while (isspace((unsigned char)*text)) {
    text++;
  }

  return text;
}

// lazer's LegacyScoreExporter names a replay `<player> playing <beatmap>
// (<date>)`, as GetDisplayTitle names the beatmap.
static bool export_replay(const storage *s, const char *player,
                          const library_map *m, int64_t date,
                          const char *replay, char *out, size_t size) {
  char meta[1024], beatmap[1280] = "unknown", name[1536], day[32];
  time_t when = (time_t)date;
  struct tm local;

  // lazer's GetDisplayTitle of the beatmap: of its metadata, then its
  // version.
  if (m) {
    bool mapped = m->mapper && *m->mapper;

    snprintf(meta, sizeof meta, "%s - %s%s%s%s",
             m->artist && *m->artist ? m->artist : "unknown artist",
             m->title && *m->title ? m->title : "unknown title",
             mapped ? " (" : "", mapped ? m->mapper : "", mapped ? ")" : "");
    snprintf(beatmap, sizeof beatmap, "%s %s%s%s", trimmed(meta),
             m->difficulty && *m->difficulty ? "[" : "",
             m->difficulty ? m->difficulty : "",
             m->difficulty && *m->difficulty ? "]" : "");
  }

  localtime_r(&when, &local);
  strftime(day, sizeof day, "%Y-%m-%d_%H-%M", &local);
  snprintf(name, sizeof name, "%s playing %s (%s)", player, trimmed(beatmap),
           day);
  return storage_export(s, replay, name, ".osr", out, size);
}

bool library_export_score(const library *l, const storage *s,
                          const library_score *sc, char *out, size_t size) {
  return export_replay(s, l->user, sc->map, sc->date, sc->replay, out, size);
}

bool library_export_play(const library *l, const storage *s, uint32_t play,
                         char *out, size_t size) {
  if (play >= l->nplays) {
    return false;
  }

  const library_play *p = &l->plays[play];

  return p->replay[0] && export_replay(s, p->user, &l->maps[p->map], p->date,
                                       p->replay, out, size);
}

/* ========================================================================== */
/* what the song select changes.                                              */
/* ========================================================================== */

typedef bool (*change)(realm_t *r, library *l, const void *what);

// one change to the database, all of it or none of it.
static bool change_db(library *l, const storage *s, change fn,
                      const void *what) {
  realm_t *r = open_db(s);

  if (!r) {
    return false;
  }

  defer close_db(r);

  if (!realm_begin_write(r)) {
    realm_clear_last_error();
    return false;
  }

  if (!fn(r, l, what) || !realm_commit(r)) {
    realm_clear_last_error();
    realm_rollback(r);
    realm_clear_last_error();
    return false;
  }

  return true;
}

static realm_object_t *find(realm_t *r, const char *name, const uint8_t id[16],
                            realm_class_key_t *class) {
  realm_value_t key = {.type = RLM_TYPE_UUID};
  bool found = false;

  if (!class_of(r, name, class)) {
    return nullptr;
  }

  memcpy(key.uuid.bytes, id, 16);

  realm_object_t *o =
    realm_object_find_with_primary_key(r, *class, key, &found);

  if (!o || !found) {
    realm_clear_last_error();
    realm_release(o);
    return nullptr;
  }

  return o;
}

library_file *library_set_files(const storage *s, const library_map *m,
                                uint32_t *count) {
  realm_t *r = open_db(s);
  realm_class_key_t sets, usages, files;

  *count = 0;

  if (!r) {
    return nullptr;
  }

  defer close_db(r);

  realm_object_t *set = find(r, "BeatmapSet", m->set_id, &sets);

  if (!set || !class_of(r, "RealmNamedFileUsage", &usages) ||
      !class_of(r, "File", &files)) {
    realm_release(set);
    realm_clear_last_error();
    return nullptr;
  }

  reader rd = {
    .r = r,
    .usage_file = prop(r, usages, "File"),
    .usage_name = prop(r, usages, "Filename"),
    .file_hash = prop(r, files, "Hash"),
  };
  realm_list_t *list = realm_get_list(set, prop(r, sets, "Files"));
  library_file *found = files_of(&rd, list, count);

  realm_release(list);
  realm_release(set);
  realm_clear_last_error();
  return found;
}

void library_files_free(library_file *files, uint32_t count) {
  free_files(files, count);
}

const char *library_file_named(const library_file *files, uint32_t count,
                               const char *name) {
  return hash_named(files, count, name);
}

static realm_value_t now_value(void) {
  return (realm_value_t){.timestamp = {(int64_t)time(nullptr), 0},
                         .type = RLM_TYPE_TIMESTAMP};
}

static realm_value_t bool_of(bool b) {
  return (realm_value_t){.boolean = b, .type = RLM_TYPE_BOOL};
}

typedef struct {
  uint32_t map;
  bool on;
} map_change;

static bool hide(realm_t *r, library *l, const void *what) {
  const map_change *c = what;
  realm_class_key_t class;
  realm_object_t *map = find(r, "Beatmap", l->maps[c->map].id, &class);
  bool done = set(map, prop(r, class, "Hidden"), bool_of(c->on));

  realm_release(map);
  return done;
}

bool library_hide(library *l, const storage *s, uint32_t map, bool hidden) {
  if (map >= l->nmaps || !change_db(l, s, hide, &(map_change){map, hidden})) {
    return false;
  }

  l->maps[map].hidden = hidden;
  return true;
}

static bool restore(realm_t *r, library *l, const void *what) {
  const library_map *first = what;
  realm_class_key_t sets, maps;
  realm_object_t *set_o = find(r, "BeatmapSet", first->set_id, &sets);
  realm_list_t *list =
    set_o ? realm_get_list(set_o, prop(r, sets, "Beatmaps")) : nullptr;
  size_t n = 0;
  bool done = list && class_of(r, "Beatmap", &maps);

  (void)l;

  if (done) {
    realm_list_size(list, &n);
  }

  realm_property_key_t hidden = done ? prop(r, maps, "Hidden") : 0;

  for (size_t i = 0; done && i < n; i++) {
    realm_object_t *map = realm_list_get_linked_object(list, i);

    if (flag(map, hidden)) {
      done = set(map, hidden, bool_of(false));
    }

    realm_release(map);
  }

  realm_release(list);
  realm_release(set_o);
  return done;
}

bool library_restore(library *l, const storage *s, uint32_t set) {
  const library_map *first = library_first(l, set);

  if (!first || !change_db(l, s, restore, first)) {
    return false;
  }

  for (uint32_t i = 0; i < l->nmaps; i++) {
    if (l->maps[i].set == set) {
      l->maps[i].hidden = false;
    }
  }

  return true;
}

typedef struct {
  uint32_t map;
  double offset;
} offset_change;

// lazer moves every beatmap of the set that has the same song, they share
// its timing.
static bool same_song(const library *l, uint32_t a, uint32_t b) {
  return l->maps[a].set == l->maps[b].set &&
         !strcmp(l->maps[a].audio, l->maps[b].audio);
}

static bool move_offset(realm_t *r, library *l, const void *what) {
  const offset_change *c = what;
  realm_class_key_t maps, settings;
  bool done = class_of(r, "BeatmapUserSettings", &settings);
  realm_property_key_t offset = done ? prop(r, settings, "Offset") : 0;

  for (uint32_t i = 0; done && i < l->nmaps; i++) {
    if (!same_song(l, c->map, i) || l->maps[i].offset == c->offset) {
      continue;
    }

    realm_object_t *map = find(r, "Beatmap", l->maps[i].id, &maps);
    realm_property_key_t held = map ? prop(r, maps, "UserSettings") : 0;
    realm_object_t *own = map ? realm_get_linked_object(map, held) : nullptr;

    if (map && !own) {
      realm_clear_last_error();
      own = realm_set_embedded(map, held);
    }

    done = set(own, offset,
               (realm_value_t){.dnum = c->offset, .type = RLM_TYPE_DOUBLE});
    realm_release(own);
    realm_release(map);
  }

  return done;
}

bool library_set_offset(library *l, const storage *s, uint32_t map,
                        double offset) {
  if (map >= l->nmaps ||
      !change_db(l, s, move_offset, &(offset_change){map, offset})) {
    return false;
  }

  for (uint32_t i = 0; i < l->nmaps; i++) {
    if (same_song(l, map, i)) {
      l->maps[i].offset = offset;
    }
  }

  return true;
}

static bool mark_played(realm_t *r, library *l, const void *what) {
  const map_change *c = what;
  realm_class_key_t class;
  realm_object_t *map = find(r, "Beatmap", l->maps[c->map].id, &class);
  realm_value_t when =
    c->on ? now_value() : (realm_value_t){.type = RLM_TYPE_NULL};
  bool done = set(map, prop(r, class, "LastPlayed"), when);

  realm_release(map);
  return done;
}

bool library_mark_played(library *l, const storage *s, uint32_t map,
                         bool played) {
  if (map >= l->nmaps ||
      !change_db(l, s, mark_played, &(map_change){map, played})) {
    return false;
  }

  l->maps[map].played = played ? (int64_t)time(nullptr) : 0;
  return true;
}

static bool delete_set(realm_t *r, library *l, const void *what) {
  const library_map *first = what;
  realm_class_key_t class;
  realm_object_t *set_o = find(r, "BeatmapSet", first->set_id, &class);
  realm_property_key_t deleted = prop(r, class, "DeletePending");
  bool done =
    set_o && (flag(set_o, deleted) || set(set_o, deleted, bool_of(true)));

  (void)l;
  realm_release(set_o);
  return done;
}

bool library_delete_set(library *l, const storage *s, uint32_t set) {
  const library_map *first = library_first(l, set);

  if (!first || !change_db(l, s, delete_set, first)) {
    return false;
  }

  for (uint32_t i = 0; i < l->nmaps; i++) {
    if (l->maps[i].set == set) {
      l->maps[i].deleted = true;
    }
  }

  return true;
}

static bool clear_scores(realm_t *r, library *l, const void *what) {
  const library_map *m = what;
  realm_class_key_t class;
  realm_value_t id = {.type = RLM_TYPE_UUID};
  size_t n = 0;

  (void)l;

  if (!class_of(r, "Score", &class)) {
    return false;
  }

  memcpy(id.uuid.bytes, m->id, 16);

  realm_query_arg_t arg = {.nb_args = 1, .arg = &id};
  realm_query_t *q =
    realm_query_parse(r, class, "BeatmapInfo.ID == $0", 1, &arg);
  realm_results_t *all = q ? realm_query_find_all(q) : nullptr;
  realm_property_key_t deleted = prop(r, class, "DeletePending");
  bool done = all != nullptr;

  if (all) {
    realm_results_count(all, &n);
  }

  for (size_t i = 0; done && i < n; i++) {
    realm_object_t *score = realm_results_get_object(all, i);

    done = flag(score, deleted) || set(score, deleted, bool_of(true));
    realm_release(score);
  }

  realm_release(all);
  realm_release(q);
  return done;
}

bool library_clear_scores(library *l, const storage *s, uint32_t map) {
  if (map >= l->nmaps || !change_db(l, s, clear_scores, &l->maps[map])) {
    return false;
  }

  library_read_plays(l, s);
  return true;
}

static bool delete_score(realm_t *r, library *l, const void *what) {
  realm_class_key_t class;
  realm_object_t *score = find(r, "Score", what, &class);
  realm_property_key_t deleted;
  bool done = false;

  (void)l;

  if (score) {
    deleted = prop(r, class, "DeletePending");
    done = flag(score, deleted) || set(score, deleted, bool_of(true));
    realm_release(score);
  }

  return done;
}

bool library_delete_score(library *l, const storage *s, uint32_t play) {
  if (play >= l->nplays || !change_db(l, s, delete_score, l->plays[play].id)) {
    return false;
  }

  library_read_plays(l, s);
  return true;
}

/* ========================================================================== */
/* collections.                                                               */
/* ========================================================================== */

void library_read_collections(library *l, const storage *s) {
  realm_t *r = open_db(s);

  if (r) {
    read_collections(r, l);
    close_db(r);
  }
}

bool library_collection_has(const library_collection *c, const char *md5) {
  for (uint32_t i = 0; md5[0] && i < c->count; i++) {
    if (!strcmp(c->md5s[i], md5)) {
      return true;
    }
  }

  return false;
}

static bool new_collection(realm_t *r, library *l, const void *what) {
  realm_class_key_t class;

  (void)l;

  if (!class_of(r, "BeatmapCollection", &class)) {
    return false;
  }

  realm_object_t *c = realm_object_create_with_primary_key(r, class, new_id());
  bool done = set(c, prop(r, class, "Name"), string_of(what)) &&
              set(c, prop(r, class, "LastModified"), now_value());

  realm_release(c);
  return done;
}

bool library_collection_new(library *l, const storage *s, const char *name) {
  if (!change_db(l, s, new_collection, name)) {
    return false;
  }

  library_read_collections(l, s);
  return true;
}

typedef struct {
  const uint8_t *id;
  const char *text;
  bool on;
} collection_change;

static bool rename_collection(realm_t *r, library *l, const void *what) {
  const collection_change *c = what;
  realm_class_key_t class;
  realm_object_t *o = find(r, "BeatmapCollection", c->id, &class);
  bool done = set(o, prop(r, class, "Name"), string_of(c->text));

  (void)l;
  realm_release(o);
  return done;
}

bool library_collection_rename(library *l, const storage *s, uint32_t which,
                               const char *name) {
  if (which >= l->ncollections ||
      !change_db(
        l, s, rename_collection,
        &(collection_change){.id = l->collections[which].id, .text = name})) {
    return false;
  }

  library_read_collections(l, s);
  return true;
}

static bool delete_collection(realm_t *r, library *l, const void *what) {
  realm_class_key_t class;
  realm_object_t *o = find(r, "BeatmapCollection", what, &class);
  bool done = o && realm_object_delete(o);

  (void)l;
  realm_release(o);
  return done;
}

bool library_collection_delete(library *l, const storage *s, uint32_t which) {
  if (which >= l->ncollections ||
      !change_db(l, s, delete_collection, l->collections[which].id)) {
    return false;
  }

  library_read_collections(l, s);
  return true;
}

static bool hold(realm_t *r, library *l, const void *what) {
  const collection_change *c = what;
  realm_class_key_t class;
  realm_object_t *o = find(r, "BeatmapCollection", c->id, &class);
  realm_list_t *list =
    o ? realm_get_list(o, prop(r, class, "BeatmapMD5Hashes")) : nullptr;
  realm_value_t md5 = string_of(c->text);
  size_t at = 0, n = 0;
  bool found = false;
  bool done = list && realm_list_find(list, &md5, &at, &found) &&
              realm_list_size(list, &n);

  (void)l;

  // lazer's list adds to its end and removes the first it finds.
  if (done && c->on && !found) {
    done = realm_list_insert(list, n, md5);
  }
  else if (done && !c->on && found) {
    done = realm_list_erase(list, at);
  }

  realm_release(list);
  realm_release(o);
  return done;
}

bool library_collection_hold(library *l, const storage *s, uint32_t which,
                             const char *md5, bool in) {
  if (which >= l->ncollections || !md5[0] ||
      !change_db(l, s, hold,
                 &(collection_change){l->collections[which].id, md5, in})) {
    return false;
  }

  library_read_collections(l, s);
  return true;
}

/* ========================================================================== */
/* presets of mods.                                                           */
/* ========================================================================== */

void library_read_presets(library *l, const storage *s) {
  realm_t *r = open_db(s);

  if (r) {
    read_presets(r, l);
    close_db(r);
  }
}

typedef struct {
  const uint8_t *id;
  const char *name, *description, *mods;
} preset_change;

static bool new_preset(realm_t *r, library *l, const void *what) {
  const preset_change *c = what;
  realm_class_key_t class, rulesets;
  bool found = false;

  (void)l;

  if (!class_of(r, "ModPreset", &class) || !class_of(r, "Ruleset", &rulesets)) {
    return false;
  }

  realm_object_t *osu =
    realm_object_find_with_primary_key(r, rulesets, string_of("osu"), &found);

  defer realm_release(osu);

  if (!osu || !found) {
    return false;
  }

  realm_object_t *p = realm_object_create_with_primary_key(r, class, new_id());
  realm_value_t ruleset = {.link = realm_object_as_link(osu),
                           .type = RLM_TYPE_LINK};
  bool done =
    set(p, prop(r, class, "Ruleset"), ruleset) &&
    set(p, prop(r, class, "Name"), string_of(c->name)) &&
    set(p, prop(r, class, "Description"), string_of(c->description)) &&
    set(p, prop(r, class, "Mods"), string_of(c->mods)) &&
    set(p, prop(r, class, "DeletePending"), bool_of(false));

  realm_release(p);
  return done;
}

bool library_preset_new(library *l, const storage *s, const char *name,
                        const char *description, const char *mods) {
  if (!change_db(l, s, new_preset,
                 &(preset_change){nullptr, name, description, mods})) {
    return false;
  }

  library_read_presets(l, s);
  return true;
}

static bool edit_preset(realm_t *r, library *l, const void *what) {
  const preset_change *c = what;
  realm_class_key_t class;
  realm_object_t *p = find(r, "ModPreset", c->id, &class);
  bool done =
    set(p, prop(r, class, "Name"), string_of(c->name)) &&
    set(p, prop(r, class, "Description"), string_of(c->description)) &&
    (!c->mods || set(p, prop(r, class, "Mods"), string_of(c->mods)));

  (void)l;
  realm_release(p);
  return done;
}

bool library_preset_edit(library *l, const storage *s, uint32_t which,
                         const char *name, const char *description,
                         const char *mods) {
  if (which >= l->npresets ||
      !change_db(
        l, s, edit_preset,
        &(preset_change){l->presets[which].id, name, description, mods})) {
    return false;
  }

  library_read_presets(l, s);
  return true;
}

static bool delete_preset(realm_t *r, library *l, const void *what) {
  realm_class_key_t class;
  realm_object_t *p = find(r, "ModPreset", what, &class);
  bool done = set(p, prop(r, class, "DeletePending"), bool_of(true));

  (void)l;
  realm_release(p);
  return done;
}

bool library_preset_delete(library *l, const storage *s, uint32_t which) {
  if (which >= l->npresets ||
      !change_db(l, s, delete_preset, l->presets[which].id)) {
    return false;
  }

  library_read_presets(l, s);
  return true;
}

/* ========================================================================== */
/* the settings of the rulesets.                                              */
/* ========================================================================== */

typedef struct {
  const char *ruleset, *key, *value;
} setting_change;

// lazer's RulesetConfigManager changes the first setting of that key, and
// makes it when there is none.
static bool write_setting(realm_t *r, library *l, const void *what) {
  const setting_change *c = what;
  realm_class_key_t class;
  size_t n = 0;

  (void)l;

  if (!class_of(r, "RulesetSetting", &class)) {
    return false;
  }

  realm_value_t values[] = {string_of(c->ruleset), string_of(c->key)};
  realm_query_arg_t args[] = {{.nb_args = 1, .arg = &values[0]},
                              {.nb_args = 1, .arg = &values[1]}};
  realm_query_t *q = realm_query_parse(
    r, class, "RulesetName == $0 && Variant == 0 && Key == $1", 2, args);
  realm_results_t *found = q ? realm_query_find_all(q) : nullptr;

  if (found) {
    realm_results_count(found, &n);
  }

  realm_object_t *o =
    n ? realm_results_get_object(found, 0) : realm_object_create(r, class);
  bool done =
    (n || (set(o, prop(r, class, "RulesetName"), string_of(c->ruleset)) &&
           set(o, prop(r, class, "Variant"), int_of(0)) &&
           set(o, prop(r, class, "Key"), string_of(c->key)))) &&
    set(o, prop(r, class, "Value"), string_of(c->value));

  realm_release(o);
  realm_release(found);
  realm_release(q);
  return done;
}

bool library_set_ruleset_setting(library *l, const storage *s,
                                 const char *ruleset, const char *key,
                                 const char *value) {
  if (!change_db(l, s, write_setting, &(setting_change){ruleset, key, value})) {
    return false;
  }

  for (uint32_t i = 0; i < l->nsettings; i++) {
    library_setting *at = &l->settings[i];
    char *now;

    if (!strcmp(at->ruleset, ruleset) && !strcmp(at->key, key) &&
        (now = strdup(value))) {
      free(at->value);
      at->value = now;
      return true;
    }
  }

  library_setting *grown =
    realloc(l->settings, (l->nsettings + 1) * sizeof *grown);

  if (grown) {
    l->settings = grown;
    grown[l->nsettings] =
      (library_setting){strdup(ruleset), strdup(key), strdup(value)};

    library_setting *made = &grown[l->nsettings];

    if (made->ruleset && made->key && made->value) {
      l->nsettings++;
    }
    else {
      free(made->ruleset);
      free(made->key);
      free(made->value);
    }
  }

  // the database has it whatever `l` could keep.
  return true;
}

/* ========================================================================== */
/* the skins.                                                                 */
/* ========================================================================== */

// the bytes of a file of the store, nullptr when it is not there.
static char *read_stored(const storage *s, const char *hash, size_t *len) {
  char path[1200];

  *len = 0;

  if (!storage_file(s, hash, path, sizeof path)) {
    return nullptr;
  }

  FILE *f = fopen(path, "rb");

  if (!f) {
    return nullptr;
  }

  defer fclose(f);

  if (fseeko(f, 0, SEEK_END)) {
    return nullptr;
  }

  off_t size = ftello(f);
  char *bytes = size >= 0 ? malloc((size_t)size + 1) : nullptr;

  rewind(f);

  if (!bytes || fread(bytes, 1, (size_t)size, f) != (size_t)size) {
    free(bytes);
    return nullptr;
  }

  bytes[size] = 0;
  *len = (size_t)size;
  return bytes;
}

// the file of the store with that hash, made when realm has none of it.
static realm_object_t *file_object(realm_t *r, const char *hash) {
  realm_class_key_t files;
  bool found = false;

  if (!class_of(r, "File", &files)) {
    return nullptr;
  }

  realm_object_t *file =
    realm_object_find_with_primary_key(r, files, string_of(hash), &found);

  if (!file || !found) {
    realm_clear_last_error();
    realm_release(file);
    file = realm_object_create_with_primary_key(r, files, string_of(hash));
  }

  return file;
}

static bool ends_with(const char *name, const char *end) {
  size_t a = strlen(name);
  size_t b = strlen(end);

  return a >= b && !strcasecmp(name + a - b, end);
}

static void trim(const char **at, const char **end) {
  while (*at < *end && isspace((unsigned char)**at)) {
    (*at)++;
  }

  while (*end > *at && isspace((unsigned char)(*end)[-1])) {
    (*end)--;
  }
}

// a skin.ini with `name` and `author` first in its [General], where lazer's
// encoder writes them, and the rest as it was. lazer decodes the whole of it
// and encodes it again, which comes to the same for what it reads.
static char *with_name(const char *ini, size_t len, const char *name,
                       const char *author, size_t *out_len) {
  static const char BOM[] = "\xef\xbb\xbf";
  char *out = nullptr;
  FILE *f = open_memstream(&out, out_len);

  if (!f) {
    return nullptr;
  }

  const char *at = ini;
  const char *end = ini + len;
  const char *first = memchr(ini, '\n', len);
  const char *nl = first && first > ini && first[-1] == '\r' ? "\r\n" : "\n";
  bool general = false;
  bool written = false;

  if (len >= 3 && !memcmp(at, BOM, 3)) {
    fwrite(BOM, 1, 3, f);
    at += 3;
  }

  const char *body = at;

  while (at < end) {
    const char *stop = memchr(at, '\n', (size_t)(end - at));
    const char *next = stop ? stop + 1 : end;
    const char *from = at;
    const char *to = stop ? stop : end;
    bool keep = true;

    trim(&from, &to);

    if (to - from >= 2 && *from == '[' && to[-1] == ']') {
      const char *inner = from + 1;
      const char *inner_end = to - 1;

      trim(&inner, &inner_end);
      general = inner_end - inner == 7 && !memcmp(inner, "General", 7);
    }
    else if (general) {
      const char *colon = memchr(from, ':', (size_t)(to - from));
      const char *key_end = colon ? colon : from;

      trim(&from, &key_end);
      keep = !colon || !((key_end - from == 4 && !memcmp(from, "Name", 4)) ||
                         (key_end - from == 6 && !memcmp(from, "Author", 6)));
    }

    if (keep) {
      fwrite(at, 1, (size_t)(next - at), f);

      if (!stop && general && !written) {
        fputs(nl, f);
      }
    }

    if (general && !written) {
      fprintf(f, "Name: %s%sAuthor: %s%s", name, nl, author, nl);
      written = true;
    }

    at = next;
  }

  if (!written) {
    fclose(f);
    free(out);
    out = nullptr;
    f = open_memstream(&out, out_len);

    if (!f) {
      return nullptr;
    }

    fwrite(ini, 1, (size_t)(body - ini), f);
    fprintf(f, "[General]%sName: %s%sAuthor: %s%s", nl, name, nl, author, nl);

    if (body < end) {
      fputs(nl, f);
      fwrite(body, 1, (size_t)(end - body), f);
    }
  }

  if (fclose(f)) {
    free(out);
    return nullptr;
  }

  return out;
}

// .net's culture order of names, near enough for those of a skin: their
// letters whatever the case, then small letters first.
static int name_order(const void *a, const void *b) {
  const library_file *x = a;
  const library_file *y = b;
  int by_letters = strcasecmp(x->name, y->name);

  return by_letters ? by_letters : -strcmp(x->name, y->name);
}

// the hash lazer gives a skin: of its .ini and .json files one after the
// other, in the order of their names. nothing when it has none.
static bool skin_hash(const storage *s, library_file *files, uint32_t n,
                      char hash[65]) {
  char *all = nullptr;
  size_t size = 0;
  FILE *f = open_memstream(&all, &size);
  bool any = false;

  if (!f) {
    return false;
  }

  qsort(files, n, sizeof *files, name_order);

  for (uint32_t i = 0; i < n; i++) {
    size_t len;
    char *bytes = nullptr;

    if (ends_with(files[i].name, ".ini") || ends_with(files[i].name, ".json")) {
      bytes = read_stored(s, files[i].hash, &len);
    }

    if (bytes) {
      fwrite(bytes, 1, len, f);
      any = true;
    }

    free(bytes);
  }

  bool made = !fclose(f) && any && size;

  if (made) {
    storage_hash(all, size, hash);
  }

  free(all);
  return made;
}

typedef struct {
  const storage *s;
  const uint8_t *id;
  const char *name;
} skin_change;

static realm_object_t *find_skin(realm_t *r, const uint8_t id[16],
                                 realm_class_key_t *class, bool editable) {
  realm_object_t *o = find(r, "Skin", id, class);

  if (o && editable && flag(o, prop(r, *class, "Protected"))) {
    realm_release(o);
    return nullptr;
  }

  return o;
}

// lazer's SkinManager.Rename: the name, then skin.ini as it is encoded with
// it, then the hash of the skin.
static bool rename_skin(realm_t *r, library *l, const void *what) {
  const skin_change *c = what;
  realm_class_key_t class, usages, files;

  (void)l;

  if (!class_of(r, "RealmNamedFileUsage", &usages) ||
      !class_of(r, "File", &files)) {
    return false;
  }

  realm_object_t *skin = find_skin(r, c->id, &class, true);

  defer realm_release(skin);

  if (!skin || !set(skin, prop(r, class, "Name"), string_of(c->name))) {
    return false;
  }

  realm_list_t *list = realm_get_list(skin, prop(r, class, "Files"));

  defer realm_release(list);

  realm_property_key_t usage_name = prop(r, usages, "Filename");
  realm_property_key_t usage_file = prop(r, usages, "File");
  realm_property_key_t file_hash = prop(r, files, "Hash");
  realm_object_t *ini = nullptr;
  size_t n = 0;

  if (!list || !realm_list_size(list, &n)) {
    return false;
  }

  for (size_t i = 0; !ini && i < n; i++) {
    realm_object_t *usage = realm_list_get_linked_object(list, i);
    char *named = text(usage, usage_name);

    if (named && !strcasecmp(named, "skin.ini")) {
      ini = usage;
    }
    else {
      realm_release(usage);
    }

    free(named);
  }

  defer realm_release(ini);

  realm_object_t *old =
    ini ? realm_get_linked_object(ini, usage_file) : nullptr;
  char old_hash[65];
  size_t len = 0;

  digits(old, file_hash, old_hash, 64);
  realm_release(old);
  realm_clear_last_error();

  char *bytes = old_hash[0] ? read_stored(c->s, old_hash, &len) : nullptr;
  char *author = text(skin, prop(r, class, "Creator"));
  size_t written = 0;
  char *patched =
    author ? with_name(bytes ? bytes : "", len, c->name, author, &written)
           : nullptr;
  char hash[65];

  free(bytes);
  free(author);

  bool stored = patched && storage_store(c->s, patched, written, hash);

  free(patched);

  if (!stored) {
    return false;
  }

  realm_object_t *file = file_object(r, hash);

  defer realm_release(file);

  if (!file) {
    return false;
  }

  realm_value_t link = {.link = realm_object_as_link(file),
                        .type = RLM_TYPE_LINK};

  if (ini) {
    if (!set(ini, usage_file, link)) {
      return false;
    }
  }
  else {
    realm_object_t *usage = realm_list_insert_embedded(list, n);
    bool added = set(usage, usage_file, link) &&
                 set(usage, usage_name, string_of("skin.ini"));

    realm_release(usage);

    if (!added) {
      return false;
    }
  }

  reader rd = {
    .usage_file = usage_file, .usage_name = usage_name, .file_hash = file_hash};
  uint32_t count;
  library_file *all = named_files(&rd, list, &count, true);
  char skin_digest[65];
  bool hashed = skin_hash(c->s, all, count, skin_digest);

  free_files(all, count);
  return !hashed || set(skin, prop(r, class, "Hash"), string_of(skin_digest));
}

bool library_skin_rename(library *l, const storage *s, uint32_t which,
                         const char *name) {
  if (which >= l->nskins || l->skins[which].protected ||
      !change_db(l, s, rename_skin,
                 &(skin_change){s, l->skins[which].id, name})) {
    return false;
  }

  library_read_skins(l, s);
  return true;
}

static bool delete_skin(realm_t *r, library *l, const void *what) {
  realm_class_key_t class;
  realm_object_t *skin = find_skin(r, what, &class, true);
  realm_property_key_t deleted = prop(r, class, "DeletePending");
  bool done =
    skin && (flag(skin, deleted) || set(skin, deleted, bool_of(true)));

  (void)l;
  realm_release(skin);
  return done;
}

bool library_skin_delete(library *l, const storage *s, uint32_t which) {
  if (which >= l->nskins || l->skins[which].protected ||
      !change_db(l, s, delete_skin, l->skins[which].id)) {
    return false;
  }

  library_read_skins(l, s);
  return true;
}

typedef bool (*each)(realm_t *r, realm_class_key_t class, realm_object_t *o);

// `fn` on every object of a class.
static bool every(realm_t *r, const char *name, each fn) {
  realm_class_key_t class;
  size_t n = 0;

  if (!class_of(r, name, &class)) {
    return false;
  }

  realm_results_t *all = realm_object_find_all(r, class);
  bool done = all && realm_results_count(all, &n);

  for (size_t i = 0; done && i < n; i++) {
    realm_object_t *o = realm_results_get_object(all, i);

    done = o && fn(r, class, o);
    realm_release(o);
  }

  realm_release(all);
  return done;
}

// what lazer deletes of all: neither deleted yet nor its own.
static bool delete_unprotected(realm_t *r, realm_class_key_t class,
                               realm_object_t *o) {
  realm_property_key_t deleted = prop(r, class, "DeletePending");

  return flag(o, prop(r, class, "Protected")) || flag(o, deleted) ||
         set(o, deleted, bool_of(true));
}

static bool delete_skins(realm_t *r, library *l, const void *what) {
  (void)l;
  (void)what;
  return every(r, "Skin", delete_unprotected);
}

bool library_skins_delete_all(library *l, const storage *s) {
  if (!change_db(l, s, delete_skins, nullptr)) {
    return false;
  }

  library_read_skins(l, s);
  return true;
}

// the length of a name for .net, in units of utf-16.
static size_t utf16_length(const char *text, size_t len) {
  size_t units = 0;

  for (size_t i = 0; i < len; i++) {
    unsigned char c = (unsigned char)text[i];

    units += (c & 0xc0) != 0x80 ? (c >= 0xf0 ? 2 : 1) : 0;
  }

  return units;
}

// lazer's GetNextBestFilename: `name.osk`, else `name (n).osk` of the least
// n that no export has yet, whatever the case.
static uint32_t copy_number(const char *entry, const char *name) {
  size_t len = strlen(name);

  if (strncasecmp(entry, name, len)) {
    return UINT32_MAX;
  }

  const char *at = entry + len;
  uint32_t n = 0;

  if (!strncmp(at, " (", 2) && at[2] >= '1' && at[2] <= '9') {
    char *end;
    unsigned long v = strtoul(at + 2, &end, 10);

    if (*end != ')' || v >= UINT32_MAX) {
      return UINT32_MAX;
    }

    n = (uint32_t)v;
    at = end + 1;
  }

  return !strcasecmp(at, ".osk") ? n : UINT32_MAX;
}

static bool export_name(const char *folder, const library_skin *skin, char *out,
                        size_t size) {
  // MAX_FILENAME_LENGTH of lazer, without the extension.
  static constexpr size_t LONGEST = 255 - (32 + 4 + 2 + 5) - 4;
  char shown[1024];
  char name[1024];
  size_t len = 0;

  snprintf(shown, sizeof shown, "%s%s%s%s", skin->name,
           skin->creator[0] ? " (" : "", skin->creator,
           skin->creator[0] ? ")" : "");

  const char *from = shown;
  const char *to = shown + strlen(shown);

  trim(&from, &to);

  for (const char *c = from; c < to && len + 1 < sizeof name; c++) {
    if ((unsigned char)*c >= 32 && !strchr("\"<>|:*?\\/", *c)) {
      name[len++] = *c;
    }
  }

  while (len && utf16_length(name, len) > LONGEST) {
    do {
      len--;
    } while (len && ((unsigned char)name[len] & 0xc0) == 0x80);
  }

  name[len] = 0;

  bool *taken = calloc(1024, sizeof *taken);
  DIR *dir = opendir(folder);

  if (!taken) {
    if (dir) {
      closedir(dir);
    }

    return false;
  }

  for (struct dirent *e; dir && (e = readdir(dir));) {
    uint32_t n = copy_number(e->d_name, name);

    if (n < 1024) {
      taken[n] = true;
    }
  }

  if (dir) {
    closedir(dir);
  }

  uint32_t best = 0;

  while (best < 1023 && taken[best]) {
    best++;
  }

  free(taken);

  int written = best ? snprintf(out, size, "%s/%s (%u).osk", folder, name, best)
                     : snprintf(out, size, "%s/%s.osk", folder, name);

  return written > 0 && (size_t)written < size;
}

static void put16(FILE *f, uint32_t v) {
  fputc((int)(v & 0xff), f);
  fputc((int)(v >> 8 & 0xff), f);
}

static void put32(FILE *f, uint32_t v) {
  put16(f, v & 0xffff);
  put16(f, v >> 16);
}

typedef struct {
  uint32_t crc, packed, size, offset;
  uint16_t method;
} zip_entry;

// one file of a zip, deflated unless that makes it no smaller.
static bool zip_file(FILE *f, const char *name, const char *bytes, size_t len,
                     uint32_t when, zip_entry *e) {
  if (len >= UINT32_MAX) {
    return false;
  }

  uLong room = compressBound((uLong)len);
  Bytef *packed = malloc(room ? room : 1);
  z_stream z = {};

  if (!packed) {
    return false;
  }

  defer free(packed);

  if (deflateInit2(&z, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -15, 8,
                   Z_DEFAULT_STRATEGY) != Z_OK) {
    return false;
  }

  z.next_in = (Bytef *)bytes;
  z.avail_in = (uInt)len;
  z.next_out = packed;
  z.avail_out = (uInt)room;

  int ended = deflate(&z, Z_FINISH);

  deflateEnd(&z);

  if (ended != Z_STREAM_END) {
    return false;
  }

  bool deflated = z.total_out < len;
  long at = ftell(f);

  if (at < 0 || at >= UINT32_MAX) {
    return false;
  }

  *e = (zip_entry){
    .crc =
      (uint32_t)crc32(crc32(0, nullptr, 0), (const Bytef *)bytes, (uInt)len),
    .packed = deflated ? (uint32_t)z.total_out : (uint32_t)len,
    .size = (uint32_t)len,
    .offset = (uint32_t)at,
    .method = deflated ? 8 : 0,
  };

  put32(f, 0x04034b50);
  put16(f, 20);
  // the name is utf-8.
  put16(f, 0x800);
  put16(f, e->method);
  put32(f, when);
  put32(f, e->crc);
  put32(f, e->packed);
  put32(f, e->size);
  put16(f, (uint32_t)strlen(name));
  put16(f, 0);
  fputs(name, f);
  fwrite(deflated ? (const void *)packed : bytes, 1, e->packed, f);
  return !ferror(f);
}

// the time of now as a zip says it, the date above the time.
static uint32_t dos_now(void) {
  time_t now = time(nullptr);
  struct tm t;

  localtime_r(&now, &t);

  uint32_t date =
    (uint32_t)((t.tm_year - 80) << 9 | (t.tm_mon + 1) << 5 | t.tm_mday);
  uint32_t clock = (uint32_t)(t.tm_hour << 11 | t.tm_min << 5 | t.tm_sec / 2);

  return date << 16 | clock;
}

// lazer's LegacyArchiveExporter: every file of the skin by its name, those
// missing from the store left out. two of the same name are an error.
static bool write_osk(const storage *s, const library_file *files, uint32_t n,
                      const char *path) {
  int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0o644);
  FILE *f = fd >= 0 ? fdopen(fd, "wb") : nullptr;

  if (!f) {
    if (fd >= 0) {
      close(fd);
    }

    return false;
  }

  zip_entry *entries = calloc(n ? n : 1, sizeof *entries);
  const char **names = calloc(n ? n : 1, sizeof *names);
  uint32_t count = 0;
  uint32_t when = dos_now();
  bool ok = entries && names;

  for (uint32_t i = 0; ok && i < n; i++) {
    for (uint32_t k = 0; ok && k < i; k++) {
      ok = strcmp(files[k].name, files[i].name);
    }

    size_t len;
    char *bytes = ok ? read_stored(s, files[i].hash, &len) : nullptr;

    if (bytes) {
      ok = zip_file(f, files[i].name, bytes, len, when, &entries[count]);
      names[count++] = files[i].name;
    }

    free(bytes);
  }

  long start = ftell(f);

  ok = ok && start >= 0 && start < UINT32_MAX;

  for (uint32_t i = 0; ok && i < count; i++) {
    put32(f, 0x02014b50);
    put16(f, 20);
    put16(f, 20);
    put16(f, 0x800);
    put16(f, entries[i].method);
    put32(f, when);
    put32(f, entries[i].crc);
    put32(f, entries[i].packed);
    put32(f, entries[i].size);
    put16(f, (uint32_t)strlen(names[i]));
    put16(f, 0);
    put16(f, 0);
    put16(f, 0);
    put16(f, 0);
    put32(f, 0);
    put32(f, entries[i].offset);
    fputs(names[i], f);
  }

  long end = ok ? ftell(f) : -1;

  ok = ok && end >= start && count < 0xffff;

  if (ok) {
    put32(f, 0x06054b50);
    put16(f, 0);
    put16(f, 0);
    put16(f, count);
    put16(f, count);
    put32(f, (uint32_t)(end - start));
    put32(f, (uint32_t)start);
    put16(f, 0);
  }

  free(entries);
  free(names);
  ok = !ferror(f) && !fclose(f) && ok;

  if (!ok) {
    unlink(path);
  }

  return ok;
}

bool library_skin_export(const library *l, const storage *s, uint32_t which,
                         char *out_path, size_t size) {
  char folder[1100];
  realm_class_key_t class, usages, files;

  if (which >= l->nskins || l->skins[which].protected) {
    return false;
  }

  storage_path(s, "exports", folder, sizeof folder);

  if (mkdir(folder, 0o755) && errno != EEXIST) {
    return false;
  }

  realm_t *r = open_db(s);

  if (!r) {
    return false;
  }

  defer close_db(r);

  realm_object_t *skin = find_skin(r, l->skins[which].id, &class, true);

  defer realm_release(skin);

  if (!skin || !class_of(r, "RealmNamedFileUsage", &usages) ||
      !class_of(r, "File", &files)) {
    return false;
  }

  reader rd = {.usage_file = prop(r, usages, "File"),
               .usage_name = prop(r, usages, "Filename"),
               .file_hash = prop(r, files, "Hash")};
  realm_list_t *list = realm_get_list(skin, prop(r, class, "Files"));
  uint32_t count;
  library_file *named = named_files(&rd, list, &count, true);

  realm_release(list);

  bool done = export_name(folder, &l->skins[which], out_path, size) &&
              write_osk(s, named, count, out_path);

  free_files(named, count);
  return done;
}

/* ========================================================================== */
/* what the maintenance of lazer does to all at once.                         */
/* ========================================================================== */

static void free_maps(library *l) {
  for (uint32_t i = 0; i < l->nmaps; i++) {
    free(l->maps[i].title);
    free(l->maps[i].artist);
    free(l->maps[i].difficulty);
    free(l->maps[i].mapper);
    free(l->maps[i].source);
    free(l->maps[i].tags);
    free(l->maps[i].user_tags);
  }

  free(l->maps);
  l->maps = nullptr;
  l->nmaps = 0;
  l->nsets = 0;
}

// the maps and the plays, read again.
static void read_maps_again(library *l, const storage *s) {
  realm_t *r = open_db(s);
  library fresh = {};
  reader rd = {.r = r, .l = &fresh};

  if (!r) {
    return;
  }

  if (read_maps(&rd)) {
    free_maps(l);
    l->maps = fresh.maps;
    l->nmaps = fresh.nmaps;
    l->nsets = fresh.nsets;
    read_plays(r, l);
  }
  else {
    free_maps(&fresh);
  }

  close_db(r);
}

static bool delete_sets(realm_t *r, library *l, const void *what) {
  (void)l;
  (void)what;
  return every(r, "BeatmapSet", delete_unprotected);
}

bool library_delete_all_sets(library *l, const storage *s) {
  if (!change_db(l, s, delete_sets, nullptr)) {
    return false;
  }

  // those read are all of the sets that are neither deleted nor lazer's.
  for (uint32_t i = 0; i < l->nmaps; i++) {
    l->maps[i].deleted = true;
  }

  return true;
}

// lazer's DeleteVideos takes the first video of each set out of it.
static bool delete_video(realm_t *r, realm_class_key_t class,
                         realm_object_t *o) {
  static const char *const VIDEOS[] = {".mp4", ".mov", ".avi", ".flv",
                                       ".mpg", ".wmv", ".m4v"};
  realm_class_key_t usages;

  if (flag(o, prop(r, class, "DeletePending")) ||
      flag(o, prop(r, class, "Protected"))) {
    return true;
  }

  if (!class_of(r, "RealmNamedFileUsage", &usages)) {
    return false;
  }

  realm_property_key_t filename = prop(r, usages, "Filename");
  realm_list_t *list = realm_get_list(o, prop(r, class, "Files"));
  size_t n = 0;
  bool done = list && realm_list_size(list, &n);

  for (size_t i = 0; done && i < n; i++) {
    realm_object_t *usage = realm_list_get_linked_object(list, i);
    char *name = text(usage, filename);
    bool video = false;

    for (size_t k = 0; name && k < countof(VIDEOS) && !video; k++) {
      video = ends_with(name, VIDEOS[k]);
    }

    free(name);
    realm_release(usage);

    if (video) {
      done = realm_list_erase(list, i);
      break;
    }
  }

  realm_release(list);
  return done;
}

static bool delete_videos(realm_t *r, library *l, const void *what) {
  (void)l;
  (void)what;
  return every(r, "BeatmapSet", delete_video);
}

bool library_delete_all_videos(library *l, const storage *s) {
  return change_db(l, s, delete_videos, nullptr);
}

static bool reset_offset(realm_t *r, realm_class_key_t class,
                         realm_object_t *o) {
  realm_class_key_t settings;
  realm_object_t *own =
    realm_get_linked_object(o, prop(r, class, "UserSettings"));

  if (!own) {
    realm_clear_last_error();
    return true;
  }

  realm_property_key_t offset = class_of(r, "BeatmapUserSettings", &settings)
                                  ? prop(r, settings, "Offset")
                                  : RLM_INVALID_PROPERTY_KEY;
  bool done =
    number(own, offset) == 0 ||
    set(own, offset, (realm_value_t){.dnum = 0, .type = RLM_TYPE_DOUBLE});

  realm_release(own);
  return done;
}

static bool reset_offsets(realm_t *r, library *l, const void *what) {
  (void)l;
  (void)what;
  return every(r, "Beatmap", reset_offset);
}

bool library_reset_all_offsets(library *l, const storage *s) {
  if (!change_db(l, s, reset_offsets, nullptr)) {
    return false;
  }

  for (uint32_t i = 0; i < l->nmaps; i++) {
    l->maps[i].offset = 0;
  }

  return true;
}

static bool unhide(realm_t *r, realm_class_key_t class, realm_object_t *o) {
  realm_property_key_t hidden = prop(r, class, "Hidden");

  return !flag(o, hidden) || set(o, hidden, bool_of(false));
}

static bool unhide_all(realm_t *r, library *l, const void *what) {
  (void)l;
  (void)what;
  return every(r, "Beatmap", unhide);
}

bool library_restore_all_hidden(library *l, const storage *s) {
  if (!change_db(l, s, unhide_all, nullptr)) {
    return false;
  }

  for (uint32_t i = 0; i < l->nmaps; i++) {
    l->maps[i].hidden = false;
  }

  return true;
}

static bool bring_back(realm_t *r, realm_class_key_t class, realm_object_t *o) {
  realm_property_key_t deleted = prop(r, class, "DeletePending");

  return !flag(o, deleted) || set(o, deleted, bool_of(false));
}

static bool undelete_sets(realm_t *r, library *l, const void *what) {
  (void)l;
  (void)what;
  return every(r, "BeatmapSet", bring_back);
}

bool library_undelete_all_sets(library *l, const storage *s) {
  if (!change_db(l, s, undelete_sets, nullptr)) {
    return false;
  }

  read_maps_again(l, s);
  return true;
}

static bool mark_deleted(realm_t *r, realm_class_key_t class,
                         realm_object_t *o) {
  realm_property_key_t deleted = prop(r, class, "DeletePending");

  return flag(o, deleted) || set(o, deleted, bool_of(true));
}

static bool delete_scores(realm_t *r, library *l, const void *what) {
  (void)l;
  (void)what;
  return every(r, "Score", mark_deleted);
}

bool library_delete_all_scores(library *l, const storage *s) {
  if (!change_db(l, s, delete_scores, nullptr)) {
    return false;
  }

  library_read_plays(l, s);
  return true;
}

static bool delete_collections(realm_t *r, library *l, const void *what) {
  realm_class_key_t class;

  (void)l;
  (void)what;

  if (!class_of(r, "BeatmapCollection", &class)) {
    return false;
  }

  realm_results_t *all = realm_object_find_all(r, class);
  bool done = all && realm_results_delete_all(all);

  realm_release(all);
  return done;
}

bool library_delete_all_collections(library *l, const storage *s) {
  if (!change_db(l, s, delete_collections, nullptr)) {
    return false;
  }

  library_read_collections(l, s);
  return true;
}

static bool delete_presets(realm_t *r, library *l, const void *what) {
  (void)l;
  (void)what;
  return every(r, "ModPreset", mark_deleted);
}

bool library_delete_all_presets(library *l, const storage *s) {
  if (!change_db(l, s, delete_presets, nullptr)) {
    return false;
  }

  library_read_presets(l, s);
  return true;
}

static bool undelete_presets(realm_t *r, library *l, const void *what) {
  (void)l;
  (void)what;
  return every(r, "ModPreset", bring_back);
}

bool library_undelete_all_presets(library *l, const storage *s) {
  if (!change_db(l, s, undelete_presets, nullptr)) {
    return false;
  }

  library_read_presets(l, s);
  return true;
}

/* ========================================================================== */
/* the bindings.                                                              */
/* ========================================================================== */

typedef struct {
  const uint8_t *id;
  const char *ruleset;
  int32_t variant, action;
  // lazer's KeyCombination: in order, each once, 0 for none.
  uint16_t keys[8];
  uint8_t nkeys;
  char text[64];
} binding_change;

static bool combination(binding_change *c, const uint16_t *keys,
                        uint8_t nkeys) {
  size_t at = 0;

  c->nkeys = 0;

  for (uint8_t i = 0; i < nkeys; i++) {
    uint8_t k = 0;

    while (k < c->nkeys && c->keys[k] < keys[i]) {
      k++;
    }

    if (!keys[i] || (k < c->nkeys && c->keys[k] == keys[i])) {
      continue;
    }

    if (c->nkeys == countof(c->keys)) {
      return false;
    }

    memmove(&c->keys[k + 1], &c->keys[k], (c->nkeys - k) * sizeof *c->keys);
    c->keys[k] = keys[i];
    c->nkeys++;
  }

  c->text[0] = 0;

  for (uint8_t i = 0; i < c->nkeys; i++) {
    at += (size_t)snprintf(c->text + at, sizeof c->text - at, "%s%u",
                           i ? "," : "", c->keys[i]);
  }

  if (!c->nkeys) {
    snprintf(c->text, sizeof c->text, "0");
  }

  return true;
}

static bool rebind(realm_t *r, library *l, const void *what) {
  const binding_change *c = what;
  realm_class_key_t class;
  realm_object_t *o = find(r, "KeyBinding", c->id, &class);
  bool done = set(o, prop(r, class, "KeyCombination"), string_of(c->text));

  (void)l;
  realm_release(o);
  return done;
}

bool library_binding_set(library *l, const storage *s, uint32_t which,
                         const uint16_t *keys, uint8_t nkeys) {
  binding_change c = {};

  if (which >= l->nkey_bindings || !combination(&c, keys, nkeys)) {
    return false;
  }

  library_key_binding *b = &l->key_bindings[which];

  c.id = b->id;

  if (!change_db(l, s, rebind, &c)) {
    return false;
  }

  memcpy(b->keys, c.keys, sizeof b->keys);
  b->nkeys = c.nkeys;
  played_bindings(l);
  return true;
}

// a new binding, as lazer's RealmKeyBinding is made: the game's have no
// ruleset and no variant.
static bool new_binding(realm_t *r, library *l, const void *what) {
  const binding_change *c = what;
  realm_class_key_t class;
  realm_value_t id = {.type = RLM_TYPE_UUID};
  realm_value_t none = {.type = RLM_TYPE_NULL};

  (void)l;

  if (!class_of(r, "KeyBinding", &class)) {
    return false;
  }

  memcpy(id.uuid.bytes, c->id, 16);

  realm_object_t *o = realm_object_create_with_primary_key(r, class, id);
  bool global = !c->ruleset[0];
  bool done =
    set(o, prop(r, class, "RulesetName"),
        global ? none : string_of(c->ruleset)) &&
    set(o, prop(r, class, "Variant"), global ? none : int_of(c->variant)) &&
    set(o, prop(r, class, "Action"), int_of(c->action)) &&
    set(o, prop(r, class, "KeyCombination"), string_of(c->text));

  realm_release(o);
  return done;
}

bool library_binding_add(library *l, const storage *s, const char *ruleset,
                         int32_t variant, int32_t action, const uint16_t *keys,
                         uint8_t nkeys) {
  realm_value_t id = new_id();
  binding_change c = {.id = id.uuid.bytes,
                      .ruleset = ruleset ? ruleset : "",
                      .variant = ruleset && ruleset[0] ? variant : 0,
                      .action = action};

  if (strlen(c.ruleset) >= sizeof l->key_bindings->ruleset ||
      !combination(&c, keys, nkeys)) {
    return false;
  }

  library_key_binding *grown =
    realloc(l->key_bindings, (l->nkey_bindings + 1) * sizeof *grown);

  if (!grown) {
    return false;
  }

  l->key_bindings = grown;

  if (!change_db(l, s, new_binding, &c)) {
    return false;
  }

  library_key_binding *b = &l->key_bindings[l->nkey_bindings++];

  *b = (library_key_binding){
    .variant = c.variant, .action = action, .nkeys = c.nkeys};
  memcpy(b->id, id.uuid.bytes, 16);
  memcpy(b->keys, c.keys, sizeof b->keys);
  snprintf(b->ruleset, sizeof b->ruleset, "%s", c.ruleset);
  played_bindings(l);
  return true;
}

static bool unbind(realm_t *r, library *l, const void *what) {
  realm_class_key_t class;
  realm_object_t *o = find(r, "KeyBinding", what, &class);
  bool done = o && realm_object_delete(o);

  (void)l;
  realm_release(o);
  return done;
}

bool library_binding_remove(library *l, const storage *s, uint32_t which) {
  if (which >= l->nkey_bindings ||
      !change_db(l, s, unbind, l->key_bindings[which].id)) {
    return false;
  }

  memmove(&l->key_bindings[which], &l->key_bindings[which + 1],
          (l->nkey_bindings - which - 1) * sizeof *l->key_bindings);
  l->nkey_bindings--;
  played_bindings(l);
  return true;
}

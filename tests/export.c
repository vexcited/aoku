#include "library/library.h"
#include "library/storage.h"

#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int failures;

#define CHECK(what)                                     \
  do {                                                  \
    if (!(what)) {                                      \
      printf("%s:%d: %s\n", __FILE__, __LINE__, #what); \
      failures++;                                       \
    }                                                   \
  } while (0)

static const char REPLAY[] = "the bytes of a replay";

static storage s;
static library l;
static library_score sc;

// the name the replay went out as, nullptr when it did not.
static const char *exported(void) {
  static char path[2048];

  if (!library_export_score(&l, &s, &sc, path, sizeof path)) {
    return nullptr;
  }

  const char *slash = strrchr(path, '/');

  return slash ? slash + 1 : path;
}

static bool holds_replay(const char *name) {
  char path[2048], read[sizeof REPLAY];

  snprintf(path, sizeof path, "%s/exports/%s", s.root, name);

  FILE *f = fopen(path, "rb");

  if (!f) {
    return false;
  }

  size_t len = fread(read, 1, sizeof read, f);

  fclose(f);
  return len == sizeof REPLAY - 1 && !memcmp(read, REPLAY, len);
}

static int removed(const char *path, const struct stat *st, int kind,
                   struct FTW *at) {
  (void)st, (void)kind, (void)at;
  return remove(path);
}

int main(void) {
  char root[] = "/tmp/aoku-export-XXXXXX";
  char name[2048];

  if (!mkdtemp(root)) {
    puts("export: no folder to write in");
    return 1;
  }

  setenv("TZ", "UTC", 1);
  tzset();
  snprintf(s.root, sizeof s.root, "%s", root);
  snprintf(l.user, sizeof l.user, "Guest");

  char artist[] = "an artist", title[] = "a/ti:tle?", mapper[] = "a mapper";
  char version[] = "hard";
  library_map map = {
    .artist = artist, .title = title, .mapper = mapper, .difficulty = version};

  sc.map = &map;
  sc.date = 1764264600;
  CHECK(storage_store(&s, REPLAY, sizeof REPLAY - 1, sc.replay));

  // lazer's GetDisplayTitle, with what a file system refuses left out.
  const char *first =
    "Guest playing an artist - atitle (a mapper) [hard] (2025-11-27_17-30)";

  snprintf(name, sizeof name, "%s.osr", first);

  const char *got = exported();

  CHECK(got && !strcmp(got, name));
  CHECK(got && holds_replay(got));

  // a name taken is numbered, the lowest number free taken.
  snprintf(name, sizeof name, "%s (1).osr", first);
  got = exported();
  CHECK(got && !strcmp(got, name));
  snprintf(name, sizeof name, "%s (2).osr", first);
  got = exported();
  CHECK(got && !strcmp(got, name));

  char path[2048];

  snprintf(path, sizeof path, "%s/exports/%s (1).osr", root, first);
  remove(path);
  snprintf(name, sizeof name, "%s (1).osr", first);
  got = exported();
  CHECK(got && !strcmp(got, name));

  // nobody mapped it and it has no version.
  map.mapper = nullptr;
  map.difficulty = nullptr;
  got = exported();
  CHECK(
    got &&
    !strcmp(got, "Guest playing an artist - atitle (2025-11-27_17-30).osr"));

  // no beatmap at all.
  sc.map = nullptr;
  got = exported();
  CHECK(got && !strcmp(got, "Guest playing unknown (2025-11-27_17-30).osr"));
  sc.map = &map;

  // cut at 208 characters as .net counts them: an é is one, an emoji two.
  char wide[1024] = "";

  for (int i = 0; i < 300; i++) {
    strcat(wide, "\xc3\xa9");
  }

  map.title = wide;
  got = exported();
  CHECK(got && strlen(got) == 26 + 182 * 2 + 4);

  wide[0] = 0;

  for (int i = 0; i < 200; i++) {
    strcat(wide, "\xf0\x9f\x98\x80");
  }

  got = exported();
  CHECK(got && strlen(got) == 26 + 91 * 4 + 4);

  nftw(root, removed, 16, FTW_DEPTH | FTW_PHYS);

  if (failures) {
    printf("%d checks failed\n", failures);
    return 1;
  }

  puts("export: ok");
  return 0;
}

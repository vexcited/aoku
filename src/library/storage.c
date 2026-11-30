#include "storage.h"

#include <CommonCrypto/CommonDigest.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <libgen.h>
#include <mach-o/dyld.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

// lazer names its folder after itself, builds made for working on it use
// `osu-development`.
static const char NAME[] = "osu";

static bool is_folder(const char *path) {
  struct stat st;

  return !stat(path, &st) && S_ISDIR(st.st_mode);
}

static bool is_file(const char *path) {
  struct stat st;

  return !stat(path, &st) && S_ISREG(st.st_mode);
}

// the value of `key` in the lines `Key = Value` of an ini file.
static bool setting(const char *path, const char *key, char *out, size_t size) {
  FILE *f = fopen(path, "r");
  // a line is as long as it is: lazer's Token is longer than most.
  char *line = nullptr;
  size_t room = 0;
  size_t len = strlen(key);
  bool found = false;

  if (!f) {
    return false;
  }

  while (!found && getline(&line, &room, f) >= 0) {
    const char *at = line + len;

    if (strncmp(line, key, len)) {
      continue;
    }

    while (*at == ' ') {
      at++;
    }

    if (*at != '=') {
      continue;
    }

    do {
      at++;
    } while (*at == ' ');

    size_t n = strcspn(at, "\r\n");

    while (n && at[n - 1] == ' ') {
      n--;
    }

    snprintf(out, size, "%.*s", (int)n, at);
    found = true;
  }

  free(line);
  fclose(f);
  return found;
}

// the folder the program is in.
static bool beside(char *out, size_t size) {
  char path[1024];
  char real[1024];
  uint32_t len = sizeof path;

  if (_NSGetExecutablePath(path, &len) || !realpath(path, real)) {
    return false;
  }

  snprintf(out, size, "%s", dirname(real));
  return true;
}

bool storage_find(storage *s, const char *given) {
  static const char *const PARENTS[] = {"Library/Application Support",
                                        ".local/share"};
  const char *home = getenv("HOME");
  char path[1100];
  bool found = false;

  *s = (storage){};

  if (given) {
    snprintf(s->root, sizeof s->root, "%s", given);
    return is_folder(s->root);
  }

  if (beside(s->root, sizeof s->root)) {
    storage_path(s, "framework.ini", path, sizeof path);
    found = is_file(path);
  }

  for (size_t i = 0; !found && home && i < sizeof PARENTS / sizeof *PARENTS;
       i++) {
    snprintf(s->root, sizeof s->root, "%s/%s/%s", home, PARENTS[i], NAME);
    found = is_folder(s->root);
  }

  if (!found) {
    return false;
  }

  // a player may have moved it all elsewhere, storage.ini stays to say where.
  // lazer goes on with this folder when the other cannot be reached.
  storage_path(s, "storage.ini", path, sizeof path);

  if (setting(path, "FullPath", path, sizeof path) && path[0] &&
      is_folder(path)) {
    snprintf(s->root, sizeof s->root, "%s", path);
  }

  return true;
}

void storage_path(const storage *s, const char *name, char *out, size_t size) {
  snprintf(out, size, "%s/%s", s->root, name);
}

bool storage_file(const storage *s, const char *hash, char *out, size_t size) {
  if (strlen(hash) != 64) {
    return false;
  }

  for (const char *c = hash; *c; c++) {
    if (!isxdigit((unsigned char)*c)) {
      return false;
    }
  }

  snprintf(out, size, "%s/files/%.1s/%.2s/%s", s->root, hash, hash, hash);
  return true;
}

bool storage_setting(const storage *s, const char *file, const char *key,
                     char *out, size_t size) {
  char path[1100];

  storage_path(s, file, path, sizeof path);
  return setting(path, key, out, size);
}

double storage_number(const storage *s, const char *file, const char *key,
                      double otherwise) {
  char value[64];
  char *end;

  if (!storage_setting(s, file, key, value, sizeof value)) {
    return otherwise;
  }

  double number = strtod(value, &end);

  return end == value ? otherwise : number;
}

bool storage_flag(const storage *s, const char *file, const char *key,
                  bool otherwise) {
  char value[16];

  if (!storage_setting(s, file, key, value, sizeof value)) {
    return otherwise;
  }

  return !strcasecmp(value, "true") ||
         (strcasecmp(value, "false") && otherwise);
}

// the whole of a file, ended by a 0, from malloc.
static char *slurp(const char *path, size_t *len) {
  FILE *f = fopen(path, "rb");
  char *text = nullptr;
  long size;

  *len = 0;

  if (!f) {
    return nullptr;
  }

  if (!fseek(f, 0, SEEK_END) && (size = ftell(f)) >= 0 &&
      !fseek(f, 0, SEEK_SET) && (text = malloc((size_t)size + 1))) {
    *len = fread(text, 1, (size_t)size, f);
    text[*len] = 0;
  }

  fclose(f);
  return text;
}

// writes a file whole or not at all: beside it first, then in its place.
static bool replace(const char *path, const void *bytes, size_t len) {
  char beside[1200];

  snprintf(beside, sizeof beside, "%s.aoku", path);

  FILE *f = fopen(beside, "wb");

  if (!f) {
    return false;
  }

  bool written = fwrite(bytes, 1, len, f) == len;

  written = !fflush(f) && !fsync(fileno(f)) && written;
  fclose(f);

  if (!written || rename(beside, path)) {
    remove(beside);
    return false;
  }

  return true;
}

bool storage_set(const storage *s, const char *file, const char *key,
                 const char *value) {
  char path[1100];
  size_t len;
  size_t klen = strlen(key);

  storage_path(s, file, path, sizeof path);

  char *old = slurp(path, &len);
  char *new = malloc(len + klen + strlen(value) + 8);
  size_t at = 0;
  bool set = false;

  if (!old || !new) {
    free(old);
    free(new);
    return false;
  }

  for (const char *line = old; *line;) {
    const char *end = strchr(line, '\n');
    size_t n = end ? (size_t)(end - line) + 1 : strlen(line);
    const char *after = line + klen;

    while (!strncmp(line, key, klen) && *after == ' ') {
      after++;
    }

    if (!set && !strncmp(line, key, klen) && *after == '=') {
      at += (size_t)sprintf(new + at, "%s = %s\n", key, value);
      set = true;
    }
    else {
      memcpy(new + at, line, n);
      at += n;
    }

    line += n;
  }

  if (!set) {
    if (at && new[at - 1] != '\n') {
      new[at++] = '\n';
    }

    at += (size_t)sprintf(new + at, "%s = %s\n", key, value);
  }

  bool written = replace(path, new, at);

  free(old);
  free(new);
  return written;
}

void storage_hash(const void *bytes, size_t len, char hash[65]) {
  uint8_t digest[CC_SHA256_DIGEST_LENGTH];

  CC_SHA256(bytes, (CC_LONG)len, digest);

  for (size_t i = 0; i < sizeof digest; i++) {
    sprintf(hash + i * 2, "%02x", digest[i]);
  }
}

bool storage_store(const storage *s, const void *bytes, size_t len,
                   char hash[65]) {
  char path[1200];

  storage_hash(bytes, len, hash);

  // files, then files/a, then files/a/ab, as lazer lays them out.
  for (int depth = 0; depth < 3; depth++) {
    int at = snprintf(path, sizeof path, "%s/files", s->root);

    if (depth > 0) {
      at += snprintf(path + at, sizeof path - (size_t)at, "/%.1s", hash);
    }

    if (depth > 1) {
      snprintf(path + at, sizeof path - (size_t)at, "/%.2s", hash);
    }

    if (mkdir(path, 0o755) && errno != EEXIST) {
      return false;
    }
  }

  storage_file(s, hash, path, sizeof path);

  // a file is what its name says, one already there needs no writing.
  return is_file(path) || replace(path, bytes, len);
}

// lazer's GetValidFilename: what some file system refuses is left out.
static void valid_filename(const char *name, char *out, size_t size) {
  size_t at = 0;

  for (const char *c = name; *c && at + 1 < size; c++) {
    if ((unsigned char)*c >= 32 && !strchr("\"<>|:*?\\/", *c)) {
      out[at++] = *c;
    }
  }

  out[at] = 0;
}

// cut at `most` characters as .net counts them, in units of utf-16.
static void cut(char *name, size_t most) {
  size_t units = 0;

  for (char *c = name; *c; c++) {
    unsigned char b = (unsigned char)*c;

    if ((b & 0xc0) == 0x80) {
      continue;
    }

    units += b >= 0xf0 ? 2 : 1;

    if (units > most) {
      *c = 0;
      return;
    }
  }
}

// the number of a copy lazer's NamingUtils reads in `entry`: 0 for `name`
// then `extension`, n for `name (n)` then it, either in any case. -1 when
// it is of another name.
static int64_t copy_number(const char *entry, const char *name,
                           const char *extension) {
  size_t n = strlen(name), e = strlen(extension), len = strlen(entry);

  if (len < n + e || strncasecmp(entry, name, n) ||
      strcasecmp(entry + len - e, extension)) {
    return -1;
  }

  const char *rest = entry + n;
  size_t left = len - n - e;

  if (!left) {
    return 0;
  }

  if (left < 4 || rest[0] != ' ' || rest[1] != '(' || rest[left - 1] != ')' ||
      rest[2] < '1' || rest[2] > '9') {
    return -1;
  }

  int64_t number = 0;

  for (size_t i = 2; i < left - 1; i++) {
    if (!isdigit((unsigned char)rest[i]) || number > INT32_MAX / 10) {
      return -1;
    }

    number = number * 10 + rest[i] - '0';
  }

  return number;
}

// the lowest number no file or folder of `folder` has the name with.
static uint32_t free_number(const char *folder, const char *name,
                            const char *extension) {
  DIR *d = opendir(folder);
  int64_t *taken = nullptr;
  size_t ntaken = 0, room = 0;

  if (!d) {
    return 0;
  }

  for (struct dirent *e; (e = readdir(d));) {
    int64_t number = copy_number(e->d_name, name, extension);

    if (number < 0) {
      continue;
    }

    if (ntaken == room) {
      room = room ? room * 2 : 16;

      int64_t *more = realloc(taken, room * sizeof *taken);

      if (!more) {
        break;
      }

      taken = more;
    }

    taken[ntaken++] = number;
  }

  closedir(d);

  uint32_t best = 0;

  for (bool again = true; again;) {
    again = false;

    for (size_t i = 0; i < ntaken; i++) {
      if (taken[i] == best) {
        best++;
        again = true;
      }
    }
  }

  free(taken);
  return best;
}

bool storage_export(const storage *s, const char *hash, const char *name,
                    const char *extension, char *out, size_t size) {
  // lazer's MAX_FILENAME_LENGTH, room left for what CreateFileSafely adds.
  static constexpr size_t MOST = 255 - (32 + 4 + 2 + 5);
  char folder[1100], from[1200], wanted[1024];
  size_t len;

  valid_filename(name, wanted, sizeof wanted);
  cut(wanted, MOST - strlen(extension));
  storage_path(s, "exports", folder, sizeof folder);

  if (!storage_file(s, hash, from, sizeof from) ||
      (mkdir(folder, 0o755) && errno != EEXIST)) {
    return false;
  }

  uint32_t number = free_number(folder, wanted, extension);
  int written =
    number
      ? snprintf(out, size, "%s/%s (%u)%s", folder, wanted, number, extension)
      : snprintf(out, size, "%s/%s%s", folder, wanted, extension);

  if (written < 0 || (size_t)written >= size) {
    return false;
  }

  char *bytes = slurp(from, &len);
  bool kept = bytes && replace(out, bytes, len);

  free(bytes);
  return kept;
}

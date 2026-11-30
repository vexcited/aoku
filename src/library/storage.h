#ifndef AOKU_STORAGE_H
#define AOKU_STORAGE_H

#include <stddef.h>

typedef struct {
  char root[1024];
} storage;

// finds the folder as lazer does: the one of the program when a
// framework.ini is beside it, else `osu` in ~/Library/Application Support
// or in ~/.local/share, whichever is there first, then the one its
// storage.ini moved everything to. `given` is taken as it is instead.
// nothing is ever written there.
bool storage_find(storage *s, const char *given);
// where `name` is in the folder: client.realm, game.ini...
void storage_path(const storage *s, const char *name, char *out, size_t size);
// where the file with this sha-256 is: files/a/ab/abcd... false when `hash`
// is no such hash.
bool storage_file(const storage *s, const char *hash, char *out, size_t size);
// what `key` is set to in one of the ini files of the folder.
bool storage_setting(const storage *s, const char *file, const char *key,
                     char *out, size_t size);
// the same as a number or as True and False, `otherwise` when not set.
double storage_number(const storage *s, const char *file, const char *key,
                      double otherwise);
bool storage_flag(const storage *s, const char *file, const char *key,
                  bool otherwise);
// sets `key` in one of the ini files, the rest of it kept as it is. lazer
// writes its own again when it closes, so this holds while it is not open.
bool storage_set(const storage *s, const char *file, const char *key,
                 const char *value);
// the sha-256 of `len` bytes as lazer writes one, 64 digits.
void storage_hash(const void *bytes, size_t len, char hash[65]);
// writes `len` bytes into the store, as lazer keeps a file: named after its
// sha-256, which `hash` is given.
bool storage_store(const storage *s, const void *bytes, size_t len,
                   char hash[65]);
// lazer's LegacyExporter: the stored file with this sha-256 copied into the
// exports of the folder, named `name` without what a file system refuses,
// then `extension`, and a number between them when the name is taken.
// `out` is where it went. false when nothing was written.
bool storage_export(const storage *s, const char *hash, const char *name,
                    const char *extension, char *out, size_t size);

#endif

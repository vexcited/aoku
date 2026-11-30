#ifndef AOKU_ARCHIVE_H
#define AOKU_ARCHIVE_H

#include <stddef.h>
#include <stdint.h>

// what is in a zip archive held in memory, as an .osz is.

// the first entry whose name ends with `ending`, whatever its case: its
// bytes as they were packed, from malloc, and how many there are in `size`.
// nullptr when there is none or it cannot be read.
uint8_t *archive_read(const uint8_t *zip, size_t length, const char *ending,
                      size_t *size);

#endif

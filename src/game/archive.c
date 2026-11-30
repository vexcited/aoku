#include "archive.h"

#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <zlib.h>

// the records of a zip, by the four bytes they start with.
static constexpr uint32_t END = 0x06054b50;
static constexpr uint32_t ENTRY = 0x02014b50;
static constexpr uint32_t LOCAL = 0x04034b50;

static uint32_t u16(const uint8_t *p) {
  return (uint32_t)p[0] | (uint32_t)p[1] << 8;
}

static uint32_t u32(const uint8_t *p) {
  return u16(p) | u16(p + 2) << 16;
}

// what was deflated, raw as zip keeps it, into `size` bytes.
static uint8_t *inflated(const uint8_t *packed, size_t length, size_t size) {
  uint8_t *out = malloc(size ? size : 1);
  z_stream z = {.next_in = (Bytef *)packed,
                .avail_in = (uInt)length,
                .next_out = out,
                .avail_out = (uInt)size};

  if (!out || inflateInit2(&z, -15) != Z_OK) {
    free(out);
    return nullptr;
  }

  int status = inflate(&z, Z_FINISH);

  inflateEnd(&z);

  if (status != Z_STREAM_END || z.total_out != size) {
    free(out);
    return nullptr;
  }

  return out;
}

static bool ends_with(const uint8_t *name, size_t n, const char *ending) {
  size_t e = strlen(ending);

  return n >= e && !strncasecmp((const char *)name + n - e, ending, e);
}

uint8_t *archive_read(const uint8_t *zip, size_t length, const char *ending,
                      size_t *size) {
  // the record that ends it is the last, a comment of up to 64k after it.
  size_t at = length >= 22 ? length - 22 : 0;
  size_t lowest = length > 22 + 65535 ? length - 22 - 65535 : 0;

  while (at > lowest && u32(zip + at) != END) {
    at--;
  }

  if (length < 22 || u32(zip + at) != END) {
    return nullptr;
  }

  uint32_t entries = u16(zip + at + 10);
  size_t entry = u32(zip + at + 16);

  for (uint32_t i = 0; i < entries; i++) {
    if (entry + 46 > length || u32(zip + entry) != ENTRY) {
      return nullptr;
    }

    const uint8_t *e = zip + entry;
    uint32_t method = u16(e + 10);
    size_t packed = u32(e + 20);
    size_t whole = u32(e + 24);
    size_t name = u16(e + 28);
    size_t local = u32(e + 42);

    if (entry + 46 + name > length) {
      return nullptr;
    }

    if (ends_with(e + 46, name, ending)) {
      if (local + 30 > length || u32(zip + local) != LOCAL) {
        return nullptr;
      }

      size_t data = local + 30 + u16(zip + local + 26) + u16(zip + local + 28);

      if (data + packed > length || (method != 0 && method != 8)) {
        return nullptr;
      }

      uint8_t *out = nullptr;

      if (method == 8) {
        out = inflated(zip + data, packed, whole);
      }
      else if ((out = malloc(packed ? packed : 1))) {
        memcpy(out, zip + data, packed);
      }

      *size = whole;
      return out;
    }

    entry += 46 + name + u16(e + 30) + u16(e + 32);
  }

  return nullptr;
}

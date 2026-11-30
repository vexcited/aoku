#ifndef AOKU_RESOURCES_H
#define AOKU_RESOURCES_H

#include <stddef.h>
#include <stdint.h>

// what of ppy/osu-resources is built into aoku, the way lazer has the whole
// of it built into its own resources: sounds, fonts and pictures, each by
// the path it has there under osu.Game.Resources.

typedef struct {
  const char *name;
  const uint8_t *data;
  size_t size;
} resource;

// the file named `name`, like "Samples/Menu/button-hover.wav". nullptr when
// it is not built in.
[[gnu::pure]] const resource *resource_find(const char *name);

#endif

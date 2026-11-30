#include "resources.h"

#include <string.h>
#include <strings.h>

// made when the build is configured, from the files CMakeLists.txt names.
extern const resource RESOURCES[];
extern const uint32_t RESOURCE_COUNT;

// lazer finds its resources whatever their case: a font of osu-resources
// names its page Semibold where the file is SemiBold.
const resource *resource_find(const char *name) {
  for (uint32_t i = 0; i < RESOURCE_COUNT; i++) {
    if (!strcasecmp(RESOURCES[i].name, name)) {
      return &RESOURCES[i];
    }
  }

  return nullptr;
}

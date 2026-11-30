#include "library/library.h"

#include <stdio.h>

// aoku-library [folder]: where the data of osu!lazer is and the beatmaps
// found in it.
int main(int argc, char **argv) {
  storage s;
  library l;

  if (!storage_find(&s, argc > 1 ? argv[1] : nullptr)) {
    fputs("no folder of osu!lazer was found\n", stderr);
    return 1;
  }

  printf("%s\n", s.root);

  if (!library_load(&l, &s)) {
    fputs("its database cannot be read\n", stderr);
    return 1;
  }

  for (uint32_t i = 0; i < l.nmaps; i++) {
    const library_map *m = &l.maps[i];

    printf("%4u  %5.2f  %s - %s [%s] by %s, %.0f s at %.0f bpm, status "
           "%d%s%s%s\n",
           m->set, m->stars, m->artist ? m->artist : "",
           m->title ? m->title : "", m->difficulty ? m->difficulty : "",
           m->mapper ? m->mapper : "", m->length / 1000, m->bpm, m->status,
           m->audio[0] ? "" : ", no song", m->background[0] ? "" : ", no image",
           m->hidden ? ", hidden" : "");
  }

  for (uint32_t i = 0; i < l.ncollections; i++) {
    printf("collection %s, %u beatmaps\n", l.collections[i].name,
           l.collections[i].count);
  }

  for (uint32_t i = 0; i < l.npresets; i++) {
    printf("preset %s: %s\n", l.presets[i].name, l.presets[i].mods);
  }

  printf("%u beatmaps in %u sets, %u plays, %u files in the skin, %u key "
         "bindings, played as %s\n",
         l.nmaps, l.nsets, l.nplays, l.nskin, l.nbindings, l.user);
  library_free(&l);
  return 0;
}

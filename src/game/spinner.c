#include "spinner.h"

#include "tween.h"

#include <math.h>

// it turns once in that long, and by a quarter every beat.
static constexpr double SPIN = 3150;
static constexpr double BEAT = 1000;

void spinner_init(spinner *s, canvas *c) {
  *s = (spinner){.notch = canvas_icon_image(c, ICON_NOTCH)};
}

void spinner_free(spinner *s, canvas *c) {
  canvas_image_free(c, &s->notch);
}

void spinner_draw(spinner *s, canvas *c, aoku_vec2 at, float wide, float u,
                  bool boxed, float alpha, double time) {
  civue_draw_list *d = &c->list;
  civue_vec2 about = {at.x, at.y};
  float side = wide * u;
  // a beat every second without a song, a third of it early.
  double beats = (time + BEAT / 3) / BEAT;
  float turn = (float)M_PI / 2 *
               ((float)fmod(floor(beats), 4) +
                eased(EASE_IN_OUT_QUART, (float)(beats - floor(beats))));
  float spun = (float)fmod(time / SPIN, 1) * 2 * (float)M_PI;
  // its notch is 0.6 of it in a box only.
  float half = side * (boxed ? 0.3f : 0.5f);
  civue_rect r = {at.x - half, at.y - half, at.x + half, at.y + half};

  if (alpha <= 0) {
    return;
  }

  if (boxed) {
    civue_rect around = {at.x - side / 2, at.y - side / 2, at.x + side / 2,
                         at.y + side / 2};
    float corner = side / 4;
    civue_color dark = rgb(0x000000, 0.2f * alpha);

    civue_dl_set_turn(d, turn, about);
    civue_dl_fill(d, around, corner, rgb(0x000000, 0.7f * alpha));
    // its triangles stay upright in the box that turns.
    risers_rise(&s->boxed, wide, wide, 2, 0.8f, time);
    civue_dl_push_clip(d, around);
    civue_dl_push_round(d, around, (float[4]){corner, corner, corner, corner});
    risers_draw(c, &s->boxed, about, wide, wide, u, turn, dark, 1);
    civue_dl_pop_round(d);
    civue_dl_pop_clip(d);
  }

  civue_dl_set_turn(d, turn + spun, about);

  if (s->notch.texture) {
    civue_dl_image_tinted(d, s->notch.texture, r, (float[4]){0, 0, 1, 1},
                          (float[4]){alpha, alpha, alpha, alpha}, false);
  }
  else {
    canvas_icon(c, ICON_NOTCH, at, half * 2, fade(CANVAS_WHITE, alpha));
  }

  civue_dl_set_turn(d, 0, about);

  // without a box, its triangles are in a circle inside its ring: clear at
  // the top of it, white at the bottom.
  if (!boxed) {
    float within = wide * 0.8f;
    float radius = within * u / 2;
    civue_rect around = {at.x - radius, at.y - radius, at.x + radius,
                         at.y + radius};

    risers_rise(&s->ringed, within, within, 4, 1, time);
    civue_dl_push_clip(d, around);
    civue_dl_push_round(d, around, (float[4]){radius, radius, radius, radius});
    risers_draw(c, &s->ringed, about, within, within, u, 0,
                fade(CANVAS_WHITE, 0.4f * alpha), 0);
    civue_dl_pop_round(d);
    civue_dl_pop_clip(d);
  }
}

void spinner_layer(spinner *s, canvas *c, civue_rect r, float corner, float u,
                   float alpha, double time) {
  float w = (float)(r.x1 - r.x0), h = (float)(r.y1 - r.y0);
  float side = clampf(fminf(w, h) / u * 0.25f, 20, 80);

  if (alpha <= 0) {
    return;
  }

  civue_dl_fill(&c->list, r, corner, rgb(0x000000, 0.5f * alpha));
  spinner_draw(s, c, (aoku_vec2){(float)r.x0 + w / 2, (float)r.y0 + h / 2},
               side, u, true, alpha, time);
}

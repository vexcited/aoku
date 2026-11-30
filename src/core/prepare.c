#include <aoku/beatmap.h>

#include "convert.h"

#include <math.h>
#include <stddefer.h>
#include <stdlib.h>
#include <string.h>

// lazer's float math is never fused, nor is it here.
#pragma STDC FP_CONTRACT OFF

// how far a bezier may be from its control polygon to be drawn as it.
static constexpr float BEZIER_TOLERANCE = 0.25f;
// how far an arc may be from the segments that draw it.
static constexpr float ARC_TOLERANCE = 0.1f;
// segments a catmull piece is cut in.
static constexpr uint32_t CATMULL_DETAIL = 50;
// objects closer than this stack.
static constexpr float STACK_DISTANCE = 3;
// how long before its end a slider may be let go, milliseconds.
static constexpr double TAIL_LENIENCY = 36;
// pixels a beat at a slider multiplier of 1.
static constexpr double SCORING_DISTANCE = 100;

typedef struct {
  aoku_vec2 *at;
  uint32_t n, room;
} points;

typedef struct {
  aoku_node *at;
  uint32_t n, room;
} nodes;

static void push(points *p, aoku_vec2 v) {
  if (p->n == p->room) {
    p->room = p->room ? p->room * 2 : 1024;
    p->at = realloc(p->at, p->room * sizeof *p->at);

    if (!p->at) {
      cilo_oom(p->room * sizeof *p->at);
    }
  }

  p->at[p->n++] = v;
}

static void push_node(nodes *p, aoku_node v) {
  if (p->n == p->room) {
    p->room = p->room ? p->room * 2 : 1024;
    p->at = realloc(p->at, p->room * sizeof *p->at);

    if (!p->at) {
      cilo_oom(p->room * sizeof *p->at);
    }
  }

  p->at[p->n++] = v;
}

static inline aoku_vec2 add(aoku_vec2 a, aoku_vec2 b) {
  return (aoku_vec2){a.x + b.x, a.y + b.y};
}

static inline aoku_vec2 sub(aoku_vec2 a, aoku_vec2 b) {
  return (aoku_vec2){a.x - b.x, a.y - b.y};
}

static inline aoku_vec2 mul(aoku_vec2 a, float s) {
  return (aoku_vec2){a.x * s, a.y * s};
}

static inline float length(aoku_vec2 a) {
  return sqrtf(a.x * a.x + a.y * a.y);
}

static inline float distance(aoku_vec2 a, aoku_vec2 b) {
  return length(sub(a, b));
}

/* ========================================================================== */
/* curves, cut into segments the way the game cuts them: a path here goes     */
/* through the same points, so a slider ends and ticks where it does there.   */
/* ========================================================================== */

static bool flat_enough(const aoku_vec2 *c, uint32_t count) {
  for (uint32_t i = 1; i + 1 < count; i++) {
    aoku_vec2 bend = add(sub(c[i - 1], mul(c[i], 2)), c[i + 1]);

    if (bend.x * bend.x + bend.y * bend.y >
        BEZIER_TOLERANCE * BEZIER_TOLERANCE * 4) {
      return false;
    }
  }

  return true;
}

// cuts a bezier in two at its middle, de casteljau's way.
static void subdivide(const aoku_vec2 *c, aoku_vec2 *l, aoku_vec2 *r,
                      aoku_vec2 *mid, uint32_t count) {
  memcpy(mid, c, count * sizeof *c);

  for (uint32_t i = 0; i < count; i++) {
    l[i] = mid[0];
    r[count - i - 1] = mid[count - i - 1];

    for (uint32_t j = 0; j + i + 1 < count; j++) {
      mid[j] = mul(add(mid[j], mid[j + 1]), 0.5f);
    }
  }
}

// a flat bezier as the points of its control polygon, smoothed.
static void approximate(const aoku_vec2 *c, points *out, aoku_vec2 *buf1,
                        aoku_vec2 *buf2, uint32_t count) {
  aoku_vec2 *l = buf2;
  aoku_vec2 *r = buf1;

  subdivide(c, l, r, buf1, count);

  for (uint32_t i = 0; i + 1 < count; i++) {
    l[count + i] = r[i + 1];
  }

  push(out, c[0]);

  for (uint32_t i = 1; i + 1 < count; i++) {
    uint32_t at = 2 * i;

    push(out, mul(add(add(l[at - 1], mul(l[at], 2)), l[at + 1]), 0.25f));
  }
}

// a b-spline of `degree` through `c`, a plain bezier when the degree is the
// number of points or 0.
static void bspline(cilo_arena *tmp, points *out, const aoku_vec2 *c,
                    uint32_t count, uint32_t degree) {
  if (count < 2) {
    if (count) {
      push(out, c[0]);
    }

    return;
  }

  uint32_t last = count - 1;

  degree = !degree || degree > last ? last : degree;

  uint32_t size = degree + 1;
  uint32_t pieces = last - degree + 1;
  // every piece is cut until it is flat, the stack only holds what is left
  // to cut and a spare for each.
  uint32_t room = pieces + 64;
  aoku_vec2 **stack = cilo_arena_alloc(tmp, room * sizeof *stack, 8);
  aoku_vec2 **spare = cilo_arena_alloc(tmp, room * sizeof *spare, 8);
  uint32_t nstack = 0;
  uint32_t nspare = 0;
  aoku_vec2 *work = cilo_arena_alloc(tmp, count * sizeof *work, 4);

  memcpy(work, c, count * sizeof *c);

  // the bezier pieces of the spline, by inserting knots. the last one is cut
  // first, so they are stacked from the end.
  for (uint32_t i = 0; i < pieces - 1; i++) {
    aoku_vec2 *piece = cilo_arena_alloc(tmp, size * sizeof *piece, 4);

    piece[0] = work[i];

    for (uint32_t j = 0; j + 1 < degree; j++) {
      piece[j + 1] = work[i + 1];

      for (uint32_t k = 1; k < degree - j; k++) {
        uint32_t l = k < last - degree - i ? k : last - degree - i;

        aoku_vec2 sum = add(mul(work[i + k], (float)l), work[i + k + 1]);

        work[i + k] =
          (aoku_vec2){sum.x / (float)(l + 1), sum.y / (float)(l + 1)};
      }
    }

    piece[degree] = work[i + 1];
    stack[pieces - 1 - i] = piece;
  }

  stack[0] = work + (last - degree);
  nstack = pieces;

  aoku_vec2 *buf1 = cilo_arena_alloc(tmp, size * sizeof *buf1, 4);
  aoku_vec2 *buf2 = cilo_arena_alloc(tmp, (degree * 2 + 1) * sizeof *buf2, 4);

  while (nstack) {
    aoku_vec2 *parent = stack[--nstack];

    if (flat_enough(parent, size)) {
      approximate(parent, out, buf1, buf2, size);

      if (nspare < room) {
        spare[nspare++] = parent;
      }

      continue;
    }

    aoku_vec2 *right =
      nspare ? spare[--nspare] : cilo_arena_alloc(tmp, size * sizeof *right, 4);

    subdivide(parent, buf2, right, buf1, size);
    memcpy(parent, buf2, size * sizeof *parent);

    if (nstack + 2 > room) {
      aoku_vec2 **grown = cilo_arena_alloc(tmp, room * 2 * sizeof *grown, 8);
      aoku_vec2 **spares = cilo_arena_alloc(tmp, room * 2 * sizeof *spares, 8);

      memcpy(grown, stack, nstack * sizeof *stack);
      memcpy(spares, spare, nspare * sizeof *spare);
      stack = grown;
      spare = spares;
      room *= 2;
    }

    stack[nstack++] = right;
    stack[nstack++] = parent;
  }

  push(out, c[last]);
}

static aoku_vec2 catmull_point(aoku_vec2 a, aoku_vec2 b, aoku_vec2 c,
                               aoku_vec2 d, float t) {
  float t2 = t * t;
  float t3 = t * t2;

  return (aoku_vec2){
    0.5f *
      (2 * b.x + (-a.x + c.x) * t + (2 * a.x - 5 * b.x + 4 * c.x - d.x) * t2 +
       (-a.x + 3 * b.x - 3 * c.x + d.x) * t3),
    0.5f *
      (2 * b.y + (-a.y + c.y) * t + (2 * a.y - 5 * b.y + 4 * c.y - d.y) * t2 +
       (-a.y + 3 * b.y - 3 * c.y + d.y) * t3),
  };
}

// returns the length of what was dropped: as the first game draws them,
// lazer keeps the points of a catmull 6 pixels apart, with the last of each
// knot, and counts what it drops at the start of the path.
static double catmull(points *out, const aoku_vec2 *c, uint32_t count) {
  uint32_t first = out->n;

  for (uint32_t i = 0; i + 1 < count; i++) {
    aoku_vec2 a = i ? c[i - 1] : c[i];
    aoku_vec2 b = c[i];
    aoku_vec2 d = c[i + 1];
    aoku_vec2 e = i + 2 < count ? c[i + 2] : sub(add(d, d), b);

    for (uint32_t s = 0; s < CATMULL_DETAIL; s++) {
      push(out, catmull_point(a, b, d, e, (float)s / CATMULL_DETAIL));
      push(out, catmull_point(a, b, d, e, (float)(s + 1) / CATMULL_DETAIL));
    }
  }

  aoku_vec2 *at = out->at + first;
  uint32_t n = out->n - first;
  uint32_t kept = 0;
  bool open = false;
  aoku_vec2 start = {};
  aoku_vec2 previous = {};
  double removed = 0;
  double dropped = 0;

  for (uint32_t i = 0; i < n; i++) {
    aoku_vec2 point = at[i];

    if (!open) {
      at[kept++] = point;
      start = point;
      previous = point;
      open = true;
      continue;
    }

    double from_start = distance(start, point);

    removed += distance(previous, point);
    previous = point;

    if (from_start > 6 || (i + 1) % (CATMULL_DETAIL * 2) == 0 || i == n - 1) {
      at[kept++] = point;
      dropped += removed - from_start;
      open = false;
      removed = 0;
    }
  }

  out->n = first + kept;
  return dropped;
}

// the arc of the circle through three points. false when it is to be drawn
// as a bezier: the points are on a line, or the arc is too fine.
static bool arc(points *out, const aoku_vec2 *p) {
  aoku_vec2 a = p[0];
  aoku_vec2 b = p[1];
  aoku_vec2 c = p[2];

  if (fabsf((b.y - a.y) * (c.x - a.x) - (b.x - a.x) * (c.y - a.y)) <= 1e-3f) {
    return false;
  }

  float d = 2 * (a.x * (b.y - c.y) + b.x * (c.y - a.y) + c.x * (a.y - b.y));
  float a2 = a.x * a.x + a.y * a.y;
  float b2 = b.x * b.x + b.y * b.y;
  float c2 = c.x * c.x + c.y * c.y;
  aoku_vec2 centre = {
    (a2 * (b.y - c.y) + b2 * (c.y - a.y) + c2 * (a.y - b.y)) / d,
    (a2 * (c.x - b.x) + b2 * (a.x - c.x) + c2 * (b.x - a.x)) / d,
  };
  aoku_vec2 from = sub(a, centre);
  aoku_vec2 to = sub(c, centre);
  float radius = length(from);
  double start = atan2(from.y, from.x);
  double end = atan2(to.y, to.x);

  while (end < start) {
    end += 2 * M_PI;
  }

  double direction = 1;
  double range = end - start;
  aoku_vec2 chord = sub(c, a);
  aoku_vec2 ortho = {chord.y, -chord.x};
  aoku_vec2 side = sub(b, a);

  // the middle point says which way round the arc goes.
  if (ortho.x * side.x + ortho.y * side.y < 0) {
    direction = -1;
    range = 2 * M_PI - range;
  }

  uint32_t count = 2;

  if (2 * radius > ARC_TOLERANCE) {
    double steps = ceil(range / (2 * acos(1 - ARC_TOLERANCE / radius)));

    if (!(steps < 1000)) {
      return false;
    }

    count = steps > 2 ? (uint32_t)steps : 2;
  }

  for (uint32_t i = 0; i < count; i++) {
    double theta = start + direction * ((double)i / (count - 1)) * range;

    push(out, add(centre, mul((aoku_vec2){(float)cos(theta), (float)sin(theta)},
                              radius)));
  }

  return true;
}

// returns the length a catmull drops, 0 for the other types.
static double sub_path(cilo_arena *tmp, points *out, const aoku_vec2 *c,
                       uint32_t count, aoku_path_type type, uint32_t degree) {
  switch (type) {
    case AOKU_PATH_LINEAR:
    case AOKU_PATH_NONE:
      for (uint32_t i = 0; i < count; i++) {
        push(out, c[i]);
      }

      return 0;

    case AOKU_PATH_PERFECT:
      if (count == 3 && arc(out, c)) {
        return 0;
      }

      break;

    case AOKU_PATH_CATMULL:
      return catmull(out, c, count);

    case AOKU_PATH_BEZIER:
      break;
  }

  bspline(tmp, out, c, count, type == AOKU_PATH_BEZIER ? degree : 0);
  return 0;
}

// the points of a slider's path and the distance run at each, appended to
// `path` and `lengths`. returns the distance of the whole.
static double build_path(cilo_arena *tmp, points *path, points *piece,
                         double **lengths, uint32_t *lengths_room,
                         const aoku_beatmap *b, aoku_slider *s) {
  const aoku_control *controls = b->controls + s->controls;
  uint32_t count = s->ncontrols;
  uint32_t first = path->n;
  aoku_vec2 *vertices =
    cilo_arena_alloc(tmp, (count + 1) * sizeof *vertices, 4);
  double dropped = 0;

  for (uint32_t i = 0; i < count; i++) {
    vertices[i] = controls[i].at;
  }

  // a point with a type ends a segment and starts the next.
  for (uint32_t i = 0, start = 0; i < count; i++) {
    if (controls[i].type == AOKU_PATH_NONE && i + 1 < count) {
      continue;
    }

    uint32_t n = i - start + 1;

    if (n == 1) {
      push(path, vertices[start]);
    }
    else {
      piece->n = 0;
      dropped += sub_path(tmp, piece, vertices + start, n, controls[start].type,
                          controls[start].degree);

      // the point two segments share is kept once.
      bool skip = path->n > first && piece->n &&
                  path->at[path->n - 1].x == piece->at[0].x &&
                  path->at[path->n - 1].y == piece->at[0].y;

      for (uint32_t j = skip; j < piece->n; j++) {
        push(path, piece->at[j]);
      }
    }

    start = i;
  }

  if (path->n == first) {
    push(path, (aoku_vec2){});
  }

  if (path->n > *lengths_room) {
    *lengths_room = path->room;
    *lengths = realloc(*lengths, *lengths_room * sizeof **lengths);

    if (!*lengths) {
      cilo_oom(*lengths_room * sizeof **lengths);
    }
  }

  aoku_vec2 *at = path->at + first;
  double *run = *lengths + first;
  uint32_t n = path->n - first;
  // what a catmull dropped counts from the start, the length stays whole.
  double total = dropped;

  run[0] = 0;

  for (uint32_t i = 1; i < n; i++) {
    total += distance(at[i], at[i - 1]);
    run[i] = total;
  }

  double expected = s->length;

  // the map says how long the slider is: the path is cut to that, or its last
  // segment is carried on to it.
  if (expected > 0 && expected != total) {
    bool doubled =
      n >= 2 && at[n - 1].x == at[n - 2].x && at[n - 1].y == at[n - 2].y;

    if (!(doubled && expected > total)) {
      uint32_t end = n - 1;

      if (total > expected) {
        while (end > 0 && run[end - 1] >= expected) {
          end--;
        }
      }

      if (end == 0) {
        n = 1;
        total = 0;
      }
      else {
        aoku_vec2 step = sub(at[end], at[end - 1]);
        float size = length(step);

        // normalised as osuTK does it, by a multiply with the inverse.
        if (size > 0) {
          aoku_vec2 direction = mul(step, 1.0f / size);

          at[end] =
            add(at[end - 1], mul(direction, (float)(expected - run[end - 1])));
        }

        run[end] = expected;
        total = expected;
        n = end + 1;
      }
    }
  }

  path->n = first + n;
  s->points = first;
  s->npoints = n;
  return total;
}

static aoku_vec2 position_in(const aoku_vec2 *at, const double *run, uint32_t n,
                             double total, double progress) {
  double d = (progress < 0 ? 0 : progress > 1 ? 1 : progress) * total;
  uint32_t lo = 0;
  uint32_t hi = n;

  // the first point at or past `d`.
  while (lo < hi) {
    uint32_t mid = lo + (hi - lo) / 2;

    if (run[mid] < d) {
      lo = mid + 1;
    }
    else {
      hi = mid;
    }
  }

  if (lo == 0) {
    return at[0];
  }

  if (lo >= n) {
    return at[n - 1];
  }

  double d0 = run[lo - 1];
  double d1 = run[lo];

  if (fabs(d0 - d1) <= 1e-7) {
    return at[lo - 1];
  }

  return add(at[lo - 1],
             mul(sub(at[lo], at[lo - 1]), (float)((d - d0) / (d1 - d0))));
}

aoku_vec2 aoku_slider_at(const aoku_beatmap *b, const aoku_slider *s,
                         double progress) {
  return position_in(b->points + s->points, b->lengths + s->points, s->npoints,
                     s->distance, progress);
}

double aoku_slider_progress(const aoku_object *o, const aoku_slider *s,
                            double time) {
  if (s->span_duration <= 0) {
    return 0;
  }

  double spans = (time - o->time) / s->span_duration;

  spans = spans < 0 ? 0 : spans > s->spans ? s->spans : spans;

  double span = floor(spans);
  double within = spans - span;

  // the end of the last span is its end, not the start of one more.
  if (span >= s->spans) {
    span = s->spans - 1;
    within = 1;
  }

  return (uint32_t)span % 2 ? 1 - within : within;
}

/* ========================================================================== */
/* when a slider is judged.                                                   */
/* ========================================================================== */

static void slider_nodes(nodes *out, const aoku_object *o, aoku_slider *s,
                         double tick_distance) {
  double total = s->distance < 100000 ? s->distance : 100000;
  double min_from_end = s->velocity * 10;

  tick_distance = tick_distance < 0       ? 0
                  : tick_distance > total ? total
                                          : tick_distance;
  s->nodes = out->n;

  for (uint32_t span = 0; span < s->spans; span++) {
    double span_start = o->time + span * s->span_duration;
    bool reversed = span % 2;
    uint32_t first = out->n;

    for (double d = tick_distance; tick_distance > 0 && d <= total;
         d += tick_distance) {
      // no tick right before the end, it would sit under the tail.
      if (d >= total - min_from_end) {
        break;
      }

      double progress = d / total;

      push_node(out,
                (aoku_node){
                  .time = span_start + (reversed ? 1 - progress : progress) *
                                         s->span_duration,
                  .progress = (float)progress,
                  .kind = AOKU_NODE_TICK,
                  .span = span,
                });
    }

    // a span run backwards meets its ticks from the far end.
    for (uint32_t i = first, j = out->n; reversed && i + 1 < j; i++) {
      aoku_node swap = out->at[i];

      out->at[i] = out->at[--j];
      out->at[j] = swap;
    }

    if (span + 1 < s->spans) {
      push_node(out, (aoku_node){
                       .time = span_start + s->span_duration,
                       .progress = (float)((span + 1) % 2),
                       .kind = AOKU_NODE_REPEAT,
                       .span = span,
                     });
    }
  }

  // the tail may be let go a little early.
  push_node(out,
            (aoku_node){
              .time = o->time + s->spans * s->span_duration - TAIL_LENIENCY,
              .progress = (float)(s->spans % 2),
              .kind = AOKU_NODE_TAIL,
              .span = s->spans - 1,
            });
  s->nnodes = out->n - s->nodes;
}

struct aoku__paths {
  cilo_arena tmp;
  points path, piece;
  nodes judged;
  double *lengths;
  uint32_t lengths_room;
};

static void prepare_sliders(aoku__paths *p, aoku_beatmap *b) {
  for (uint32_t i = 0; i < b->nobjects; i++) {
    aoku_object *o = &b->objects[i];

    if (o->kind != AOKU_SLIDER) {
      continue;
    }

    aoku_slider *s = &b->sliders[o->slider];
    const aoku_timing *timing = aoku_timing_at(b, o->time);

    s->distance = build_path(&p->tmp, &p->path, &p->piece, &p->lengths,
                             &p->lengths_room, b, s);
    cilo_arena_reset(&p->tmp);

    // a slider that goes nowhere is not run back and forth.
    if (fabs(s->distance) <= 1e-7) {
      s->spans = 1;
    }

    // the velocity goes through a float on its way, as it does in the game.
    double multiplier = (double)(float)(100.0 / timing->velocity);

    multiplier = (multiplier < 10     ? 10
                  : multiplier > 1000 ? 1000
                                      : multiplier) /
                 100.0;
    s->velocity = SCORING_DISTANCE * b->slider_multiplier /
                  (timing->beat_length * multiplier);
    s->span_duration = s->distance / s->velocity;
    o->end_time = o->time + s->spans * s->distance / s->velocity;

    aoku_vec2 end = position_in(p->path.at + s->points, p->lengths + s->points,
                                s->npoints, s->distance, 1);

    o->end_at = s->spans % 2 ? add(o->at, end) : o->at;

    double scoring = s->velocity * timing->beat_length;

    slider_nodes(&p->judged, o, s,
                 timing->ticks ? scoring / b->slider_tick_rate : INFINITY);
  }

  // read from where they are built until they are kept.
  b->points = p->path.at;
  b->lengths = p->lengths;
}

void aoku__path_rebuild(aoku__paths *p, aoku_beatmap *b, aoku_object *o) {
  aoku_slider *s = &b->sliders[o->slider];

  s->distance = build_path(&p->tmp, &p->path, &p->piece, &p->lengths,
                           &p->lengths_room, b, s);
  cilo_arena_reset(&p->tmp);
  b->points = p->path.at;
  b->lengths = p->lengths;
  aoku__end_at(b, o);
}

static void keep_paths(aoku__paths *p, aoku_beatmap *b) {
  b->npoints = p->path.n;
  b->nnodes = p->judged.n;
  b->points = cilo_arena_alloc(&b->arena, (p->path.n + 1) * sizeof *b->points,
                               alignof(aoku_vec2));
  b->lengths = cilo_arena_alloc(&b->arena, (p->path.n + 1) * sizeof *b->lengths,
                                alignof(double));
  b->nodes = cilo_arena_alloc(&b->arena, (p->judged.n + 1) * sizeof *b->nodes,
                              alignof(aoku_node));

  if (p->path.n) {
    memcpy(b->points, p->path.at, p->path.n * sizeof *b->points);
    memcpy(b->lengths, p->lengths, p->path.n * sizeof *b->lengths);
  }

  if (p->judged.n) {
    memcpy(b->nodes, p->judged.at, p->judged.n * sizeof *b->nodes);
  }
}

/* ========================================================================== */
/* stacks. objects on the same spot close in time are spread up and left so   */
/* each can be read.                                                          */
/* ========================================================================== */

static float stack_threshold(const aoku_beatmap *b) {
  return (float)(int)b->preempt * b->stack_leniency;
}

static void stack(aoku_beatmap *b) {
  aoku_object *o = b->objects;
  int32_t count = (int32_t)b->nobjects;
  float threshold = stack_threshold(b);

  // from the last object back, each one looks for the stack under it.
  for (int32_t i = count - 1; i > 0; i--) {
    int32_t n = i;
    aoku_object *top = &o[i];

    if (top->stack != 0 || top->kind == AOKU_SPINNER) {
      continue;
    }

    if (top->kind == AOKU_CIRCLE) {
      while (--n >= 0) {
        aoku_object *under = &o[n];

        if (under->kind == AOKU_SPINNER) {
          continue;
        }

        if ((float)((int)top->time - (int)under->end_time) > threshold) {
          break;
        }

        // circles under the end of a slider go down and right instead, the
        // slider stays where it is.
        if (under->kind == AOKU_SLIDER &&
            distance(under->end_at, top->at) < STACK_DISTANCE) {
          int32_t offset = top->stack - under->stack + 1;

          for (int32_t j = n + 1; j <= i; j++) {
            if (distance(under->end_at, o[j].at) < STACK_DISTANCE) {
              o[j].stack -= offset;
            }
          }

          break;
        }

        if (distance(under->at, top->at) < STACK_DISTANCE) {
          under->stack = top->stack + 1;
          top = under;
        }
      }
    }
    else {
      // from a slider on, everything before it stacks up.
      while (--n >= 0) {
        aoku_object *under = &o[n];

        if (under->kind == AOKU_SPINNER) {
          continue;
        }

        if (top->time - under->time > (double)threshold) {
          break;
        }

        if (distance(under->end_at, top->at) < STACK_DISTANCE) {
          under->stack = top->stack + 1;
          top = under;
        }
      }
    }
  }
}

// how maps older than version 6 stack.
static void stack_old(aoku_beatmap *b) {
  aoku_object *o = b->objects;
  float threshold = stack_threshold(b);

  for (uint32_t i = 0; i < b->nobjects; i++) {
    aoku_object *current = &o[i];

    if (current->stack != 0 && current->kind != AOKU_SLIDER) {
      continue;
    }

    double start = current->end_time;
    int32_t under_slider = 0;
    aoku_vec2 end = current->at;

    if (current->kind == AOKU_SLIDER) {
      end =
        add(current->at, aoku_slider_at(b, &b->sliders[current->slider], 1));
    }

    for (uint32_t j = i + 1; j < b->nobjects; j++) {
      if (o[j].time - threshold > start) {
        break;
      }

      if (distance(o[j].at, current->at) < STACK_DISTANCE) {
        current->stack++;
        start = o[j].time;
      }
      else if (distance(o[j].at, end) < STACK_DISTANCE) {
        under_slider++;
        o[j].stack -= under_slider;
        start = o[j].time;
      }
    }
  }
}

/* ========================================================================== */
/* the whole.                                                                 */
/* ========================================================================== */

// lazer's combo information: which combo each object is of, its number in
// it, and its color.
static void combos(aoku_beatmap *b) {
  uint32_t color = 0;
  uint32_t number = 0;
  uint32_t combo = 0;
  aoku_object *last = nullptr;

  for (uint32_t i = 0; i < b->nobjects; i++) {
    aoku_object *o = &b->objects[i];

    // a spinner never starts a combo, the object after one always does.
    if (o->kind != AOKU_SPINNER &&
        (o->new_combo || !last || last->kind == AOKU_SPINNER)) {
      o->new_combo = true;
      number = 0;
      combo++;
      color += o->combo_skip + 1u;

      if (last) {
        last->last_in_combo = true;
      }
    }

    o->number = ++number;
    o->color = color;
    o->combo = combo;
    o->last_in_combo = false;
    last = o;
  }
}

// lazer's LegacySampleControlPoint.ApplyTo: the timing at `time` decides
// what the object left open.
static void resolve_sample(const aoku_beatmap *b, aoku_sample *s, double time) {
  const aoku_timing *t = aoku_sample_timing_at(b, time);
  uint8_t bank = t ? t->bank : AOKU_BANK_NORMAL;

  s->bank = s->own_bank ? s->own_bank : bank;
  s->addition_bank = s->own_addition_bank ? s->own_addition_bank : bank;
  s->volume = s->own_volume ? s->own_volume : t ? t->volume : 100;
  s->custom = s->own_custom > 0 ? s->own_custom : t ? t->custom : 0;
  s->layered = s->sounds && !(s->sounds & AOKU_SOUND_NORMAL);

  // a file is always the beatmap's own.
  if (s->file.len) {
    s->custom = 1;
  }
}

// each sound takes the timing a little past its time, as lazer's decoder
// has it from the first game.
static void resolve_samples(aoku_beatmap *b) {
  static constexpr double LENIENCY = 5;

  for (uint32_t i = 0; i < b->nobjects; i++) {
    aoku_object *o = &b->objects[i];

    if (o->kind != AOKU_SLIDER) {
      resolve_sample(b, &o->sample, o->end_time + LENIENCY);
      continue;
    }

    aoku_slider *s = &b->sliders[o->slider];

    resolve_sample(b, &o->sample, o->time + LENIENCY + 1);

    for (uint32_t n = 0; n < s->nsamples; n++) {
      // the tail is the last whatever became of the repeats.
      uint32_t at = n == s->nsamples - 1 ? s->spans : n;

      resolve_sample(b, &s->samples[n],
                     o->time + at * (o->end_time - o->time) / s->spans +
                       LENIENCY);
    }
  }
}

void aoku_beatmap_prepare(aoku_beatmap *b) {
  aoku_mods none;

  aoku_mods_init(&none);
  aoku_beatmap_prepare_mods(b, &none);
}

void aoku_beatmap_prepare_mods(aoku_beatmap *b, const aoku_mods *m) {
  if (b->prepared) {
    return;
  }

  b->mods = *m;
  b->original =
    (aoku_stats){.cs = b->cs, .ar = b->ar, .od = b->od, .hp = b->hp};

  aoku_stats stats = aoku_mods_stats(m, b->original);

  b->cs = stats.cs;
  b->ar = stats.ar;
  b->od = stats.od;
  b->hp = stats.hp;
  combos(b);

  b->preempt = (double)(int)aoku_difficulty_range(b->ar, 1800, 1200, 450);
  b->fade_in = 400 * (b->preempt / 450 < 1 ? b->preempt / 450 : 1);
  // the scale carries a rounding of the first game, kept for its maps to
  // play the same.
  b->scale = (float)(1.0f - 0.7f * aoku_difficulty_range(b->cs, -1, 0, 1)) / 2 *
             1.00041f;
  b->radius = AOKU_OBJECT_RADIUS * b->scale;
  b->great = floor(aoku_difficulty_range(b->od, 80, 50, 20)) - 0.5;
  b->ok = floor(aoku_difficulty_range(b->od, 140, 100, 60)) - 0.5;
  b->meh = floor(aoku_difficulty_range(b->od, 200, 150, 100)) - 0.5;

  for (uint32_t i = 0; i < b->nobjects; i++) {
    b->objects[i].preempt = b->preempt;
    b->objects[i].fade_in = b->fade_in;
  }

  if (m->on & AOKU_MOD_BIT(AOKU_MOD_HR)) {
    aoku__hard_rock(b);
  }

  if (m->on & AOKU_MOD_BIT(AOKU_MOD_MR)) {
    aoku__mirror(b, m);
  }

  aoku__paths p = {};

  defer {
    cilo_arena_drop(&p.tmp);
    free(p.path.at);
    free(p.piece.at);
    free(p.judged.at);
    free(p.lengths);
  }

  prepare_sliders(&p, b);
  resolve_samples(b);

  if (b->version >= 6) {
    stack(b);
  }
  else {
    stack_old(b);
  }

  b->first_shown = -1;

  for (uint32_t i = 0; i < b->nobjects && b->first_shown < 0; i++) {
    if (b->objects[i].kind != AOKU_SPINNER) {
      b->first_shown = (int32_t)i;
    }
  }

  // the mods on the whole, in the order lazer lists them.
  if (m->on & AOKU_MOD_BIT(AOKU_MOD_HD)) {
    aoku__hidden(b);
  }

  if (m->on & AOKU_MOD_BIT(AOKU_MOD_TP)) {
    aoku__target_practice(b, m);
    // the first object of hidden and traceable is one of those gone.
    b->first_shown = -1;
  }

  if (m->on & AOKU_MOD_BIT(AOKU_MOD_RD)) {
    aoku__randomize(&p, b, m);
  }

  if (m->on & AOKU_MOD_BIT(AOKU_MOD_FR)) {
    aoku__freeze_frame(b);
  }

  keep_paths(&p, b);
  b->max_combo = 0;

  for (uint32_t i = 0; i < b->nobjects; i++) {
    const aoku_object *o = &b->objects[i];

    b->max_combo +=
      o->kind == AOKU_SLIDER ? 1 + b->sliders[o->slider].nnodes : 1;
  }

  b->prepared = true;
}

aoku_error aoku_beatmap_playable(aoku_beatmap *out, const aoku_beatmap *b,
                                 const aoku_mods *m) {
  aoku_error e = aoku_beatmap_decode(out, b->text.at, b->text.len);

  if (e == AOKU_OK) {
    aoku_beatmap_prepare_mods(out, m);
  }

  return e;
}

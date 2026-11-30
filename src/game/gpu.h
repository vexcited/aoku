#ifndef AOKU_GPU_H
#define AOKU_GPU_H

#include <stddef.h>
#include <stdint.h>

// what the game asks of the gpu and the system past what civue draws, the
// handles the gpu's own: id<MTLDevice>, id<MTLCommandQueue>, id<MTLTexture>.

// the allocator of macos holds on to what is freed, some hundred megabytes
// of it over a session. it gives them back when told to as a program
// starts: the program is started over once, told so. called first of all.
void gpu_spare_memory(char **argv);

void *gpu_device(void);
void *gpu_queue(void *device);
void gpu_release(void *object);

// a texture to draw into and to sample after, bgra8.
void *gpu_target(void *device, uint32_t width, uint32_t height);
// a command buffer of `queue` to encode into, then committed with
// gpu_commit. with `wait` the call returns once the gpu is done.
void *gpu_begin(void *queue);
void gpu_commit(void *commands, bool wait);

// draws paths the way lazer draws the body of a slider: every pixel within
// `radius` of the path takes the color of how far from it it is, the
// closest part of the path having the last word.
void *gpu_paths(void *device);
// a path of `count` points, each an x and a y in pixels of `target`, drawn
// alone over a `width` by `height` target cleared first. `colors` are
// `ncolors` of premultiplied rgba8, from the edge of the path to its
// middle.
void gpu_paths_draw(void *paths, void *queue, void *target, uint32_t width,
                    uint32_t height, const float *points, uint32_t count,
                    float radius, const uint8_t *colors, uint32_t ncolors);

// draws argon's health bar the way lazer's ArgonBarPath shaders do: a line
// along its top, down a slash and along its bottom, each pixel colored by
// how far from it it is.
void *gpu_bars(void *device);

typedef struct {
  // in units of lazer, which the softness of its edges is measured in.
  float size[2];
  // the part of the path drawn, from 0 to 1 of its length.
  float progress[2];
  float radius, glow_portion;
  float bar[4], glow[4];
  // the alpha at its left, growing to all of it at its right.
  float left;
  // lazer's ArgonBarPathBackground instead, the whole path.
  uint32_t background;
} gpu_bar;

// `bar` over a `width` by `height` target cleared first, premultiplied.
void gpu_bars_draw(void *bars, void *queue, void *target, uint32_t width,
                   uint32_t height, const gpu_bar *bar);

// draws the body of one of lazer's volume meters, its VolumeMeter: a disc,
// the ring of how loud it is, that ring's glow, and the glow around a meter
// chosen.
void *gpu_meters(void *device);

typedef struct {
  // where the middle of the disc is in the target, and its radius, in
  // pixels.
  float center[2];
  float radius;
  // pixels to a unit of lazer, which the glow of one chosen reaches 10 of.
  float unit;
  // how far round the ring goes, from 0 to 1 of a turn.
  float progress;
  // how chosen it is, from 0 to 1.
  float chosen;
  float color[3];
} gpu_meter;

// `meter` over a target cleared first, premultiplied, encoded in
// `commands` from gpu_begin. its glows are added to what is under it.
void gpu_meters_draw(void *meters, void *commands, void *target,
                     const gpu_meter *meter);

// a texture of `width` by `height` premultiplied rgba8 pixels to sample,
// their rows `stride` bytes apart.
void *gpu_texture(void *device, const uint8_t *rgba, uint32_t width,
                  uint32_t height, size_t stride);

// blurs the way osu!framework does what is behind lazer's screens: its
// sh_Blur, a gaussian read every other pixel between two of them, once
// along and once down.
void *gpu_blurs(void *device);
// `source` drawn all over `target`, then blurred by a gaussian of `sigma`
// of its pixels through `scratch`, a target as large. encoded in `commands`
// from gpu_begin.
void gpu_blurs_draw(void *blurs, void *commands, void *source, void *target,
                    void *scratch, float sigma);

// how many times a second the main display shows a frame, 60 when it does
// not say.
double gpu_refresh_rate(void);
// whether the main display waits for frames, up to its rate, instead of
// showing one at every refresh.
bool gpu_variable_refresh(void);
// the sizes the main display can show, in pixels, each once, the largest
// first and none under 800x600, and how many there are, up to `most`.
// `usable` is the size it shows now.
void gpu_resolutions(uint32_t (*sizes)[2], uint32_t *count, uint32_t most,
                     uint32_t usable[2]);
// whether caps lock is on, as of now.
bool gpu_caps_lock(void);
// the names of the outputs of sound, up to `most`, and how many there are.
uint32_t gpu_audio_devices(char (*names)[128], uint32_t most);

// the pixels of an image file as premultiplied rgba8, from malloc. false when
// it cannot be read. no side is over `max` pixels, it is scaled down to fit.
bool gpu_decode_image(const char *path, uint32_t max, uint8_t **rgba,
                      uint32_t *width, uint32_t *height);
// the same of an image file held in memory.
bool gpu_decode_image_of(const void *data, size_t size, uint32_t max,
                         uint8_t **rgba, uint32_t *width, uint32_t *height);
// writes premultiplied rgba8 pixels as a png.
bool gpu_write_png(const char *path, const uint8_t *rgba, uint32_t width,
                   uint32_t height);

#endif

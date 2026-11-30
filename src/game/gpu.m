#include "gpu.h"

#import <AppKit/AppKit.h>
#import <CoreAudio/CoreAudio.h>
#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#import <Metal/Metal.h>

#include <limits.h>
#include <mach-o/dyld.h>
#include <math.h>
#include <stdlib.h>
#include <unistd.h>

void gpu_spare_memory(char **argv) {
  static const char NAME[] = "MallocSpaceEfficient";
  char path[PATH_MAX];
  uint32_t size = sizeof path;

  // set already when the app was opened as one, by its Info.plist, or to
  // anything by who wants it left alone.
  if (getenv(NAME) || _NSGetExecutablePath(path, &size)) {
    return;
  }

  setenv(NAME, "1", 1);
  execv(path, argv);
}

void *gpu_device(void) {
  return (__bridge_retained void *)MTLCreateSystemDefaultDevice();
}

void *gpu_queue(void *device) {
  return (
    __bridge_retained void *)[(__bridge id<MTLDevice>)device newCommandQueue];
}

void gpu_release(void *object) {
  if (object) {
    CFRelease(object);
  }
}

void *gpu_target(void *device, uint32_t width, uint32_t height) {
  MTLTextureDescriptor *d = [MTLTextureDescriptor
    texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                 width:width
                                height:height
                             mipmapped:NO];

  d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
  d.storageMode = MTLStorageModePrivate;
  return (__bridge_retained void *)[(__bridge id<MTLDevice>)device
    newTextureWithDescriptor:d];
}

void *gpu_begin(void *queue) {
  return (__bridge_retained void *)[(
    __bridge id<MTLCommandQueue>)queue commandBuffer];
}

void gpu_commit(void *commands, bool wait) {
  id<MTLCommandBuffer> cb = (__bridge_transfer id<MTLCommandBuffer>)commands;

  [cb commit];

  if (wait) {
    [cb waitUntilCompleted];
  }
}

@interface Paths : NSObject
@property(nonatomic) id<MTLDevice> device;
@property(nonatomic) id<MTLRenderPipelineState> pipeline;
@property(nonatomic) id<MTLDepthStencilState> nearest;
@property(nonatomic) id<MTLSamplerState> sampler;
@end

@implementation Paths
@end

// a segment is a box around it, each pixel of which measures how far from
// the segment it is. the depth is that distance, so that where segments
// meet the closest one is kept, as in lazer's path.
static NSString *const PATHS =
  @"#include <metal_stdlib>\n"
   "using namespace metal;\n"
   "struct Corner { packed_float2 at; packed_float2 a; packed_float2 b; };\n"
   "struct Sizes { float2 size; float radius; float texels; };\n"
   "struct Out {\n"
   "  float4 position [[position]];\n"
   "  float2 at;\n"
   "  float2 a [[flat]];\n"
   "  float2 b [[flat]];\n"
   "};\n"
   "vertex Out path_vs(uint id [[vertex_id]],\n"
   "                   const device Corner *corners [[buffer(0)]],\n"
   "                   constant Sizes &sizes [[buffer(1)]]) {\n"
   "  Out out;\n"
   "  float2 at = corners[id].at;\n"
   "  out.position = float4(at.x / sizes.size.x * 2 - 1,\n"
   "                        1 - at.y / sizes.size.y * 2, 0, 1);\n"
   "  out.at = at;\n"
   "  out.a = corners[id].a;\n"
   "  out.b = corners[id].b;\n"
   "  return out;\n"
   "}\n"
   "struct Pixel { float4 color [[color(0)]]; float depth [[depth(any)]]; };\n"
   "fragment Pixel path_fs(Out in [[stage_in]],\n"
   "                       constant Sizes &sizes [[buffer(1)]],\n"
   "                       texture2d<float> colors [[texture(0)]],\n"
   "                       sampler linear [[sampler(0)]]) {\n"
   "  float2 along = in.b - in.a;\n"
   "  float length = dot(along, along);\n"
   "  float where = length > 0\n"
   "    ? clamp(dot(in.at - in.a, along) / length, 0.0, 1.0) : 0.0;\n"
   "  float far = distance(in.at, in.a + along * where) / sizes.radius;\n"
   "  if (far >= 1) {\n"
   "    discard_fragment();\n"
   "  }\n"
   "  Pixel pixel;\n"
   "  float u = ((1 - far) * (sizes.texels - 1) + 0.5) / sizes.texels;\n"
   "  pixel.color = colors.sample(linear, float2(u, 0.5));\n"
   "  pixel.depth = far;\n"
   "  return pixel;\n"
   "}\n";

void *gpu_paths(void *device) {
  Paths *paths = [Paths new];
  NSError *error = nil;

  paths.device = (__bridge id<MTLDevice>)device;

  id<MTLLibrary> library = [paths.device newLibraryWithSource:PATHS
                                                      options:nil
                                                        error:&error];

  if (!library) {
    return nullptr;
  }

  MTLRenderPipelineDescriptor *made = [MTLRenderPipelineDescriptor new];

  made.vertexFunction = [library newFunctionWithName:@"path_vs"];
  made.fragmentFunction = [library newFunctionWithName:@"path_fs"];
  made.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
  made.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
  paths.pipeline = [paths.device newRenderPipelineStateWithDescriptor:made
                                                                error:&error];

  MTLDepthStencilDescriptor *depth = [MTLDepthStencilDescriptor new];

  depth.depthCompareFunction = MTLCompareFunctionLess;
  depth.depthWriteEnabled = YES;
  paths.nearest = [paths.device newDepthStencilStateWithDescriptor:depth];

  MTLSamplerDescriptor *sampler = [MTLSamplerDescriptor new];

  sampler.minFilter = sampler.magFilter = MTLSamplerMinMagFilterLinear;
  paths.sampler = [paths.device newSamplerStateWithDescriptor:sampler];

  if (!paths.pipeline) {
    return nullptr;
  }

  return (__bridge_retained void *)paths;
}

void gpu_paths_draw(void *handle, void *queue, void *target, uint32_t width,
                    uint32_t height, const float *points, uint32_t count,
                    float radius, const uint8_t *colors, uint32_t ncolors) {
  @autoreleasepool {
    Paths *paths = (__bridge Paths *)handle;
    // a path of one point is a disc: a segment that goes nowhere.
    uint32_t segments = count > 1 ? count - 1 : 1;
    size_t size = (size_t)segments * 6 * 6 * sizeof(float);
    id<MTLBuffer> corners =
      count ? [paths.device newBufferWithLength:size
                                        options:MTLResourceStorageModeShared]
            : nil;
    float *out = corners.contents;

    for (uint32_t i = 0; out && i < segments; i++) {
      const float *a = points + i * 2;
      const float *b = count > 1 ? a + 2 : a;
      float dx = b[0] - a[0];
      float dy = b[1] - a[1];
      float length = sqrtf(dx * dx + dy * dy);

      dx = length > 0 ? dx / length * radius : radius;
      dy = length > 0 ? dy / length * radius : 0;

      // the box, a radius past the segment every way.
      float box[4][2] = {{a[0] - dx + dy, a[1] - dy - dx},
                         {a[0] - dx - dy, a[1] - dy + dx},
                         {b[0] + dx + dy, b[1] + dy - dx},
                         {b[0] + dx - dy, b[1] + dy + dx}};
      static const uint8_t ORDER[6] = {0, 1, 2, 2, 1, 3};

      for (uint32_t n = 0; n < 6; n++) {
        *out++ = box[ORDER[n]][0];
        *out++ = box[ORDER[n]][1];
        *out++ = a[0];
        *out++ = a[1];
        *out++ = b[0];
        *out++ = b[1];
      }
    }

    MTLTextureDescriptor *lut = [MTLTextureDescriptor
      texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                   width:ncolors
                                  height:1
                               mipmapped:NO];
    id<MTLTexture> gradient = [paths.device newTextureWithDescriptor:lut];

    [gradient replaceRegion:MTLRegionMake2D(0, 0, ncolors, 1)
                mipmapLevel:0
                  withBytes:colors
                bytesPerRow:ncolors * 4];

    MTLTextureDescriptor *far = [MTLTextureDescriptor
      texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float
                                   width:width
                                  height:height
                               mipmapped:NO];

    far.usage = MTLTextureUsageRenderTarget;
    far.storageMode = paths.device.hasUnifiedMemory ? MTLStorageModeMemoryless
                                                    : MTLStorageModePrivate;

    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor new];

    pass.colorAttachments[0].texture = (__bridge id<MTLTexture>)target;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
    pass.depthAttachment.texture = [paths.device newTextureWithDescriptor:far];
    pass.depthAttachment.loadAction = MTLLoadActionClear;
    pass.depthAttachment.storeAction = MTLStoreActionDontCare;
    pass.depthAttachment.clearDepth = 1;

    id<MTLCommandBuffer> commands =
      [(__bridge id<MTLCommandQueue>)queue commandBuffer];
    id<MTLRenderCommandEncoder> encoder =
      [commands renderCommandEncoderWithDescriptor:pass];

    struct {
      float size[2];
      float radius, texels;
    } sizes = {{(float)width, (float)height}, radius, (float)ncolors};

    if (corners) {
      [encoder setRenderPipelineState:paths.pipeline];
      [encoder setDepthStencilState:paths.nearest];
      [encoder setVertexBuffer:corners offset:0 atIndex:0];
      [encoder setVertexBytes:&sizes length:sizeof sizes atIndex:1];
      [encoder setFragmentBytes:&sizes length:sizeof sizes atIndex:1];
      [encoder setFragmentTexture:gradient atIndex:0];
      [encoder setFragmentSamplerState:paths.sampler atIndex:0];
      [encoder drawPrimitives:MTLPrimitiveTypeTriangle
                  vertexStart:0
                  vertexCount:segments * 6];
    }

    [encoder endEncoding];
    [commands commit];
  }
}

@interface Bars : NSObject
@property(nonatomic) id<MTLDevice> device;
@property(nonatomic) id<MTLRenderPipelineState> pipeline;
@end

@implementation Bars
@end

// lazer's sh_ArgonBarPathUtils.h, sh_ArgonBarPath.fs and
// sh_ArgonBarPathBackground.fs, over a quad covering the target.
static NSString *const BARS =
  @"#include <metal_stdlib>\n"
   "using namespace metal;\n"
   "constant float HALF_PI = 1.57079632679;\n"
   "constant float TWO_PI = 6.28318530718;\n"
   "constant float PI = 3.1415926536;\n"
   "struct Bar {\n"
   "  float2 size, progress;\n"
   "  float radius, portion;\n"
   "  float4 bar, glow;\n"
   "  float left;\n"
   "  uint background;\n"
   "};\n"
   "struct Out { float4 position [[position]]; float2 uv; };\n"
   "vertex Out bar_vs(uint id [[vertex_id]]) {\n"
   "  float2 corner = float2(id & 1, id >> 1);\n"
   "  Out out;\n"
   "  out.position = float4(corner.x * 2 - 1, 1 - corner.y * 2, 0, 1);\n"
   "  out.uv = corner;\n"
   "  return out;\n"
   "}\n"
   "static float to_line(float2 start, float2 end, float2 p) {\n"
   "  float length = distance(end, start);\n"
   "  if (length < 0.001) return distance(p, start);\n"
   "  float2 a = (end - start) / length;\n"
   "  float2 closest = clamp(dot(a, p - start), 0.0, length) * a + start;\n"
   "  return distance(closest, p);\n"
   "}\n"
   "static float to_arc(float2 at, float radius, float angle, float2 p,\n"
   "                    float rotation) {\n"
   "  p -= at;\n"
   "  float pa = atan2(-p.y, -p.x) - HALF_PI + rotation;\n"
   "  pa += float(pa < 0.0) * TWO_PI;\n"
   "  float2 cs = float2(cos(pa - HALF_PI), sin(pa - HALF_PI));\n"
   "  p = cs * length(p);\n"
   "  p.x = abs(p.x);\n"
   "  float2 sc = float2(sin(angle * 0.5), cos(angle * 0.5));\n"
   "  return (sc.y * p.x > sc.x * p.y) ? length(p - sc * radius)\n"
   "                                   : abs(length(p) - radius);\n"
   "}\n"
   "static float to_top_line(float2 r, float2 p1, float2 a1s, float pa1s,\n"
   "                         float2 p) {\n"
   "  if (r.x > pa1s) return 1000.0;\n"
   "  if (pa1s < 0.001) return distance(p, a1s);\n"
   "  r.y = min(r.y, pa1s);\n"
   "  return to_line(mix(p1, a1s, r.x / pa1s), mix(p1, a1s, r.y / pa1s), p);\n"
   "}\n"
   "static float to_top_arc(float2 r, float radius, float pa1s, float pa1e,\n"
   "                        float2 centre, float slash, float full,\n"
   "                        float2 p) {\n"
   "  if (r.x > pa1e || r.y < pa1s) return 1000.0;\n"
   "  if (pa1e - pa1s < 0.001)\n"
   "    return distance(p, float2(centre.x, centre.y - radius));\n"
   "  r.x = max(r.x, pa1s);\n"
   "  r.y = min(r.y, pa1e);\n"
   "  float angle = full * (r.y - r.x) / (pa1e - pa1s);\n"
   "  float offset = full * (r.x - pa1s) / (pa1e - pa1s);\n"
   "  return to_arc(centre, radius, angle, p,\n"
   "                HALF_PI + (slash + full - angle) * 0.5 - offset);\n"
   "}\n"
   "static float to_slash(float2 r, float2 a1e, float2 a2s, float pa1e,\n"
   "                      float pa2s, float2 p) {\n"
   "  if (r.x > pa2s || r.y < pa1e) return 1000.0;\n"
   "  r.x = max(r.x, pa1e);\n"
   "  r.y = min(r.y, pa2s);\n"
   "  return to_line(mix(a1e, a2s, (r.x - pa1e) / (pa2s - pa1e)),\n"
   "                 mix(a1e, a2s, (r.y - pa1e) / (pa2s - pa1e)), p);\n"
   "}\n"
   "static float to_bottom_arc(float2 r, float radius, float pa2s,\n"
   "                           float pa2e, float2 centre, float slash,\n"
   "                           float full, float2 p) {\n"
   "  if (r.x > pa2e || r.y < pa2s) return 1000.0;\n"
   "  if (pa2e - pa2s < 0.001)\n"
   "    return distance(p, float2(centre.x, centre.y + radius));\n"
   "  r.x = max(r.x, pa2s);\n"
   "  r.y = min(r.y, pa2e);\n"
   "  float angle = full * (r.y - r.x) / (pa2e - pa2s);\n"
   "  float offset = full * (r.x - pa2s) / (pa2e - pa2s);\n"
   "  return to_arc(centre, radius, angle, p,\n"
   "                PI + HALF_PI + (slash - full + angle) * 0.5 + offset);\n"
   "}\n"
   "static float to_bottom_line(float2 r, float2 a2e, float2 p4,\n"
   "                            float pa2e, float2 p) {\n"
   "  if (r.y < pa2e) return 1000.0;\n"
   "  if (1.0 - pa2e < 0.001) return distance(p, a2e);\n"
   "  r.x = max(r.x, pa2e);\n"
   "  return to_line(mix(a2e, p4, (r.x - pa2e) / (1.0 - pa2e)),\n"
   "                 mix(a2e, p4, (r.y - pa2e) / (1.0 - pa2e)), p);\n"
   "}\n";

// the second half, too long for one string.
static NSString *const BARS_END =
  @"static float along_bar(float2 size, float2 r, float radius, float2 p) {\n"
   "  float2 p1 = float2(min(radius, size.x * 0.5),\n"
   "                     min(radius, size.y * 0.5));\n"
   "  float2 p4 = float2(max(size.x - radius, size.x * 0.5),\n"
   "                     max(size.y - radius, size.y * 0.5));\n"
   "  if (p4.y == p1.y)\n"
   "    return to_line(float2(p1.x + r.x * (p4.x - p1.x), p1.y),\n"
   "                   float2(p1.x + r.y * (p4.x - p1.x), p1.y), p);\n"
   "  float top = max(size.x - radius - 70.0, p1.x) - p1.x;\n"
   "  float bottom = p4.x - max(size.x - radius - 40.0, p1.x);\n"
   "  if (top < bottom) {\n"
   "    top = bottom = (top + bottom) * 0.5;\n"
   "  }\n"
   "  float2 p2 = float2(p1.x + top, p1.y);\n"
   "  float2 p3 = float2(p4.x - bottom, p4.y);\n"
   "  float slash_length = distance(p2, p3);\n"
   "  float round = min(min(top, slash_length * 0.5), 10.0);\n"
   "  float2 a1s = float2(p2.x - round, p2.y);\n"
   "  float2 a1e = mix(p2, p3, round / slash_length);\n"
   "  float2 a2s = mix(p2, p3, 1.0 - round / slash_length);\n"
   "  float2 a2e = float2(p3.x + round, p3.y);\n"
   "  float slash = atan2(p2.y - p3.y, p2.x - p3.x) - HALF_PI;\n"
   "  slash += float(slash < 0.0) * TWO_PI;\n"
   "  slash = TWO_PI - HALF_PI - slash;\n"
   "  float arc_angle = (HALF_PI - slash * 0.5) * 2.0;\n"
   "  float arc_radius = round * tan(slash * 0.5);\n"
   "  float arc_length = arc_angle * arc_radius;\n"
   "  float l1 = a1s.x - p1.x;\n"
   "  float l2 = distance(a1e, a2s);\n"
   "  float l3 = p4.x - a2e.x;\n"
   "  float total = l1 + l2 + l3 + arc_length * 2.0;\n"
   "  float pa1s = l1 / total;\n"
   "  float pa1e = (l1 + arc_length) / total;\n"
   "  float pa2s = (l1 + arc_length + l2) / total;\n"
   "  float pa2e = (l1 + l2 + arc_length * 2.0) / total;\n"
   "  float2 c1 = float2(p2.x - round, p2.y + arc_radius);\n"
   "  float2 c2 = float2(p3.x + round, p3.y - arc_radius);\n"
   "  float d = to_top_line(r, p1, a1s, pa1s, p);\n"
   "  d = min(d, to_top_arc(r, arc_radius, pa1s, pa1e, c1, slash,\n"
   "                        arc_angle, p));\n"
   "  d = min(d, to_slash(r, a1e, a2s, pa1e, pa2s, p));\n"
   "  d = min(d, to_bottom_arc(r, arc_radius, pa2s, pa2e, c2, slash,\n"
   "                           arc_angle, p));\n"
   "  d = min(d, to_bottom_line(r, a2e, p4, pa2e, p));\n"
   "  return d;\n"
   "}\n"
   "static float4 back_at(float t, float radius) {\n"
   "  float along = clamp(t / radius, 0.0, 1.5);\n"
   "  return mix(float4(0, 0, 0, 0.2), float4(1, 1, 1, 0.8), along / 1.5);\n"
   "}\n"
   "static float4 back(float t, float radius) {\n"
   "  if (t > radius - 1.0)\n"
   "    return mix(float4(1), float4(1, 1, 1, 0), t - (radius - 1.0));\n"
   "  if (t > radius - 2.0)\n"
   "    return mix(back_at(t, radius), float4(1), t - (radius - 2.0));\n"
   "  return back_at(t, radius);\n"
   "}\n"
   "static float4 lit(constant Bar &b, float t) {\n"
   "  float portion = b.radius * b.portion;\n"
   "  t = clamp(t, 0.0, b.radius);\n"
   "  if (t < b.radius - portion - 1.0) return b.bar;\n"
   "  if (t < b.radius - portion)\n"
   "    return mix(b.glow, b.bar, b.radius - portion - t);\n"
   "  float m = 1.0 - (t - b.radius + portion) / portion;\n"
   "  m *= m;\n"
   "  m *= m;\n"
   "  m *= m;\n"
   "  return float4(b.glow.rgb, b.glow.a * m);\n"
   "}\n"
   "fragment float4 bar_fs(Out in [[stage_in]], constant Bar &b "
   "[[buffer(0)]])\n"
   "{\n"
   "  float2 p = b.size * in.uv;\n"
   "  float4 c;\n"
   "  if (b.background) {\n"
   "    c = back(along_bar(b.size, float2(0, 1), 10.0, p), 10.0);\n"
   "  } else {\n"
   "    c = lit(b, along_bar(b.size, b.progress, b.radius, p));\n"
   "  }\n"
   "  c = clamp(c, 0.0, 1.0);\n"
   "  c.a *= mix(b.left, 1.0, in.uv.x);\n"
   "  return float4(c.rgb * c.a, c.a);\n"
   "}\n";

void *gpu_bars(void *device) {
  Bars *bars = [Bars new];
  NSError *error = nil;

  bars.device = (__bridge id<MTLDevice>)device;

  id<MTLLibrary> library =
    [bars.device newLibraryWithSource:[BARS stringByAppendingString:BARS_END]
                              options:nil
                                error:&error];

  if (!library) {
    return nullptr;
  }

  MTLRenderPipelineDescriptor *made = [MTLRenderPipelineDescriptor new];

  made.vertexFunction = [library newFunctionWithName:@"bar_vs"];
  made.fragmentFunction = [library newFunctionWithName:@"bar_fs"];
  made.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
  bars.pipeline = [bars.device newRenderPipelineStateWithDescriptor:made
                                                              error:&error];

  if (!bars.pipeline) {
    return nullptr;
  }

  return (__bridge_retained void *)bars;
}

void gpu_bars_draw(void *handle, void *queue, void *target, uint32_t width,
                   uint32_t height, const gpu_bar *bar) {
  @autoreleasepool {
    Bars *bars = (__bridge Bars *)handle;
    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor new];

    (void)width;
    (void)height;
    pass.colorAttachments[0].texture = (__bridge id<MTLTexture>)target;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);

    // laid out as the shader's Bar.
    struct {
      float size[2], progress[2];
      float radius, portion, pad[2];
      float bar[4], glow[4];
      float left;
      uint32_t background;
      float tail[2];
    } uniforms = {
      .size = {bar->size[0], bar->size[1]},
      .progress = {bar->progress[0], bar->progress[1]},
      .radius = bar->radius,
      .portion = bar->glow_portion,
      .bar = {bar->bar[0], bar->bar[1], bar->bar[2], bar->bar[3]},
      .glow = {bar->glow[0], bar->glow[1], bar->glow[2], bar->glow[3]},
      .left = bar->left,
      .background = bar->background,
    };

    id<MTLCommandBuffer> commands =
      [(__bridge id<MTLCommandQueue>)queue commandBuffer];
    id<MTLRenderCommandEncoder> encoder =
      [commands renderCommandEncoderWithDescriptor:pass];

    [encoder setRenderPipelineState:bars.pipeline];
    [encoder setFragmentBytes:&uniforms length:sizeof uniforms atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangleStrip
                vertexStart:0
                vertexCount:4];
    [encoder endEncoding];
    [commands commit];
  }
}

@interface Meters : NSObject
@property(nonatomic) id<MTLRenderPipelineState> pipeline;
@end

@implementation Meters
@end

// lazer's VolumeMeter, its BufferedContainer worked out the way lazer blends
// it: a disc of Gray1, the ring as a pie under a cover of the same gray,
// then a thinner ring blurred and added as its glow. the glow of one chosen
// is lazer's edge effect, added over it all.
static NSString *const METERS =
  @"#include <metal_stdlib>\n"
   "using namespace metal;\n"
   "constant float PI = 3.1415926536;\n"
   "constant float GRAY = 17.0 / 255.0;\n"
   "struct Meter {\n"
   "  float2 center;\n"
   "  float radius, unit, progress, chosen;\n"
   "  float2 pad;\n"
   "  float4 color;\n"
   "};\n"
   "struct Out { float4 position [[position]]; };\n"
   "vertex Out meter_vs(uint id [[vertex_id]]) {\n"
   "  float2 corner = float2(id & 1, id >> 1);\n"
   "  Out out;\n"
   "  out.position = float4(corner.x * 2 - 1, 1 - corner.y * 2, 0, 1);\n"
   "  return out;\n"
   "}\n"
   "static float under(float x, float sigma) {\n"
   "  float t = clamp(x / sigma, -10.0, 10.0);\n"
   "  return 0.5 * (1.0 + tanh(0.7978845608 * (t + 0.044715 * t * t * t)));\n"
   "}\n"
   "static float within(float angle, float end, float d) {\n"
   "  float quarter = PI / 2;\n"
   "  float inside = angle <= end\n"
   "    ? min(sin(min(angle, quarter)), sin(min(end - angle, quarter)))\n"
   "    : -min(sin(min(angle - end, quarter)),\n"
   "           sin(min(2 * PI - angle, quarter)));\n"
   "  return clamp(inside * d + 0.5, 0.0, 1.0);\n"
   "}\n"
   "fragment float4 meter_fs(Out in [[stage_in]], constant Meter &m "
   "[[buffer(0)]])\n"
   "{\n"
   "  float2 p = in.position.xy - m.center;\n"
   "  float d = length(p);\n"
   "  float r = m.radius;\n"
   "  float angle = atan2(-p.x, p.y);\n"
   "  angle += float(angle < 0.0) * 2 * PI;\n"
   "  float end = 2 * PI * m.progress;\n"
   "  float3 rgb = float3(0.0);\n"
   "  float a = 0.0;\n"
   "  if (all(abs(p) <= float2(r))) {\n"
   "    float disc = clamp(r - d + 0.5, 0.0, 1.0);\n"
   "    rgb = GRAY * disc;\n"
   "    a = disc;\n"
   "    if (end > 0.0) {\n"
   "      float pie = clamp(0.78 * r - d + 0.5, 0.0, 1.0) *\n"
   "                  within(angle, end, d);\n"
   "      float cover = clamp(0.75 * r - d + 0.5, 0.0, 1.0);\n"
   "      rgb = pie + rgb * (1.0 - pie);\n"
   "      rgb = GRAY * cover + rgb * (1.0 - cover);\n"
   "      float outer = 0.77 * r;\n"
   "      float inner = outer * (1.0 - 0.024);\n"
   "      float middle = end / 2;\n"
   "      float turned = angle - middle;\n"
   "      turned -= float(turned > PI) * 2 * PI;\n"
   "      float s = (middle + turned) * d;\n"
   "      float span = end * d;\n"
   "      float b = (under(outer - d, 5.0) - under(inner - d, 5.0)) *\n"
   "                (under(span - s, 5.0) - under(-s, 5.0));\n"
   "      float g = min(5.0 * b, 1.0);\n"
   "      rgb = min(rgb + m.color.rgb * b * g, 1.0);\n"
   "      a = min(a + pie + cover + g, 1.0);\n"
   "    }\n"
   "  }\n"
   "  float far = d - r;\n"
   "  float lit = max(1.0 - far / (10.0 * m.unit), 0.0);\n"
   "  lit = far <= 0.0 ? 1.0 : lit * lit;\n"
   "  rgb = rgb * a + m.color.rgb * 0.1 * m.chosen * lit;\n"
   "  return float4(min(rgb, 1.0), a);\n"
   "}\n";

void *gpu_meters(void *device) {
  Meters *meters = [Meters new];
  NSError *error = nil;
  id<MTLDevice> gpu = (__bridge id<MTLDevice>)device;
  id<MTLLibrary> library = [gpu newLibraryWithSource:METERS
                                             options:nil
                                               error:&error];

  if (!library) {
    return nullptr;
  }

  MTLRenderPipelineDescriptor *made = [MTLRenderPipelineDescriptor new];

  made.vertexFunction = [library newFunctionWithName:@"meter_vs"];
  made.fragmentFunction = [library newFunctionWithName:@"meter_fs"];
  made.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
  meters.pipeline = [gpu newRenderPipelineStateWithDescriptor:made
                                                        error:&error];

  if (!meters.pipeline) {
    return nullptr;
  }

  return (__bridge_retained void *)meters;
}

void gpu_meters_draw(void *handle, void *commands, void *target,
                     const gpu_meter *meter) {
  @autoreleasepool {
    Meters *meters = (__bridge Meters *)handle;
    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor new];

    pass.colorAttachments[0].texture = (__bridge id<MTLTexture>)target;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);

    // laid out as the shader's Meter.
    struct {
      float center[2];
      float radius, unit, progress, chosen;
      float pad[2];
      float color[4];
    } uniforms = {
      .center = {meter->center[0], meter->center[1]},
      .radius = meter->radius,
      .unit = meter->unit,
      .progress = meter->progress,
      .chosen = meter->chosen,
      .color = {meter->color[0], meter->color[1], meter->color[2], 1},
    };

    id<MTLRenderCommandEncoder> encoder =
      [(__bridge id<MTLCommandBuffer>)commands
        renderCommandEncoderWithDescriptor:pass];

    [encoder setRenderPipelineState:meters.pipeline];
    [encoder setFragmentBytes:&uniforms length:sizeof uniforms atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangleStrip
                vertexStart:0
                vertexCount:4];
    [encoder endEncoding];
  }
}

void *gpu_texture(void *device, const uint8_t *rgba, uint32_t width,
                  uint32_t height, size_t stride) {
  MTLTextureDescriptor *d = [MTLTextureDescriptor
    texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                 width:width
                                height:height
                             mipmapped:NO];

  d.usage = MTLTextureUsageShaderRead;

  id<MTLTexture> texture =
    [(__bridge id<MTLDevice>)device newTextureWithDescriptor:d];

  [texture replaceRegion:MTLRegionMake2D(0, 0, width, height)
             mipmapLevel:0
               withBytes:rgba
             bytesPerRow:stride];
  return (__bridge_retained void *)texture;
}

@interface Blurs : NSObject
@property(nonatomic) id<MTLRenderPipelineState> pipeline;
@property(nonatomic) id<MTLSamplerState> sampler;
@end

@implementation Blurs
@end

// osu!framework's sh_Blur: the middle pixel, then two pixels at once from
// between them on each side, out to the radius its Blur.KernelSize gives.
// without a radius it is the picture as it is.
static NSString *const BLURS =
  @"#include <metal_stdlib>\n"
   "using namespace metal;\n"
   "struct Blur {\n"
   "  float2 direction;\n"
   "  float sigma, radius;\n"
   "  float2 size;\n"
   "  float2 pad;\n"
   "};\n"
   "struct Out { float4 position [[position]]; float2 uv; };\n"
   "vertex Out blur_vs(uint id [[vertex_id]]) {\n"
   "  float2 corner = float2(id & 1, id >> 1);\n"
   "  Out out;\n"
   "  out.position = float4(corner.x * 2 - 1, 1 - corner.y * 2, 0, 1);\n"
   "  out.uv = corner;\n"
   "  return out;\n"
   "}\n"
   "static float gauss(float x, float sigma) {\n"
   "  return 0.39894 * exp(-0.5 * x * x / (sigma * sigma)) / sigma;\n"
   "}\n"
   "fragment float4 blur_fs(Out in [[stage_in]],\n"
   "                        constant Blur &b [[buffer(0)]],\n"
   "                        texture2d<float> picture [[texture(0)]],\n"
   "                        sampler s [[sampler(0)]]) {\n"
   "  if (b.radius <= 0.0) {\n"
   "    return picture.sample(s, in.uv);\n"
   "  }\n"
   "  float factor = gauss(0.0, b.sigma);\n"
   "  float4 sum = picture.sample(s, in.uv) * factor;\n"
   "  float total = factor;\n"
   "  for (int i = 2; i <= 200; i += 2) {\n"
   "    float x = float(i) - 0.5;\n"
   "    float2 by = b.direction * x / b.size;\n"
   "    factor = gauss(x, b.sigma) * 2.0;\n"
   "    total += 2.0 * factor;\n"
   "    sum += picture.sample(s, in.uv + by) * factor;\n"
   "    sum += picture.sample(s, in.uv - by) * factor;\n"
   "    if (float(i) >= b.radius) {\n"
   "      break;\n"
   "    }\n"
   "  }\n"
   "  return sum / total;\n"
   "}\n";

void *gpu_blurs(void *device) {
  Blurs *blurs = [Blurs new];
  NSError *error = nil;
  id<MTLDevice> gpu = (__bridge id<MTLDevice>)device;
  id<MTLLibrary> library = [gpu newLibraryWithSource:BLURS
                                             options:nil
                                               error:&error];

  if (!library) {
    return nullptr;
  }

  MTLRenderPipelineDescriptor *made = [MTLRenderPipelineDescriptor new];
  MTLSamplerDescriptor *sampled = [MTLSamplerDescriptor new];

  made.vertexFunction = [library newFunctionWithName:@"blur_vs"];
  made.fragmentFunction = [library newFunctionWithName:@"blur_fs"];
  made.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
  blurs.pipeline = [gpu newRenderPipelineStateWithDescriptor:made error:&error];
  sampled.minFilter = MTLSamplerMinMagFilterLinear;
  sampled.magFilter = MTLSamplerMinMagFilterLinear;
  sampled.sAddressMode = MTLSamplerAddressModeClampToEdge;
  sampled.tAddressMode = MTLSamplerAddressModeClampToEdge;
  blurs.sampler = [gpu newSamplerStateWithDescriptor:sampled];

  if (!blurs.pipeline || !blurs.sampler) {
    return nullptr;
  }

  return (__bridge_retained void *)blurs;
}

// osu!framework's Blur.KernelSize: how far the gaussian is read, to where
// it falls under a tenth of its middle.
static float kernel_size(float sigma) {
  if (sigma <= 0) {
    return 0;
  }

  for (int i = 0; i < 200; i++) {
    if (expf(-0.5f * (float)(i * i) / (sigma * sigma)) < 0.1f) {
      return (float)(i > 1 ? i - 1 : 0);
    }
  }

  return 200;
}

void gpu_blurs_draw(void *handle, void *commands, void *source, void *target,
                    void *scratch, float sigma) {
  @autoreleasepool {
    Blurs *blurs = (__bridge Blurs *)handle;
    id<MTLTexture> into = (__bridge id<MTLTexture>)target;

    // laid out as the shader's Blur.
    struct {
      float direction[2];
      float sigma, radius;
      float size[2];
      float pad[2];
    } uniforms = {.sigma = sigma, .size = {into.width, into.height}};

    // the picture as large as the target, then along, then down.
    void *passes[3][2] = {
      {source, target}, {target, scratch}, {scratch, target}};
    float radius = kernel_size(sigma);

    for (uint32_t i = 0; i < (radius > 0 ? 3 : 1); i++) {
      MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor new];

      pass.colorAttachments[0].texture = (__bridge id<MTLTexture>)passes[i][1];
      pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
      pass.colorAttachments[0].storeAction = MTLStoreActionStore;
      uniforms.radius = i ? radius : 0;
      uniforms.direction[0] = i == 1;
      uniforms.direction[1] = i == 2;

      id<MTLRenderCommandEncoder> encoder =
        [(__bridge id<MTLCommandBuffer>)commands
          renderCommandEncoderWithDescriptor:pass];

      [encoder setRenderPipelineState:blurs.pipeline];
      [encoder setFragmentBytes:&uniforms length:sizeof uniforms atIndex:0];
      [encoder setFragmentTexture:(__bridge id<MTLTexture>)passes[i][0]
                          atIndex:0];
      [encoder setFragmentSamplerState:blurs.sampler atIndex:0];
      [encoder drawPrimitives:MTLPrimitiveTypeTriangleStrip
                  vertexStart:0
                  vertexCount:4];
      [encoder endEncoding];
    }
  }
}

double gpu_refresh_rate(void) {
  CGDisplayModeRef mode = CGDisplayCopyDisplayMode(CGMainDisplayID());
  double rate = mode ? CGDisplayModeGetRefreshRate(mode) : 0;

  CGDisplayModeRelease(mode);
  return rate > 0 ? rate : 60;
}

bool gpu_variable_refresh(void) {
  @autoreleasepool {
    for (NSScreen *screen in NSScreen.screens) {
      NSNumber *number = screen.deviceDescription[@"NSScreenNumber"];

      if (number.unsignedIntValue == CGMainDisplayID()) {
        return screen.maximumRefreshInterval >
               screen.minimumRefreshInterval * 1.01;
      }
    }

    return false;
  }
}

// takes `source` with it.
static bool decode(CGImageSourceRef source, uint32_t max, uint8_t **rgba,
                   uint32_t *width, uint32_t *height) {
  @autoreleasepool {
    if (!source) {
      return false;
    }

    // decoded at the size asked, not whole and then scaled.
    NSDictionary *options = @{
      (id)kCGImageSourceCreateThumbnailFromImageAlways : @YES,
      (id)kCGImageSourceCreateThumbnailWithTransform : @YES,
      (id)kCGImageSourceThumbnailMaxPixelSize : @(max),
    };
    CGImageRef image = CGImageSourceCreateThumbnailAtIndex(
      source, 0, (__bridge CFDictionaryRef)options);

    CFRelease(source);

    if (!image) {
      return false;
    }

    size_t w = CGImageGetWidth(image);
    size_t h = CGImageGetHeight(image);
    uint8_t *pixels = calloc(w * h, 4);
    CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx =
      pixels
        ? CGBitmapContextCreate(pixels, w, h, 8, w * 4, srgb,
                                (CGBitmapInfo)kCGImageAlphaPremultipliedLast |
                                  kCGBitmapByteOrder32Big)
        : nullptr;

    CGColorSpaceRelease(srgb);

    if (!ctx) {
      free(pixels);
      CGImageRelease(image);
      return false;
    }

    CGContextDrawImage(ctx, CGRectMake(0, 0, w, h), image);
    CGContextRelease(ctx);
    CGImageRelease(image);
    *rgba = pixels;
    *width = (uint32_t)w;
    *height = (uint32_t)h;
    return true;
  }
}

bool gpu_decode_image(const char *path, uint32_t max, uint8_t **rgba,
                      uint32_t *width, uint32_t *height) {
  @autoreleasepool {
    NSURL *url = [NSURL fileURLWithFileSystemRepresentation:path
                                                isDirectory:NO
                                              relativeToURL:nil];

    return decode(CGImageSourceCreateWithURL((__bridge CFURLRef)url, nullptr),
                  max, rgba, width, height);
  }
}

bool gpu_decode_image_of(const void *data, size_t size, uint32_t max,
                         uint8_t **rgba, uint32_t *width, uint32_t *height) {
  // the bytes are read where they are, they outlive the decoding.
  CFDataRef bytes =
    CFDataCreateWithBytesNoCopy(nullptr, data, (CFIndex)size, kCFAllocatorNull);

  if (!bytes) {
    return false;
  }

  CGImageSourceRef source = CGImageSourceCreateWithData(bytes, nullptr);

  CFRelease(bytes);
  return decode(source, max, rgba, width, height);
}

bool gpu_write_png(const char *path, const uint8_t *rgba, uint32_t width,
                   uint32_t height) {
  @autoreleasepool {
    CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGDataProviderRef data = CGDataProviderCreateWithData(
      nullptr, rgba, (size_t)width * height * 4, nullptr);
    CGImageRef image = CGImageCreate(
      width, height, 8, 32, (size_t)width * 4, srgb,
      (CGBitmapInfo)kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big,
      data, nullptr, false, kCGRenderingIntentDefault);
    NSURL *url = [NSURL fileURLWithFileSystemRepresentation:path
                                                isDirectory:NO
                                              relativeToURL:nil];
    CGImageDestinationRef out = CGImageDestinationCreateWithURL(
      (__bridge CFURLRef)url, CFSTR("public.png"), 1, nullptr);
    bool written = false;

    if (image && out) {
      CGImageDestinationAddImage(out, image, nullptr);
      written = CGImageDestinationFinalize(out);
    }

    if (out) {
      CFRelease(out);
    }

    CGImageRelease(image);
    CGDataProviderRelease(data);
    CGColorSpaceRelease(srgb);
    return written;
  }
}

static int bigger(const void *a, const void *b) {
  const uint32_t *x = a, *y = b;

  if (x[0] != y[0]) {
    return x[0] < y[0] ? 1 : -1;
  }

  return x[1] < y[1] ? 1 : x[1] > y[1] ? -1 : 0;
}

void gpu_resolutions(uint32_t (*sizes)[2], uint32_t *count, uint32_t most,
                     uint32_t usable[2]) {
  CGDirectDisplayID display = CGMainDisplayID();
  CFDictionaryRef options = (__bridge CFDictionaryRef)
    @{(__bridge NSString *)kCGDisplayShowDuplicateLowResolutionModes : @YES};
  CFArrayRef modes = CGDisplayCopyAllDisplayModes(display, options);
  CGDisplayModeRef now = CGDisplayCopyDisplayMode(display);

  *count = 0;
  usable[0] = now ? (uint32_t)CGDisplayModeGetPixelWidth(now) : 0;
  usable[1] = now ? (uint32_t)CGDisplayModeGetPixelHeight(now) : 0;
  CGDisplayModeRelease(now);

  for (CFIndex i = 0; modes && i < CFArrayGetCount(modes); i++) {
    CGDisplayModeRef mode = (CGDisplayModeRef)CFArrayGetValueAtIndex(modes, i);
    uint32_t w = (uint32_t)CGDisplayModeGetPixelWidth(mode);
    uint32_t h = (uint32_t)CGDisplayModeGetPixelHeight(mode);
    bool known = w < 800 || h < 600;

    for (uint32_t j = 0; !known && j < *count; j++) {
      known = sizes[j][0] == w && sizes[j][1] == h;
    }

    if (!known && *count < most) {
      sizes[*count][0] = w;
      sizes[*count][1] = h;
      (*count)++;
    }
  }

  if (modes) {
    CFRelease(modes);
  }

  qsort(sizes, *count, sizeof *sizes, bigger);
}

bool gpu_caps_lock(void) {
  return (NSEvent.modifierFlags & NSEventModifierFlagCapsLock) != 0;
}

uint32_t gpu_audio_devices(char (*names)[128], uint32_t most) {
  AudioObjectPropertyAddress all = {kAudioHardwarePropertyDevices,
                                    kAudioObjectPropertyScopeGlobal,
                                    kAudioObjectPropertyElementMain};
  UInt32 size = 0;

  if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &all, 0, nullptr,
                                     &size) != noErr) {
    return 0;
  }

  uint32_t total = size / sizeof(AudioObjectID);
  AudioObjectID *ids = malloc(size ? size : 1);
  uint32_t count = 0;

  if (!ids || AudioObjectGetPropertyData(kAudioObjectSystemObject, &all, 0,
                                         nullptr, &size, ids) != noErr) {
    free(ids);
    return 0;
  }

  for (uint32_t i = 0; i < total && count < most; i++) {
    AudioObjectPropertyAddress streams = {kAudioDevicePropertyStreams,
                                          kAudioObjectPropertyScopeOutput,
                                          kAudioObjectPropertyElementMain};
    UInt32 n = 0;

    if (AudioObjectGetPropertyDataSize(ids[i], &streams, 0, nullptr, &n) !=
          noErr ||
        n == 0) {
      continue;
    }

    AudioObjectPropertyAddress named = {kAudioObjectPropertyName,
                                        kAudioObjectPropertyScopeGlobal,
                                        kAudioObjectPropertyElementMain};
    CFStringRef name = nullptr;
    UInt32 length = sizeof name;

    if (AudioObjectGetPropertyData(ids[i], &named, 0, nullptr, &length,
                                   &name) != noErr ||
        !name) {
      continue;
    }

    if (CFStringGetCString(name, names[count], sizeof names[count],
                           kCFStringEncodingUTF8)) {
      count++;
    }

    CFRelease(name);
  }

  free(ids);
  return count;
}

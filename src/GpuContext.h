#pragma once

/*
 * GpuContext: the process-wide Metal device, queue and CoreVideo texture
 * cache that Frame uses, for other Objective-C++ (.mm) GPU code. One GPU job
 * at a time: hold gpuMutex() while encoding and waiting.
 */

#ifdef __OBJC__
#import <CoreVideo/CoreVideo.h>
#import <Metal/Metal.h>
#include <cstddef>
#include <mutex>

namespace mantle {

bool gpuAvailable();
id<MTLDevice> gpuDevice();
id<MTLCommandQueue> gpuQueue();
std::mutex &gpuMutex();
// How GPU code reads a frame's pixel buffer: yuv = NV12 (8-bit) or x420
// (10-bit), both video range: plane 0 Y (f0), plane 1 CbCr (f1), normalized
// as (Y - range[0]) * range[1] and (CbCr - range[2]) * range[3]; else BGRA
// (f0). False for other pixel formats.
struct GpuSource {
  bool yuv = false;
  MTLPixelFormat f0 = MTLPixelFormatInvalid, f1 = MTLPixelFormatInvalid;
  float range[4] = {0, 1, 0, 1};
};
bool gpuSourceFormat(CVPixelBufferRef pb, GpuSource &s);
// Metal texture of one plane of a pixel buffer (release with CFRelease); gpuMutex held
CVMetalTextureRef gpuPlaneTexture(CVPixelBufferRef pb, size_t plane, MTLPixelFormat fmt);
// new BGRA IOSurface pixel buffer from a pool (release with CVPixelBufferRelease); gpuMutex held
CVPixelBufferRef gpuNewBGRA(int w, int h);
// YCbCr -> RGB coefficients of the buffer's matrix: kr, kgu, kgv, kb (BT.709 default)
void gpuYuvCoefficients(CVPixelBufferRef pb, float k[4]);
// drop cached textures after a job; gpuMutex held
void gpuFlushTextures();
size_t gpuRoundPages(size_t n);

}  // namespace mantle
#endif

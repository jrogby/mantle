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

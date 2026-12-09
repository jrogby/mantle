/*
 * Frame: see Frame.h. NV12 -> BGR (+ downscale) in one Metal compute pass,
 * written straight into page-aligned memory owned by a cv::Mat.
 */

#import <CoreVideo/CoreVideo.h>
#import <Metal/Metal.h>
#include <cmath>
#include <cstdlib>
#include <unistd.h>
#include "Frame.h"
#include "Log.h"

namespace mantle {

LOG_DECLARE("Frame");

// ---------------------------------------------------------------- page-aligned cv::Mat memory

static size_t pageSize() {
  static size_t ps = (size_t)getpagesize();
  return ps;
}

static size_t roundPages(size_t n) { return (n + pageSize() - 1) / pageSize() * pageSize(); }

// like OpenCV's default allocator, but page-aligned and rounded up to whole
// pages so Metal can wrap the memory with newBufferWithBytesNoCopy
class PageAllocator : public cv::MatAllocator {
 public:
  cv::UMatData *allocate(int dims, const int *sizes, int type, void *data0, size_t *step, cv::AccessFlag,
                         cv::UMatUsageFlags) const override {
    size_t total = CV_ELEM_SIZE(type);
    for(int i = dims - 1; i >= 0; i--) {
      if(step) {
        if(data0 && step[i] != CV_AUTOSTEP)
          total = step[i];
        else
          step[i] = total;
      }
      total *= sizes[i];
    }
    uchar *data = (uchar *)data0;
    if(data == nullptr) {
      void *p = nullptr;
      if(posix_memalign(&p, pageSize(), roundPages(total)) != 0) CV_Error(cv::Error::StsNoMem, "page-aligned allocation failed");
      data = (uchar *)p;
    }
    cv::UMatData *u = new cv::UMatData(this);
    u->data = u->origdata = data;
    u->size = total;
    if(data0) u->flags |= cv::UMatData::USER_ALLOCATED;
    return u;
  }
  bool allocate(cv::UMatData *u, cv::AccessFlag, cv::UMatUsageFlags) const override { return u != nullptr; }
  void deallocate(cv::UMatData *u) const override {
    if(u == nullptr) return;
    if(!(u->flags & cv::UMatData::USER_ALLOCATED)) free(u->origdata);
    delete u;
  }
};

cv::Mat gpuSharedMat(int rows, int cols, int type) {
  static PageAllocator alloc;
  cv::Mat m;
  m.allocator = &alloc;
  m.create(rows, cols, type);
  return m;
}

// ---------------------------------------------------------------- Metal

static const char *kKernels = R"(
#include <metal_stdlib>
using namespace metal;
struct Params { uint w, h, stride, taps; float kr, kgu, kgv, kb; };
// NV12 (video range) -> packed BGR; each output pixel averages taps x taps
// bilinear samples over its footprint (box filter when downscaling)
kernel void nv12_to_bgr(texture2d<float> ytex [[texture(0)]], texture2d<float> ctex [[texture(1)]],
                        device uchar *out [[buffer(0)]], constant Params &p [[buffer(1)]],
                        uint2 gid [[thread_position_in_grid]]) {
  if(gid.x >= p.w || gid.y >= p.h) return;
  constexpr sampler s(coord::normalized, filter::linear, address::clamp_to_edge);
  float2 px = 1.0 / float2(p.w, p.h);
  float3 acc = 0;
  for(uint j = 0; j < p.taps; j++)
    for(uint i = 0; i < p.taps; i++) {
      float2 uv = (float2(gid) + (float2(i, j) + 0.5) / float(p.taps)) * px;
      float y = (ytex.sample(s, uv).r - 16.0 / 255.0) * (255.0 / 219.0);
      float2 c = (ctex.sample(s, uv).rg - 128.0 / 255.0) * (255.0 / 224.0);
      acc += float3(y + p.kr * c.y, y + p.kgu * c.x + p.kgv * c.y, y + p.kb * c.x);
    }
  float3 rgb = saturate(acc / float(p.taps * p.taps));
  device uchar *o = out + gid.y * p.stride + gid.x * 3;
  o[0] = uchar(rgb.b * 255.0 + 0.5);
  o[1] = uchar(rgb.g * 255.0 + 0.5);
  o[2] = uchar(rgb.r * 255.0 + 0.5);
}
)";

struct Params {
  uint32_t w, h, stride, taps;
  float kr, kgu, kgv, kb;
};

namespace {
struct Gpu {
  id<MTLDevice> device = nil;
  id<MTLCommandQueue> queue = nil;
  id<MTLComputePipelineState> nv12 = nil;
  CVMetalTextureCacheRef cache = nullptr;
  std::mutex mtx;  // one conversion at a time (they are ~1-3 ms)
  bool ok = false;

  Gpu() {
    @autoreleasepool {
      this->device = MTLCreateSystemDefaultDevice();
      if(this->device == nil) {
        LOG(MANTLE_ERROR, "no Metal device");
        return;
      }
      this->queue = [this->device newCommandQueue];
      NSError *err = nil;
      id<MTLLibrary> lib = [this->device newLibraryWithSource:@(kKernels) options:nil error:&err];
      if(lib == nil) {
        LOG(MANTLE_ERROR, "Metal kernels failed to compile: " << [[err localizedDescription] UTF8String]);
        return;
      }
      id<MTLFunction> fn = [lib newFunctionWithName:@"nv12_to_bgr"];
      this->nv12 = [this->device newComputePipelineStateWithFunction:fn error:&err];
      [fn release];
      [lib release];
      if(this->nv12 == nil) {
        LOG(MANTLE_ERROR, "Metal pipeline failed: " << [[err localizedDescription] UTF8String]);
        return;
      }
      if(CVMetalTextureCacheCreate(kCFAllocatorDefault, nullptr, this->device, nullptr, &this->cache) != kCVReturnSuccess) {
        LOG(MANTLE_ERROR, "CVMetalTextureCacheCreate failed");
        return;
      }
      this->ok = true;
    }
  }
};

Gpu &gpu() {
  static Gpu g;  // lives for the process
  return g;
}

// YCbCr -> RGB coefficients from the buffer's matrix (BT.709 default)
void coefficients(CVPixelBufferRef pb, Params &p) {
  CFTypeRef m = CVBufferCopyAttachment(pb, kCVImageBufferYCbCrMatrixKey, nullptr);
  if(m && CFEqual(m, kCVImageBufferYCbCrMatrix_ITU_R_601_4)) {
    p.kr = 1.402f, p.kgu = -0.344136f, p.kgv = -0.714136f, p.kb = 1.772f;
  } else if(m && CFEqual(m, kCVImageBufferYCbCrMatrix_ITU_R_2020)) {
    p.kr = 1.4746f, p.kgu = -0.16455f, p.kgv = -0.57135f, p.kb = 1.8814f;
  } else {
    p.kr = 1.5748f, p.kgu = -0.1873f, p.kgv = -0.4681f, p.kb = 1.8556f;
  }
  if(m) CFRelease(m);
}

CVMetalTextureRef planeTexture(CVPixelBufferRef pb, size_t plane, MTLPixelFormat fmt) {
  CVMetalTextureRef t = nullptr;
  CVMetalTextureCacheCreateTextureFromImage(kCFAllocatorDefault, gpu().cache, pb, nullptr, fmt, CVPixelBufferGetWidthOfPlane(pb, plane),
                                            CVPixelBufferGetHeightOfPlane(pb, plane), plane, &t);
  return t;
}
}  // namespace

// ---------------------------------------------------------------- Frame

Frame::Frame(void *pixel_buffer, double pts_sec) {
  this->pb = CVPixelBufferRetain((CVPixelBufferRef)pixel_buffer);
  this->w = (int)CVPixelBufferGetWidth((CVPixelBufferRef)this->pb);
  this->h = (int)CVPixelBufferGetHeight((CVPixelBufferRef)this->pb);
  this->pts_sec = pts_sec;
}

Frame::~Frame() { CVPixelBufferRelease((CVPixelBufferRef)this->pb); }

cv::Mat Frame::bgr(double scale) {
  scale = std::min(1.0, std::max(0.01, scale));
  int key = (int)std::lround(scale * 1000);
  std::lock_guard<std::mutex> lk(this->mtx);
  auto it = this->cache.find(key);
  if(it != this->cache.end()) return it->second;

  CVPixelBufferRef pb = (CVPixelBufferRef)this->pb;
  if(CVPixelBufferGetPlaneCount(pb) != 2) {
    LOG(MANTLE_ERROR, "Frame::bgr: only NV12 frames are supported");
    return cv::Mat();
  }
  Gpu &g = gpu();
  if(!g.ok) return cv::Mat();

  int ow = std::max(1, (int)std::lround(this->w * scale)), oh = std::max(1, (int)std::lround(this->h * scale));
  cv::Mat out = gpuSharedMat(oh, ow, CV_8UC3);
  Params p;
  p.w = ow, p.h = oh, p.stride = (uint32_t)out.step[0];
  p.taps = std::min(4u, (uint32_t)std::ceil(1.0 / scale));
  coefficients(pb, p);

  bool ok = false;
  @autoreleasepool {
    std::lock_guard<std::mutex> glk(g.mtx);
    CVMetalTextureRef ty = planeTexture(pb, 0, MTLPixelFormatR8Unorm);
    CVMetalTextureRef tc = planeTexture(pb, 1, MTLPixelFormatRG8Unorm);
    id<MTLBuffer> buf = [g.device newBufferWithBytesNoCopy:out.data
                                                    length:roundPages(out.step[0] * out.rows)
                                                   options:MTLResourceStorageModeShared
                                               deallocator:nil];
    if(ty && tc && buf) {
      id<MTLCommandBuffer> cb = [g.queue commandBuffer];
      id<MTLComputeCommandEncoder> enc = [cb computeCommandEncoder];
      [enc setComputePipelineState:g.nv12];
      [enc setTexture:CVMetalTextureGetTexture(ty) atIndex:0];
      [enc setTexture:CVMetalTextureGetTexture(tc) atIndex:1];
      [enc setBuffer:buf offset:0 atIndex:0];
      [enc setBytes:&p length:sizeof(p) atIndex:1];
      MTLSize tg = MTLSizeMake(16, 16, 1);
      [enc dispatchThreads:MTLSizeMake(ow, oh, 1) threadsPerThreadgroup:tg];
      [enc endEncoding];
      [cb commit];
      [cb waitUntilCompleted];
      ok = cb.status == MTLCommandBufferStatusCompleted;
      if(!ok) LOG(MANTLE_ERROR, "NV12 -> BGR conversion failed on the GPU");
    }
    [buf release];
    if(ty) CFRelease(ty);
    if(tc) CFRelease(tc);
    CVMetalTextureCacheFlush(g.cache, 0);
  }
  if(!ok) return cv::Mat();
  this->cache[key] = out;
  return out;
}

}  // namespace mantle

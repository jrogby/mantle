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
#include "GpuContext.h"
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

// One renderer for every conversion: the source is NV12 (video range) or
// BGRA; each output pixel maps to a source position through a 2x3 affine
// matrix in normalized coordinates and averages taps x taps bilinear samples
// over its footprint (box filter when shrinking). Output: packed BGR into a
// buffer (cv::Mat memory) or a BGRA texture (a new Frame).
static const char *kKernels = R"(
#include <metal_stdlib>
using namespace metal;
struct Params { uint w, h, stride, taps; float kr, kgu, kgv, kb; float4 range; float4 m0, m1; };
constant bool IN_NV12 [[function_constant(0)]];

static float3 fetch(texture2d<float> t0, texture2d<float> t1, float2 uv, constant Params &p) {
  constexpr sampler s(coord::normalized, filter::linear, address::clamp_to_edge);
  if(IN_NV12) {  // NV12 or x420: range = Y offset, Y scale, CbCr offset, CbCr scale
    float y = (t0.sample(s, uv).r - p.range.x) * p.range.y;
    float2 c = (t1.sample(s, uv).rg - p.range.z) * p.range.w;
    return float3(y + p.kr * c.y, y + p.kgu * c.x + p.kgv * c.y, y + p.kb * c.x);
  }
  return t0.sample(s, uv).rgb;  // BGRA texture: .rgb is RGB
}

static float3 shade(texture2d<float> t0, texture2d<float> t1, uint2 gid, constant Params &p) {
  float2 px = 1.0 / float2(p.w, p.h);
  float3 acc = 0;
  for(uint j = 0; j < p.taps; j++)
    for(uint i = 0; i < p.taps; i++) {
      float2 o = (float2(gid) + (float2(i, j) + 0.5) / float(p.taps)) * px;
      float2 uv = float2(dot(p.m0.xy, o) + p.m0.z, dot(p.m1.xy, o) + p.m1.z);
      acc += fetch(t0, t1, uv, p);
    }
  return saturate(acc / float(p.taps * p.taps));
}

kernel void to_bgr(texture2d<float> t0 [[texture(0)]], texture2d<float> t1 [[texture(1)]],
                   device uchar *out [[buffer(0)]], constant Params &p [[buffer(1)]], uint2 gid [[thread_position_in_grid]]) {
  if(gid.x >= p.w || gid.y >= p.h) return;
  float3 rgb = shade(t0, t1, gid, p);
  device uchar *o = out + gid.y * p.stride + gid.x * 3;
  o[0] = uchar(rgb.b * 255.0 + 0.5);
  o[1] = uchar(rgb.g * 255.0 + 0.5);
  o[2] = uchar(rgb.r * 255.0 + 0.5);
}

// full-resolution composite: full frame where the mask is 0, the processed
// proxy (packed BGR buffer, bilinear) where it is 1
struct CParams { uint w, h, pw, ph, pstride, mw, mh, mstride; float kr, kgu, kgv, kb, yo, ys, co, cs; };
constant bool C_NV12 [[function_constant(1)]];

static float3 bgrAt(device const uchar *b, uint stride, int x, int y) {
  device const uchar *p = b + y * stride + x * 3;
  return float3(p[2], p[1], p[0]) / 255.0;  // rgb
}

kernel void composite(texture2d<float> t0 [[texture(0)]], texture2d<float> t1 [[texture(1)]],
                      texture2d<float, access::write> out [[texture(2)]], device const uchar *proc [[buffer(0)]],
                      device const uchar *mask [[buffer(2)]], constant CParams &p [[buffer(1)]], uint2 gid [[thread_position_in_grid]]) {
  if(gid.x >= p.w || gid.y >= p.h) return;
  float2 uv = (float2(gid) + 0.5) / float2(p.w, p.h);
  constexpr sampler s(coord::normalized, filter::linear, address::clamp_to_edge);
  float3 base;
  if(C_NV12) {
    float y = (t0.sample(s, uv).r - p.yo) * p.ys;
    float2 c = (t1.sample(s, uv).rg - p.co) * p.cs;
    base = float3(y + p.kr * c.y, y + p.kgu * c.x + p.kgv * c.y, y + p.kb * c.x);
  } else
    base = t0.sample(s, uv).rgb;
  // mask, bilinear
  float2 mp = clamp(uv * float2(p.mw, p.mh) - 0.5, 0.0, float2(p.mw - 1, p.mh - 1));
  int2 m0 = int2(mp); int2 m1 = min(m0 + 1, int2(p.mw - 1, p.mh - 1)); float2 mf = mp - float2(m0);
  float m = mix(mix(mask[m0.y * p.mstride + m0.x], mask[m0.y * p.mstride + m1.x], mf.x),
                mix(mask[m1.y * p.mstride + m0.x], mask[m1.y * p.mstride + m1.x], mf.x), mf.y) / 255.0;
  float3 rgb = base;
  if(m > 0.002) {
    float2 pp = clamp(uv * float2(p.pw, p.ph) - 0.5, 0.0, float2(p.pw - 1, p.ph - 1));
    int2 a = int2(pp); int2 b = min(a + 1, int2(p.pw - 1, p.ph - 1)); float2 f = pp - float2(a);
    float3 proc_rgb = mix(mix(bgrAt(proc, p.pstride, a.x, a.y), bgrAt(proc, p.pstride, b.x, a.y), f.x),
                          mix(bgrAt(proc, p.pstride, a.x, b.y), bgrAt(proc, p.pstride, b.x, b.y), f.x), f.y);
    rgb = mix(base, proc_rgb, m);
  }
  out.write(float4(saturate(rgb), 1.0), gid);
}

kernel void to_bgra(texture2d<float> t0 [[texture(0)]], texture2d<float> t1 [[texture(1)]],
                    texture2d<float, access::write> out [[texture(2)]], constant Params &p [[buffer(1)]],
                    uint2 gid [[thread_position_in_grid]]) {
  if(gid.x >= p.w || gid.y >= p.h) return;
  out.write(float4(shade(t0, t1, gid, p), 1.0), gid);
}
)";

struct Params {
  uint32_t w, h, stride, taps;
  float kr, kgu, kgv, kb;
  float range[4];
  float m0[4], m1[4];
};

namespace {
struct Gpu {
  id<MTLDevice> device = nil;
  id<MTLCommandQueue> queue = nil;
  id<MTLComputePipelineState> ps[2][2] = {{nil, nil}, {nil, nil}};  // [in_nv12][out_bgra]
  id<MTLComputePipelineState> comp[2] = {nil, nil};                 // composite [in_nv12]
  CVMetalTextureCacheRef cache = nullptr;
  std::map<std::pair<int, int>, CVPixelBufferPoolRef> pools;  // BGRA output buffers by size
  std::mutex mtx;                                             // one GPU job at a time (they take ~1-3 ms)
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
      for(int nv = 0; nv < 2; nv++)
        for(int bgra = 0; bgra < 2; bgra++) {
          MTLFunctionConstantValues *cv = [[MTLFunctionConstantValues alloc] init];
          bool b = nv;
          [cv setConstantValue:&b type:MTLDataTypeBool atIndex:0];
          id<MTLFunction> fn = [lib newFunctionWithName:(bgra ? @"to_bgra" : @"to_bgr") constantValues:cv error:&err];
          [cv release];
          if(fn) this->ps[nv][bgra] = [this->device newComputePipelineStateWithFunction:fn error:&err];
          [fn release];
          if(this->ps[nv][bgra] == nil) {
            LOG(MANTLE_ERROR, "Metal pipeline failed: " << (err ? [[err localizedDescription] UTF8String] : "?"));
            [lib release];
            return;
          }
        }
      for(int nv = 0; nv < 2; nv++) {
        MTLFunctionConstantValues *cv = [[MTLFunctionConstantValues alloc] init];
        bool b = nv, f = false;
        [cv setConstantValue:&f type:MTLDataTypeBool atIndex:0];
        [cv setConstantValue:&b type:MTLDataTypeBool atIndex:1];
        id<MTLFunction> fn = [lib newFunctionWithName:@"composite" constantValues:cv error:&err];
        [cv release];
        if(fn) this->comp[nv] = [this->device newComputePipelineStateWithFunction:fn error:&err];
        [fn release];
        if(this->comp[nv] == nil) {
          LOG(MANTLE_ERROR, "Metal composite pipeline failed: " << (err ? [[err localizedDescription] UTF8String] : "?"));
          [lib release];
          return;
        }
      }
      [lib release];
      if(CVMetalTextureCacheCreate(kCFAllocatorDefault, nullptr, this->device, nullptr, &this->cache) != kCVReturnSuccess) {
        LOG(MANTLE_ERROR, "CVMetalTextureCacheCreate failed");
        return;
      }
      this->ok = true;
    }
  }

  CVPixelBufferRef newBGRA(int w, int h) {  // mtx held
    CVPixelBufferPoolRef &pool = this->pools[std::make_pair(w, h)];
    if(pool == nullptr) {
      NSDictionary *attrs = @{
        (id)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_32BGRA),
        (id)kCVPixelBufferWidthKey : @(w),
        (id)kCVPixelBufferHeightKey : @(h),
        (id)kCVPixelBufferIOSurfacePropertiesKey : @{},
        (id)kCVPixelBufferMetalCompatibilityKey : @YES,
      };
      CVPixelBufferPoolCreate(kCFAllocatorDefault, nullptr, (CFDictionaryRef)attrs, &pool);
      if(pool == nullptr) return nullptr;
    }
    CVPixelBufferRef pb = nullptr;
    CVPixelBufferPoolCreatePixelBuffer(kCFAllocatorDefault, pool, &pb);
    return pb;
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

// how the kernels read a pixel buffer: NV12 (8-bit) or x420 (10-bit in the
// high bits of 16), both video range, or BGRA
bool sourceFormat(CVPixelBufferRef pb, GpuSource &s) {
  OSType fmt = CVPixelBufferGetPixelFormatType(pb);
  if(fmt == kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange) {
    s.yuv = true, s.f0 = MTLPixelFormatR8Unorm, s.f1 = MTLPixelFormatRG8Unorm;
    s.range[0] = 16.0f / 255, s.range[1] = 255.0f / 219, s.range[2] = 128.0f / 255, s.range[3] = 255.0f / 224;
    return true;
  }
  if(fmt == kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange) {
    // unorm value = code * 64 / 65535
    const float q = 64.0f / 65535;
    s.yuv = true, s.f0 = MTLPixelFormatR16Unorm, s.f1 = MTLPixelFormatRG16Unorm;
    s.range[0] = 64 * q, s.range[1] = 1 / (876 * q), s.range[2] = 512 * q, s.range[3] = 1 / (896 * q);
    return true;
  }
  if(fmt == kCVPixelFormatType_32BGRA) {
    s.yuv = false, s.f0 = s.f1 = MTLPixelFormatBGRA8Unorm;
    s.range[0] = 0, s.range[1] = 1, s.range[2] = 0, s.range[3] = 1;
    return true;
  }
  return false;
}

CVMetalTextureRef planeTexture(CVPixelBufferRef pb, size_t plane, MTLPixelFormat fmt) {
  CVMetalTextureRef t = nullptr;
  bool planar = CVPixelBufferIsPlanar(pb);
  CVMetalTextureCacheCreateTextureFromImage(kCFAllocatorDefault, gpu().cache, pb, nullptr, fmt,
                                            planar ? CVPixelBufferGetWidthOfPlane(pb, plane) : CVPixelBufferGetWidth(pb),
                                            planar ? CVPixelBufferGetHeightOfPlane(pb, plane) : CVPixelBufferGetHeight(pb), plane, &t);
  return t;
}

// run the renderer: source pb -> packed BGR buffer (out_mat) or BGRA buffer (out_pb)
bool renderInto(CVPixelBufferRef pb, const float m[6], int ow, int oh, cv::Mat *out_mat, CVPixelBufferRef out_pb) {
  Gpu &g = gpu();
  if(!g.ok) return false;
  GpuSource src;
  if(!sourceFormat(pb, src)) {
    LOG(MANTLE_ERROR, "Frame: unsupported pixel format (NV12, x420 video range or BGRA only)");
    return false;
  }
  bool nv12 = src.yuv;
  Params p = {};
  for(int i = 0; i < 4; i++) p.range[i] = src.range[i];
  p.w = ow, p.h = oh, p.stride = out_mat ? (uint32_t)out_mat->step[0] : 0;
  // source pixels per output pixel -> taps of the box filter
  double iw = CVPixelBufferGetWidth(pb), ih = CVPixelBufferGetHeight(pb);
  double sx = std::hypot(m[0] * iw, m[3] * ih) / ow, sy = std::hypot(m[1] * iw, m[4] * ih) / oh;
  p.taps = (uint32_t)std::min(4.0, std::max(1.0, std::ceil(std::max(sx, sy) - 1e-6)));
  if(nv12) coefficients(pb, p);
  p.m0[0] = m[0], p.m0[1] = m[1], p.m0[2] = m[2];
  p.m1[0] = m[3], p.m1[1] = m[4], p.m1[2] = m[5];

  bool ok = false;
  @autoreleasepool {
    std::lock_guard<std::mutex> lk(g.mtx);
    CVMetalTextureRef t0 = planeTexture(pb, 0, src.f0);
    CVMetalTextureRef t1 = nv12 ? planeTexture(pb, 1, src.f1) : nullptr;
    CVMetalTextureRef to = out_pb ? planeTexture(out_pb, 0, MTLPixelFormatBGRA8Unorm) : nullptr;
    id<MTLBuffer> buf = nil;
    if(out_mat)
      buf = [g.device newBufferWithBytesNoCopy:out_mat->data
                                        length:roundPages(out_mat->step[0] * out_mat->rows)
                                       options:MTLResourceStorageModeShared
                                   deallocator:nil];
    if(t0 && (!nv12 || t1) && (out_mat ? buf != nil : to != nullptr)) {
      id<MTLCommandBuffer> cb = [g.queue commandBuffer];
      id<MTLComputeCommandEncoder> enc = [cb computeCommandEncoder];
      [enc setComputePipelineState:g.ps[nv12][out_pb != nullptr]];
      [enc setTexture:CVMetalTextureGetTexture(t0) atIndex:0];
      [enc setTexture:(t1 ? CVMetalTextureGetTexture(t1) : CVMetalTextureGetTexture(t0)) atIndex:1];
      if(to) [enc setTexture:CVMetalTextureGetTexture(to) atIndex:2];
      if(buf) [enc setBuffer:buf offset:0 atIndex:0];
      [enc setBytes:&p length:sizeof(p) atIndex:1];
      [enc dispatchThreads:MTLSizeMake(ow, oh, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)];
      [enc endEncoding];
      [cb commit];
      [cb waitUntilCompleted];
      ok = cb.status == MTLCommandBufferStatusCompleted;
      if(!ok) LOG(MANTLE_ERROR, "Frame: GPU render failed");
    }
    [buf release];
    if(t0) CFRelease(t0);
    if(t1) CFRelease(t1);
    if(to) CFRelease(to);
    CVMetalTextureCacheFlush(g.cache, 0);
  }
  return ok;
}
}  // namespace

// ---------------------------------------------------------------- shared context (GpuContext.h)

bool gpuAvailable() { return gpu().ok; }
id<MTLDevice> gpuDevice() { return gpu().device; }
id<MTLCommandQueue> gpuQueue() { return gpu().queue; }
std::mutex &gpuMutex() { return gpu().mtx; }
CVMetalTextureRef gpuPlaneTexture(CVPixelBufferRef pb, size_t plane, MTLPixelFormat fmt) { return planeTexture(pb, plane, fmt); }
bool gpuSourceFormat(CVPixelBufferRef pb, GpuSource &s) { return sourceFormat(pb, s); }
CVPixelBufferRef gpuNewBGRA(int w, int h) { return gpu().newBGRA(w, h); }
void gpuYuvCoefficients(CVPixelBufferRef pb, float k[4]) {
  Params p = {};
  coefficients(pb, p);
  k[0] = p.kr, k[1] = p.kgu, k[2] = p.kgv, k[3] = p.kb;
}
void gpuFlushTextures() { CVMetalTextureCacheFlush(gpu().cache, 0); }
size_t gpuRoundPages(size_t n) { return roundPages(n); }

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
  int ow = std::max(1, (int)std::lround(this->w * scale)), oh = std::max(1, (int)std::lround(this->h * scale));
  cv::Mat out = gpuSharedMat(oh, ow, CV_8UC3);
  const float id[6] = {1, 0, 0, 0, 1, 0};
  if(!renderInto((CVPixelBufferRef)this->pb, id, ow, oh, &out, nullptr)) return cv::Mat();
  this->cache[key] = out;
  return out;
}

FramePtr Frame::render(const float m[6], int ow, int oh) {
  if(ow <= 0 || oh <= 0) return nullptr;
  CVPixelBufferRef out = nullptr;
  {
    std::lock_guard<std::mutex> lk(gpu().mtx);
    if(gpu().ok) out = gpu().newBGRA(ow, oh);
  }
  if(out == nullptr) return nullptr;
  FramePtr f;
  if(renderInto((CVPixelBufferRef)this->pb, m, ow, oh, nullptr, out)) f = std::make_shared<Frame>((void *)out, this->pts_sec);
  CVPixelBufferRelease(out);  // the Frame holds its own reference
  return f;
}

FramePtr compositeProxy(const FramePtr &full, const cv::Mat &proxy_bgr, const cv::Mat &mask) {
  Gpu &g = gpu();
  if(!g.ok || !full || proxy_bgr.empty() || proxy_bgr.type() != CV_8UC3 || mask.empty() || mask.type() != CV_8UC1) return nullptr;
  CVPixelBufferRef pb = (CVPixelBufferRef)full->pixelBuffer();
  GpuSource src;
  if(!sourceFormat(pb, src)) return nullptr;
  bool nv12 = src.yuv;
  int w = full->width(), h = full->height();
  cv::Mat proc = proxy_bgr.isContinuous() ? proxy_bgr : proxy_bgr.clone();
  cv::Mat msk = mask.isContinuous() ? mask : mask.clone();
  Params cp = {};
  if(nv12) coefficients(pb, cp);
  struct CParams {
    uint32_t w, h, pw, ph, pstride, mw, mh, mstride;
    float kr, kgu, kgv, kb, yo, ys, co, cs;
  } p = {(uint32_t)w,
         (uint32_t)h,
         (uint32_t)proc.cols,
         (uint32_t)proc.rows,
         (uint32_t)proc.step[0],
         (uint32_t)msk.cols,
         (uint32_t)msk.rows,
         (uint32_t)msk.step[0],
         cp.kr,
         cp.kgu,
         cp.kgv,
         cp.kb,
         src.range[0],
         src.range[1],
         src.range[2],
         src.range[3]};
  FramePtr result;
  @autoreleasepool {
    std::lock_guard<std::mutex> lk(g.mtx);
    CVPixelBufferRef out = g.newBGRA(w, h);
    if(out == nullptr) return nullptr;
    CVMetalTextureRef t0 = planeTexture(pb, 0, src.f0);
    CVMetalTextureRef t1 = nv12 ? planeTexture(pb, 1, src.f1) : nullptr;
    CVMetalTextureRef to = planeTexture(out, 0, MTLPixelFormatBGRA8Unorm);
    // proxy-size inputs are copied into GPU buffers (a few MB)
    id<MTLBuffer> pbuf = [g.device newBufferWithBytes:proc.data length:proc.step[0] * proc.rows options:MTLResourceStorageModeShared];
    id<MTLBuffer> mbuf = [g.device newBufferWithBytes:msk.data length:msk.step[0] * msk.rows options:MTLResourceStorageModeShared];
    if(t0 && (!nv12 || t1) && to && pbuf && mbuf) {
      id<MTLCommandBuffer> cb = [g.queue commandBuffer];
      id<MTLComputeCommandEncoder> enc = [cb computeCommandEncoder];
      [enc setComputePipelineState:g.comp[nv12]];
      [enc setTexture:CVMetalTextureGetTexture(t0) atIndex:0];
      [enc setTexture:(t1 ? CVMetalTextureGetTexture(t1) : CVMetalTextureGetTexture(t0)) atIndex:1];
      [enc setTexture:CVMetalTextureGetTexture(to) atIndex:2];
      [enc setBuffer:pbuf offset:0 atIndex:0];
      [enc setBytes:&p length:sizeof(p) atIndex:1];
      [enc setBuffer:mbuf offset:0 atIndex:2];
      [enc dispatchThreads:MTLSizeMake(w, h, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)];
      [enc endEncoding];
      [cb commit];
      [cb waitUntilCompleted];
      if(cb.status == MTLCommandBufferStatusCompleted)
        result = std::make_shared<Frame>((void *)out, full->pts());
      else
        LOG(MANTLE_ERROR, "Frame: GPU composite failed");
    }
    [pbuf release];
    [mbuf release];
    if(t0) CFRelease(t0);
    if(t1) CFRelease(t1);
    if(to) CFRelease(to);
    CVPixelBufferRelease(out);
    CVMetalTextureCacheFlush(g.cache, 0);
  }
  return result;
}

}  // namespace mantle

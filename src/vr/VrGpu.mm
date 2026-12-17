/*
 * VrGpu: see VrGpu.h. The lens formulas mirror Projection.cpp (same names,
 * same conventions); keep them in step.
 */

#import <CoreVideo/CoreVideo.h>
#import <Metal/Metal.h>
#include <cmath>
#include "VrGpu.h"
#include "../GpuContext.h"
#include "../Log.h"

namespace mantle {
namespace vr {

LOG_DECLARE("VrGpu");

static const char *kVrKernels = R"(
#include <metal_stdlib>
using namespace metal;

// lens of one eye, in that eye's pixels. proj 0 equirect: a = hfov, b = vfov (rad);
// 3 flat: a = tan(hfov/2), b = tan(vfov/2); 1 fisheye, 2 equisolid: a = fov/2 (rad)
struct GLens { int proj; float a, b, cx, cy, rx, ry, ex, ey, ew, eh; };
struct GCrop { float r[9]; float tan_half; int eye, cell_x, cell_y, cell, taps, bx0, by0, bx1, by1; };
struct UParams { uint aw, ah, astride, ncrops, fw, fh; float k[8]; GLens lens[2]; GCrop crops[8]; };
struct RParams { uint fw, fh, aw, ah, astride, wstride, ncrops, wscale; float k[8]; GLens lens[2]; GCrop crops[8]; };
constant bool IN_NV12 [[function_constant(0)]];

static float3 fetch(texture2d<float> t0, texture2d<float> t1, float2 uv, constant float *k) {
  constexpr sampler s(coord::normalized, filter::linear, address::clamp_to_edge);
  if(IN_NV12) {  // k[4..7]: Y offset, Y scale, CbCr offset, CbCr scale (8 or 10 bit)
    float y = (t0.sample(s, uv).r - k[4]) * k[5];
    float2 c = (t1.sample(s, uv).rg - k[6]) * k[7];
    return float3(y + k[0] * c.y, y + k[1] * c.x + k[2] * c.y, y + k[3] * c.x);
  }
  return t0.sample(s, uv).rgb;
}

static float3 toRay(constant GLens &L, float2 p, thread bool &ok) {
  float x = 2 * p.x / L.ew - 1, y = 2 * p.y / L.eh - 1;
  if(L.proj == 0) {
    float phi = x * L.a * 0.5, lam = y * L.b * 0.5;
    ok = abs(x) <= 1 && abs(y) <= 1;
    return float3(cos(lam) * sin(phi), sin(lam), cos(lam) * cos(phi));
  }
  if(L.proj == 3) {
    ok = abs(x) <= 1 && abs(y) <= 1;
    return normalize(float3(x * L.a, y * L.b, 1));
  }
  float u = (p.x - L.cx) / L.rx, v = (p.y - L.cy) / L.ry;
  float rho = length(float2(u, v));
  ok = rho <= 1;
  float th = L.proj == 1 ? rho * L.a : 2 * asin(min(1.0, rho * sin(L.a * 0.5)));
  float2 d = rho > 1e-6 ? float2(u, v) / rho : float2(0);
  return float3(sin(th) * d, cos(th));
}

static float2 fromRay(constant GLens &L, float3 r, thread bool &ok) {
  if(L.proj == 0) {
    float phi = atan2(r.x, r.z), lam = asin(clamp(r.y, -1.0, 1.0));
    float x = phi / (L.a * 0.5), y = lam / (L.b * 0.5);
    ok = abs(x) <= 1 && abs(y) <= 1;
    return float2((x + 1) * 0.5 * L.ew, (y + 1) * 0.5 * L.eh);
  }
  if(L.proj == 3) {
    ok = r.z > 1e-6;
    float x = r.x / r.z / L.a, y = r.y / r.z / L.b;
    ok = ok && abs(x) <= 1 && abs(y) <= 1;
    return float2((x + 1) * 0.5 * L.ew, (y + 1) * 0.5 * L.eh);
  }
  float th = acos(clamp(r.z, -1.0, 1.0));
  ok = th <= L.a;
  float rho = L.proj == 1 ? th / L.a : sin(th * 0.5) / sin(L.a * 0.5);
  float n = length(r.xy);
  float2 d = n > 1e-9 ? r.xy / n : float2(0);
  return float2(L.cx + rho * d.x * L.rx, L.cy + rho * d.y * L.ry);
}

// atlas cell pixel -> frame pixels, rendered with taps x taps samples
kernel void unwarp(texture2d<float> t0 [[texture(0)]], texture2d<float> t1 [[texture(1)]], device uchar *out [[buffer(0)]],
                   constant UParams &p [[buffer(1)]], uint2 gid [[thread_position_in_grid]]) {
  if(gid.x >= p.aw || gid.y >= p.ah) return;
  float3 rgb = 0;
  for(uint k = 0; k < p.ncrops; k++) {
    constant GCrop &c = p.crops[k];
    int lx = int(gid.x) - c.cell_x, ly = int(gid.y) - c.cell_y;
    if(lx < 0 || ly < 0 || lx >= c.cell || ly >= c.cell) continue;
    constant GLens &L = p.lens[c.eye];
    float3 acc = 0;
    for(int j = 0; j < c.taps; j++)
      for(int i = 0; i < c.taps; i++) {
        float2 q = (float2(lx, ly) + (float2(i, j) + 0.5) / float(c.taps)) / float(c.cell) * 2 - 1;
        float3 cam = float3(q * c.tan_half, 1);
        float3 ray = normalize(float3(dot(float3(c.r[0], c.r[1], c.r[2]), cam), dot(float3(c.r[3], c.r[4], c.r[5]), cam),
                                      dot(float3(c.r[6], c.r[7], c.r[8]), cam)));
        bool ok;
        float2 e = fromRay(L, ray, ok);
        if(ok) acc += fetch(t0, t1, (float2(L.ex, L.ey) + e) / float2(p.fw, p.fh), p.k);
      }
    rgb = acc / float(c.taps * c.taps);
    break;
  }
  rgb = saturate(rgb);
  device uchar *o = out + gid.y * p.astride + gid.x * 3;
  o[0] = uchar(rgb.b * 255.0 + 0.5);
  o[1] = uchar(rgb.g * 255.0 + 0.5);
  o[2] = uchar(rgb.r * 255.0 + 0.5);
}

static float3 atlasAt(device const uchar *a, uint stride, int2 q) {
  device const uchar *p = a + q.y * stride + q.x * 3;
  return float3(p[2], p[1], p[0]) / 255.0;
}

// frame pixel: the source, with the atlas blended in where a crop covers it
kernel void rewarp(texture2d<float> t0 [[texture(0)]], texture2d<float> t1 [[texture(1)]],
                   texture2d<float, access::write> out [[texture(2)]], device const uchar *atlas [[buffer(0)]],
                   constant RParams &p [[buffer(1)]], device const uchar *wt [[buffer(2)]], uint2 gid [[thread_position_in_grid]]) {
  if(gid.x >= p.fw || gid.y >= p.fh) return;
  float2 fp = float2(gid) + 0.5;
  float3 rgb = fetch(t0, t1, fp / float2(p.fw, p.fh), p.k);
  for(uint k = 0; k < p.ncrops; k++) {
    constant GCrop &c = p.crops[k];
    if(int(gid.x) < c.bx0 || int(gid.y) < c.by0 || int(gid.x) >= c.bx1 || int(gid.y) >= c.by1) continue;
    constant GLens &L = p.lens[c.eye];
    bool ok;
    float3 ray = toRay(L, fp - float2(L.ex, L.ey), ok);
    if(!ok) continue;
    float3 cam = float3(c.r[0], c.r[1], c.r[2]) * ray.x + float3(c.r[3], c.r[4], c.r[5]) * ray.y + float3(c.r[6], c.r[7], c.r[8]) * ray.z;
    if(cam.z <= 1e-6) continue;
    float2 q = cam.xy / cam.z / c.tan_half;
    if(abs(q.x) > 1 || abs(q.y) > 1) continue;
    float2 cp = clamp((q + 1) * 0.5 * float(c.cell) - 0.5, 0.0, float(c.cell - 1));
    int2 a = int2(floor(cp));
    int2 b = min(a + 1, int2(c.cell - 1));
    float2 f = cp - float2(a);
    int2 o = int2(c.cell_x, c.cell_y);
    // weight: a smooth map at 1/wscale of the atlas resolution
    int ws = int(p.wscale), wc = c.cell / ws;
    float2 wp = clamp((cp + 0.5) / float(ws) - 0.5, 0.0, float(wc - 1));
    int2 wa = int2(floor(wp));
    int2 wb = min(wa + 1, int2(wc - 1));
    float2 wf = wp - float2(wa);
    int2 wo = o / ws;
    float w = mix(mix(float(wt[(wo.y + wa.y) * p.wstride + wo.x + wa.x]), float(wt[(wo.y + wa.y) * p.wstride + wo.x + wb.x]), wf.x),
                  mix(float(wt[(wo.y + wb.y) * p.wstride + wo.x + wa.x]), float(wt[(wo.y + wb.y) * p.wstride + wo.x + wb.x]), wf.x), wf.y) /
              255.0;
    if(w < 0.002) continue;
    float3 col = mix(mix(atlasAt(atlas, p.astride, o + a), atlasAt(atlas, p.astride, o + int2(b.x, a.y)), f.x),
                     mix(atlasAt(atlas, p.astride, o + int2(a.x, b.y)), atlasAt(atlas, p.astride, o + b), f.x), f.y);
    rgb = mix(rgb, col, w);
  }
  out.write(float4(saturate(rgb), 1.0), gid);
}
)";

struct GLens {
  int32_t proj;
  float a, b, cx, cy, rx, ry, ex, ey, ew, eh;
};
struct GCrop {
  float r[9];
  float tan_half;
  int32_t eye, cell_x, cell_y, cell, taps, bx0, by0, bx1, by1;
};
static const int kMaxCrops = 8;
struct UParams {
  uint32_t aw, ah, astride, ncrops, fw, fh;
  float k[8];
  GLens lens[2];
  GCrop crops[kMaxCrops];
};
struct RParams {
  uint32_t fw, fh, aw, ah, astride, wstride, ncrops, wscale;
  float k[8];
  GLens lens[2];
  GCrop crops[kMaxCrops];
};

namespace {
struct Kernels {
  id<MTLComputePipelineState> unwarp[2] = {nil, nil}, rewarp[2] = {nil, nil};  // [in_nv12]
  bool ok = false;
  Kernels() {
    if(!gpuAvailable()) return;
    @autoreleasepool {
      NSError *err = nil;
      id<MTLLibrary> lib = [gpuDevice() newLibraryWithSource:@(kVrKernels) options:nil error:&err];
      if(lib == nil) {
        LOG(MANTLE_ERROR, "VR kernels failed to compile: " << [[err localizedDescription] UTF8String]);
        return;
      }
      for(int nv = 0; nv < 2; nv++) {
        MTLFunctionConstantValues *cv = [[MTLFunctionConstantValues alloc] init];
        bool b = nv;
        [cv setConstantValue:&b type:MTLDataTypeBool atIndex:0];
        id<MTLFunction> fu = [lib newFunctionWithName:@"unwarp" constantValues:cv error:&err];
        id<MTLFunction> fr = [lib newFunctionWithName:@"rewarp" constantValues:cv error:&err];
        [cv release];
        if(fu) this->unwarp[nv] = [gpuDevice() newComputePipelineStateWithFunction:fu error:&err];
        if(fr) this->rewarp[nv] = [gpuDevice() newComputePipelineStateWithFunction:fr error:&err];
        [fu release];
        [fr release];
        if(this->unwarp[nv] == nil || this->rewarp[nv] == nil) {
          LOG(MANTLE_ERROR, "VR pipeline failed: " << (err ? [[err localizedDescription] UTF8String] : "?"));
          [lib release];
          return;
        }
      }
      [lib release];
      this->ok = true;
    }
  }
};

Kernels &kernels() {
  static Kernels k;  // compiled on first use, lives for the process
  return k;
}

const double kDeg = M_PI / 180.0;

void fillLens(const Eye &e, GLens &g) {
  const Lens &l = e.lens;
  g.proj = l.proj;
  g.ex = (float)e.x, g.ey = (float)e.y, g.ew = (float)e.w, g.eh = (float)e.h;
  g.cx = (float)(l.cx * e.w), g.cy = (float)(l.cy * e.h);
  g.rx = (float)(l.rx * e.w), g.ry = (float)(l.ry > 0 ? l.ry * e.h : l.rx * e.w);
  if(l.proj == PROJ_EQUIRECT)
    g.a = (float)(l.hfov * kDeg), g.b = (float)(l.vfov * kDeg);
  else if(l.proj == PROJ_FLAT) {
    g.a = (float)std::tan(l.hfov * kDeg / 2);
    g.b = (float)(l.vfov > 0 ? std::tan(l.vfov * kDeg / 2) : std::tan(l.hfov * kDeg / 2) * e.h / e.w);
  } else
    g.a = (float)(l.hfov * kDeg / 2), g.b = 0;
}

int fillCrops(const CropSet &s, GCrop *out) {
  int n = 0;
  for(const Crop &c : s.crops) {
    if(n >= kMaxCrops) break;
    GCrop &g = out[n++];
    for(int i = 0; i < 9; i++) g.r[i] = (float)c.R.val[i];
    g.tan_half = (float)c.tan_half;
    g.eye = c.eye, g.cell_x = c.cell_x, g.cell_y = c.cell_y, g.cell = c.cell, g.taps = std::max(1, std::min(4, c.taps));
    g.bx0 = c.bbox.x, g.by0 = c.bbox.y, g.bx1 = c.bbox.x + c.bbox.width, g.by1 = c.bbox.y + c.bbox.height;
  }
  return n;
}

// YCbCr coefficients and range of the frame into k[0..7]
void frameCoefficients(CVPixelBufferRef pb, float k[8]) {
  gpuYuvCoefficients(pb, k);
  GpuSource src;
  gpuSourceFormat(pb, src);
  for(int i = 0; i < 4; i++) k[4 + i] = src.range[i];
}

bool frameTextures(CVPixelBufferRef pb, bool &nv12, CVMetalTextureRef &t0, CVMetalTextureRef &t1) {
  GpuSource src;
  if(!gpuSourceFormat(pb, src)) return false;
  nv12 = src.yuv;
  t0 = gpuPlaneTexture(pb, 0, src.f0);
  t1 = nv12 ? gpuPlaneTexture(pb, 1, src.f1) : nullptr;
  return t0 != nullptr && (!nv12 || t1 != nullptr);
}
}  // namespace

cv::Mat gpuUnwarp(const CropSet &s) {
  Kernels &k = kernels();
  if(!k.ok || !s.frame || s.atlas_w <= 0 || s.atlas_h <= 0) return cv::Mat();
  cv::Mat atlas = gpuSharedMat(s.atlas_h, s.atlas_w, CV_8UC3);
  UParams p = {};
  p.aw = s.atlas_w, p.ah = s.atlas_h, p.astride = (uint32_t)atlas.step[0];
  p.fw = s.frame->width(), p.fh = s.frame->height();
  for(int e = 0; e < 2; e++) fillLens(s.eyes[e < s.eye_count ? e : 0], p.lens[e]);
  p.ncrops = fillCrops(s, p.crops);
  CVPixelBufferRef pb = (CVPixelBufferRef)s.frame->pixelBuffer();
  frameCoefficients(pb, p.k);

  bool ok = false;
  @autoreleasepool {
    std::lock_guard<std::mutex> lk(gpuMutex());
    bool nv12 = false;
    CVMetalTextureRef t0 = nullptr, t1 = nullptr;
    id<MTLBuffer> buf = [gpuDevice() newBufferWithBytesNoCopy:atlas.data
                                                       length:gpuRoundPages(atlas.step[0] * atlas.rows)
                                                      options:MTLResourceStorageModeShared
                                                  deallocator:nil];
    if(frameTextures(pb, nv12, t0, t1) && buf != nil) {
      id<MTLCommandBuffer> cb = [gpuQueue() commandBuffer];
      id<MTLComputeCommandEncoder> enc = [cb computeCommandEncoder];
      [enc setComputePipelineState:k.unwarp[nv12]];
      [enc setTexture:CVMetalTextureGetTexture(t0) atIndex:0];
      [enc setTexture:CVMetalTextureGetTexture(t1 ? t1 : t0) atIndex:1];
      [enc setBuffer:buf offset:0 atIndex:0];
      [enc setBytes:&p length:sizeof(p) atIndex:1];
      [enc dispatchThreads:MTLSizeMake(p.aw, p.ah, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)];
      [enc endEncoding];
      [cb commit];
      [cb waitUntilCompleted];
      ok = cb.status == MTLCommandBufferStatusCompleted;
      if(!ok) LOG(MANTLE_ERROR, "VR unwarp failed on the GPU");
    }
    [buf release];
    if(t0) CFRelease(t0);
    if(t1) CFRelease(t1);
    gpuFlushTextures();
  }
  return ok ? atlas : cv::Mat();
}

FramePtr gpuRewarp(const CropSet &s, const cv::Mat &atlas_in, const cv::Mat &weight_in) {
  Kernels &k = kernels();
  if(!k.ok || !s.frame || atlas_in.type() != CV_8UC3 || weight_in.type() != CV_8UC1 || weight_in.cols <= 0 || atlas_in.cols != s.atlas_w ||
     atlas_in.rows != s.atlas_h)
    return nullptr;
  int wscale = atlas_in.cols / weight_in.cols;
  if(wscale < 1 || weight_in.cols * wscale != atlas_in.cols || weight_in.rows * wscale != atlas_in.rows) return nullptr;
  for(const Crop &c : s.crops)
    if(c.cell % wscale != 0 || c.cell_x % wscale != 0 || c.cell_y % wscale != 0) return nullptr;
  cv::Mat atlas = atlas_in.isContinuous() ? atlas_in : atlas_in.clone();
  cv::Mat weight = weight_in.isContinuous() ? weight_in : weight_in.clone();
  RParams p = {};
  p.fw = s.frame->width(), p.fh = s.frame->height();
  p.aw = atlas.cols, p.ah = atlas.rows, p.astride = (uint32_t)atlas.step[0], p.wstride = (uint32_t)weight.step[0];
  p.wscale = (uint32_t)wscale;
  for(int e = 0; e < 2; e++) fillLens(s.eyes[e < s.eye_count ? e : 0], p.lens[e]);
  p.ncrops = fillCrops(s, p.crops);
  CVPixelBufferRef pb = (CVPixelBufferRef)s.frame->pixelBuffer();
  frameCoefficients(pb, p.k);

  FramePtr result;
  @autoreleasepool {
    std::lock_guard<std::mutex> lk(gpuMutex());
    CVPixelBufferRef out = gpuNewBGRA(p.fw, p.fh);
    if(out == nullptr) return nullptr;
    bool nv12 = false;
    CVMetalTextureRef t0 = nullptr, t1 = nullptr;
    CVMetalTextureRef to = gpuPlaneTexture(out, 0, MTLPixelFormatBGRA8Unorm);
    // atlas-size inputs are copied into GPU buffers (about a megabyte)
    id<MTLBuffer> abuf = [gpuDevice() newBufferWithBytes:atlas.data length:atlas.step[0] * atlas.rows options:MTLResourceStorageModeShared];
    id<MTLBuffer> wbuf = [gpuDevice() newBufferWithBytes:weight.data
                                                  length:weight.step[0] * weight.rows
                                                 options:MTLResourceStorageModeShared];
    if(frameTextures(pb, nv12, t0, t1) && to && abuf && wbuf) {
      id<MTLCommandBuffer> cb = [gpuQueue() commandBuffer];
      id<MTLComputeCommandEncoder> enc = [cb computeCommandEncoder];
      [enc setComputePipelineState:k.rewarp[nv12]];
      [enc setTexture:CVMetalTextureGetTexture(t0) atIndex:0];
      [enc setTexture:CVMetalTextureGetTexture(t1 ? t1 : t0) atIndex:1];
      [enc setTexture:CVMetalTextureGetTexture(to) atIndex:2];
      [enc setBuffer:abuf offset:0 atIndex:0];
      [enc setBytes:&p length:sizeof(p) atIndex:1];
      [enc setBuffer:wbuf offset:0 atIndex:2];
      [enc dispatchThreads:MTLSizeMake(p.fw, p.fh, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)];
      [enc endEncoding];
      [cb commit];
      [cb waitUntilCompleted];
      if(cb.status == MTLCommandBufferStatusCompleted)
        result = std::make_shared<Frame>((void *)out, s.frame->pts());
      else
        LOG(MANTLE_ERROR, "VR rewarp failed on the GPU");
    }
    [abuf release];
    [wbuf release];
    if(t0) CFRelease(t0);
    if(t1) CFRelease(t1);
    if(to) CFRelease(to);
    CVPixelBufferRelease(out);
    gpuFlushTextures();
  }
  return result;
}

}  // namespace vr
}  // namespace mantle

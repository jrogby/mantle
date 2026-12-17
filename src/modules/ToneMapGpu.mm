/*
 * ToneMapGpu: see ToneMapGpu.h. Manual retain/release (the build has no ARC).
 *
 * Per pixel: Y'CbCr (8 or 10 bit) or BGRA -> R'G'B' -> linear light in nits
 * (PQ EOTF, HLG inverse OETF + OOTF, or gamma 2.4 for SDR with white at
 * sdr_white) -> BT.709 primaries (gamut compressed) -> relative to SDR white,
 * exposure -> contrast -> tone curve -> saturation -> BT.1886 / sRGB encode.
 */

#import <CoreVideo/CoreVideo.h>
#import <Metal/Metal.h>
#include <cmath>
#include "ToneMapGpu.h"
#include "../GpuContext.h"
#include "../Log.h"

namespace mantle {

LOG_DECLARE("ToneMap");

static const char *kToneKernels = R"(
#include <metal_stdlib>
using namespace metal;

struct TParams {
  uint w, h, gw, gh;
  int transfer, prim, op, mode;
  int gamut, outtf, yuv, pad0;
  float kr, kgu, kgv, kb;
  float4 range;
  float exposure, sdr_white, peak, hlg_peak;
  float knee, contrast, saturation, pad1;
};

constant float3 LUM709 = float3(0.2126, 0.7152, 0.0722);
constant float3 LUM2020 = float3(0.2627, 0.6780, 0.0593);

static float3 sampleRGB(texture2d<float> t0, texture2d<float> t1, float2 uv, constant TParams &p) {
  constexpr sampler s(coord::normalized, filter::linear, address::clamp_to_edge);
  if(p.yuv != 0) {
    float y = (t0.sample(s, uv).r - p.range.x) * p.range.y;
    float2 c = (t1.sample(s, uv).rg - p.range.z) * p.range.w;
    return float3(y + p.kr * c.y, y + p.kgu * c.x + p.kgv * c.y, y + p.kb * c.x);
  }
  return t0.sample(s, uv).rgb;
}

// ---------------------------------------------------------------- transfer functions
constant float PQ_M1 = 0.1593017578125, PQ_M2 = 78.84375;
constant float PQ_C1 = 0.8359375, PQ_C2 = 18.8515625, PQ_C3 = 18.6875;

static float pqEotf(float e) {  // signal -> nits
  float ep = pow(clamp(e, 0.0, 1.0), 1.0 / PQ_M2);
  return 10000.0 * pow(max(ep - PQ_C1, 0.0) / (PQ_C2 - PQ_C3 * ep), 1.0 / PQ_M1);
}
static float pqOetf(float nits) {  // nits -> signal
  float y = pow(clamp(nits / 10000.0, 0.0, 1.0), PQ_M1);
  return pow((PQ_C1 + PQ_C2 * y) / (1.0 + PQ_C3 * y), PQ_M2);
}
static float hlgInvOetf(float e) {
  const float a = 0.17883277, b = 0.28466892, c = 0.55991073;
  e = max(e, 0.0);
  return e <= 0.5 ? e * e / 3.0 : (exp((e - c) / a) + b) / 12.0;
}

// R'G'B' -> linear BT.709 light in nits
static float3 linear709(float3 e, constant TParams &p) {
  float3 c;
  if(p.transfer == 1) {
    c = float3(pqEotf(e.r), pqEotf(e.g), pqEotf(e.b));
  } else if(p.transfer == 2) {
    float3 s = float3(hlgInvOetf(e.r), hlgInvOetf(e.g), hlgInvOetf(e.b));  // scene light 0..1
    float gamma = 1.2 + 0.42 * log10(p.hlg_peak / 1000.0);                 // BT.2100 OOTF
    float ys = max(dot(s, LUM2020), 1e-6);
    c = p.hlg_peak * pow(ys, gamma - 1.0) * s;
  } else {
    c = pow(max(e, 0.0), 2.4) * p.sdr_white;
  }
  if(p.prim == 1)
    c = float3(dot(float3(1.660491, -0.587641, -0.072850), c), dot(float3(-0.124550, 1.132900, -0.008349), c),
               dot(float3(-0.018151, -0.100579, 1.118730), c));
  else if(p.prim == 2)
    c = float3(dot(float3(1.224940, -0.224940, 0.0), c), dot(float3(-0.042057, 1.042057, 0.0), c),
               dot(float3(-0.019638, -0.078636, 1.098274), c));
  return c;
}

// out-of-gamut colours (a negative channel): clip, or desaturate towards
// their luminance just enough to fit (keeps hue and luminance)
static float3 gamutFit(float3 c, int mode) {
  if(mode == 1) {
    float y = dot(c, LUM709), m = min(c.r, min(c.g, c.b));
    if(m < 0.0 && y > 0.0) c = y + (c - y) * (y / (y - m));
  }
  return max(c, 0.0);
}

// ---------------------------------------------------------------- operators
// v and P (source peak) relative to SDR white; result 0..1 display light

static float reinhard(float v, float P) { return v * (1.0 + v / (P * P)) / (1.0 + v); }  // P -> 1

static float hableF(float x) {
  const float A = 0.15, B = 0.50, C = 0.10, D = 0.20, E = 0.02, F = 0.30;
  return (x * (A * x + C * B) + D * E) / (x * (A * x + B) + D * F) - E / F;
}
static float hable(float v, float P) { return hableF(2.0 * v) / hableF(2.0 * max(P, 1.0)); }

static float mobius(float v, float P, float j) {  // linear up to j, then a smooth roll-off reaching 1 at P
  if(v <= j || P <= 1.0) return v;
  float a = -j * j * (P - 1.0) / (j * j - 2.0 * j + P);
  float b = (j * j - 2.0 * j * P + P) / max(P - 1.0, 1e-6);
  return (b * b + 2.0 * b * j + j * j) / (b - a) * (v + a) / (v + b);
}

// ITU-R BT.2390 EETF (in the PQ domain): source 0..P -> target 0..1
static float bt2390(float v, float P, float W) {
  float src = P * W;
  if(src <= W * 1.0001) return v;
  float pw = pqOetf(src);
  float e1 = min(pqOetf(v * W) / pw, 1.0);
  float maxl = pqOetf(W) / pw;
  float ks = max(1.5 * maxl - 0.5, 0.0);
  float e2 = e1;
  if(e1 > ks) {
    float t = (e1 - ks) / (1.0 - ks), t2 = t * t, t3 = t2 * t;
    e2 = (2.0 * t3 - 3.0 * t2 + 1.0) * ks + (t3 - 2.0 * t2 + t) * (1.0 - ks) + (-2.0 * t3 + 3.0 * t2) * maxl;
  }
  return pqEotf(e2 * pw) / W;
}

static float3 aces(float3 v) {  // Stephen Hill's fit of the ACES RRT + sRGB ODT
  float3 a = float3(dot(float3(0.59719, 0.35458, 0.04823), v), dot(float3(0.07600, 0.90834, 0.01566), v),
                    dot(float3(0.02840, 0.13383, 0.83777), v));
  a = (a * (a + 0.0245786) - 0.000090537) / (a * (0.983729 * a + 0.4329510) + 0.238081);
  return float3(dot(float3(1.60475, -0.53108, -0.07367), a), dot(float3(-0.10208, 1.10813, -0.00605), a),
                dot(float3(-0.00327, -0.07276, 1.07602), a));
}

// AgX (Troy Sobotka), minimal fit with a 6th order sigmoid; the look (power,
// saturation: Blender's Punchy is 1.35, 1.4) applies in AgX's encoded space
static float3 agx(float3 v, float power, float sat) {
  const float3x3 inset = float3x3(float3(0.842479062253094, 0.0423282422610123, 0.0423756549057051),
                                  float3(0.0784335999999992, 0.878468636469772, 0.0784336),
                                  float3(0.0792237451477643, 0.0791661274605434, 0.879142973793104));
  const float3x3 outset = float3x3(float3(1.19687900512017, -0.0528968517574562, -0.0529716355144438),
                                   float3(-0.0980208811401368, 1.15190312990417, -0.0980434501171241),
                                   float3(-0.0990297440797205, -0.0989611768448433, 1.15107367264116));
  const float lo = -12.47393, hi = 4.026069;
  v = inset * max(v, 1e-10);
  v = (clamp(log2(v), lo, hi) - lo) / (hi - lo);
  float3 x2 = v * v, x4 = x2 * x2;
  v = 15.5 * x4 * x2 - 40.14 * x4 * v + 31.96 * x4 - 6.868 * x2 * v + 0.4298 * x2 + 0.1191 * v - 0.00232;
  if(power != 1.0) v = pow(max(v, 0.0), power);
  float l = dot(v, LUM709);
  v = l + sat * (v - l);
  return pow(max(outset * v, 0.0), 2.2);
}

static float curve(float v, float P, constant TParams &p) {
  switch(p.op) {
    case 1: return reinhard(v, P);
    case 2: return hable(v, P);
    case 5: return bt2390(v, P, p.sdr_white);
    case 6: return mobius(v, P, p.knee);
    default: return v;
  }
}

static float3 toneCurve(float3 x, float P, constant TParams &p) {
  if(p.op == 3) return aces(x);
  if(p.op == 4) return agx(x, p.contrast, p.saturation);
  if(p.op == 0) return x;
  if(p.mode == 0) return float3(curve(x.r, P, p), curve(x.g, P, p), curve(x.b, P, p));
  float k = p.mode == 1 ? dot(x, LUM709) : max(x.r, max(x.g, x.b));
  return k > 1e-6 ? x * (curve(k, P, p) / k) : x;
}

static float3 encode(float3 y, int tf) {
  y = clamp(y, 0.0, 1.0);
  if(tf == 1) return select(1.055 * pow(y, 1.0 / 2.4) - 0.055, 12.92 * y, y <= 0.0031308);
  return pow(y, 1.0 / 2.4);
}

kernel void tonemap(texture2d<float> t0 [[texture(0)]], texture2d<float> t1 [[texture(1)]],
                    texture2d<float, access::write> out [[texture(2)]], constant TParams &p [[buffer(0)]],
                    uint2 gid [[thread_position_in_grid]]) {
  if(gid.x >= p.w || gid.y >= p.h) return;
  float2 uv = (float2(gid) + 0.5) / float2(p.w, p.h);
  float3 x = linear709(sampleRGB(t0, t1, uv, p), p) * (p.exposure / p.sdr_white);
  x = gamutFit(x, p.gamut);
  if(p.contrast != 1.0 && p.op != 4) {  // agx: inside its look
    float y = dot(x, LUM709);
    if(y > 1e-6) x *= 0.18 * pow(y / 0.18, p.contrast) / y;
  }
  float P = p.peak / p.sdr_white * p.exposure;
  float3 y = toneCurve(x, P, p);
  if(p.saturation != 1.0 && p.op != 4) {
    float l = dot(y, LUM709);
    y = gamutFit(l + (y - l) * p.saturation, 1);
  }
  out.write(float4(encode(y, p.outtf), 1.0), gid);
}

// scene statistics: per grid cell the mean luminance and the peak max RGB
// (nits) of 4 x 4 samples
kernel void tonestats(texture2d<float> t0 [[texture(0)]], texture2d<float> t1 [[texture(1)]],
                      device float2 *out [[buffer(1)]], constant TParams &p [[buffer(0)]], uint2 gid [[thread_position_in_grid]]) {
  if(gid.x >= p.gw || gid.y >= p.gh) return;
  float lum = 0, peak = 0;
  for(uint j = 0; j < 4; j++)
    for(uint i = 0; i < 4; i++) {
      float2 uv = (float2(gid) + (float2(i, j) + 0.5) / 4.0) / float2(p.gw, p.gh);
      float3 c = max(linear709(sampleRGB(t0, t1, uv, p), p), 0.0);
      lum += dot(c, LUM709);
      peak = max(peak, max(c.r, max(c.g, c.b)));
    }
  out[gid.y * p.gw + gid.x] = float2(lum / 16.0, peak);
}
)";

namespace {

struct TParams {
  uint32_t w, h, gw, gh;
  int32_t transfer, prim, op, mode;
  int32_t gamut, outtf, yuv, pad0;
  float kr, kgu, kgv, kb;
  float range[4];
  float exposure, sdr_white, peak, hlg_peak;
  float knee, contrast, saturation, pad1;
};

struct Kernels {
  id<MTLComputePipelineState> tonemap = nil, stats = nil;
  bool ok = false;
  Kernels() {
    @autoreleasepool {
      if(!gpuAvailable()) return;
      NSError *err = nil;
      id<MTLLibrary> lib = [gpuDevice() newLibraryWithSource:@(kToneKernels) options:nil error:&err];
      if(lib == nil) {
        LOG(MANTLE_ERROR, "tone mapping kernels failed to compile: " << [[err localizedDescription] UTF8String]);
        return;
      }
      id<MTLFunction> f1 = [lib newFunctionWithName:@"tonemap"];
      id<MTLFunction> f2 = [lib newFunctionWithName:@"tonestats"];
      if(f1) this->tonemap = [gpuDevice() newComputePipelineStateWithFunction:f1 error:&err];
      if(f2) this->stats = [gpuDevice() newComputePipelineStateWithFunction:f2 error:&err];
      [f1 release];
      [f2 release];
      [lib release];
      this->ok = this->tonemap != nil && this->stats != nil;
      if(!this->ok) LOG(MANTLE_ERROR, "tone mapping pipeline failed: " << (err ? [[err localizedDescription] UTF8String] : "?"));
    }
  }
};

Kernels &kernels() {
  static Kernels k;  // lives for the process
  return k;
}

uint16_t be16(const uint8_t *b) { return (uint16_t)(b[0] << 8 | b[1]); }
uint32_t be32(const uint8_t *b) { return (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3]; }

bool fill(const FramePtr &f, const ToneSource &src, const ToneParams &tp, TParams &p, GpuSource &fmt) {
  CVPixelBufferRef pb = (CVPixelBufferRef)f->pixelBuffer();
  if(!gpuSourceFormat(pb, fmt)) return false;
  p = {};
  p.w = f->width(), p.h = f->height();
  p.transfer = src.transfer, p.prim = src.primaries, p.op = tp.op, p.mode = tp.mode;
  p.gamut = tp.gamut, p.outtf = tp.output, p.yuv = fmt.yuv ? 1 : 0;
  float k[4] = {0, 0, 0, 0};
  if(fmt.yuv) gpuYuvCoefficients(pb, k);
  p.kr = k[0], p.kgu = k[1], p.kgv = k[2], p.kb = k[3];
  for(int i = 0; i < 4; i++) p.range[i] = fmt.range[i];
  p.exposure = tp.exposure, p.sdr_white = std::max(1.0f, tp.sdr_white), p.peak = std::max(1.0f, tp.peak);
  p.hlg_peak = std::max(100.0f, tp.hlg_peak);
  p.knee = std::min(0.95f, std::max(0.01f, tp.knee)), p.contrast = std::max(0.1f, tp.contrast),
  p.saturation = std::max(0.0f, tp.saturation);
  return true;
}

}  // namespace

std::string ToneSource::name() const {
  std::string s = this->transfer == PQ ? "PQ" : this->transfer == HLG ? "HLG" : "SDR";
  if(this->primaries == BT2020) s += " BT.2020";
  if(this->primaries == P3) s += " P3";
  return s;
}

ToneSource toneSourceOf(const FramePtr &f) {
  ToneSource s;
  if(!f) return s;
  CVPixelBufferRef pb = (CVPixelBufferRef)f->pixelBuffer();
  CFTypeRef tf = CVBufferCopyAttachment(pb, kCVImageBufferTransferFunctionKey, nullptr);
  if(tf) {
    if(CFEqual(tf, kCVImageBufferTransferFunction_SMPTE_ST_2084_PQ)) s.transfer = ToneSource::PQ;
    if(CFEqual(tf, kCVImageBufferTransferFunction_ITU_R_2100_HLG)) s.transfer = ToneSource::HLG;
    CFRelease(tf);
  }
  CFTypeRef pr = CVBufferCopyAttachment(pb, kCVImageBufferColorPrimariesKey, nullptr);
  if(pr) {
    if(CFEqual(pr, kCVImageBufferColorPrimaries_ITU_R_2020)) s.primaries = ToneSource::BT2020;
    if(CFEqual(pr, kCVImageBufferColorPrimaries_P3_D65)) s.primaries = ToneSource::P3;
    CFRelease(pr);
  }
  // HDR10 metadata: big-endian structures as in the HEVC SEI messages
  CFTypeRef cll = CVBufferCopyAttachment(pb, kCVImageBufferContentLightLevelInfoKey, nullptr);
  if(cll) {
    if(CFGetTypeID(cll) == CFDataGetTypeID() && CFDataGetLength((CFDataRef)cll) >= 4) s.max_cll = be16(CFDataGetBytePtr((CFDataRef)cll));
    CFRelease(cll);
  }
  CFTypeRef md = CVBufferCopyAttachment(pb, kCVImageBufferMasteringDisplayColorVolumeKey, nullptr);
  if(md) {
    if(CFGetTypeID(md) == CFDataGetTypeID() && CFDataGetLength((CFDataRef)md) >= 24)
      s.mastering_max = be32(CFDataGetBytePtr((CFDataRef)md) + 16) / 10000.0f;
    CFRelease(md);
  }
  return s;
}

bool toneStats(const FramePtr &f, const ToneSource &src, const ToneParams &tp, int gw, int gh, std::vector<float> &out) {
  Kernels &k = kernels();
  if(!k.ok || !f || gw <= 0 || gh <= 0) return false;
  TParams p;
  GpuSource fmt;
  if(!fill(f, src, tp, p, fmt)) return false;
  p.gw = gw, p.gh = gh;
  out.assign((size_t)gw * gh * 2, 0.0f);
  CVPixelBufferRef pb = (CVPixelBufferRef)f->pixelBuffer();
  bool ok = false;
  @autoreleasepool {
    std::lock_guard<std::mutex> lk(gpuMutex());
    CVMetalTextureRef t0 = gpuPlaneTexture(pb, 0, fmt.f0);
    CVMetalTextureRef t1 = fmt.yuv ? gpuPlaneTexture(pb, 1, fmt.f1) : nullptr;
    id<MTLBuffer> buf = [gpuDevice() newBufferWithLength:out.size() * sizeof(float) options:MTLResourceStorageModeShared];
    if(t0 && (!fmt.yuv || t1) && buf) {
      id<MTLCommandBuffer> cb = [gpuQueue() commandBuffer];
      id<MTLComputeCommandEncoder> enc = [cb computeCommandEncoder];
      [enc setComputePipelineState:k.stats];
      [enc setTexture:CVMetalTextureGetTexture(t0) atIndex:0];
      [enc setTexture:CVMetalTextureGetTexture(t1 ? t1 : t0) atIndex:1];
      [enc setBytes:&p length:sizeof(p) atIndex:0];
      [enc setBuffer:buf offset:0 atIndex:1];
      [enc dispatchThreads:MTLSizeMake(gw, gh, 1) threadsPerThreadgroup:MTLSizeMake(16, 8, 1)];
      [enc endEncoding];
      [cb commit];
      [cb waitUntilCompleted];
      ok = cb.status == MTLCommandBufferStatusCompleted;
      if(ok) memcpy(out.data(), buf.contents, out.size() * sizeof(float));
    }
    [buf release];
    if(t0) CFRelease(t0);
    if(t1) CFRelease(t1);
    gpuFlushTextures();
  }
  return ok;
}

FramePtr toneMap(const FramePtr &f, const ToneSource &src, const ToneParams &tp) {
  Kernels &k = kernels();
  if(!k.ok || !f) return nullptr;
  TParams p;
  GpuSource fmt;
  if(!fill(f, src, tp, p, fmt)) return nullptr;
  CVPixelBufferRef pb = (CVPixelBufferRef)f->pixelBuffer();
  FramePtr result;
  @autoreleasepool {
    std::lock_guard<std::mutex> lk(gpuMutex());
    CVPixelBufferRef out = gpuNewBGRA(p.w, p.h);
    if(out == nullptr) return nullptr;
    // tag the output as what it is: SDR BT.709
    CVBufferSetAttachment(out, kCVImageBufferColorPrimariesKey, kCVImageBufferColorPrimaries_ITU_R_709_2,
                          kCVAttachmentMode_ShouldPropagate);
    CVBufferSetAttachment(out, kCVImageBufferTransferFunctionKey,
                          tp.output == 1 ? kCVImageBufferTransferFunction_sRGB : kCVImageBufferTransferFunction_ITU_R_709_2,
                          kCVAttachmentMode_ShouldPropagate);
    CVMetalTextureRef t0 = gpuPlaneTexture(pb, 0, fmt.f0);
    CVMetalTextureRef t1 = fmt.yuv ? gpuPlaneTexture(pb, 1, fmt.f1) : nullptr;
    CVMetalTextureRef to = gpuPlaneTexture(out, 0, MTLPixelFormatBGRA8Unorm);
    if(t0 && (!fmt.yuv || t1) && to) {
      id<MTLCommandBuffer> cb = [gpuQueue() commandBuffer];
      id<MTLComputeCommandEncoder> enc = [cb computeCommandEncoder];
      [enc setComputePipelineState:k.tonemap];
      [enc setTexture:CVMetalTextureGetTexture(t0) atIndex:0];
      [enc setTexture:CVMetalTextureGetTexture(t1 ? t1 : t0) atIndex:1];
      [enc setTexture:CVMetalTextureGetTexture(to) atIndex:2];
      [enc setBytes:&p length:sizeof(p) atIndex:0];
      [enc dispatchThreads:MTLSizeMake(p.w, p.h, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)];
      [enc endEncoding];
      [cb commit];
      [cb waitUntilCompleted];
      if(cb.status == MTLCommandBufferStatusCompleted)
        result = std::make_shared<Frame>((void *)out, f->pts());
      else
        LOG(MANTLE_ERROR, "tone mapping failed on the GPU");
    }
    if(t0) CFRelease(t0);
    if(t1) CFRelease(t1);
    if(to) CFRelease(to);
    CVPixelBufferRelease(out);
    gpuFlushTextures();
  }
  return result;
}

}  // namespace mantle

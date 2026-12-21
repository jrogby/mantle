/*
 * VtSuperRes: VideoToolbox VTSuperResolutionScaler / VTLowLatencySuperResolutionScaler
 * (VTFrameProcessor, macOS 26). See VtSuperRes.h.
 *
 * Frames go in and out as IOSurface-backed CVPixelBuffers in a pixel format
 * the scaler lists (BGRA preferred, else 4:2:0 bi-planar), converted from and
 * to BGR with OpenCV. Manual reference counting (the project builds without ARC).
 */

#import <Foundation/Foundation.h>
#import <CoreVideo/CoreVideo.h>
#import <VideoToolbox/VideoToolbox.h>
#include <algorithm>
#include <cmath>
#include <opencv2/imgproc.hpp>
#include "VtSuperRes.h"

namespace mantle {

struct VtSuperRes::Impl {
  id processor = nil;  // VTFrameProcessor
  id config = nil;     // VT*SuperResolutionScalerConfiguration
  OSType in_fmt = 0, out_fmt = 0;
  NSDictionary *in_attr = nil, *out_attr = nil;
  CVPixelBufferRef prev_in = nullptr, prev_out = nullptr;  // QUALITY: previous frame and its result
  int64_t frame = 0;
  bool downloading = false;
  std::string download_err;
};

static std::string nsErr(NSError *e) { return e ? std::string([[e localizedDescription] UTF8String]) : std::string("unknown error"); }

static std::string fourcc(OSType t) {
  char s[5] = {(char)(t >> 24), (char)(t >> 16), (char)(t >> 8), (char)t, 0};
  return s;
}

// a format we can convert, from the scaler's list: BGRA, else NV12 (video or full range)
static OSType pickFormat(NSArray<NSNumber *> *formats) {
  OSType pref[4] = {kCVPixelFormatType_32BGRA, kCVPixelFormatType_64RGBAHalf, kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange,
                    kCVPixelFormatType_420YpCbCr8BiPlanarFullRange};
  for(OSType p : pref)
    for(NSNumber *n : formats)
      if((OSType)[n unsignedIntValue] == p) return p;
  return 0;
}

static CVPixelBufferRef makeBuffer(int w, int h, OSType fmt, NSDictionary *attr) {
  NSMutableDictionary *a = attr ? [[attr mutableCopy] autorelease] : [NSMutableDictionary dictionary];
  a[(id)kCVPixelBufferIOSurfacePropertiesKey] = @{};
  a[(id)kCVPixelBufferPixelFormatTypeKey] = @(fmt);
  a[(id)kCVPixelBufferWidthKey] = @(w);
  a[(id)kCVPixelBufferHeightKey] = @(h);
  CVPixelBufferRef pb = nullptr;
  CVPixelBufferCreate(kCFAllocatorDefault, w, h, fmt, (CFDictionaryRef)a, &pb);
  return pb;
}

static bool toBuffer(const cv::Mat &bgr, CVPixelBufferRef pb) {
  CVPixelBufferLockBaseAddress(pb, 0);
  OSType fmt = CVPixelBufferGetPixelFormatType(pb);
  int w = (int)CVPixelBufferGetWidth(pb), h = (int)CVPixelBufferGetHeight(pb);
  bool ok = true;
  if(fmt == kCVPixelFormatType_32BGRA) {
    cv::Mat dst(h, w, CV_8UC4, CVPixelBufferGetBaseAddress(pb), CVPixelBufferGetBytesPerRow(pb));
    cv::cvtColor(bgr, dst, cv::COLOR_BGR2BGRA);
  } else if(fmt == kCVPixelFormatType_64RGBAHalf) {
    cv::Mat rgba;
    cv::cvtColor(bgr, rgba, cv::COLOR_BGR2RGBA);
    cv::Mat dst(h, w, CV_16FC4, CVPixelBufferGetBaseAddress(pb), CVPixelBufferGetBytesPerRow(pb));
    rgba.convertTo(dst, CV_16F, 1.0 / 255);
  } else {
    // BGR -> I420 -> NV12 planes
    cv::Mat i420;
    cv::cvtColor(bgr, i420, cv::COLOR_BGR2YUV_I420);
    cv::Mat Y(h, w, CV_8UC1, CVPixelBufferGetBaseAddressOfPlane(pb, 0), CVPixelBufferGetBytesPerRowOfPlane(pb, 0));
    cv::Mat UV(h / 2, w / 2, CV_8UC2, CVPixelBufferGetBaseAddressOfPlane(pb, 1), CVPixelBufferGetBytesPerRowOfPlane(pb, 1));
    i420.rowRange(0, h).copyTo(Y);
    // the chroma planes follow Y; with h / 2 odd, V starts in the middle of a row
    uint8_t *chroma = i420.ptr(h);
    cv::Mat U(h / 2, w / 2, CV_8UC1, chroma), V(h / 2, w / 2, CV_8UC1, chroma + (size_t)(h / 2) * (w / 2));
    std::vector<cv::Mat> uv = {U, V};
    cv::merge(uv, UV);
    ok = true;
  }
  CVPixelBufferUnlockBaseAddress(pb, 0);
  return ok;
}

static void fromBuffer(CVPixelBufferRef pb, cv::Mat &bgr) {
  CVPixelBufferLockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
  OSType fmt = CVPixelBufferGetPixelFormatType(pb);
  int w = (int)CVPixelBufferGetWidth(pb), h = (int)CVPixelBufferGetHeight(pb);
  if(fmt == kCVPixelFormatType_32BGRA) {
    cv::Mat src(h, w, CV_8UC4, CVPixelBufferGetBaseAddress(pb), CVPixelBufferGetBytesPerRow(pb));
    cv::cvtColor(src, bgr, cv::COLOR_BGRA2BGR);
  } else if(fmt == kCVPixelFormatType_64RGBAHalf) {
    cv::Mat src(h, w, CV_16FC4, CVPixelBufferGetBaseAddress(pb), CVPixelBufferGetBytesPerRow(pb)), f, rgba;
    src.convertTo(f, CV_32F);
    f.convertTo(rgba, CV_8U, 255.0);
    cv::cvtColor(rgba, bgr, cv::COLOR_RGBA2BGR);
  } else {
    cv::Mat Y(h, w, CV_8UC1, CVPixelBufferGetBaseAddressOfPlane(pb, 0), CVPixelBufferGetBytesPerRowOfPlane(pb, 0));
    cv::Mat UV(h / 2, w / 2, CV_8UC2, CVPixelBufferGetBaseAddressOfPlane(pb, 1), CVPixelBufferGetBytesPerRowOfPlane(pb, 1));
    cv::cvtColorTwoPlane(Y, UV, bgr, cv::COLOR_YUV2BGR_NV12);
  }
  CVPixelBufferUnlockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
}

VtSuperRes::VtSuperRes() : impl(new Impl()) {}
VtSuperRes::~VtSuperRes() { this->stop(); }

bool VtSuperRes::supported(Kind kind) {
  if(@available(macOS 26.0, *)) {
    return kind == QUALITY ? [VTSuperResolutionScalerConfiguration isSupported]
                           : [VTLowLatencySuperResolutionScalerConfiguration isSupported];
  }
  return false;
}

std::vector<float> VtSuperRes::scaleFactors(Kind kind, int width, int height) {
  std::vector<float> res;
  if(@available(macOS 26.0, *)) {
    NSArray<NSNumber *> *a = kind == QUALITY ? [VTSuperResolutionScalerConfiguration supportedScaleFactors]
                                             : [VTLowLatencySuperResolutionScalerConfiguration supportedScaleFactorsForFrameWidth:width
                                                                                                                      frameHeight:height];
    for(NSNumber *n : a) res.push_back([n floatValue]);
  }
  return res;
}

void VtSuperRes::sizeLimits(Kind kind, cv::Size &min_size, cv::Size &max_size) {
  min_size = cv::Size(2, 2);
  // QUALITY: no API for the limits; measured on macOS 26.2: up to 1920x1080
  // (landscape only, 1080x1920 is refused), 4x only
  max_size = cv::Size(1920, 1080);
  if(kind != LOW_LATENCY) return;
  if(@available(macOS 26.0, *)) {
    CMVideoDimensions mn = [VTLowLatencySuperResolutionScalerConfiguration minimumDimensions];
    CMVideoDimensions mx = [VTLowLatencySuperResolutionScalerConfiguration maximumDimensions];
    min_size = cv::Size(mn.width, mn.height);
    max_size = cv::Size(mx.width, mx.height);
  }
}

bool VtSuperRes::started() const { return this->impl->processor != nil; }

void VtSuperRes::resetSequence() {
  if(this->impl->prev_in) CVPixelBufferRelease(this->impl->prev_in);
  if(this->impl->prev_out) CVPixelBufferRelease(this->impl->prev_out);
  this->impl->prev_in = this->impl->prev_out = nullptr;
}

void VtSuperRes::stop() {
  Impl &im = *this->impl;
  this->resetSequence();
  if(im.processor) {
    if(@available(macOS 26.0, *)) [(VTFrameProcessor *)im.processor endSession];
    [im.processor release];
    im.processor = nil;
  }
  [im.config release];
  im.config = nil;
  [im.in_attr release];
  [im.out_attr release];
  im.in_attr = im.out_attr = nil;
  im.frame = 0;
  this->in_size = cv::Size();
  this->scale_ = 0;
}

bool VtSuperRes::start(Kind kind, int width, int height, float scale) {
  this->stop();
  this->err.clear();
  Impl &im = *this->impl;
  if(@available(macOS 26.0, *)) {
    if(!supported(kind)) {
      this->err = "not supported on this Mac";
      return false;
    }
    std::vector<float> f = scaleFactors(kind, width, height);
    if(f.empty()) {
      this->err = "no scale factor offered for " + std::to_string(width) + "x" + std::to_string(height);
      return false;
    }
    float best = f[0];
    for(float s : f)
      if(std::abs(s - scale) < std::abs(best - scale)) best = s;
    NSArray<NSNumber *> *fmts = nil;
    if(kind == QUALITY) {
      VTSuperResolutionScalerConfiguration *c =
          [[VTSuperResolutionScalerConfiguration alloc] initWithFrameWidth:width
                                                               frameHeight:height
                                                               scaleFactor:(NSInteger)std::lround(best)
                                                                 inputType:VTSuperResolutionScalerConfigurationInputTypeVideo
                                                        usePrecomputedFlow:NO
                                                     qualityPrioritization:VTSuperResolutionScalerConfigurationQualityPrioritizationNormal
                                                                  revision:[VTSuperResolutionScalerConfiguration defaultRevision]];
      if(!c) {
        this->err = "configuration refused for " + std::to_string(width) + "x" + std::to_string(height) + " x" + std::to_string((int)best);
        return false;
      }
      im.config = c;
      fmts = [c frameSupportedPixelFormats];
      im.in_attr = [[c sourcePixelBufferAttributes] retain];
      im.out_attr = [[c destinationPixelBufferAttributes] retain];
    } else {
      VTLowLatencySuperResolutionScalerConfiguration *c = [[VTLowLatencySuperResolutionScalerConfiguration alloc] initWithFrameWidth:width
                                                                                                                         frameHeight:height
                                                                                                                         scaleFactor:best];
      if(!c) {
        this->err = "configuration refused";
        return false;
      }
      im.config = c;
      fmts = [c frameSupportedPixelFormats];
      im.in_attr = [[c sourcePixelBufferAttributes] retain];
      im.out_attr = [[c destinationPixelBufferAttributes] retain];
    }
    im.in_fmt = im.out_fmt = pickFormat(fmts);
    if(!im.in_fmt) {
      std::string list;
      for(NSNumber *n : fmts) list += fourcc([n unsignedIntValue]) + " ";
      this->err = "no usable pixel format (scaler offers: " + list + ")";
      this->stop();
      return false;
    }
    this->kind_ = kind;
    this->in_size = cv::Size(width, height);
    this->scale_ = best;
    if(kind == QUALITY && !this->modelReady()) return true;  // session starts once the model is there
    VTFrameProcessor *p = [[VTFrameProcessor alloc] init];
    NSError *e = nil;
    if(![p startSessionWithConfiguration:(id<VTFrameProcessorConfiguration>)im.config error:&e]) {
      this->err = "session failed: " + nsErr(e);
      [p release];
      this->stop();
      return false;
    }
    im.processor = p;
    return true;
  }
  this->err = "needs macOS 26";
  return false;
}

bool VtSuperRes::modelReady() {
  if(this->kind_ != QUALITY) return true;
  if(@available(macOS 26.0, *)) {
    Impl &im = *this->impl;
    VTSuperResolutionScalerConfiguration *c = (VTSuperResolutionScalerConfiguration *)im.config;
    if(!c) return false;
    if([c configurationModelStatus] == VTSuperResolutionScalerConfigurationModelStatusReady) return true;
    if(!im.downloading && [c configurationModelStatus] == VTSuperResolutionScalerConfigurationModelStatusDownloadRequired) {
      im.downloading = true;
      Impl *ip = &im;
      [c downloadConfigurationModelWithCompletionHandler:^(NSError *error) {
        if(error) ip->download_err = nsErr(error);
        ip->downloading = false;
      }];
    }
  }
  return false;
}

std::string VtSuperRes::modelStatus() {
  if(this->kind_ != QUALITY) return "built in";
  if(@available(macOS 26.0, *)) {
    VTSuperResolutionScalerConfiguration *c = (VTSuperResolutionScalerConfiguration *)this->impl->config;
    if(!c) return "";
    if(!this->impl->download_err.empty()) return "download failed: " + this->impl->download_err;
    switch([c configurationModelStatus]) {
      case VTSuperResolutionScalerConfigurationModelStatusReady:
        return "ready";
      case VTSuperResolutionScalerConfigurationModelStatusDownloading:
        return "downloading " + std::to_string((int)std::lround([c configurationModelPercentageAvailable] * 100)) + "%";
      default:
        return "download required";
    }
  }
  return "";
}

bool VtSuperRes::process(const cv::Mat &bgr, cv::Mat &out) {
  Impl &im = *this->impl;
  if(@available(macOS 26.0, *)) {
    if(bgr.size() != this->in_size) {
      this->err = "frame size changed";
      return false;
    }
    if(!im.processor) {
      // QUALITY: waiting for the model download, then start the session
      if(!im.config || !this->modelReady()) return false;
      VTFrameProcessor *p = [[VTFrameProcessor alloc] init];
      NSError *e = nil;
      if(![p startSessionWithConfiguration:(id<VTFrameProcessorConfiguration>)im.config error:&e]) {
        this->err = "session failed: " + nsErr(e);
        [p release];
        return false;
      }
      im.processor = p;
    }
    @autoreleasepool {
      int ow = (int)std::lround(this->in_size.width * this->scale_), oh = (int)std::lround(this->in_size.height * this->scale_);
      CVPixelBufferRef src = makeBuffer(this->in_size.width, this->in_size.height, im.in_fmt, im.in_attr);
      CVPixelBufferRef dst = makeBuffer(ow, oh, im.out_fmt, im.out_attr);
      if(!src || !dst) {
        if(src) CVPixelBufferRelease(src);
        if(dst) CVPixelBufferRelease(dst);
        this->err = "pixel buffer allocation failed";
        return false;
      }
      toBuffer(bgr, src);
      CMTime pts = CMTimeMake(im.frame++, 30);
      VTFrameProcessorFrame *sf = [[[VTFrameProcessorFrame alloc] initWithBuffer:src presentationTimeStamp:pts] autorelease];
      VTFrameProcessorFrame *df = [[[VTFrameProcessorFrame alloc] initWithBuffer:dst presentationTimeStamp:pts] autorelease];
      id params = nil;
      if(this->kind_ == QUALITY) {
        CMTime ppts = CMTimeMake(im.frame - 2, 30);
        VTFrameProcessorFrame *pf =
            im.prev_in ? [[[VTFrameProcessorFrame alloc] initWithBuffer:im.prev_in presentationTimeStamp:ppts] autorelease] : nil;
        VTFrameProcessorFrame *pof =
            im.prev_out ? [[[VTFrameProcessorFrame alloc] initWithBuffer:im.prev_out presentationTimeStamp:ppts] autorelease] : nil;
        params = [[[VTSuperResolutionScalerParameters alloc] initWithSourceFrame:sf
                                                                   previousFrame:pf
                                                             previousOutputFrame:pof
                                                                     opticalFlow:nil
                                                                  submissionMode:VTSuperResolutionScalerParametersSubmissionModeSequential
                                                                destinationFrame:df] autorelease];
      } else {
        params = [[[VTLowLatencySuperResolutionScalerParameters alloc] initWithSourceFrame:sf destinationFrame:df] autorelease];
      }
      NSError *e = nil;
      BOOL ok = params && [(VTFrameProcessor *)im.processor processWithParameters:(id<VTFrameProcessorParameters>)params error:&e];
      if(ok)
        fromBuffer(dst, out);
      else
        this->err = "processing failed: " + nsErr(e);
      if(this->kind_ == QUALITY && ok) {
        this->resetSequence();
        im.prev_in = src;  // keep (owned)
        im.prev_out = dst;
      } else {
        CVPixelBufferRelease(src);
        CVPixelBufferRelease(dst);
      }
      return ok;
    }
  }
  this->err = "needs macOS 26";
  return false;
}

}  // namespace mantle

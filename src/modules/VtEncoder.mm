/*
 * VtEncoder: see VtEncoder.h. Manual retain/release (the build has no ARC).
 */

#import <AVFoundation/AVFoundation.h>
#include <unistd.h>
#include "VtEncoder.h"

namespace mantle {

struct VtEncoder::Impl {
  AVAssetWriter *writer = nil;
  AVAssetWriterInput *input = nil;
  AVAssetWriterInputPixelBufferAdaptor *adaptor = nil;
  double fps = 30;
  long index = 0;
  int w = 0, h = 0;
  ~Impl() {
    [this->adaptor release];
    [this->input release];
    [this->writer release];
  }
};

VtEncoder::VtEncoder() : impl(nullptr) {}

VtEncoder::~VtEncoder() {
  if(this->impl) this->close();
}

bool VtEncoder::open(const std::string &path, int width, int height, double fps, const std::string &codec, int bitrate_kbps,
                     const std::string &prores_profile) {
  this->err.clear();
  @autoreleasepool {
    NSURL *url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path.c_str()]];
    [[NSFileManager defaultManager] removeItemAtURL:url error:nil];  // AVAssetWriter does not overwrite
    std::string ext = path.size() >= 4 ? path.substr(path.size() - 4) : "";
    for(char &c : ext) c = (char)tolower(c);
    NSString *type = (ext == ".mp4" || ext == ".m4v") ? AVFileTypeMPEG4 : AVFileTypeQuickTimeMovie;
    NSError *e = nil;
    AVAssetWriter *writer = [[AVAssetWriter alloc] initWithURL:url fileType:type error:&e];
    if(writer == nil) {
      this->err = e ? [[e localizedDescription] UTF8String] : "AVAssetWriter failed";
      return false;
    }
    NSString *ctype = AVVideoCodecTypeH264;
    if(codec == "hevc") ctype = AVVideoCodecTypeHEVC;
    if(codec == "prores") {
      ctype = AVVideoCodecTypeAppleProRes422;
      if(prores_profile == "proxy") ctype = AVVideoCodecTypeAppleProRes422Proxy;
      if(prores_profile == "lt") ctype = AVVideoCodecTypeAppleProRes422LT;
      if(prores_profile == "hq") ctype = AVVideoCodecTypeAppleProRes422HQ;
      if(prores_profile == "4444") ctype = AVVideoCodecTypeAppleProRes4444;
    }
    NSMutableDictionary *settings = [NSMutableDictionary dictionaryWithDictionary:@{
      AVVideoCodecKey : ctype,
      AVVideoWidthKey : @(width),
      AVVideoHeightKey : @(height),
      AVVideoColorPropertiesKey : @{
        AVVideoColorPrimariesKey : AVVideoColorPrimaries_ITU_R_709_2,
        AVVideoTransferFunctionKey : AVVideoTransferFunction_ITU_R_709_2,
        AVVideoYCbCrMatrixKey : AVVideoYCbCrMatrix_ITU_R_709_2,
      },
    }];
    if(codec != "prores")
      settings[AVVideoCompressionPropertiesKey] = @{
        AVVideoAverageBitRateKey : @(bitrate_kbps * 1000),
        AVVideoExpectedSourceFrameRateKey : @(fps),
      };
    AVAssetWriterInput *input = [[AVAssetWriterInput alloc] initWithMediaType:AVMediaTypeVideo outputSettings:settings];
    input.expectsMediaDataInRealTime = false;
    if(![writer canAddInput:input]) {
      this->err = "the encoder does not accept these settings (" + codec + " " + std::to_string(width) + "x" + std::to_string(height) + ")";
      [input release];
      [writer release];
      return false;
    }
    [writer addInput:input];
    AVAssetWriterInputPixelBufferAdaptor *adaptor = [[AVAssetWriterInputPixelBufferAdaptor alloc] initWithAssetWriterInput:input
                                                                                               sourcePixelBufferAttributes:nil];
    if(![writer startWriting]) {
      NSError *we = writer.error;
      this->err = we ? [[we localizedDescription] UTF8String] : "startWriting failed";
      [adaptor release];
      [input release];
      [writer release];
      return false;
    }
    [writer startSessionAtSourceTime:kCMTimeZero];
    this->impl = new Impl();
    this->impl->writer = writer;
    this->impl->input = input;
    this->impl->adaptor = adaptor;
    this->impl->fps = fps > 0 ? fps : 30;
    this->impl->w = width;
    this->impl->h = height;
  }
  return true;
}

bool VtEncoder::write(const FramePtr &frame) {
  if(this->impl == nullptr || !frame) return false;
  Impl *im = this->impl;
  FramePtr f = frame;
  if(f->width() != im->w || f->height() != im->h) {
    // another size than the first frame: scale on the GPU
    const float id[6] = {1, 0, 0, 0, 1, 0};
    f = frame->render(id, im->w, im->h);
    if(!f) {
      this->err = "GPU resize failed";
      return false;
    }
  }
  @autoreleasepool {
    // the encoder takes frames as fast as the media engine goes; wait when it is busy
    for(int i = 0; !im->input.readyForMoreMediaData; i++) {
      if(im->writer.status != AVAssetWriterStatusWriting || i > 20000) {  // ~10 s
        NSError *we = im->writer.error;
        this->err = we ? [[we localizedDescription] UTF8String] : "encoder stalled";
        return false;
      }
      usleep(500);
    }
    CMTime t = CMTimeMakeWithSeconds(im->index / im->fps, 600000);
    if(![im->adaptor appendPixelBuffer:(CVPixelBufferRef)f->pixelBuffer() withPresentationTime:t]) {
      NSError *we = im->writer.error;
      this->err = we ? [[we localizedDescription] UTF8String] : "appendPixelBuffer failed";
      return false;
    }
    im->index++;
  }
  return true;
}

bool VtEncoder::close() {
  if(this->impl == nullptr) return false;
  bool ok = true;
  @autoreleasepool {
    Impl *im = this->impl;
    [im->input markAsFinished];
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    [im->writer finishWritingWithCompletionHandler:^{ dispatch_semaphore_signal(done); }];
    dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
    dispatch_release(done);
    if(im->writer.status != AVAssetWriterStatusCompleted) {
      NSError *we = im->writer.error;
      this->err = we ? [[we localizedDescription] UTF8String] : "finishWriting failed";
      ok = false;
    }
  }
  delete this->impl;
  this->impl = nullptr;
  return ok;
}

}  // namespace mantle

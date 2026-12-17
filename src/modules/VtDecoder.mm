/*
 * VtDecoder: see VtDecoder.h. Manual retain/release (the build has no ARC).
 */

#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#include <cmath>
#include "VtDecoder.h"

namespace mantle {

struct VtDecoder::Impl {
  AVURLAsset *asset = nil;
  AVAssetTrack *track = nil;
  AVAssetReader *reader = nil;
  AVAssetReaderTrackOutput *output = nil;

  void stopReader() {
    if(this->reader) [this->reader cancelReading];
    [this->output release];
    [this->reader release];
    this->output = nil;
    this->reader = nil;
  }
  ~Impl() {
    this->stopReader();
    [this->track release];
    [this->asset release];
  }
};

VtDecoder::VtDecoder() : impl(nullptr) {}

VtDecoder::~VtDecoder() { this->close(); }

void VtDecoder::close() {
  delete this->impl;
  this->impl = nullptr;
}

bool VtDecoder::open(const std::string &path) {
  this->close();
  this->err.clear();
  @autoreleasepool {
    NSURL *url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path.c_str()]];
    AVURLAsset *asset = [AVURLAsset URLAssetWithURL:url options:@{AVURLAssetPreferPreciseDurationAndTimingKey : @YES}];
    NSArray *tracks = [asset tracksWithMediaType:AVMediaTypeVideo];
    if(tracks.count == 0) {
      this->err = "no video track (or a format AVFoundation cannot read)";
      return false;
    }
    this->impl = new Impl();
    this->impl->asset = [asset retain];
    this->impl->track = [tracks[0] retain];
    AVAssetTrack *t = this->impl->track;
    this->rate = t.nominalFrameRate;
    this->start = CMTIME_IS_NUMERIC(t.timeRange.start) ? CMTimeGetSeconds(t.timeRange.start) : 0;
    double dur = CMTimeGetSeconds(asset.duration);
    this->frames = this->rate > 0 && std::isfinite(dur) ? (long)std::lround(dur * this->rate) : 0;
    CGSize sz = t.naturalSize;
    this->w = (int)sz.width;
    this->h = (int)sz.height;
    this->probeRange();
    if(!this->startReader()) {
      this->close();
      return false;
    }
  }
  return true;
}

void VtDecoder::probeRange() {
  this->hdr_src = false;
  this->range_name = "SDR";
  NSArray *fds = this->impl->track.formatDescriptions;
  if(fds.count == 0) return;
  CMFormatDescriptionRef fd = (CMFormatDescriptionRef)fds[0];
  CFTypeRef tf = CMFormatDescriptionGetExtension(fd, kCMFormatDescriptionExtension_TransferFunction);
  bool pq = tf && CFEqual(tf, kCMFormatDescriptionTransferFunction_SMPTE_ST_2084_PQ);
  bool hlg = tf && CFEqual(tf, kCMFormatDescriptionTransferFunction_ITU_R_2100_HLG);
  // Dolby Vision: its own codec type, or a dvcC / dvvC box next to an HEVC base layer
  FourCharCode sub = CMFormatDescriptionGetMediaSubType(fd);
  bool dv = sub == 'dvh1' || sub == 'dvhe' || sub == 'dva1' || sub == 'dvav';
  CFDictionaryRef atoms =
      (CFDictionaryRef)CMFormatDescriptionGetExtension(fd, kCMFormatDescriptionExtension_SampleDescriptionExtensionAtoms);
  if(atoms && (CFDictionaryContainsKey(atoms, CFSTR("dvcC")) || CFDictionaryContainsKey(atoms, CFSTR("dvvC")))) dv = true;
  bool hdr_char = false;
  if(@available(macOS 11.0, *)) hdr_char = [this->impl->track hasMediaCharacteristic:AVMediaCharacteristicContainsHDRVideo];
  this->hdr_src = pq || hlg || dv || hdr_char;
  if(dv)
    this->range_name = pq ? "Dolby Vision (PQ)" : hlg ? "Dolby Vision (HLG)" : "Dolby Vision";
  else if(pq)
    this->range_name = "HDR10 (PQ)";
  else if(hlg)
    this->range_name = "HLG";
  else if(this->hdr_src)
    this->range_name = "HDR";
  this->ten_bit = this->hdr_src && this->hdr_mode == Hdr::KEEP;
}

bool VtDecoder::startReader(double from) {
  Impl *im = this->impl;
  im->stopReader();
  NSError *e = nil;
  im->reader = [[AVAssetReader alloc] initWithAsset:im->asset error:&e];
  if(im->reader == nil) {
    this->err = e ? [[e localizedDescription] UTF8String] : "AVAssetReader failed";
    return false;
  }
  if(from > 0) im->reader.timeRange = CMTimeRangeMake(CMTimeMakeWithSeconds(from, 90000), kCMTimePositiveInfinity);
  // NV12 (the decoder's native format: fastest), IOSurface-backed for Metal;
  // x420 (10-bit) to keep HDR. HDR -> SDR: asking for BT.709 colour makes
  // AVFoundation tone map (the conversion QuickTime Player uses)
  NSMutableDictionary *settings = [NSMutableDictionary dictionaryWithDictionary:@{
    (id)kCVPixelBufferPixelFormatTypeKey :
        @(this->ten_bit ? kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange : kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange),
    (id)kCVPixelBufferIOSurfacePropertiesKey : @{},
    (id)kCVPixelBufferMetalCompatibilityKey : @YES,
  }];
  if(this->hdr_src && this->hdr_mode == Hdr::SDR)
    settings[AVVideoColorPropertiesKey] = @{
      AVVideoColorPrimariesKey : AVVideoColorPrimaries_ITU_R_709_2,
      AVVideoTransferFunctionKey : AVVideoTransferFunction_ITU_R_709_2,
      AVVideoYCbCrMatrixKey : AVVideoYCbCrMatrix_ITU_R_709_2,
    };
  im->output = [[AVAssetReaderTrackOutput alloc] initWithTrack:im->track outputSettings:settings];
  im->output.alwaysCopiesSampleData = false;
  if(![im->reader canAddOutput:im->output]) {
    this->err = this->ten_bit ? "the video track cannot be decoded to 10-bit x420" : "the video track cannot be decoded to NV12";
    return false;
  }
  [im->reader addOutput:im->output];
  if(![im->reader startReading]) {
    NSError *re = im->reader.error;
    this->err = re ? [[re localizedDescription] UTF8String] : "startReading failed";
    return false;
  }
  return true;
}

bool VtDecoder::rewind() {
  if(this->impl == nullptr) return false;
  @autoreleasepool {
    return this->startReader();
  }
}

bool VtDecoder::seek(double sec) {
  if(this->impl == nullptr) return false;
  @autoreleasepool {
    return this->startReader(sec);
  }
}

FramePtr VtDecoder::read() {
  if(this->impl == nullptr || this->impl->output == nil) return nullptr;
  @autoreleasepool {
    while(true) {
      CMSampleBufferRef sb = [this->impl->output copyNextSampleBuffer];
      if(sb == nullptr) return nullptr;  // end (or a reader error)
      CVImageBufferRef pb = CMSampleBufferGetImageBuffer(sb);
      if(pb == nullptr) {  // e.g. a marker sample without image
        CFRelease(sb);
        continue;
      }
      double pts = CMTimeGetSeconds(CMSampleBufferGetPresentationTimeStamp(sb));
      FramePtr f = std::make_shared<Frame>((void *)pb, pts);  // retains the pixel buffer
      CFRelease(sb);
      return f;
    }
  }
}

}  // namespace mantle

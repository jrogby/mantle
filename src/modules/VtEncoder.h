#pragma once

/*
 * VtEncoder: hardware encoding of GPU frames with AVFoundation (AVAssetWriter
 * on VideoToolbox). Frames (NV12 or BGRA IOSurface buffers) go to the encoder
 * as they are: no copy, no CPU colour conversion.
 */

#include <string>
#include "../Frame.h"

namespace mantle {

class VtEncoder {
 public:
  VtEncoder();
  ~VtEncoder();

  // codec: h264, hevc or prores (profile: proxy, lt, standard, hq, 4444)
  bool open(const std::string &path, int width, int height, double fps, const std::string &codec, int bitrate_kbps,
            const std::string &prores_profile);
  bool write(const FramePtr &frame);  // frames are timed index / fps
  bool close();                       // waits until the file is complete
  bool isOpen() const { return this->impl != nullptr; }
  const std::string &error() const { return this->err; }

 private:
  struct Impl;
  Impl *impl;
  std::string err;
};

// true if VtEncoder handles this codec
inline bool vtEncoderCodec(const std::string &codec) { return codec == "h264" || codec == "hevc" || codec == "prores"; }

}  // namespace mantle

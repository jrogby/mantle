#pragma once

/*
 * VtDecoder: hardware video decoding with AVFoundation (AVAssetReader on
 * VideoToolbox). Frames come out as NV12 IOSurface buffers wrapped in Frame,
 * with no copy and almost no CPU (8K HEVC: ~190 fps, <1 ms CPU per frame).
 */

#include <string>
#include "../Frame.h"

namespace mantle {

class VtDecoder {
 public:
  VtDecoder();
  ~VtDecoder();

  bool open(const std::string &path);  // false (see error()) if the file cannot be decoded
  void close();
  bool isOpen() const { return this->impl != nullptr; }

  FramePtr read();  // next frame, null at the end
  bool rewind();    // back to the first frame
  // continue from the frame shown at 'sec' (presentation time). The first
  // frame's time stamp is clipped to 'sec'. False on failure
  bool seek(double sec);
  double startTime() const { return this->start; }  // presentation time of the first frame

  double fps() const { return this->rate; }
  long frameCount() const { return this->frames; }
  int width() const { return this->w; }
  int height() const { return this->h; }
  const std::string &error() const { return this->err; }

 private:
  struct Impl;
  Impl *impl;
  bool startReader(double from = -1);
  double rate = 0;
  double start = 0;
  long frames = 0;
  int w = 0, h = 0;
  std::string err;
};

}  // namespace mantle

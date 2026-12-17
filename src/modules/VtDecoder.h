#pragma once

/*
 * VtDecoder: hardware video decoding with AVFoundation (AVAssetReader on
 * VideoToolbox). Frames come out as NV12 IOSurface buffers wrapped in Frame,
 * with no copy and almost no CPU (8K HEVC: ~190 fps, <1 ms CPU per frame).
 *
 * HDR sources (PQ / HLG, Dolby Vision through its HDR base layer) are either
 * tone mapped to SDR BT.709 by macOS while decoding (Hdr::SDR), kept as
 * 10-bit x420 frames with their PQ / HLG transfer tagged on the buffer for
 * the ToneMap module (Hdr::KEEP), or squeezed into 8-bit NV12 without any
 * conversion (Hdr::RAW, washed out). SDR sources always decode to NV12.
 */

#include <string>
#include "../Frame.h"

namespace mantle {

class VtDecoder {
 public:
  VtDecoder();
  ~VtDecoder();

  enum class Hdr { SDR, KEEP, RAW };
  void setHdr(Hdr mode) { this->hdr_mode = mode; }  // before open()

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
  // the source's dynamic range: "SDR", "HDR10 (PQ)", "HLG", "Dolby Vision (PQ)" ...
  const std::string &dynamicRange() const { return this->range_name; }
  bool isHdr() const { return this->hdr_src; }
  bool tenBit() const { return this->ten_bit; }  // frames are x420 (Hdr::KEEP on an HDR source)

 private:
  struct Impl;
  Impl *impl;
  bool startReader(double from = -1);
  void probeRange();
  double rate = 0;
  double start = 0;
  long frames = 0;
  int w = 0, h = 0;
  std::string err;
  Hdr hdr_mode = Hdr::SDR;
  bool hdr_src = false, ten_bit = false;
  std::string range_name = "SDR";
};

}  // namespace mantle

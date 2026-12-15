#pragma once

#include <deque>
#include <memory>
#include <vector>
#include "ImageFilterModule.h"
#include "ModelSettings.h"
#include "OnnxModel.h"

namespace mantle {

class VtSuperRes;

/*
 * SuperResolution: upscales video frames with Apple's VideoToolbox scalers or
 * an ONNX upscaler (single-frame Real-ESRGAN / BSRGAN / UltraSharp class, or
 * temporal TSPAN / RealBasicVSR). See SuperResolutionModule.cpp.
 */
class SuperResolutionModule : public ImageFilterModule {
 public:
  SuperResolutionModule();
  virtual ~SuperResolutionModule();
  virtual void update();
  virtual void stop();
  virtual std::string statusText();
  virtual std::string infoText();

  void requestReload() { this->reload = true; }
  void applyPreset();

  enum Kind { VT_QUALITY, VT_LOW_LATENCY, SINGLE, TSPAN, RBVSR };

 protected:
  void applyFilter(cv::Mat &image) {}  // update() does the work

 private:
  struct Frame {
    cv::Mat img;
    long seq = 0;
  };
  Kind kind() const;
  bool load(const cv::Size &frame_size);
  // run the ONNX model over the frame(s) in tiles: 1 window frame for SINGLE,
  // 5 for TSPAN (centre is the output), 10 for RBVSR (10 outputs)
  std::vector<cv::Mat> runTiled(const std::vector<cv::Mat> &win);
  // one input frame in; false = nothing to emit yet (temporal models lag)
  bool process(const cv::Mat &in, long seq, cv::Mat &out, long &out_seq);
  void resetSequence();

  ModelSettings msettings;
  OnnxModel net;
  std::unique_ptr<VtSuperRes> vt;
  bool reload = true;
  Kind loaded_kind = SINGLE;
  int loaded_tile = 0, model_scale = 0;
  cv::Size loaded_size;

  std::deque<Frame> window;  // temporal models: recent input frames
  long next_index = 0;       // RBVSR: absolute index of window.front()
  long last_seq = 0;
  std::deque<Frame> ready;  // RBVSR: upscaled frames waiting to go out

  // status
  double last_ms = 0;
  int last_tiles = 0;
  cv::Size last_in, last_out;
  std::string note;

  MODULE_INTERNALS();
};

}  // namespace mantle

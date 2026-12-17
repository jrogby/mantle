#pragma once

#include <atomic>
#include <mutex>
#include <string>
#include "../Module.h"
#include "../Frame.h"
#include "FrameOutputs.h"
#include "OpenCVCompat.h"
#include "ToneMapGpu.h"

namespace mantle {

class DataStream;

// HDR -> SDR tone mapping of GPU frames (Video with hdr = keep): exposure in
// f-stops, automatic exposure with compensation, tone curve operators and
// presets, all in one Metal pass
class ToneMapModule : public Module {
 public:
  ToneMapModule();

  virtual void notifyData(DataStream *source);
  virtual void update();
  virtual std::string statusText();

  void applyPreset();
  void paramChanged();

 private:
  DataStream *input;
  FrameOutputs out;

  bool applying = false;  // a preset is writing the parameters

  // adaptation state (update thread)
  double last_pts = -1;
  double auto_ev = 0;     // smoothed automatic exposure (stops)
  double scene_peak = 0;  // smoothed measured peak (nits)
  double last_key = -1;   // log2 of the previous frame's mean luminance (scene cuts)
  bool have_state = false;

  // status (any thread)
  std::mutex info_mtx;
  std::string info;
  std::atomic<double> ms{0};

  MODULE_INTERNALS();
};

}  // namespace mantle

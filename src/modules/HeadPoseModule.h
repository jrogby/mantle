#pragma once

#include <map>
#include "FaceAnalysisBase.h"
#include "OnnxModel.h"

namespace mantle {

// Full-range head pose (HFHPE or 6DRepNet360) per face, and a 0..1 weight
// that fades face effects out at angles they cannot handle. See HeadPoseModule.cpp.
class HeadPoseModule : public FaceAnalysisBase {
 public:
  HeadPoseModule();
  virtual ~HeadPoseModule();
  virtual void stop();
  virtual std::string statusText();
  virtual std::string infoText();
  void requestModelReload() { this->model_loaded = false; }

 protected:
  void analyze(const cv::Mat &frame, DataGenericList &faces, cv::Mat &out);

 private:
  void loadModel();
  OnnxModel net;
  bool model_loaded = false;
  bool sixd = false;  // 6DRepNet360 (else HFHPE)
  int net_size = 128;

  struct Track {
    double c[3] = {1, 1, 1}, s[3] = {0, 0, 0};  // smoothed cos/sin of yaw, pitch, roll
    double weight = 1;
    bool init = false;
    long last = 0;
  };
  std::map<int, Track> tracks;
  long frame_no = 0;
  int64 last_tick = 0;
  double last_ms = 0, last_yaw = 0, last_weight = 1;

  MODULE_INTERNALS();
};

}  // namespace mantle

#pragma once

#include <map>
#include <vector>
#include "FaceAnalysisBase.h"
#include "OnnxModel.h"

namespace mantle {

// 68 landmarks per face from a head crop (HRFFA), robust to extreme angles.
// See FaceLandmarksModule.cpp.
class FaceLandmarksModule : public FaceAnalysisBase {
 public:
  FaceLandmarksModule();
  virtual ~FaceLandmarksModule();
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
  int net_size = 256;

  // One-Euro smoothing per face ID
  struct Track {
    std::vector<cv::Point2f> pts;
    float speed = 0;
    long last = 0;
  };
  std::map<int, Track> tracks;
  long frame_no = 0;
  int64 last_tick = 0;
  int filled = 0, refined = 0;
  double last_ms = 0;

  MODULE_INTERNALS();
};

}  // namespace mantle

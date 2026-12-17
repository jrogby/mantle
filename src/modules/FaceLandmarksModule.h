#pragma once

#include "FaceAnalysisBase.h"
#include "OnnxModel.h"
#include "PointSmoother.h"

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

  PointSmoother<cv::Point2f> smoother;
  long frame_no = 0;
  int64 last_tick = 0;
  int filled = 0, refined = 0;
  double last_ms = 0;

  MODULE_INTERNALS();
};

}  // namespace mantle

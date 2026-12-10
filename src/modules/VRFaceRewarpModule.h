#pragma once

#include <mutex>
#include "../Module.h"
#include "../Frame.h"
#include "../SeqHistory.h"
#include "../vr/Projection.h"
#include "OpenCVCompat.h"

namespace mantle {

class DataStream;

// Puts the processed face atlas of VRFaceUnwarp back into the full-resolution VR frame
class VRFaceRewarpModule : public Module {
 public:
  VRFaceRewarpModule();
  virtual ~VRFaceRewarpModule();

  virtual void notifyData(DataStream *source);
  virtual void update();
  virtual void stop();
  virtual std::string statusText();

 private:
  DataStream *in_atlas, *in_crops, *in_mask;
  DataStream *fout, *mout;

  std::mutex mtx;
  SeqHistory<vr::CropSetPtr> crops;
  SeqHistory<cv::Mat> masks;

  FramePtr out_frame;
  cv::Mat out_mat;
  int pasted = 0;
  long unmatched = 0;

  cv::Mat weights(const vr::CropSet &s, const cv::Mat &mask);
  cv::Mat cell_ramp;  // soft cell border, cached per cell size and feather
  int ramp_key = 0;

  MODULE_INTERNALS();
};

}  // namespace mantle

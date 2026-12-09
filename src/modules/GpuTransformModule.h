#pragma once

#include <mutex>
#include "../Module.h"
#include "../Frame.h"
#include "OpenCVCompat.h"

namespace mantle {

class DataStream;

// Crop, rotate, flip and resize a Frame on the GPU (one Metal pass, no CPU copy)
class GpuTransformModule : public Module {
 public:
  GpuTransformModule();
  virtual ~GpuTransformModule();

  virtual void notifyData(DataStream *source);
  virtual void update();

 private:
  DataStream *input;
  DataStream *fout;  // "Frame"
  DataStream *mout;  // "cv::Mat", converted only when connected
  FramePtr out_frame;
  cv::Mat out_mat;
  // output -> source matrix (normalized coordinates) and output size for a w x h source
  void layout(int w, int h, float m[6], int &ow, int &oh);

  MODULE_INTERNALS();
};

}  // namespace mantle

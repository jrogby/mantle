#pragma once

#include <mutex>
#include "../Module.h"
#include "../Frame.h"
#include "FrameOutputs.h"
#include "OpenCVCompat.h"

namespace mantle {

class DataStream;

// Crop, rotate, flip and resize a Frame on the GPU (one Metal pass, no CPU copy)
class GpuTransformModule : public Module {
 public:
  GpuTransformModule();

  virtual void notifyData(DataStream *source);
  virtual void update();

  void applyPreset();
  void paramChanged();  // a crop, rotate or flip setting was written

 private:
  DataStream *input;
  FrameOutputs out;
  bool applying = false;  // a preset is setting the values
  // output -> source matrix (normalized coordinates) and output size for a w x h source
  void layout(int w, int h, float m[6], int &ow, int &oh);

  MODULE_INTERNALS();
};

}  // namespace mantle

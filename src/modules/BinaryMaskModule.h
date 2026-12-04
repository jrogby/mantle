
#pragma once

#include "../Module.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers

namespace mantle {

class DataStream;

class BinaryMaskModule : public Module {
 public:
  BinaryMaskModule();
  virtual ~BinaryMaskModule();

  virtual void notifyData(DataStream *input);

  void update();

 private:
  DataStream *input;
  DataStream *mask;
  DataStream *output;
  cv::Mat *output_buffer;
  cv::Mat *split{};

  MODULE_INTERNALS();
};

}  // namespace mantle

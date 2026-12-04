
#pragma once

#include "../Module.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers

namespace mantle {

class DataStream;

class CombineModule : public Module {
 public:
  CombineModule();
  virtual ~CombineModule();

  virtual void notifyData(DataStream *input);

  void update();

 private:
  DataStream *input1;
  DataStream *input2;
  DataStream *output;
  cv::Mat *output_buffer;
  cv::Mat *split{};

  MODULE_INTERNALS();
};

}  // namespace mantle

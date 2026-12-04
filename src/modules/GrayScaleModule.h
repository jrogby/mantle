
#pragma once

#include "ImageFilterModule.h"

namespace mantle {

class GrayScaleModule : public ImageFilterModule {
 public:
  GrayScaleModule();
  virtual ~GrayScaleModule();

 protected:
  void applyFilter(cv::Mat &image);
  void allocateBuffers();
  MODULE_INTERNALS();
};

}  // namespace mantle

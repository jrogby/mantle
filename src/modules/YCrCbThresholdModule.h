
#pragma once

#include "ImageFilterModule.h"

namespace mantle {

class YCrCbThresholdModule : public ImageFilterModule {
 public:
  YCrCbThresholdModule();
  virtual void allocateBuffers();
  virtual ~YCrCbThresholdModule();

 protected:
  void applyFilter(cv::Mat &image);
  MODULE_INTERNALS();
};

}  // namespace mantle

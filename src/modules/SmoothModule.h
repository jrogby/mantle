
#pragma once

#include "ImageFilterModule.h"

namespace mantle {

class SmoothModule : public ImageFilterModule8 {
 public:
  SmoothModule();
  virtual ~SmoothModule();

 protected:
  void applyFilter(cv::Mat &image);
  int width{}, height{};

  MODULE_INTERNALS();
};

}  // namespace mantle

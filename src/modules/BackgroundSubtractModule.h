
#pragma once

#include "ImageFilterModule.h"

namespace mantle {

class BackgroundSubtractModule : public ImageFilterModule {
 public:
  BackgroundSubtractModule();

 protected:
  cv::Mat background;

  void applyFilter(cv::Mat& image);
  void stop();

  MODULE_INTERNALS();
};

}  // namespace mantle

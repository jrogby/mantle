
#pragma once

#include "ImageFilterModule.h"

namespace mantle {

class BackgroundSubtractModule : public ImageFilterModule {
 public:
  BackgroundSubtractModule();

 protected:
  cv::Mat background;

  void applyFilter(cv::Mat& image);
  bool modifiesInput() const override { return false; }  // only reads the image
  void stop();

  MODULE_INTERNALS();
};

}  // namespace mantle

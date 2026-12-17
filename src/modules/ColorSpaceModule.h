#pragma once

#include "ImageFilterModule.h"

namespace mantle {

// Converts between colour spaces, gray included
class ColorSpaceModule : public ImageFilterModule {
 public:
  ColorSpaceModule();

 protected:
  void applyFilter(cv::Mat &image) override;

  MODULE_INTERNALS();
};

}  // namespace mantle

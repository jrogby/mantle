#pragma once

#include "ImageFilterModule.h"

namespace mantle {

// Brightness: gain, histogram equalization, inversion
class LevelsModule : public ImageFilterModule {
 public:
  LevelsModule();

 protected:
  void applyFilter(cv::Mat &image) override;

  MODULE_INTERNALS();
};

}  // namespace mantle

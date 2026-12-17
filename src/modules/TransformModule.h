#pragma once

#include "ImageFilterModule.h"

namespace mantle {

// Crop and flip
class TransformModule : public ImageFilterModule {
 public:
  TransformModule();

 protected:
  void applyFilter(cv::Mat &image) override;

  MODULE_INTERNALS();
};

}  // namespace mantle

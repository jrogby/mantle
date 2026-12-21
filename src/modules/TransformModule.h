#pragma once

#include "ImageFilterModule.h"

namespace mantle {

// Crop and flip
class TransformModule : public ImageFilterModule {
 public:
  TransformModule();

 protected:
  void applyFilter(cv::Mat &image) override;
  bool modifiesInput() const override { return false; }  // only reads the image

  MODULE_INTERNALS();
};

}  // namespace mantle

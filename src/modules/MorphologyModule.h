#pragma once

#include "ImageFilterModule.h"

namespace mantle {

// Erode, dilate, open, close
class MorphologyModule : public ImageFilterModule {
 public:
  MorphologyModule();

 protected:
  void applyFilter(cv::Mat &image) override;
  bool modifiesInput() const override { return false; }  // only reads the image

  MODULE_INTERNALS();
};

}  // namespace mantle

#pragma once

#include "ImageFilterModule.h"

namespace mantle {

// Median, gaussian and box blur, and high-pass
class BlurModule : public ImageFilterModule {
 public:
  BlurModule();

 protected:
  void applyFilter(cv::Mat &image) override;
  bool modifiesInput() const override { return false; }  // only reads the image

  MODULE_INTERNALS();
};

}  // namespace mantle

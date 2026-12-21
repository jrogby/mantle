#pragma once

#include "ImageFilterModule.h"

namespace mantle {

// Black/white mask of the pixels within a colour range (HSV or YCrCb)
class ColorRangeModule : public ImageFilterModule {
 public:
  ColorRangeModule();

 protected:
  void applyFilter(cv::Mat &image) override;
  bool modifiesInput() const override { return false; }  // only reads the image

 private:
  void addLimit(const std::string &name, int value, int max, const std::string &help);

  MODULE_INTERNALS();
};

}  // namespace mantle

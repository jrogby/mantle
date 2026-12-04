
#pragma once

#include "ImageFilterModule.h"

namespace mantle {

class HighpassModule : public ImageFilterModule {
 public:
  HighpassModule();
  virtual ~HighpassModule();

 protected:
  void applyFilter(cv::Mat &image);
  int size{};
  MODULE_INTERNALS();
};

}  // namespace mantle

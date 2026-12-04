
#pragma once

#include "ImageFilterModule.h"

namespace mantle {

class RoiModule : public ImageFilterModule {
 public:
  RoiModule();
  virtual ~RoiModule();

 protected:
  void applyFilter(cv::Mat &image);
  int size{};
  MODULE_INTERNALS();
};

}  // namespace mantle

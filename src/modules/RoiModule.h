
#pragma once

#include "ImageFilterModule.h"

namespace movid {

class RoiModule : public ImageFilterModule {
 public:
  RoiModule();
  virtual ~RoiModule();

 protected:
  void applyFilter(cv::Mat &image);
  int size{};
  MODULE_INTERNALS();
};

}  // namespace movid

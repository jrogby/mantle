
#pragma once

#include "ImageFilterModule.h"

namespace movid {

class SmoothModule : public ImageFilterModule8 {
 public:
  SmoothModule();
  virtual ~SmoothModule();

 protected:
  void applyFilter(cv::Mat &image);
  int width{}, height{};

  MODULE_INTERNALS();
};

}  // namespace movid

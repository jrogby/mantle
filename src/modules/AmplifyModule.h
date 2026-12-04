
#pragma once

#include "ImageFilterModule.h"

namespace mantle {

class AmplifyModule : public ImageFilterModule {
 public:
  AmplifyModule();
  virtual ~AmplifyModule();

 protected:
  void applyFilter(cv::Mat &image);
  MODULE_INTERNALS();
};

}  // namespace mantle

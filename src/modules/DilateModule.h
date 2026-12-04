
#pragma once

#include <string>
#include "ImageFilterModule.h"

namespace mantle {

class DilateModule : public ImageFilterModule {
 public:
  DilateModule();
  ~DilateModule();

 protected:
  void applyFilter(cv::Mat &image);

  MODULE_INTERNALS();
};

}  // namespace mantle


#pragma once

#include <string>
#include "ImageFilterModule.h"

namespace mantle {

class InvertModule : public ImageFilterModule8 {
 public:
  InvertModule();
  virtual ~InvertModule();

 protected:
  void applyFilter(cv::Mat &image);

  MODULE_INTERNALS();
};

}  // namespace mantle

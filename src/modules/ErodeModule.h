
#pragma once

#include <string>
#include "ImageFilterModule.h"

namespace mantle {

class ErodeModule : public ImageFilterModule {
 public:
  ErodeModule();
  ~ErodeModule();

 protected:
  void applyFilter(cv::Mat &image);

  MODULE_INTERNALS();
};

}  // namespace mantle


#pragma once

#include <string>
#include "ImageFilterModule.h"

namespace movid {

class ErodeModule : public ImageFilterModule {
 public:
  ErodeModule();
  ~ErodeModule();

 protected:
  void applyFilter(cv::Mat &image);

  MODULE_INTERNALS();
};

}  // namespace movid

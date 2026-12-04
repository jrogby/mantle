
#pragma once

#include "ImageFilterModule.h"

namespace movid {

class CannyModule : public ImageFilterModule {
 public:
  CannyModule();
  virtual ~CannyModule();

 protected:
  void applyFilter(cv::Mat &image);

  MODULE_INTERNALS();
};

}  // namespace movid

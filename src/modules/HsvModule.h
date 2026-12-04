
#pragma once

#include "ImageFilterModule.h"

namespace movid {

class HsvModule : public ImageFilterModule {
 public:
  HsvModule();
  virtual void allocateBuffers();
  virtual ~HsvModule();

 protected:
  void applyFilter(cv::Mat &image);
  MODULE_INTERNALS();
};

}  // namespace movid

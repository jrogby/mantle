
#pragma once

#include "ImageFilterModule.h"

namespace movid {

class EqualizeHistModule : public ImageFilterModule8 {
 public:
  EqualizeHistModule();
  virtual ~EqualizeHistModule();

 protected:
  void applyFilter(cv::Mat &image);

  MODULE_INTERNALS();
};

}  // namespace movid

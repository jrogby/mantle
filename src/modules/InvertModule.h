
#pragma once

#include <string>
#include "ImageFilterModule.h"

namespace movid {

class InvertModule : public ImageFilterModule8 {
 public:
  InvertModule();
  virtual ~InvertModule();

 protected:
  void applyFilter(cv::Mat &image);

  MODULE_INTERNALS();
};

}  // namespace movid

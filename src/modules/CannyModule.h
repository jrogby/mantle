
#pragma once

#include "ImageFilterModule.h"

namespace mantle {

class CannyModule : public ImageFilterModule {
 public:
  CannyModule();
  virtual ~CannyModule();

 protected:
  void applyFilter(cv::Mat &image);
  bool modifiesInput() const override { return false; }  // only reads the image

  MODULE_INTERNALS();
};

}  // namespace mantle

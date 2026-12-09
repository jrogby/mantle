#pragma once

#include "ImageFilterModule.h"

namespace mantle {

class InfoOverlayModule : public ImageFilterModule {
 public:
  InfoOverlayModule();
  virtual ~InfoOverlayModule();

 protected:
  void applyFilter(cv::Mat &image);
  MODULE_INTERNALS();
};

}  // namespace mantle

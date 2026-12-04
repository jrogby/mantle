
#pragma once

#include "ImageFilterModule.h"

namespace mantle {

class BackgroundSubtractModule : public ImageFilterModule8 {
 public:
  BackgroundSubtractModule();
  virtual ~BackgroundSubtractModule();

 protected:
  bool recapture{};
  bool toggle{};
  cv::Mat* bg_buffer;

  void applyFilter(cv::Mat& image);
  void allocateBuffers();
  void stop();

  MODULE_INTERNALS();
};

}  // namespace mantle

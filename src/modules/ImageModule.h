
#pragma once

#include "OpenCVCompat.h"  // OpenCV 5.x headers
#include "../Module.h"

namespace mantle {

class DataStream;

class ImageModule : public Module {
 public:
  ImageModule();
  virtual ~ImageModule();

  void start();
  void stop();
  void update();

  void reloadImage();

 private:
  cv::Mat *image;
  DataStream *stream;

  MODULE_INTERNALS();
};

}  // namespace mantle

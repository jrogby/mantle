
#pragma once

#include <string>
#include "../Module.h"

#include "OpenCVCompat.h"  // OpenCV 5.x headers

namespace mantle {

class DataStream;

class ImageDisplayModule : public Module {
 public:
  ImageDisplayModule();
  virtual ~ImageDisplayModule();

  void notifyData(DataStream *stream);
  void update();

  void stop();

 private:
  DataStream *input;
  cv::Mat *img;
  std::string window_name;
  cv::Size window_frame;
  std::string closed_name;  // window the user closed: not reopened until restart   // frame size the window was last sized for

  MODULE_INTERNALS();
};

}  // namespace mantle


#pragma once

#include "../Module.h"
#include "OpenCVCompat.h"

namespace mantle {

class DataStream;

class CameraModule : public Module {
 public:
  CameraModule();
  virtual ~CameraModule();

  virtual void start();
  virtual void stop();
  virtual void update();
  virtual void poll();

 private:
  cv::VideoCapture *camera;
  DataStream *stream;
  DataStream *monochrome;
  cv::Mat frame;  // must outlive update(): streams hold a pointer to it
  cv::Mat held;   // last frame captured, re-pushed while paused
  long held_gen = -1;

  MODULE_INTERNALS();
};

}  // namespace mantle

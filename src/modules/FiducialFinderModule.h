
#pragma once

#include "../DataGenericContainer.h"
#include "../Utils.h"
#include "ImageFilterModule.h"

namespace mantle {

#define MAX_FIDUCIALS 512

class FiducialFinderModule : public ImageFilterModule {
 public:
  FiducialFinderModule();
  virtual ~FiducialFinderModule();

 protected:
  DataGenericList fiducials;  // built during a frame
  DataGenericList published;  // what the output stream points to
  DataStream *output_data;

  void applyFilter(cv::Mat &image);
  void allocateBuffers();
  void clearFiducials();

  void *internal;

  MODULE_INTERNALS();
};

}  // namespace mantle

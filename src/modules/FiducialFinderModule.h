
#pragma once

#include "../DataGenericContainer.h"
#include "../Utils.h"
#include "ImageFilterModule.h"

namespace movid {

#define MAX_FIDUCIALS 512

class FiducialFinderModule : public ImageFilterModule {
 public:
  FiducialFinderModule();
  virtual ~FiducialFinderModule();

 protected:
  DataGenericList fiducials;
  DataStream *output_data;

  void applyFilter(cv::Mat &image);
  void allocateBuffers();
  void clearFiducials();

  void *internal;

  MODULE_INTERNALS();
};

}  // namespace movid

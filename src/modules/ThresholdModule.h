
#pragma once

#include "ImageFilterModule.h"

namespace movid {

class ThresholdModule : public ImageFilterModule {
 public:
  ThresholdModule();
  virtual ~ThresholdModule();

 protected:
  void applyFilter(cv::Mat &image);
  void stop();
  int getCvType(const std::string &filter);
  int getCvAdaptativeType(const std::string &filter);
  int getCvMode(const std::string &filter);

  MODULE_INTERNALS();
};

}  // namespace movid

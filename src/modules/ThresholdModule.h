
#pragma once

#include "ImageFilterModule.h"

namespace mantle {

class ThresholdModule : public ImageFilterModule {
 public:
  ThresholdModule();
  virtual ~ThresholdModule();

 protected:
  void applyFilter(cv::Mat &image);
  bool modifiesInput() const override { return false; }  // only reads the image
  void stop();
  int getCvType(const std::string &filter);
  int getCvAdaptativeType(const std::string &filter);
  int getCvMode(const std::string &filter);

  MODULE_INTERNALS();
};

}  // namespace mantle

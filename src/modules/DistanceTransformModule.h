
#pragma once

#include "ImageFilterModule.h"

namespace movid {

class DistanceTransformModule : public ImageFilterModule {
 public:
  DistanceTransformModule();
  virtual ~DistanceTransformModule();

 protected:
  void applyFilter(cv::Mat& image);
  void allocateBuffers();
  int toCvType(const std::string&);
  int toCvMaskSize(const std::string&);
  int width{}, height{};
  cv::Mat* converted{};
  cv::Mat* dist{};

  MODULE_INTERNALS();
};

}  // namespace movid

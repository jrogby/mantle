
#pragma once

#include "../DataGenericContainer.h"
#include "ImageFilterModule.h"

namespace mantle {

class FingerTipFinderModule : public ImageFilterModule {
 public:
  FingerTipFinderModule();
  virtual ~FingerTipFinderModule();

 protected:
  DataGenericList fingertips;

  DataStream *output_data;
  void applyFilter(cv::Mat &image);
  void clearFingertips();

  bool searchFingerTips(cv::Mat &src, const std::vector<std::vector<cv::Point>> &contours);
  bool searchPalmCenter(cv::Mat &src, const std::vector<std::vector<cv::Point>> &contours);

  MODULE_INTERNALS();
};

}  // namespace mantle

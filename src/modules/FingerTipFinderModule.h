
#pragma once

#include "../DataGenericContainer.h"
#include "ImageFilterModule.h"

namespace mantle {

class FingerTipFinderModule : public ImageFilterModule {
 public:
  FingerTipFinderModule();
  virtual ~FingerTipFinderModule();

 protected:
  DataGenericList fingertips;  // built during a frame
  DataGenericList published;   // what the output stream points to, swapped under its lock

  DataStream *output_data;
  void applyFilter(cv::Mat &image);
  void clearFingertips();

  bool searchFingerTips(cv::Mat &src, const std::vector<std::vector<cv::Point>> &contours);
  bool searchPalmCenter(cv::Mat &src, const std::vector<std::vector<cv::Point>> &contours);

  MODULE_INTERNALS();
};

}  // namespace mantle

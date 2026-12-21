
#pragma once

#include <assert.h>
#include <math.h>
#include <fstream>
#include <iostream>
#include "OpenCVCompat.h"  // OpenCV 5.x headers
#include "../DataGenericContainer.h"
#include "../Log.h"
#include "../Utils.h"
#include "ImageFilterModule.h"
// Need to get MAX_FIDUCIALS from here:
#include "FiducialFinderModule.h"

namespace mantle {

typedef std::pair<int, bool> match;

class HuObjectFinderModule : public ImageFilterModule {
 public:
  HuObjectFinderModule();
  virtual ~HuObjectFinderModule();

  std::vector<std::vector<cv::Point>> stored_contours;
  bool contours_restored;

 protected:
  cv::Mat *mask;
  DataStream *output_mask;
  void applyFilter(cv::Mat &image);
  void clearRecognizedObjects();
  void serializeContour(const std::vector<cv::Point> &cont);
  float boundingBoxCheck(const std::vector<cv::Point> &cont1, const std::vector<cv::Point> &cont2, cv::RotatedRect &mar);
  match findMatchingShape(const std::vector<cv::Point> &cont, cv::RotatedRect &mar);
  DataGenericList recognized_objects;  // built during a frame
  DataGenericList published;           // what the output stream points to
  DataStream *output_data;

  MODULE_INTERNALS();
};

}  // namespace mantle

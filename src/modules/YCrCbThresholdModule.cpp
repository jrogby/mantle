
#include <assert.h>
#include "YCrCbThresholdModule.h"
#include "../Log.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers

namespace mantle {

MODULE_DECLARE(YCrCbThreshold, "native",
               "Color filter: converts a 3-channel BGR image to YCrCb and outputs a 1-channel binary image where pixels inside all Y/Cr/Cb "
               "ranges are white. The defaults roughly match skin color, e.g. for FingerTipFinder.");

YCrCbThresholdModule::YCrCbThresholdModule() : ImageFilterModule() {
  MODULE_INIT();

  // declare properties her, e.g:
  this->properties["Y_min"] = new Property(0, "Minimum luma Y (0-255)");
  this->properties["Y_min"]->setMin(0);
  this->properties["Y_min"]->setMax(255);
  this->properties["Y_max"] = new Property(255, "Maximum luma Y (0-255)");
  this->properties["Y_max"]->setMin(0);
  this->properties["Y_max"]->setMax(255);
  this->properties["Cr_min"] = new Property(145, "Minimum red-difference Cr (0-255)");
  this->properties["Cr_min"]->setMin(0);
  this->properties["Cr_min"]->setMax(255);
  this->properties["Cr_max"] = new Property(175, "Maximum red-difference Cr (0-255)");
  this->properties["Cr_max"]->setMin(0);
  this->properties["Cr_max"]->setMax(255);
  this->properties["Cb_min"] = new Property(100, "Minimum blue-difference Cb (0-255)");
  this->properties["Cb_min"]->setMin(0);
  this->properties["Cb_min"]->setMax(255);
  this->properties["Cb_max"] = new Property(130, "Maximum blue-difference Cb (0-255)");
  this->properties["Cb_max"]->setMin(0);
  this->properties["Cb_max"]->setMax(255);

  this->setOutputType(0, "cv::Mat");
}

YCrCbThresholdModule::~YCrCbThresholdModule() {}

void YCrCbThresholdModule::allocateBuffers() {
  cv::Mat* src = static_cast<cv::Mat*>(this->input->getData());
  if(src == nullptr) return;
  this->output_buffer = new cv::Mat(src->size(), CV_MAKETYPE(src->depth(), 1));  //only one channel
}

void YCrCbThresholdModule::applyFilter(cv::Mat& image) {
  cv::Mat ycrcb;
  int ymin = this->property("Y_min").asInteger(), ymax = this->property("Y_max").asInteger(), crmin = this->property("Cr_min").asInteger(),
      crmax = this->property("Cr_max").asInteger(), cbmin = this->property("Cb_min").asInteger(),
      cbmax = this->property("Cb_max").asInteger();

  cv::cvtColor(image, ycrcb, cv::COLOR_BGR2YCrCb);
  cv::inRange(ycrcb, cv::Scalar(ymin, crmin, cbmin), cv::Scalar(ymax, crmax, cbmax), *this->output_buffer);
}

}  // namespace mantle


#include <assert.h>
#include "HsvModule.h"
#include "../Log.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers

namespace mantle {

MODULE_DECLARE(Hsv, "native",
               "Color filter: converts a 3-channel BGR image to HSV and outputs a 1-channel binary image where pixels inside the H/S/V "
               "ranges are white. Useful for tracking colored objects.");

HsvModule::HsvModule() : ImageFilterModule() {
  MODULE_INIT();

  // declare properties her, e.g:
  this->properties["hmin"] = new Property(0, "Minimum hue (0-180)");
  this->properties["hmin"]->setMin(0);
  this->properties["hmin"]->setMax(180);
  this->properties["hmax"] = new Property(20, "Maximum hue (0-180)");
  this->properties["hmax"]->setMin(0);
  this->properties["hmax"]->setMax(180);
  this->properties["smin"] = new Property(0, "Minimum saturation (0-255)");
  this->properties["smin"]->setMin(0);
  this->properties["smin"]->setMax(255);
  this->properties["smax"] = new Property(20, "Maximum saturation (0-255)");
  this->properties["smax"]->setMin(0);
  this->properties["smax"]->setMax(255);
  this->properties["vmin"] = new Property(0, "Minimum value/brightness (0-255)");
  this->properties["vmin"]->setMin(0);
  this->properties["vmin"]->setMax(255);
  this->properties["vmax"] = new Property(255, "Maximum value/brightness (0-255)");
  this->properties["vmax"]->setMin(0);
  this->properties["vmax"]->setMax(255);

  this->setOutputType(0, "cv::Mat");
}

HsvModule::~HsvModule() {}

void HsvModule::allocateBuffers() {
  cv::Mat* src = static_cast<cv::Mat*>(this->input->getData());
  if(src == nullptr) return;
  this->output_buffer = new cv::Mat(src->size(), CV_MAKETYPE(src->depth(), 1));  //only one channel
  LOG(MANTLE_DEBUG, "allocated output buffer for Hsv module.");
}

void HsvModule::applyFilter(cv::Mat& image) {
  cv::Mat hsv;
  int hmin = this->property("hmin").asInteger(), hmax = this->property("hmax").asInteger(), smin = this->property("smin").asInteger(),
      smax = this->property("smax").asInteger(), vmin = this->property("vmin").asInteger(), vmax = this->property("vmax").asInteger();

  cv::cvtColor(image, hsv, cv::COLOR_BGR2HSV);
  cv::inRange(hsv, cv::Scalar(hmin, smin, vmin), cv::Scalar(hmax, smax, vmax), *this->output_buffer);
}

}  // namespace mantle

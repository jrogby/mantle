#include "ColorRangeModule.h"
#include "../Log.h"
#include "../Property.h"

namespace mantle {

MODULE_DECLARE(ColorRange, "native",
               "Color filter: outputs a 1-channel binary image where pixels whose color lies within all ranges are white. Use hsv to track "
               "colored objects; the ycrcb defaults roughly match skin, e.g. for FingerTipFinder. Expects a 3-channel BGR image.");
MODULE_CLASSIFY(ColorRange, "filter", "cpu", "filter");

ColorRangeModule::ColorRangeModule() {
  MODULE_INIT();
  this->properties["space"] = new Property("hsv", "Color space of the limits");
  this->properties["space"]->setChoices("hsv;ycrcb");
  this->addFilterParameter("space");
  this->addLimit("hmin", 0, 180, "Minimum hue (0-180); above hmax: the range goes through red (180 = 0)");
  this->addLimit("hmax", 20, 180, "Maximum hue (0-180)");
  this->addLimit("smin", 0, 255, "Minimum saturation (0-255)");
  this->addLimit("smax", 20, 255, "Maximum saturation (0-255)");
  this->addLimit("vmin", 0, 255, "Minimum value/brightness (0-255)");
  this->addLimit("vmax", 255, 255, "Maximum value/brightness (0-255)");
  this->addLimit("Y_min", 0, 255, "Minimum luma Y (0-255)");
  this->addLimit("Y_max", 255, 255, "Maximum luma Y (0-255)");
  this->addLimit("Cr_min", 145, 255, "Minimum red-difference Cr (0-255)");
  this->addLimit("Cr_max", 175, 255, "Maximum red-difference Cr (0-255)");
  this->addLimit("Cb_min", 100, 255, "Minimum blue-difference Cb (0-255)");
  this->addLimit("Cb_max", 130, 255, "Maximum blue-difference Cb (0-255)");
  this->setPropertyShowIf("space=hsv", {"hmin", "hmax", "smin", "smax", "vmin", "vmax"});
  this->setPropertyShowIf("space=ycrcb", {"Y_min", "Y_max", "Cr_min", "Cr_max", "Cb_min", "Cb_max"});
}

void ColorRangeModule::addLimit(const std::string &name, int value, int max, const std::string &help) {
  this->properties[name] = new Property(value, help);
  this->properties[name]->setMin(0);
  this->properties[name]->setMax(max);
  this->addFilterParameter(name);
}

void ColorRangeModule::applyFilter(cv::Mat &image) {
  if(image.channels() != 3) {
    this->setError("ColorRange needs a 3-channel color image");
    *this->output_buffer = cv::Mat::zeros(image.size(), CV_8UC1);
    return;
  }
  auto limit = [this](const char *name) { return (double)this->property(name).asInteger(); };
  cv::Mat converted;
  if(this->property("space").asString() == "ycrcb") {
    cv::cvtColor(image, converted, cv::COLOR_BGR2YCrCb);
    cv::inRange(converted, cv::Scalar(limit("Y_min"), limit("Cr_min"), limit("Cb_min")),
                cv::Scalar(limit("Y_max"), limit("Cr_max"), limit("Cb_max")), *this->output_buffer);
    return;
  }
  double hmin = limit("hmin"), hmax = limit("hmax"), smin = limit("smin"), smax = limit("smax"), vmin = limit("vmin"), vmax = limit("vmax");
  cv::cvtColor(image, converted, cv::COLOR_BGR2HSV);
  if(hmin <= hmax) {
    cv::inRange(converted, cv::Scalar(hmin, smin, vmin), cv::Scalar(hmax, smax, vmax), *this->output_buffer);
    return;
  }
  cv::Mat low, high;
  cv::inRange(converted, cv::Scalar(0, smin, vmin), cv::Scalar(hmax, smax, vmax), low);
  cv::inRange(converted, cv::Scalar(hmin, smin, vmin), cv::Scalar(180, smax, vmax), high);
  cv::bitwise_or(low, high, *this->output_buffer);
}

}  // namespace mantle

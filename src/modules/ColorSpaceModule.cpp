#include "ColorSpaceModule.h"
#include "../Log.h"
#include "../Property.h"

namespace mantle {

MODULE_DECLARE(
    ColorSpace, "native",
    "Converts an image between color spaces: BGR (what Camera, Video and Image give), gray, HSV, YCrCb and Lab. The default makes "
    "a 1-channel grayscale image, which Threshold, Canny and others need. 1-channel input is always taken as gray.");
MODULE_CLASSIFY(ColorSpace, "filter", "cpu", "filter");

ColorSpaceModule::ColorSpaceModule() {
  MODULE_INIT();
  this->properties["from"] = new Property("bgr", "Color space of the input (ignored for 1-channel images, which are gray)");
  this->properties["from"]->setChoices("bgr;hsv;ycrcb;lab");
  this->properties["to"] = new Property("gray", "Color space of the output; gray has 1 channel, the others 3");
  this->properties["to"]->setChoices("gray;bgr;hsv;ycrcb;lab");
  this->addFilterParameter("from");
  this->addFilterParameter("to");
}

void ColorSpaceModule::applyFilter(cv::Mat &image) {
  std::string from = image.channels() == 1 ? "gray" : this->property("from").asString(), to = this->property("to").asString();
  if(from == to) {
    *this->output_buffer = image;
    return;
  }
  // by way of BGR
  cv::Mat bgr = image;
  if(from == "gray")
    cv::cvtColor(image, bgr, cv::COLOR_GRAY2BGR);
  else if(from == "hsv")
    cv::cvtColor(image, bgr, cv::COLOR_HSV2BGR);
  else if(from == "ycrcb")
    cv::cvtColor(image, bgr, cv::COLOR_YCrCb2BGR);
  else if(from == "lab")
    cv::cvtColor(image, bgr, cv::COLOR_Lab2BGR);
  if(to == "gray")
    cv::cvtColor(bgr, *this->output_buffer, cv::COLOR_BGR2GRAY);
  else if(to == "hsv")
    cv::cvtColor(bgr, *this->output_buffer, cv::COLOR_BGR2HSV);
  else if(to == "ycrcb")
    cv::cvtColor(bgr, *this->output_buffer, cv::COLOR_BGR2YCrCb);
  else if(to == "lab")
    cv::cvtColor(bgr, *this->output_buffer, cv::COLOR_BGR2Lab);
  else
    *this->output_buffer = bgr;
}

}  // namespace mantle

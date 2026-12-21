#include "BlurModule.h"
#include "../Log.h"
#include "../Property.h"

namespace mantle {

MODULE_DECLARE(
    Blur, "native",
    "Blurs a gray or color image to reduce noise (median, gaussian, box). highpass does the opposite: it subtracts a blurred copy "
    "to keep only fine detail, e.g. small bright spots such as fingertips in FTIR setups.");
MODULE_CLASSIFY(Blur, "filter", "cpu", "filter");

BlurModule::BlurModule() {
  MODULE_INIT();
  this->properties["filter"] = new Property("median", "median, gaussian or blur (box); highpass = image minus its gaussian blur");
  this->properties["filter"]->setChoices("median;gaussian;blur;highpass");
  this->properties["size"] = new Property(1, "Blur radius; the kernel is 2*size+1 pixels wide");
  this->properties["size"]->setMin(0);
  this->properties["blur"] = new Property(2, "highpass: blur radius applied to the result to reduce noise");
  this->properties["blur"]->setMin(0);
  this->setPropertyShowIf("filter=highpass", {"blur"});
  this->addFilterParameter("filter");
  this->addFilterParameter("size");
  this->addFilterParameter("blur");
}

void BlurModule::applyFilter(cv::Mat &image) {
  cv::Mat &out = *this->output_buffer;
  int size = this->property("size").asInteger() * 2 + 1;
  std::string filter = this->property("filter").asString();
  if(filter == "median") {
    cv::medianBlur(image, out, size);
  } else if(filter == "gaussian") {
    cv::GaussianBlur(image, out, cv::Size(size, size), 0);
  } else if(filter == "highpass") {
    int after = this->property("blur").asInteger() * 2 + 1;
    cv::GaussianBlur(image, out, cv::Size(size, size), 0);
    cv::subtract(image, out, out);
    cv::GaussianBlur(out, out, cv::Size(after, after), 0);
  } else if(size <= 15) {
    // same result as cv::blur, which is not vectorized for colour images in
    // this OpenCV: 4K BGR 3x3 in 1.5 ms instead of 11 (break-even near 17 px)
    cv::Mat k = cv::Mat::ones(1, size, CV_32F) / (float)size;
    cv::sepFilter2D(image, out, -1, k, k);
  } else {
    cv::blur(image, out, cv::Size(size, size));
  }
}

}  // namespace mantle

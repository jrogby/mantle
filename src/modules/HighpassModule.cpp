
#include "HighpassModule.h"
#include "../Log.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers

namespace mantle {

MODULE_DECLARE(Highpass, "native",
               "High-pass filter: subtracts a blurred copy of the image to keep only fine detail, then blurs the result slightly to reduce "
               "noise. Typically used on grayscale input to isolate small bright spots such as fingertips in FTIR setups.");

HighpassModule::HighpassModule() : ImageFilterModule() {
  MODULE_INIT();

  // declare properties
  this->properties["size"] = new Property(2, "Blur radius used for the background estimate (kernel = 2*size+1)");
  this->properties["blur"] = new Property(2, "Blur radius applied to the result to reduce noise (kernel = 2*size+1)");
}

HighpassModule::~HighpassModule() {}

void HighpassModule::applyFilter(cv::Mat &image) {
  int b1 = this->property("size").asInteger() * 2 + 1;  //make sure its odd
  int b2 = this->property("blur").asInteger() * 2 + 1;  //make sure its odd
  cv::GaussianBlur(image, *this->output_buffer, cv::Size(b1, b1), 0);
  cv::subtract(image, *this->output_buffer, *this->output_buffer);
  cv::GaussianBlur(*this->output_buffer, *this->output_buffer, cv::Size(b2, b2), 0);
}

}  // namespace mantle

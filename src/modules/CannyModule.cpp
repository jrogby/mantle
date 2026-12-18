
#include <assert.h>
#include "CannyModule.h"
#include "../Log.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers

namespace mantle {

MODULE_DECLARE(Canny, "native",
               "Detects edges with the Canny edge detector and outputs a binary edge image (white edges on black). Expects a 1-channel "
               "8-bit grayscale image; add ColorSpace first for color input.");
MODULE_CLASSIFY(Canny, "filter", "cpu", "filter");

CannyModule::CannyModule() : ImageFilterModule() {
  MODULE_INIT();

  // declare properties
  this->properties["lower_threshold"] = new Property(100, "Lower hysteresis threshold for edge linking (0-500)");
  this->properties["lower_threshold"]->setMin(0);
  this->properties["lower_threshold"]->setMax(500);
  this->properties["upper_threshold"] = new Property(200, "Upper hysteresis threshold for strong edges (0-500)");
  this->properties["upper_threshold"]->setMin(0);
  this->properties["upper_threshold"]->setMax(500);

  // Register filter parameters for auto-reprocessing
  this->addFilterParameter("lower_threshold");
  this->addFilterParameter("upper_threshold");

  this->setInputType(0, "cv::Mat");
  this->setOutputType(0, "cv::Mat");
}

CannyModule::~CannyModule() {}

void CannyModule::applyFilter(cv::Mat &image) {
  cv::Canny(image, *this->output_buffer, this->property("lower_threshold").asInteger(), this->property("upper_threshold").asInteger(), 3);
}

}  // namespace mantle

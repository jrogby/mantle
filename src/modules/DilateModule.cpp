
#include "DilateModule.h"
#include "../Log.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers

namespace mantle {

MODULE_DECLARE(Dilate, "native",
               "Morphological dilation: grows bright regions and fills small dark holes. Works on any image, typically a binary image "
               "after Threshold to merge fragmented blobs.");

DilateModule::DilateModule() {
  MODULE_INIT();
  this->properties["iterations"] = new Property(1, "Number of times the 3x3 dilation is applied");
  this->addFilterParameter("iterations");

  this->setInputType(0, "cv::Mat");
  this->setOutputType(0, "cv::Mat");
}

DilateModule::~DilateModule() {}

void DilateModule::applyFilter(cv::Mat &image) {
  int iter = this->property("iterations").asInteger();
  cv::dilate(image, *this->output_buffer, cv::Mat(), cv::Point(-1, -1), iter);
}

}  // namespace mantle

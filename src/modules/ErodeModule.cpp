
#include "ErodeModule.h"
#include "../Log.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers

namespace mantle {

MODULE_DECLARE(Erode, "native",
               "Morphological erosion: shrinks bright regions and removes small white specks. Works on any image, typically a binary image "
               "after Threshold to remove noise.");

ErodeModule::ErodeModule() {
  MODULE_INIT();
  this->properties["iterations"] = new Property(1, "Number of times the 3x3 erosion is applied");
  this->addFilterParameter("iterations");

  this->setInputType(0, "cv::Mat");
  this->setOutputType(0, "cv::Mat");
}

ErodeModule::~ErodeModule() {}

void ErodeModule::applyFilter(cv::Mat &image) {
  int iter = this->property("iterations").asInteger();
  cv::erode(image, *this->output_buffer, cv::Mat(), cv::Point(-1, -1), iter);
}

}  // namespace mantle

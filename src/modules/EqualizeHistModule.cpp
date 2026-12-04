
#include <assert.h>
#include "EqualizeHistModule.h"
#include "../Log.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers

namespace mantle {

MODULE_DECLARE(EqualizeHist, "native",
               "Equalizes the image histogram to spread brightness over the full 0-255 range, improving contrast. Expects a 1-channel "
               "8-bit grayscale image; output is on the image8 port.");

EqualizeHistModule::EqualizeHistModule() : ImageFilterModule8() {
  MODULE_INIT();

  // declare properties
}

EqualizeHistModule::~EqualizeHistModule() {}

void EqualizeHistModule::applyFilter(cv::Mat &image) { cv::equalizeHist(image, *this->output_buffer); }

}  // namespace mantle

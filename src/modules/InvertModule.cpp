
#include "InvertModule.h"
#include "../Log.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers

namespace mantle {

MODULE_DECLARE(Invert, "native",
               "Inverts the image (each pixel becomes 255 - value), turning dark into bright and vice versa. Works on any 8-bit image; "
               "useful to make dark objects white before BlobFinder.");

InvertModule::InvertModule() { MODULE_INIT(); }

InvertModule::~InvertModule() {}

void InvertModule::applyFilter(cv::Mat &image) { cv::bitwise_not(image, *this->output_buffer); }

}  // namespace mantle

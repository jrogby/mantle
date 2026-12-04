
#include <assert.h>
#include "GrayScaleModule.h"
#include "../Log.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers

namespace mantle {

MODULE_DECLARE(GrayScale, "native",
               "Converts a 3-channel BGR color image to a 1-channel 8-bit grayscale image. Place it after Camera or Image before filters "
               "that need grayscale input.");

GrayScaleModule::GrayScaleModule() : ImageFilterModule() {
  MODULE_INIT();
  this->setOutputType(0, "cv::Mat");
}

GrayScaleModule::~GrayScaleModule() {}

void GrayScaleModule::allocateBuffers() {
  cv::Mat* src = static_cast<cv::Mat*>(this->input->getData());
  if(src == nullptr || src->empty()) return;
  this->output_buffer = new cv::Mat(src->size(), CV_8UC1);  // Single channel grayscale
  LOG(MANTLE_DEBUG, "allocated output buffer for GrayScale module.");
}

void GrayScaleModule::applyFilter(cv::Mat& image) {
  if(!image.empty() && this->output_buffer != nullptr) { cv::cvtColor(image, *this->output_buffer, cv::COLOR_BGR2GRAY); }
}

}  // namespace mantle

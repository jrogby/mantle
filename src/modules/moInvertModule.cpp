
#include "moInvertModule.h"
#include "../moLog.h"
#include "moOpenCVCompat.h" // OpenCV 4.x compatibility

MODULE_DECLARE(Invert, "native", "Calculate the invert of an image");

moInvertModule::moInvertModule() {
	MODULE_INIT();
}

moInvertModule::~moInvertModule() {
}

void moInvertModule::applyFilter(cv::Mat &image) {
	cv::bitwise_not(image, *this->output_buffer);
}



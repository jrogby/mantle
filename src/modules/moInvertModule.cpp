
#include "moInvertModule.h"
#include "../moLog.h"
#include "moOpenCVCompat.h" // OpenCV 5.x headers

MODULE_DECLARE(Invert, "native", "Inverts the image (each pixel becomes 255 - value), turning dark into bright and vice versa. Works on any 8-bit image; useful to make dark objects white before BlobFinder.");

moInvertModule::moInvertModule() {
	MODULE_INIT();
}

moInvertModule::~moInvertModule() {
}

void moInvertModule::applyFilter(cv::Mat &image) {
	cv::bitwise_not(image, *this->output_buffer);
}



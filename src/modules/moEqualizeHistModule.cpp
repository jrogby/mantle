
#include <assert.h>
#include "moEqualizeHistModule.h"
#include "../moLog.h"
#include "moOpenCVCompat.h" // OpenCV 4.x compatibility

MODULE_DECLARE(EqualizeHist, "native", "EqualizeHist an image with one of several filters");

moEqualizeHistModule::moEqualizeHistModule() : moImageFilterModule8() {

	MODULE_INIT();

	// declare properties
}

moEqualizeHistModule::~moEqualizeHistModule() {
}

void moEqualizeHistModule::applyFilter(cv::Mat &image) {
	cv::equalizeHist(image, *this->output_buffer);
}



#include <assert.h>
#include "moEqualizeHistModule.h"
#include "../moLog.h"
#include "moOpenCVCompat.h" // OpenCV 5.x headers

MODULE_DECLARE(EqualizeHist, "native", "Equalizes the image histogram to spread brightness over the full 0-255 range, improving contrast. Expects a 1-channel 8-bit grayscale image; output is on the image8 port.");

moEqualizeHistModule::moEqualizeHistModule() : moImageFilterModule8() {

	MODULE_INIT();

	// declare properties
}

moEqualizeHistModule::~moEqualizeHistModule() {
}

void moEqualizeHistModule::applyFilter(cv::Mat &image) {
	cv::equalizeHist(image, *this->output_buffer);
}



#include "moAmplifyModule.h"
#include "../moLog.h"
#include "moOpenCVCompat.h" // OpenCV 5.x headers

MODULE_DECLARE(Amplify, "native", "Multiplies every pixel value by 'amplification' (p = p * amp, clipped to the valid range). Works on images of any channel count; use it to brighten or darken an image before thresholding.");

moAmplifyModule::moAmplifyModule() : moImageFilterModule(){
	MODULE_INIT();
	this->properties["amplification"] = new moProperty(0.2, "Gain factor applied to every pixel (1.0 = unchanged)");
}

moAmplifyModule::~moAmplifyModule() {
}

void moAmplifyModule::applyFilter(cv::Mat &image) {
	// Amplify the image by multiplying with a scalar
	double amp = this->property("amplification").asDouble();
	image.convertTo(*this->output_buffer, -1, amp, 0);
}


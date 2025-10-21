
#include "moAmplifyModule.h"
#include "../moLog.h"
#include "moOpenCVCompat.h" // OpenCV 4.x compatibility

MODULE_DECLARE(Amplify, "native", "Amplifies input image (for every pixel: p = p^amp, so larger values get larger quicker");

moAmplifyModule::moAmplifyModule() : moImageFilterModule(){
	MODULE_INIT();
	this->properties["amplification"] = new moProperty(0.2);
}

moAmplifyModule::~moAmplifyModule() {
}

void moAmplifyModule::applyFilter(cv::Mat &image) {
	// Amplify the image by multiplying with a scalar
	double amp = this->property("amplification").asDouble();
	image.convertTo(*this->output_buffer, -1, amp, 0);
}


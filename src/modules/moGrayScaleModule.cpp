
#include <assert.h>
#include "moGrayScaleModule.h"
#include "../moLog.h"
#include "moOpenCVCompat.h" // OpenCV 4.x compatibility

MODULE_DECLARE(GrayScale, "native", "Converts input image to a one channel grayscale image");

moGrayScaleModule::moGrayScaleModule() : moImageFilterModule(){
	MODULE_INIT();
	this->setOutputType(0, "cv::Mat");
}

moGrayScaleModule::~moGrayScaleModule() {
}

void moGrayScaleModule::allocateBuffers() {
	cv::Mat* src = static_cast<cv::Mat*>(this->input->getData());
	if ( src == NULL || src->empty() )
		return;
	this->output_buffer = new cv::Mat(src->size(), CV_8UC1);  // Single channel grayscale
	LOG(MO_DEBUG, "allocated output buffer for GrayScale module.");
}

void moGrayScaleModule::applyFilter(cv::Mat &image) {
	if ( !image.empty() && this->output_buffer != NULL ) {
		cv::cvtColor(image, *this->output_buffer, cv::COLOR_BGR2GRAY);
	}
}


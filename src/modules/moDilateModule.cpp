
#include "moDilateModule.h"
#include "../moLog.h"
#include "moOpenCVCompat.h" // OpenCV 5.x headers

MODULE_DECLARE(Dilate, "native", "Morphological dilation: grows bright regions and fills small dark holes. Works on any image, typically a binary image after Threshold to merge fragmented blobs.");

moDilateModule::moDilateModule() {
	MODULE_INIT();
	this->properties["iterations"] = new moProperty(1, "Number of times the 3x3 dilation is applied");
	this->addFilterParameter("iterations");

	this->setInputType(0, "cv::Mat");
	this->setOutputType(0, "cv::Mat");
}

moDilateModule::~moDilateModule() {
}

void moDilateModule::applyFilter(cv::Mat &image) {
	int iter = this->property("iterations").asInteger();
	cv::dilate(image, *this->output_buffer, cv::Mat(), cv::Point(-1, -1), iter);
}



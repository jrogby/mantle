
#include "moDilateModule.h"
#include "../moLog.h"
#include "moOpenCVCompat.h" // OpenCV 4.x compatibility

MODULE_DECLARE(Dilate, "native", "Dilates the image (make bright regions bigger)");

moDilateModule::moDilateModule() {
	MODULE_INIT();
	this->properties["iterations"] = new moProperty(1);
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



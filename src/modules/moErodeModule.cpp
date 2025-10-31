
#include "moErodeModule.h"
#include "../moLog.h"
#include "moOpenCVCompat.h" // OpenCV 4.x compatibility

MODULE_DECLARE(Erode, "native", "Erodes the image (make bright regions smaller)");

moErodeModule::moErodeModule() {
	MODULE_INIT();
	this->properties["iterations"] = new moProperty(1);
	this->addFilterParameter("iterations");

	this->setInputType(0, "cv::Mat");
	this->setOutputType(0, "cv::Mat");
}

moErodeModule::~moErodeModule() {
}

void moErodeModule::applyFilter(cv::Mat &image) {
	int iter = this->property("iterations").asInteger();
	cv::erode(image, *this->output_buffer, cv::Mat(), cv::Point(-1, -1), iter);
}


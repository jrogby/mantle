
#include "moErodeModule.h"
#include "../moLog.h"
#include "moOpenCVCompat.h" // OpenCV 5.x headers

MODULE_DECLARE(Erode, "native", "Morphological erosion: shrinks bright regions and removes small white specks. Works on any image, typically a binary image after Threshold to remove noise.");

moErodeModule::moErodeModule() {
	MODULE_INIT();
	this->properties["iterations"] = new moProperty(1, "Number of times the 3x3 erosion is applied");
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


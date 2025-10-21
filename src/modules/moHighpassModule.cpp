
#include "moHighpassModule.h"
#include "../moLog.h"
#include "moOpenCVCompat.h" // OpenCV 4.x compatibility

MODULE_DECLARE(Highpass, "native", "Highpass filter");

moHighpassModule::moHighpassModule() : moImageFilterModule(){

	MODULE_INIT();

	// declare properties
	this->properties["size"] = new moProperty(2);
	this->properties["blur"] = new moProperty(2);

}

moHighpassModule::~moHighpassModule() {
}

void moHighpassModule::applyFilter(cv::Mat &image) {
	int b1 = this->property("size").asInteger()*2+1; //make sure its odd
	int b2 = this->property("blur").asInteger()*2+1; //make sure its odd
	cv::GaussianBlur(image, *this->output_buffer, cv::Size(b1, b1), 0);
	cv::subtract(image, *this->output_buffer, *this->output_buffer);
	cv::GaussianBlur(*this->output_buffer, *this->output_buffer, cv::Size(b2, b2), 0);
}



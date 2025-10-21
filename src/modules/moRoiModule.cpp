
#include "moRoiModule.h"
#include "../moLog.h"
#include "moOpenCVCompat.h" // OpenCV 4.x compatibility

MODULE_DECLARE(Roi, "native", "Roi filter");

moRoiModule::moRoiModule() : moImageFilterModule(){

	MODULE_INIT();

	// declare properties
	this->properties["left"] = new moProperty(20);
	this->properties["top"] = new moProperty(10);
	this->properties["width"] = new moProperty(200);
	this->properties["height"] = new moProperty(100);

}

moRoiModule::~moRoiModule() {
}

void moRoiModule::applyFilter(cv::Mat &image) {
	int left	= this->property("left").asInteger(),
		top		= this->property("top").asInteger(),
		width	= this->property("width").asInteger(),
		height	= this->property("height").asInteger();

	if ( left < 0 )
		left = 0;
	if ( left > image.cols )
		left = image.cols;
	if ( top < 0 )
		top = 0;
	if ( top > image.rows )
		top = image.rows;
	if ( width < 0 )
		width = 0;
	if ( (left + width) > image.cols )
		width = image.cols - left;
	if ( height < 0 )
		height = 0;
	if ( (top + height) > image.rows )
		height = image.rows - top;

	// Extract ROI from source image
	cv::Rect roi(left, top, width, height);
	cv::Mat roi_mat = image(roi);

	// Copy to output buffer (assuming it's already allocated with correct size)
	roi_mat.copyTo(*this->output_buffer);
}



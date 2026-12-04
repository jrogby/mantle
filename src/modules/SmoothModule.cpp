
#include <assert.h>
#include "SmoothModule.h"
#include "../Log.h"
#include "OpenCVCompat.h" // OpenCV 5.x headers

namespace movid {

MODULE_DECLARE(Smooth, "native", "Smooths the image to reduce noise using a median, gaussian or box blur filter. Works on grayscale or color images; grayscale output is on the image8 port.");

SmoothModule::SmoothModule() : ImageFilterModule8() {

	MODULE_INIT();

	// declare properties
	this->properties["size"] = new Property(1, "Filter radius; kernel size is 2*size+1");
	this->properties["size"]->setMin(1);
	this->properties["size"]->setMax(6);
	this->properties["filter"] = new Property("median", "Filter type: median, gaussian, blur or blur_no_scale");
	this->properties["filter"]->setChoices("median;gaussian;blur;blur_no_scale");

	// Register filter parameters for auto-reprocessing
	this->addFilterParameter("size");
	this->addFilterParameter("filter");
}

SmoothModule::~SmoothModule() {
}

// Obsolete with OpenCV 5.x C++ API - filter type now handled in applyFilter()
/*
int SmoothModule::toCvType(const std::string &filter) {
	if ( filter == "median" )
		return CV_MEDIAN;
	if ( filter == "gaussian" )
		return CV_GAUSSIAN;
	if ( filter == "blur" )
		return CV_BLUR;
	if ( filter == "blur_no_scale" )
		return CV_BLUR_NO_SCALE;

	LOGM(MO_ERROR, "Unsupported filter type: " << filter);
	this->setError("Unsupported filter type");
	return 0;
}
*/

void SmoothModule::applyFilter(cv::Mat &image) {
	int size = this->property("size").asInteger()*2+1; //make sure its odd
	std::string filter = this->property("filter").asString();

	if (filter == "median") {
		cv::medianBlur(image, *this->output_buffer, size);
	} else if (filter == "gaussian") {
		cv::GaussianBlur(image, *this->output_buffer, cv::Size(size, size), 0);
	} else if (filter == "blur" || filter == "blur_no_scale") {
		cv::blur(image, *this->output_buffer, cv::Size(size, size));
	} else {
		LOGM(MO_ERROR, "Unsupported filter type: " << filter);
		this->setError("Unsupported filter type");
	}
}

}  // namespace movid

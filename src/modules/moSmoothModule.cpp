/***********************************************************************
 ** Copyright (C) 2010 Movid Authors.  All rights reserved.
 **
 ** This file is part of the Movid Software.
 **
 ** This file may be distributed under the terms of the Q Public License
 ** as defined by Trolltech AS of Norway and appearing in the file
 ** LICENSE included in the packaging of this file.
 **
 ** This file is provided AS IS with NO WARRANTY OF ANY KIND, INCLUDING THE
 ** WARRANTY OF DESIGN, MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE.
 **
 ** Contact info@movid.org if any conditions of this licensing are
 ** not clear to you.
 **
 **********************************************************************/


#include <assert.h>
#include "moSmoothModule.h"
#include "../moLog.h"
#include "moOpenCVCompat.h" // OpenCV 4.x compatibility

MODULE_DECLARE(Smooth, "native", "Smooth an image with one of several filters");

moSmoothModule::moSmoothModule() : moImageFilterModule8() {

	MODULE_INIT();

	// declare properties
	this->properties["size"] = new moProperty(1);
	this->properties["size"]->setMin(1);
	this->properties["size"]->setMax(6);
	this->properties["filter"] = new moProperty("median");
	this->properties["filter"]->setChoices("median;gaussian;blur;blur_no_scale");
}

moSmoothModule::~moSmoothModule() {
}

// Obsolete with OpenCV 4.x - filter type now handled in applyFilter()
/*
int moSmoothModule::toCvType(const std::string &filter) {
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

void moSmoothModule::applyFilter(cv::Mat &image) {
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


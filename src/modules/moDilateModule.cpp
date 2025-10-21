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


#include "moDilateModule.h"
#include "../moLog.h"
#include "moOpenCVCompat.h" // OpenCV 4.x compatibility

MODULE_DECLARE(Dilate, "native", "Dilates the image (make bright regions bigger)");

moDilateModule::moDilateModule() {
	MODULE_INIT();
	this->properties["iterations"] = new moProperty(1);

	this->setInputType(0, "cv::Mat");
	this->setOutputType(0, "cv::Mat");
}

moDilateModule::~moDilateModule() {
}

void moDilateModule::applyFilter(cv::Mat &image) {
	int iter = this->property("iterations").asInteger();
	cv::dilate(image, *this->output_buffer, cv::Mat(), cv::Point(-1, -1), iter);
}



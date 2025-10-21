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


#include <sstream>
#include <assert.h>

#include "moOpenCVCompat.h" // OpenCV 4.x compatibility

#include "moImageDisplayModule.h"
#include "../moDataStream.h"
#include "../moLog.h"

MODULE_DECLARE(ImageDisplay, "native", "Display image on a window");

static unsigned int _count = 0;

moImageDisplayModule::moImageDisplayModule() : moModule(MO_MODULE_INPUT) {

	MODULE_INIT();

	this->input = NULL;
	this->img = NULL;

	// declare inputs
	this->declareInput(0, &this->input, new moDataStreamInfo(
			"image", "IplImage,IplImage8", "Show image stream in a window"));

	// declare properties
	std::ostringstream oss;
	oss << "Movid" << (_count++);
	this->properties["name"] = new moProperty(oss.str());
}

moImageDisplayModule::~moImageDisplayModule(){
	if ( this->img != NULL )
		delete this->img; this->img = NULL;
}

void moImageDisplayModule::stop() {
	moModule::stop();
	cv::destroyWindow(this->property("name").asString().c_str());
}

void moImageDisplayModule::notifyData(moDataStream *input) {
	// ensure that input data is IfiImage
	assert( input != NULL );
	assert( input == this->input );
	assert( input->getFormat() == "cv::Mat" || input->getFormat() == "cv::Mat" );


	// out input have been updated !
	this->input->lock();
	if ( this->img != NULL ) {
		delete this->img; this->img = NULL;
		this->img = NULL;
	}
	if ( this->input->getData() != NULL )
		this->img = new cv::Mat(static_cast<cv::Mat*>(this->input->getData())->clone());
	this->input->unlock();

	this->notifyUpdate();
}

void moImageDisplayModule::update() {
	this->input->lock();
	if (this->img != NULL && !this->img->empty())
		cv::imshow(this->property("name").asString().c_str(), *this->img);
	this->input->unlock();
}


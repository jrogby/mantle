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

#include "../moLog.h"
#include "../moModule.h"
#include "../moDataStream.h"
#include "moCombineModule.h"

MODULE_DECLARE(Combine, "native", "Take the maximum color from 2 image");

moCombineModule::moCombineModule() : moModule(MO_MODULE_INPUT|MO_MODULE_OUTPUT) {
	MODULE_INIT();

	this->input1 = NULL;
	this->input2 = NULL;
	this->output = new moDataStream("cv::Mat");
	this->output_buffer = NULL;

	// declare inputs/output
	this->declareInput(0, &this->input1, new moDataStreamInfo(
			"image1", "cv::Mat", "Background image"));
	this->declareInput(1, &this->input2, new moDataStreamInfo(
			"image2", "cv::Mat", "Image to combine to background (black is transparent)"));
	this->declareOutput(0, &this->output, new moDataStreamInfo(
			"combine", "cv::Mat", "Result of the combine"));
}

moCombineModule::~moCombineModule() {
}

void moCombineModule::notifyData(moDataStream *input) {
	cv::Mat* src = static_cast<cv::Mat*>(input->getData());
	assert( input->getFormat() == "cv::Mat" );
	if ( src == NULL )
		return;

	if ( this->output_buffer == NULL ) {
		this->output_buffer = new cv::Mat(src->size(), CV_MAKETYPE(src->depth(), src->channels()));
		this->split = new cv::Mat(src->size(), CV_MAKETYPE(src->depth(), 1));
	} else {
		if ( this->output_buffer->cols != src->cols ||
			 this->output_buffer->rows != src->rows ) {
			LOG(MO_CRITICAL, "cannot combine image with different size");
		}
	}

	this->notifyUpdate();
}

void moCombineModule::update() {
	cv::Mat *d1 = NULL, *d2 = NULL;
	if ( this->input1 == NULL || this->output_buffer == NULL )
		return;

	this->input1->lock();
	d1 = static_cast<cv::Mat*>(this->input1->getData());
	if ( d1 == NULL ) {
		this->input1->unlock();
		return;
	}

	cv::Mat d1_clone = d1->clone();
	this->input1->unlock();

	if ( this->input2 == NULL ) {
		d1_clone.copyTo(*this->output_buffer);
	} else {
		this->input2->lock();
		d2 = static_cast<cv::Mat*>(this->input2->getData());
		if ( d2 == NULL ) {
			this->input2->unlock();
			return;
		}

		cv::Mat d2_clone = d2->clone();
		this->input2->unlock();

		// Extract channel from d2 for mask
		std::vector<cv::Mat> channels;
		cv::split(d2_clone, channels);
		*this->split = channels[0];  // Use first channel as mask

		// Copy d1 to output
		d1_clone.copyTo(*this->output_buffer);

		// Copy d2 to output using mask
		d2_clone.copyTo(*this->output_buffer, *this->split);
	}

	this->output->push(this->output_buffer);
}

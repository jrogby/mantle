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
#include "moBinaryMaskModule.h"

MODULE_DECLARE(BinaryMask, "native", "Everything that's black in the second image is black in the output image. Rest unchanged.");

moBinaryMaskModule::moBinaryMaskModule() : moModule(MO_MODULE_INPUT|MO_MODULE_OUTPUT) {
	MODULE_INIT();

	this->input = NULL;
	this->mask = NULL;
	this->output = new moDataStream("cv::Mat");
	this->output_buffer = NULL;

	// declare inputs/output
	this->declareInput(0, &this->input, new moDataStreamInfo(
			"image", "cv::Mat", "Original image"));
	this->declareInput(1, &this->mask, new moDataStreamInfo(
			"mask", "cv::Mat", "Binary mask image."));
	this->declareOutput(0, &this->output, new moDataStreamInfo(
			"masked", "cv::Mat", "Result of the masking."));
}

moBinaryMaskModule::~moBinaryMaskModule() {
}

void moBinaryMaskModule::notifyData(moDataStream *input) {
	cv::Mat* src = static_cast<cv::Mat*>(input->getData());
	assert( input->getFormat() == "cv::Mat" );
	if ( src == NULL )
		return;

	if ( this->output_buffer == NULL ) {
		this->output_buffer = new cv::Mat(src->size(), src->type());
		this->split = new cv::Mat(src->size(), CV_MAKETYPE(src->depth(), 1));
	} else {
		if ( this->output_buffer->cols != src->cols ||
			 this->output_buffer->rows != src->rows ) {
			LOG(MO_CRITICAL, "cannot mask images with different sizes");
		}
	}

	this->notifyUpdate();
}

void moBinaryMaskModule::update() {
	cv::Mat d1, d2;
	if ( this->input == NULL || this->output_buffer == NULL )
		return;

	this->input->lock();
	cv::Mat* src1 = static_cast<cv::Mat*>(this->input->getData());
	if ( src1 == NULL ) {
		this->input->unlock();
		return;
	}
	d1 = src1->clone();
	this->input->unlock();

	if ( this->mask == NULL )
		return;
	else {
		this->mask->lock();
		cv::Mat* src2 = static_cast<cv::Mat*>(this->mask->getData());
		if ( src2 == NULL ) {
			this->mask->unlock();
			return;
		}
		d2 = src2->clone();
		this->mask->unlock();

		cv::bitwise_and(d1, d2, *this->output_buffer);
	}

	this->output->push(this->output_buffer);
}


#include <assert.h>

#include "../moLog.h"
#include "../moModule.h"
#include "../moDataStream.h"
#include "moImageModule.h"
#include "moOpenCVCompat.h" // OpenCV 5.x headers

MODULE_DECLARE(Image, "native", "Loads a static image file and outputs it repeatedly as a source, useful for testing a pipeline without a camera. Output is a 3-channel BGR image.");

void fileChangedCallback(moProperty *prop, void *_inst) {
	moImageModule *inst = static_cast<moImageModule*> (_inst);
	inst->reloadImage();
}

moImageModule::moImageModule() : moModule(MO_MODULE_OUTPUT) {

	MODULE_INIT();

	this->image = NULL;
	this->stream = new moDataStream("cv::Mat");

	// declare outputs
	this->declareOutput(0, &this->stream, new moDataStreamInfo(
			"image", "cv::Mat", "Image loaded from file (3-channel BGR, 8-bit)"));

	// declare properties
	this->properties["filename"] = new moProperty("", "Path of the image file to load");
	this->properties["filename"]->addCallback(fileChangedCallback, this);
}

moImageModule::~moImageModule() {
}

void moImageModule::reloadImage() {
	if (this->image != NULL) {
		delete this->image;
		this->image = NULL;
	}
	this->image = new cv::Mat(cv::imread(this->property("filename").asString().c_str()));
	if ( this->image->empty() ) {
		LOGM(MO_ERROR, "could not load image: " << this->property("filename").asString());
		this->setError("unable to load image");
	}
	else {
		this->notifyUpdate();
	}
}

void moImageModule::start() {
	if ( this->image != NULL )
		this->stop();

	moModule::start();
	this->reloadImage();
}

void moImageModule::stop() {
	moModule::stop();
	if ( this->image != NULL ) {
		LOGM(MO_TRACE, "release Image");
		delete this->image;
		this->image = NULL;
	}
}

void moImageModule::update() {
	if ( this->image != NULL ) {
		// push a new image on the stream
		LOGM(MO_TRACE, "push a new image on the stream");
		this->stream->push(this->image);
	}
}


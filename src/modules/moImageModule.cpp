
#include <assert.h>

#include "../moLog.h"
#include "../moModule.h"
#include "../moDataStream.h"
#include "moImageModule.h"
#include "moOpenCVCompat.h" // OpenCV 5.x headers
#include "moInputScale.h"

MODULE_DECLARE(Image, "native", "Loads a static image file and outputs it repeatedly as a source, useful for testing a pipeline without a camera. Output is a 3-channel BGR image.");

void fileChangedCallback(moProperty *prop, void *_inst) {
	moImageModule *inst = static_cast<moImageModule*> (_inst);
	inst->reloadImage();
}

static void scaleChangedCallback(moProperty *prop, void *_inst) {
	moImageModule *inst = static_cast<moImageModule*> (_inst);
	if ( inst->isStarted() )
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
	this->properties["scale"] = moInputScaleProperty();
	this->properties["scale"]->addCallback(scaleChangedCallback, this);
}

moImageModule::~moImageModule() {
}

void moImageModule::reloadImage() {
	if (this->image != NULL) {
		this->stream->clear(this->image);   // threaded readers must not see it once freed
		delete this->image;
		this->image = NULL;
	}
	cv::Mat loaded = cv::imread(this->property("filename").asString().c_str());
	moInputScale(loaded, loaded, moInputScaleFactor(this->property("scale").asString()));
	this->image = new cv::Mat(loaded);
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
		this->stream->clear(this->image);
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


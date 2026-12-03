
#include <assert.h>

#include "../moLog.h"
#include "../moModule.h"
#include "../moDataStream.h"
#include "moCameraModule.h"
#include "moOpenCVCompat.h" // OpenCV 5.x headers
#include "moInputScale.h"

MODULE_DECLARE(Camera, "native", "Captures live frames from a camera (selected by 'index') and outputs them as a source for the pipeline. Color frames go to the 'image' port (3-channel BGR); mono cameras output on 'image8'.");

moCameraModule::moCameraModule() : moModule(MO_MODULE_OUTPUT) {

	MODULE_INIT();

	this->camera = NULL;
	this->stream = new moDataStream("cv::Mat");
	this->monochrome = new moDataStream("cv::Mat");

	// declare outputs
	this->declareOutput(0, &this->stream, new moDataStreamInfo(
			"image", "cv::Mat", "Color image from the camera (3-channel BGR, 8-bit)"));
	this->declareOutput(1, &this->monochrome, new moDataStreamInfo(
			"image8", "cv::Mat", "Grayscale image from the camera (1-channel, 8-bit; only used if the camera delivers mono frames)"));

	// declare properties
	this->properties["index"] = new moProperty(0, "Camera device index (0 = first camera)");
	this->properties["scale"] = moInputScaleProperty();
}

moCameraModule::~moCameraModule() {
}

void moCameraModule::start() {
	assert( this->camera == NULL );
	LOGM(MO_TRACE, "start camera");

	this->camera = new cv::VideoCapture(this->property("index").asInteger());
	if ( this->camera == NULL || !this->camera->isOpened() ) {
		LOGM(MO_ERROR, "could not load camera: " << this->property("index").asInteger());
		this->setError("Unable to open camera");
		if (this->camera != NULL) {
			delete this->camera;
			this->camera = NULL;
		}
	}
	moModule::start();
}

void moCameraModule::stop() {
	moModule::stop();
	if ( this->camera != NULL ) {
		LOGM(MO_TRACE, "release camera");
		this->camera->release();
		delete this->camera;
		this->camera = NULL;
	}
}

void moCameraModule::update() {
	if ( this->camera != NULL ) {
		// push a new image on the stream
		LOGM(MO_TRACE, "push a new image on the stream");
		cv::Mat captured;
		bool got = this->camera->read(captured);
		// read() blocks until the camera delivers a frame: that is waiting, not processing
		this->statsMarkWait();
		if (got && !captured.empty()) {
			moInputScale(captured, captured, moInputScaleFactor(this->property("scale").asString()));
			moDataStream *out = (captured.channels() == 1) ? this->monochrome : this->stream;
			// swap in the new frame under the stream lock so readers never see a half-updated Mat
			out->lock();
			this->frame = captured;
			out->unlock();
			if (captured.channels() == 3)
				this->stream->push(&this->frame);
			else if (captured.channels() == 1)
				this->monochrome->push(&this->frame);
			else {
				std::cout << "CAMERA: Unsupported amount of camera image channels " << captured.channels() << std::endl;
				assert(0);
			}
			this->notifyUpdate();
		}
	}
}

void moCameraModule::poll() {
	this->notifyUpdate();
	moModule::poll();
}


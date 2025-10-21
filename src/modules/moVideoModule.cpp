
#include "moOpenCVCompat.h" // OpenCV 4.x compatibility

#include "moVideoModule.h"
#include "../moDataStream.h"
#include "../moLog.h"

MODULE_DECLARE(Video, "native", "Provide a stream from a video file");

moVideoModule::moVideoModule() : moModule(MO_MODULE_OUTPUT) {

	MODULE_INIT();

	this->video = NULL;
	this->stream = new moDataStream("cv::Mat");

	// declare outputs
	this->declareOutput(0, &this->stream, new moDataStreamInfo(
			"video", "cv::Mat", "Video image stream"));

	// declare properties
	this->properties["filename"] = new moProperty("");
	this->properties["loop"] = new moProperty(true);
}

moVideoModule::~moVideoModule() {
	if ( this->stream != NULL )
		delete this->stream;
}

void moVideoModule::start() {
	assert( this->video == NULL );
	LOGM(MO_TRACE, "start video");
	this->video = new cv::VideoCapture(this->property("filename").asString().c_str());
	if (!this->video->isOpened()) {
		LOGM(MO_ERROR, "could not load video: " << this->property("filename").asString());
		delete this->video;
		this->video = NULL;
		return;
	}
	this->numframes = static_cast<int>(this->video->get(cv::CAP_PROP_FRAME_COUNT));
	moModule::start();
}

void moVideoModule::stop() {
	moModule::stop();
	if ( this->video != NULL ) {
		LOGM(MO_TRACE, "release video");
		this->video->release();
		delete this->video;
		this->video = NULL;
	}
}

void moVideoModule::update() {
	// push a new image on the stream
	LOGM(MO_TRACE, "push a new image on the stream");
	cv::Mat frame;
	if (this->video->read(frame) && !frame.empty()) {
		this->stream->push(&frame);
	}

	if ( this->numframes-- > 0 )
		return;

	if ( this->property("loop").asBool() ) {
		this->video->set(cv::CAP_PROP_POS_FRAMES, 0);
		this->numframes = static_cast<int>(this->video->get(cv::CAP_PROP_FRAME_COUNT));
	}

}

void moVideoModule::poll() {
	this->notifyUpdate();
	moModule::poll();
}


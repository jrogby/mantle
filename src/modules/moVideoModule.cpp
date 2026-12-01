
#include "moOpenCVCompat.h" // OpenCV 5.x headers

#include "moVideoModule.h"
#include "../moDataStream.h"
#include "../moLog.h"

MODULE_DECLARE(Video, "native", "Plays a video file frame by frame as a pipeline source, optionally looping at the end. Output is a 3-channel BGR image.");

moVideoModule::moVideoModule() : moModule(MO_MODULE_OUTPUT) {

	MODULE_INIT();

	this->video = NULL;
	this->stream = new moDataStream("cv::Mat");

	// declare outputs
	this->declareOutput(0, &this->stream, new moDataStreamInfo(
			"video", "cv::Mat", "Video frames (3-channel BGR, 8-bit)"));

	// declare properties
	this->properties["filename"] = new moProperty("", "Path of the video file to play");
	this->properties["loop"] = new moProperty(true, "Restart the video when it reaches the end");
}

moVideoModule::~moVideoModule() {
	if ( this->stream != NULL )
		delete this->stream;
}

void moVideoModule::start() {
	// Clean up existing video if already open
	if (this->video != NULL) {
		LOGM(MO_WARNING, "video already open, cleaning up before restart");
		this->video->release();
		delete this->video;
		this->video = NULL;
	}

	LOGM(MO_TRACE, "start video");

	std::string filename = this->property("filename").asString();
	if (filename.empty()) {
		LOGM(MO_ERROR, "no filename specified for video module");
		return;
	}

	this->video = new cv::VideoCapture(filename.c_str());
	if (!this->video->isOpened()) {
		LOGM(MO_ERROR, "could not load video: " << filename);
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
	// Guard against NULL video pointer (file failed to load)
	if (this->video == NULL) {
		LOGM(MO_WARNING, "video is not opened, skipping update");
		return;
	}

	// push a new image on the stream
	LOGM(MO_TRACE, "push a new image on the stream");
	cv::Mat *frame = new cv::Mat();
	if (this->video->read(*frame) && !frame->empty()) {
		this->stream->push(frame);
	} else {
		delete frame;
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


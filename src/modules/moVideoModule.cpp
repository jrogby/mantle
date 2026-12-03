
#include "moOpenCVCompat.h" // OpenCV 5.x headers

#include "moVideoModule.h"
#include "moInputScale.h"
#include "../moDataStream.h"
#include "../moLog.h"

MODULE_DECLARE(Video, "native", "Plays a video file frame by frame as a pipeline source, optionally looping at the end. Output is a 3-channel BGR image.");

static void videoFileChanged(moProperty *prop, void *inst) {
	moVideoModule *m = static_cast<moVideoModule*>(inst);
	// switch videos while running (e.g. a file chosen or dropped in the GUI)
	if ( m->isStarted() )
		m->openVideo();
}

moVideoModule::moVideoModule() : moModule(MO_MODULE_OUTPUT) {

	MODULE_INIT();

	this->video = NULL;
	this->stream = new moDataStream("cv::Mat");

	// declare outputs
	this->declareOutput(0, &this->stream, new moDataStreamInfo(
			"video", "cv::Mat", "Video frames (3-channel BGR, 8-bit)"));

	// declare properties
	this->properties["filename"] = new moProperty("", "Path of the video file to play");
	this->properties["filename"]->addCallback(videoFileChanged, this);
	this->properties["loop"] = new moProperty(true, "Restart the video when it reaches the end");
	this->properties["scale"] = moInputScaleProperty();
}

moVideoModule::~moVideoModule() {
	if ( this->stream != NULL )
		delete this->stream;
}

bool moVideoModule::openVideo() {
	if (this->video != NULL) {
		this->video->release();
		delete this->video;
		this->video = NULL;
	}

	std::string filename = this->property("filename").asString();
	if (filename.empty()) {
		LOGM(MO_ERROR, "no filename specified for video module");
		this->setError("No video file set");
		return false;
	}

	cv::VideoCapture *v = new cv::VideoCapture(filename.c_str());
	if (!v->isOpened()) {
		LOGM(MO_ERROR, "could not load video: " << filename);
		this->setError("Unable to open video file");
		delete v;
		return false;
	}
	this->video = v;
	this->numframes = static_cast<int>(this->video->get(cv::CAP_PROP_FRAME_COUNT));
	this->src_fps = this->video->get(cv::CAP_PROP_FPS);
	this->pos_sec = 0;
	this->playing = filename;
	LOGM(MO_INFO, "playing " << filename);
	return true;
}

void moVideoModule::start() {
	LOGM(MO_TRACE, "start video");
	this->openVideo();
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
	if (this->video == NULL)
		return;   // no (valid) file: openVideo() already reported it

	// push a new image on the stream
	LOGM(MO_TRACE, "push a new image on the stream");
	cv::Mat captured;
	if (this->video->read(captured) && !captured.empty()) {
		this->pos_sec = this->video->get(cv::CAP_PROP_POS_MSEC) / 1000.0;
		moInputScale(captured, captured, moInputScaleFactor(this->property("scale").asString()));
		// swap in the new frame under the stream lock so readers never see a half-updated Mat
		this->stream->lock();
		this->frame = captured;
		this->stream->unlock();
		this->stream->push(&this->frame);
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



#include <algorithm>
#include <sstream>

#include "moOpenCVCompat.h" // OpenCV 5.x headers

#include "moVideoModule.h"
#include "moInputScale.h"
#include "../moDataStream.h"
#include "../moLog.h"
#include "../moPipeline.h"
#include "../moUtils.h"
#include "moVideoWriterModule.h"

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
	this->pushed_at = 0;
	this->next_due = 0;
	this->stream = new moDataStream("cv::Mat");

	// declare outputs
	this->declareOutput(0, &this->stream, new moDataStreamInfo(
			"video", "cv::Mat", "Video frames (3-channel BGR, 8-bit)"));

	// declare properties
	this->properties["filename"] = new moProperty("", "Path of the video file to play");
	this->properties["filename"]->addCallback(videoFileChanged, this);
	this->properties["loop"] = new moProperty(true, "Restart the video when it reaches the end (never while a VideoWriter records: the recording ends with the video)");
	this->properties["realtime"] = new moProperty(true, "Play at the file's frame rate; off = as fast as the pipeline goes. While a VideoWriter records, every frame is processed regardless");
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
	this->pos_frame = 0;
	this->recorded_seq = 0;
	this->at_end = false;
	this->next_due = 0;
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
	if ( this->exporting ) {
		moModule::export_mode = false;
		this->exporting = false;
	}
	moModule::stop();
	if ( this->video != NULL ) {
		LOGM(MO_TRACE, "release video");
		this->video->release();
		delete this->video;
		this->video = NULL;
	}
}

bool moVideoModule::exportRunning() {
	moPipeline *pipeline = dynamic_cast<moPipeline*>(this->owner);
	if ( pipeline == NULL )
		return false;
	for ( unsigned int i = 0; i < pipeline->size(); i++ ) {
		moVideoWriterModule *w = dynamic_cast<moVideoWriterModule*>(pipeline->getModule(i));
		if ( w != NULL && w->isRecording() && !w->isBypassed() )
			return true;
	}
	return false;
}

void moVideoModule::update() {
	if ( this->video == NULL || this->at_end ) {
		this->statsNoFrame();   // no (valid) file, or played to the end
		return;
	}

	double now = moUtils::time();
	bool paced = this->exportRunning();
	if ( paced && !this->exporting ) {
		// export starts: frame numbers restart, every frame gets processed
		this->recorded_seq = this->pos_frame.load();
		moModule::export_epoch++;
		moModule::export_mode = true;
	} else if ( !paced && this->exporting )
		moModule::export_mode = false;
	this->exporting = paced;
	if ( paced ) {
		// export: the pipeline itself holds the next frame back until the
		// first module took the previous one (moModule::runUpdate); here the
		// number of frames between this source and the writer is bounded
		const long depth = 8;
		if ( this->pos_frame - this->recorded_seq >= depth ) {
			// safety net if no frame reaches the writer (e.g. it is not
			// connected downstream); the first frames wait for models to load
			double limit = this->recorded_seq <= 0 ? 120 : 20;
			if ( now - this->pushed_at < limit ) {
				this->statsNoFrame();
				return;
			}
			LOGM(MO_WARNING, "frame " << this->recorded_seq + 1 << " did not reach the VideoWriter within "
					<< limit << " s, continuing");
			this->recorded_seq = this->pos_frame.load();
		}
	} else if ( this->property("realtime").asBool() && this->src_fps > 0 && this->src_fps <= 1000 ) {
		if ( now < this->next_due ) {
			this->statsNoFrame();
			return;
		}
		// next frame one period later; after a stall, don't race to catch up
		this->next_due = std::max(this->next_due + 1.0 / this->src_fps, now - 0.1);
	}

	cv::Mat captured;
	bool ok = this->video->read(captured) && !captured.empty();
	if ( !ok && !paced && this->property("loop").asBool() && this->pos_frame > 0 ) {
		this->video->set(cv::CAP_PROP_POS_FRAMES, 0);
		ok = this->video->read(captured) && !captured.empty();
	}
	if ( !ok ) {
		LOGM(MO_INFO, "end of video " << this->playing << " (" << this->pos_frame << " frames)");
		this->at_end = true;
		this->statsNoFrame();
		return;
	}

	this->pos_sec = this->video->get(cv::CAP_PROP_POS_MSEC) / 1000.0;
	this->pos_frame = (long) this->video->get(cv::CAP_PROP_POS_FRAMES);
	moInputScale(captured, captured, moInputScaleFactor(this->property("scale").asString()));
	// swap in the new frame under the stream lock so readers never see a half-updated Mat
	this->stream->lock();
	this->frame = captured;
	this->stream->unlock();
	this->pushed_at = now;
	moModule::setCurrentSeq(this->pos_frame);   // frame number carried by the push
	this->stream->push(&this->frame);
}

std::string moVideoModule::statusText() {
	if ( this->video == NULL )
		return "";
	std::ostringstream oss;
	if ( this->at_end )
		oss << "ended · ";
	else if ( this->exporting )
		oss << "export · ";
	oss << "frame " << this->pos_frame;
	if ( this->numframes > 0 )
		oss << " / " << this->numframes;
	return oss.str();
}

double moVideoModule::progress() {
	if ( this->video == NULL || this->numframes <= 0 )
		return -1;
	return std::min(1.0, (double) this->pos_frame / (double) this->numframes);
}

void moVideoModule::poll() {
	this->notifyUpdate();
	moModule::poll();
}


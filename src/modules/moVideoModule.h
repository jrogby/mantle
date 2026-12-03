#ifndef MO_VIDEO_MODULE_H
#define MO_VIDEO_MODULE_H

#include <atomic>
#include <string>
#include "../moModule.h"
#include "moOpenCVCompat.h"

class moVideoModule : public moModule {
public:
	moVideoModule();
	virtual ~moVideoModule();

	virtual void start();
	virtual void stop();
	virtual void update();
	virtual void poll();
	bool openVideo();   // (re)open 'filename'; false if it cannot be played

	// for VideoWriter's audio pass-through
	std::string playingFile() const { return this->playing; }
	double positionSeconds() const { return this->pos_sec; }   // of the last pushed frame
	double sourceFps() const { return this->src_fps; }

private:
	moDataStream *stream;
	int numframes;
	cv::VideoCapture *video;
	std::atomic<double> pos_sec{0};
	std::atomic<double> src_fps{0};
	std::string playing;
	cv::Mat frame;   // must outlive update(): the stream holds a pointer to it

	MODULE_INTERNALS();
};

#endif


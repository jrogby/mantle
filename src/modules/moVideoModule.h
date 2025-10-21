#ifndef MO_VIDEO_MODULE_H
#define MO_VIDEO_MODULE_H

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

private:
	moDataStream *stream;
	int numframes;
	cv::VideoCapture *video;

	MODULE_INTERNALS();
};

#endif


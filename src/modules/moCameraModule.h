
#ifndef MO_CAMERA_H
#define MO_CAMERA_H

#include "../moModule.h"
#include "moOpenCVCompat.h"

class moDataStream;

class moCameraModule : public moModule {
public:
	moCameraModule();
	virtual ~moCameraModule();

	virtual void start();
	virtual void stop();
	virtual void update();
	virtual void poll();

private:
	cv::VideoCapture *camera;
	moDataStream *stream;
	moDataStream *monochrome;
	cv::Mat frame; // must outlive update(): streams hold a pointer to it


	MODULE_INTERNALS();
};

#endif



#pragma once

#include "moOpenCVCompat.h" // OpenCV 5.x headers
#include "../moModule.h"

class moDataStream;

class moImageModule : public moModule {
public:
	moImageModule(); 
	virtual ~moImageModule();

	void start();
	void stop();
	void update();

	void reloadImage();

private:
	cv::Mat*image;
	moDataStream *stream;


	MODULE_INTERNALS();
};

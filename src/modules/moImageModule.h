
#ifndef MO_IMAGE_H
#define MO_IMAGE_H

#include "moOpenCVCompat.h" // OpenCV 4.x compatibility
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

#endif



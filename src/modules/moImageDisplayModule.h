
#ifndef MO_IMAGE_DISPLAY_MODULE_H
#define MO_IMAGE_DISPLAY_MODULE_H

#include <string>
#include "../moModule.h"

#include "moOpenCVCompat.h" // OpenCV 4.x compatibility

class moDataStream;

class moImageDisplayModule : public moModule {
public:
	moImageDisplayModule();
	virtual ~moImageDisplayModule();

	void notifyData(moDataStream *stream);
	void update();

	void stop();

private:
	moDataStream *input;
	cv::Mat*img;
	std::string window_name;

	MODULE_INTERNALS();
};

#endif


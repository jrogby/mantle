
#ifndef MO_IMAGE_DISPLAY_MODULE_H
#define MO_IMAGE_DISPLAY_MODULE_H

#include <string>
#include "../moModule.h"

#include "moOpenCVCompat.h" // OpenCV 5.x headers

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
	cv::Size window_frame;
	std::string closed_name; // window the user closed: not reopened until restart   // frame size the window was last sized for

	MODULE_INTERNALS();
};

#endif


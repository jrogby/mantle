
#ifndef MO_BG_SUB__MODULE_H
#define MO_BG_SUB__MODULE_H

#include "moImageFilterModule.h"

class moBackgroundSubtractModule : public moImageFilterModule8 {
public:
	moBackgroundSubtractModule();
	virtual ~moBackgroundSubtractModule();

protected:
	bool recapture;
	bool toggle;
	cv::Mat* bg_buffer;
	
	void applyFilter(cv::Mat &image);
	void allocateBuffers();
	void stop();

	MODULE_INTERNALS();
};

#endif


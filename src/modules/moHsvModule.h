
#pragma once

#include "moImageFilterModule.h"

class moHsvModule : public moImageFilterModule{
public:
	moHsvModule();
	virtual void allocateBuffers();
	virtual ~moHsvModule();
	
protected:
	void applyFilter(cv::Mat &image);
	MODULE_INTERNALS();
};

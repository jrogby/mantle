
#pragma once

#include "moImageFilterModule.h"

class moYCrCbThresholdModule : public moImageFilterModule{
public:
	moYCrCbThresholdModule();
	virtual void allocateBuffers();
	virtual ~moYCrCbThresholdModule();

protected:
	void applyFilter(cv::Mat &image);
	MODULE_INTERNALS();
};

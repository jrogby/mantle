
#pragma once

#include "moImageFilterModule.h"

class moAmplifyModule : public moImageFilterModule{
public:
	moAmplifyModule();
	virtual ~moAmplifyModule();

protected:
	void applyFilter(cv::Mat &image);
	MODULE_INTERNALS();
};

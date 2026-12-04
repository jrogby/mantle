
#pragma once

#include "moImageFilterModule.h"

class moEqualizeHistModule : public moImageFilterModule8 {
public:
	moEqualizeHistModule();
	virtual ~moEqualizeHistModule();
	
protected:
	void applyFilter(cv::Mat &image);

	MODULE_INTERNALS();
};

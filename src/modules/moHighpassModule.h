
#pragma once

#include "moImageFilterModule.h"

class moHighpassModule : public moImageFilterModule{
public:
	moHighpassModule();
	virtual ~moHighpassModule();
	
protected:
	void applyFilter(cv::Mat &image);
	int size;
	MODULE_INTERNALS();
};

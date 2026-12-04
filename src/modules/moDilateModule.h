
#pragma once

#include <string>
#include "moImageFilterModule.h"

class moDilateModule : public moImageFilterModule {
public:
	moDilateModule();
	~moDilateModule();
	
protected:
	void applyFilter(cv::Mat &image);
	
	MODULE_INTERNALS();
};

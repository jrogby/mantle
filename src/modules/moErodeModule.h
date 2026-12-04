
#pragma once

#include <string>
#include "moImageFilterModule.h"

class moErodeModule : public moImageFilterModule {
public:
	moErodeModule();
	~moErodeModule();
	
protected:
	void applyFilter(cv::Mat &image);
	
	MODULE_INTERNALS();
};

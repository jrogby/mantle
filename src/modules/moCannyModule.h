
#pragma once

#include "moImageFilterModule.h"

class moCannyModule : public moImageFilterModule{
public:
	moCannyModule();
	virtual ~moCannyModule();

protected:
	void applyFilter(cv::Mat &image);

	MODULE_INTERNALS();
};

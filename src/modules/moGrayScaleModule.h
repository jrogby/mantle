
#pragma once

#include "moImageFilterModule.h"

class moGrayScaleModule : public moImageFilterModule{
public:
	moGrayScaleModule();
	virtual ~moGrayScaleModule();

protected:
	void applyFilter(cv::Mat &image);
	void allocateBuffers();
	MODULE_INTERNALS();
};

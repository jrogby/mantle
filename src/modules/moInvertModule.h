
#pragma once

#include <string>
#include "moImageFilterModule.h"

class moInvertModule : public moImageFilterModule8 {
public:
	moInvertModule();
	virtual ~moInvertModule();

protected:
	void applyFilter(cv::Mat &image);

	MODULE_INTERNALS();
};


#pragma once

#include "moImageFilterModule.h"

class moMaskModule : public moImageFilterModule{
public:
	moMaskModule();
	virtual ~moMaskModule();

	void reloadMask();

	bool save_data;
	
protected:
	cv::Mat* mask_buffer;

	void applyFilter(cv::Mat &image);

	MODULE_INTERNALS();
};

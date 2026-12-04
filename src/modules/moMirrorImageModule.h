
#pragma once

#include "moImageFilterModule.h"

class moMirrorImageModule : public moImageFilterModule{
public:
	moMirrorImageModule();
	virtual ~moMirrorImageModule();
	
protected:
	int toCvType(const std::string &axis);
	void applyFilter(cv::Mat &image);
	int width, height;
	
	MODULE_INTERNALS();
};

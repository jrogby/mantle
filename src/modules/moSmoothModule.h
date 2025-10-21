
#ifndef MO_SMOOTH_MODULE_H
#define MO_SMOOTH_MODULE_H

#include "moImageFilterModule.h"

class moSmoothModule : public moImageFilterModule8 {
public:
	moSmoothModule();
	virtual ~moSmoothModule();
	
protected:
	void applyFilter(cv::Mat &image);
	int toCvType(const std::string&);
	int width, height;

	MODULE_INTERNALS();
};

#endif


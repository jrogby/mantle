
#ifndef MO_HSV_MODULE_H
#define MO_HSV_MODULE_H

#include "moImageFilterModule.h"

class moHsvModule : public moImageFilterModule{
public:
	moHsvModule();
	virtual void allocateBuffers();
	virtual ~moHsvModule();
	
protected:
	void applyFilter(cv::Mat &image);
	MODULE_INTERNALS();
};

#endif


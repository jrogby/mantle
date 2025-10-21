
#ifndef MO_YCRCBTHRESHOLD_MODULE_H
#define MO_YCRCBTHRESHOLD_MODULE_H

#include "moImageFilterModule.h"

class moYCrCbThresholdModule : public moImageFilterModule{
public:
	moYCrCbThresholdModule();
	virtual void allocateBuffers();
	virtual ~moYCrCbThresholdModule();

protected:
	void applyFilter(cv::Mat &image);
	MODULE_INTERNALS();
};

#endif


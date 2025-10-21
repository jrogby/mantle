
#ifndef MO_SMOOTH_MODULE_H
#define MO_SMOOTH_MODULE_H

#include "moImageFilterModule.h"

class moEqualizeHistModule : public moImageFilterModule8 {
public:
	moEqualizeHistModule();
	virtual ~moEqualizeHistModule();
	
protected:
	void applyFilter(cv::Mat &image);

	MODULE_INTERNALS();
};

#endif


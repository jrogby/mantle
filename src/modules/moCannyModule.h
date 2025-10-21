
#ifndef MO_CANNY_MODULE_H
#define MO_CANNY_MODULE_H

#include "moImageFilterModule.h"

class moCannyModule : public moImageFilterModule{
public:
	moCannyModule();
	virtual ~moCannyModule();

protected:
	void applyFilter(cv::Mat &image);

	MODULE_INTERNALS();
};

#endif


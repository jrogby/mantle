
#ifndef MO_INVERT_MODULE_H
#define MO_INVERT_MODULE_H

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

#endif


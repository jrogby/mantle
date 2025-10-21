
#ifndef MO_MASK_MODULE_H
#define MO_MASK_MODULE_H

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

#endif


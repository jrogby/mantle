
#ifndef MO_THRESHOLD_MODULE_H
#define MO_THRESHOLD_MODULE_H

#include "moImageFilterModule.h"

class moThresholdModule : public moImageFilterModule{
public:
	moThresholdModule();
	virtual ~moThresholdModule();
	
protected:
	void applyFilter(cv::Mat &image);
	void stop();
	int getCvType(const std::string &filter);
	int getCvAdaptativeType(const std::string &filter);
	int getCvMode(const std::string &filter);
	
	MODULE_INTERNALS();
};

#endif



#ifndef MO_DISTANCETRANSFORM_MODULE_H
#define MO_DISTANCETRANSFORM_MODULE_H

#include "moImageFilterModule.h"

class moDistanceTransformModule : public moImageFilterModule{
public:
	moDistanceTransformModule();
	virtual ~moDistanceTransformModule();

protected:
	void applyFilter(cv::Mat &image);
	void allocateBuffers();
	int toCvType(const std::string&);
	int toCvMaskSize(const std::string&);
	int width, height;
	cv::Mat* converted;
	cv::Mat* dist;

	MODULE_INTERNALS();
};

#endif


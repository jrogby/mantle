
#ifndef UMO_FINGERTIPFINDER_MODULE_H
#define UMO_FINGERTIPFINDER_MODULE_H

#include "../moDataGenericContainer.h"
#include "moImageFilterModule.h"

class moFingerTipFinderModule : public moImageFilterModule {
public:
	moFingerTipFinderModule();
	virtual ~moFingerTipFinderModule();


protected:
	moDataGenericList fingertips;

	moDataStream *output_data;
	void applyFilter(cv::Mat &image);
	void clearFingertips();

	bool searchFingerTips(cv::Mat &src, const std::vector<std::vector<cv::Point>> &contours);
	bool searchPalmCenter(cv::Mat &src, const std::vector<std::vector<cv::Point>> &contours);

	MODULE_INTERNALS();
};

#endif

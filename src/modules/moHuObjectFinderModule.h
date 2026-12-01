
#ifndef MO_HUOBJECTFINDER_MODULE_H
#define MO_HUOBJECTFINDER_MODULE_H

#include <assert.h>
#include <math.h>
#include <fstream>
#include <iostream>
#include "moOpenCVCompat.h" // OpenCV 5.x headers
#include "../moDataGenericContainer.h"
#include "../moLog.h"
#include "../moUtils.h"
#include "moImageFilterModule.h"
// Need to get MAX_FIDUCIALS from here:
#include "moFiducialFinderModule.h"

typedef std::pair<int, bool> match;

class moHuObjectFinderModule : public moImageFilterModule {
public:
	moHuObjectFinderModule();
	virtual ~moHuObjectFinderModule();

	std::vector<std::vector<cv::Point>> stored_contours;
	bool contours_restored;

protected:
	cv::Mat* mask;
	moDataStream* output_mask;
	void applyFilter(cv::Mat &image);
	void clearRecognizedObjects();
	void serializeContour(const std::vector<cv::Point> &cont);
	float boundingBoxCheck(const std::vector<cv::Point> &cont1, const std::vector<cv::Point> &cont2, cv::RotatedRect &mar);
	match findMatchingShape(const std::vector<cv::Point> &cont, cv::RotatedRect &mar);
	moDataGenericList recognized_objects;
	moDataStream *output_data;

	MODULE_INTERNALS();
};

#endif

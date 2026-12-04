
#pragma once

#include "ImageFilterModule.h"
#include "../DataGenericContainer.h"

namespace movid {

typedef std::pair<double, Point> doubleToPoint;

class PeakFinderModule : public ImageFilterModule{
public:
	PeakFinderModule();
	virtual ~PeakFinderModule();

protected:
	std::vector<doubleToPoint> peaks;
	DataGenericList *blobs;
	DataStream *output_data;
	void findRange(cv::Mat* src);
	void removeDuplicates();
	void findMaxima();
	void drawPeaks();
	void applyFilter(cv::Mat &image);

	MODULE_INTERNALS();
};

}  // namespace movid

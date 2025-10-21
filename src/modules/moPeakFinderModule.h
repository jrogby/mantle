
#ifndef MO_PeakFinder_MODULE_H
#define MO_PeakFinder_MODULE_H

#include "moImageFilterModule.h"
#include "../moDataGenericContainer.h"

typedef std::pair<double, moPoint> doubleToPoint;

class moPeakFinderModule : public moImageFilterModule{
public:
	moPeakFinderModule();
	virtual ~moPeakFinderModule();

protected:
	std::vector<doubleToPoint> peaks;
	moDataGenericList *blobs;
	moDataStream *output_data;
	void findRange(cv::Mat* src);
	void removeDuplicates();
	void findMaxima();
	void drawPeaks();
	void applyFilter(cv::Mat &image);

	MODULE_INTERNALS();
};

#endif


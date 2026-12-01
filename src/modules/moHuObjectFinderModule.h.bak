
#ifndef MO_HUOBJECTFINDER_MODULE_H
#define MO_HUOBJECTFINDER_MODULE_H

#include <assert.h>
#include <math.h>
#include <fstream>
#include <iostream>
#include "moOpenCVCompat.h" // OpenCV 4.x compatibility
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

	std::vector<CvSeq*> stored_contours;
	bool contours_restored;
	
protected:
	cv::Mat* mask;
	moDataStream* output_mask;
	void applyFilter(cv::Mat &image);
	void clearRecognizedObjects();
	void serializeContour(CvSeq*);
	float boundingBoxCheck(CvSeq *cont1, CvSeq *cont2, CvBox2D &mar);
	match findMatchingShape(CvSeq *cont, CvBox2D &mar);
	moDataGenericList recognized_objects;
	moDataStream *output_data;

	CvMemStorage *storage;

	MODULE_INTERNALS();
};

#endif


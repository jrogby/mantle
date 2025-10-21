
#ifndef MO_FIDUCIAL_FINDER_MODULE_H
#define MO_FIDUCIAL_FINDER_MODULE_H

#include "../moDataGenericContainer.h"
#include "../moUtils.h"
#include "moImageFilterModule.h"

#define MAX_FIDUCIALS 512

class moFiducialFinderModule : public moImageFilterModule {
public:
	moFiducialFinderModule();
	virtual ~moFiducialFinderModule();
	
protected:
	moDataGenericList fiducials;
	moDataStream *output_data;
	
	void applyFilter(cv::Mat &image);
	void allocateBuffers();
	void clearFiducials();

	void *internal;

	MODULE_INTERNALS();
};

#endif


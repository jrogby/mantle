
#ifndef MO_BLOBFINDER_MODULE_H
#define MO_BLOBFINDER_MODULE_H

#include <vector>
#include "moImageFilterModule.h"
#include "../moDataGenericContainer.h"

class moBlobFinderModule : public moImageFilterModule{
public:
	moBlobFinderModule();
	virtual ~moBlobFinderModule();

protected:
	void clearBlobs();
	void applyFilter(cv::Mat &image);

	moDataGenericList *blobs;
	moDataStream *output_data;

	MODULE_INTERNALS();
};

#endif



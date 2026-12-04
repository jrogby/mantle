
#pragma once

#include "moAbstractBlobTrackerModule.h"

class moGreedyBlobTrackerModule : public moAbstractBlobTrackerModule {
public:
	moGreedyBlobTrackerModule();

protected:
	std::vector<int> reused;
	virtual void trackBlobs();
	MODULE_INTERNALS();
};

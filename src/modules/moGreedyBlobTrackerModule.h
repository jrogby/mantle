
#ifndef MO_GREEDYBLOBTRACKER_MODULE_H
#define MO_GREEDYBLOBTRACKER_MODULE_H

#include "moAbstractBlobTrackerModule.h"

class moGreedyBlobTrackerModule : public moAbstractBlobTrackerModule {
public:
	moGreedyBlobTrackerModule();

protected:
	std::vector<int> reused;
	virtual void trackBlobs();
	MODULE_INTERNALS();
};

#endif


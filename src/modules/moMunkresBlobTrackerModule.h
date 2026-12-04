
#pragma once

#include "moAbstractBlobTrackerModule.h"
extern "C" {
	#include "match.h"
}


class moMunkresBlobTrackerModule : public moAbstractBlobTrackerModule {
public:
	moMunkresBlobTrackerModule();

protected:
	virtual void trackBlobs();
	MODULE_INTERNALS();
};

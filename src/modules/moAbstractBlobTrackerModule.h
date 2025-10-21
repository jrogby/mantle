
#ifndef MO_ABSTRACTBLOBTRACKER_MODULE_H
#define MO_ABSTRACTBLOBTRACKER_MODULE_H

#include "../moModule.h"
#include "../moDataStream.h"
#include "../moDataGenericContainer.h"
#include "moOpenCVCompat.h" // OpenCV 4.x compatibility
// Needed for thread-safe increment of the static ID if we have more than
// one tracker.

class moAbstractBlobTrackerModule : public moModule {
public:
	moAbstractBlobTrackerModule();
	virtual ~moAbstractBlobTrackerModule();

	void notifyData(moDataStream *stream);
	void update();

protected:
	static int id_counter;
	moDataGenericList* new_blobs;
	moDataGenericList* old_blobs;
	moDataGenericList* adolescent;

	moDataStream *input;
	moDataStream *output;

	virtual void trackBlobs();
	void trackAngles();

	MODULE_INTERNALS();
};

#endif


#ifndef MO_MULTIPERSONTRACKER_MODULE_H
#define MO_MULTIPERSONTRACKER_MODULE_H

#include "moFaceTrackerBase.h"

/*
 * Tracks multiple people (faces) with persistent IDs, and estimates each
 * person's eye/iris positions and gaze using the EyeTracker model.
 * See moMultiPersonTrackerModule.cpp for outputs and data fields.
 */
class moMultiPersonTrackerModule : public moFaceTrackerBase {
public:
	moMultiPersonTrackerModule();
	virtual ~moMultiPersonTrackerModule();

protected:
	virtual moFace::TrackerConfig readConfig();
	virtual void publish(const std::vector<const moFace::TrackedFace *> &people, const cv::Size &frame);
	virtual std::string markerTitle() { return "People"; }

	MODULE_INTERNALS();
};

#endif

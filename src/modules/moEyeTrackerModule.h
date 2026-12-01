#ifndef MO_EYETRACKER_MODULE_H
#define MO_EYETRACKER_MODULE_H

#include "moFaceTrackerBase.h"

/*
 * Webcam eye/gaze tracker (single person).
 * C++ port of the gaze model in JEOresearch/EyeTracker Webcam3DTracker/MonitorTracking.py
 * (MIT License, Copyright (c) 2024 JEOresearch). See moFaceUtils.h for the tracking details.
 */
class moEyeTrackerModule : public moFaceTrackerBase {
public:
	moEyeTrackerModule();
	virtual ~moEyeTrackerModule();

protected:
	virtual void publish(const std::vector<const moFace::TrackedFace *> &people, const cv::Size &frame);
	virtual std::string markerTitle() { return "Eye tracker"; }

	MODULE_INTERNALS();
};

#endif

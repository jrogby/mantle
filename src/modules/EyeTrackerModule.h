#pragma once

#include "FaceTrackerBase.h"

namespace mantle {

/*
 * Webcam eye/gaze tracker (single person).
 * C++ port of the gaze model in JEOresearch/EyeTracker Webcam3DTracker/MonitorTracking.py
 * (MIT License, Copyright (c) 2024 JEOresearch). See FaceUtils.h for the tracking details.
 */
class EyeTrackerModule : public FaceTrackerBase {
 public:
  EyeTrackerModule();
  virtual ~EyeTrackerModule();

 protected:
  virtual void publish(const std::vector<const Face::TrackedFace *> &people, const cv::Size &frame);
  virtual std::string markerTitle() { return "Eye tracker"; }

  MODULE_INTERNALS();
};

}  // namespace mantle

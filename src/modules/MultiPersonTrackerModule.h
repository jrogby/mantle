#pragma once

#include "FaceTrackerBase.h"

namespace mantle {

/*
 * Tracks multiple people (faces) with persistent IDs, and estimates each
 * person's eye/iris positions and gaze using the EyeTracker model.
 * See MultiPersonTrackerModule.cpp for outputs and data fields.
 */
class MultiPersonTrackerModule : public FaceTrackerBase {
 public:
  MultiPersonTrackerModule();
  virtual ~MultiPersonTrackerModule();

 protected:
  virtual Face::TrackerConfig readConfig();
  virtual void publish(const std::vector<const Face::TrackedFace *> &people, const cv::Size &frame);
  virtual std::string markerTitle() { return "People"; }

  MODULE_INTERNALS();
};

}  // namespace mantle

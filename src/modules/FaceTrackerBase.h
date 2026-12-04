#pragma once

#include "../DataGenericContainer.h"
#include "ImageFilterModule.h"
#include "FaceUtils.h"

namespace mantle {

/*
 * Shared base for EyeTracker and MultiPersonTracker: tracking + gaze via
 * Face::FaceTracker, common properties, and optional smooth markers.
 * Subclasses decide how many people to follow and what data to publish.
 */
class FaceTrackerBase : public ImageFilterModule {
 public:
  FaceTrackerBase(bool multi);
  virtual ~FaceTrackerBase();
  virtual void stop();
  virtual void notifyData(DataStream *input);

  void requestCalibration() { this->calibrate_requested = true; }
  void requestCascadeReload() { this->cascades_loaded = false; }
  void requestReset() { this->reset_requested = true; }

 protected:
  virtual void applyFilter(cv::Mat &image);
  // called once per frame with the people to publish (confirmed + visible)
  virtual void publish(const std::vector<const Face::TrackedFace *> &people, const cv::Size &frame) = 0;
  virtual std::string markerTitle() = 0;

  virtual Face::TrackerConfig readConfig();
  // optional built-in detector used when no 'faces' input is connected
  // (return true if it ran, even with zero faces)
  virtual bool detectFaces(const cv::Mat &color, std::vector<Face::ExternalFace> &out) { return false; }
  // called after tracking, before publish/draw (e.g. landmark-based eyes)
  virtual void postTrack(const cv::Mat &color, const cv::Mat &gray, const Face::TrackerConfig &cfg, bool calibrate,
                         const std::vector<Face::ExternalFace> *ext) {}
  void clearData();
  DataGenericContainer *newContainer(const Face::TrackedFace &p, const cv::Size &frame);

  bool multi;
  Face::FaceTracker tracker;
  bool cascades_loaded;
  volatile bool calibrate_requested;
  volatile bool reset_requested;

  DataGenericList data;
  DataStream *output_data;
  DataStream *output_source;  // NULL unless a subclass declares it
  DataStream *input_faces;    // optional face data from e.g. FaceDetector
  struct InFace {
    cv::Rect2f box;
    bool has_eyes;
    cv::Point2f eye[2];
    bool has_nose;
    cv::Point2f nose, mouth[2];
  };  // normalized 0..1
  std::vector<InFace> in_faces;
  bool in_faces_valid;
  int in_faces_age;  // frames since the last face data arrived
  cv::Mat source;
};

}  // namespace mantle

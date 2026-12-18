/*
 * Multi-person face + gaze tracker.
 *
 * Detects every face in the frame, keeps a persistent ID per person, and runs
 * the EyeTracker iris/gaze model (port of JEOresearch/EyeTracker, MIT License,
 * Copyright (c) 2024 JEOresearch) for each person independently. Tracking,
 * smoothing and markers are shared with EyeTracker (FaceUtils / FaceTrackerBase):
 *   - known faces are searched near their last position first, the whole frame
 *     is scanned when someone is lost or periodically for newcomers;
 *   - a new face must be seen for a few frames before it gets an ID (filters
 *     one-frame false detections); a lost face is held and fades out for
 *     max_missed frames; IDs are never reused;
 *   - face boxes, eye regions and irises are smoothed (adaptive to fast moves).
 *
 * Outputs:
 *   0 "image"  : input frame with optional markers (BGR).
 *   1 "faces"  : list (type "face"), one entry per visible person. Positions are
 *                normalized to 0..1 of the frame (multiply by frame_width /
 *                frame_height for pixels):
 *                  id, age                     persistent ID, frames tracked
 *                  x, y, width, height         face center and size
 *                  face_x, face_y              face top-left
 *                  left_eye_x/_y, right_eye_x/_y  iris centers (image left/right)
 *                  eyes                        irises found this frame (0-2)
 *                  yaw, pitch                  smoothed gaze, degrees (+yaw = right, +pitch = up)
 *                  gaze_x, gaze_y              gaze mapped to a screen, 0..1
 *                  calibrated                  eyeball positions locked
 *                  frame_width, frame_height   source frame size in pixels
 *   2 "source" : the unannotated input frame the face data refers to (for
 *                modules that modify faces, e.g. face swapping).
 */

#include "MultiPersonTrackerModule.h"
#include "../Log.h"

namespace mantle {

MODULE_DECLARE(
    MultiPersonTracker, "native",
    "Tracks several people at once: each face gets a persistent ID, plus per-person iris positions and gaze. Outputs an annotated image, a "
    "'face' data list (boxes, eyes, gaze; normalized 0..1) and the clean source frame, e.g. for a face-swap module.");
MODULE_CLASSIFY(MultiPersonTracker, "tracking", "cpu", "people");

MultiPersonTrackerModule::MultiPersonTrackerModule() : FaceTrackerBase(true) {
  MODULE_INIT();

  this->output_data = new DataStream("face");
  this->declareOutput(
      1, &this->output_data,
      new DataStreamInfo("faces", "face", "One entry per tracked person: id, face box, iris positions, gaze (normalized 0..1)"));
  this->output_source = new DataStream("cv::Mat");
  this->declareOutput(
      2, &this->output_source,
      new DataStreamInfo("source", "cv::Mat", "Clean input frame (3-channel BGR) matching the face data, e.g. for face swapping"));

  this->properties["max_people"] = new Property(8, "Maximum number of people tracked at once");
  this->properties["max_people"]->setMin(1);
  this->properties["max_people"]->setMax(32);
}

MultiPersonTrackerModule::~MultiPersonTrackerModule() {}

Face::TrackerConfig MultiPersonTrackerModule::readConfig() {
  Face::TrackerConfig c = FaceTrackerBase::readConfig();
  c.max_people = this->property("max_people").asInteger();
  return c;
}

void MultiPersonTrackerModule::publish(const std::vector<const Face::TrackedFace *> &people, const cv::Size &frame) {
  for(size_t i = 0; i < people.size(); i++) {
    DataGenericContainer *c = this->newContainer(*people[i], frame);
    c->properties["implements"] = new Property("pos,size,face,gaze");
    this->data.push_back(c);
  }
}

}  // namespace mantle

/*
 * Webcam eye / gaze tracker (single person).
 *
 * Ported from JEOresearch/EyeTracker (https://github.com/JEOresearch/EyeTracker),
 * Webcam3DTracker/MonitorTracking.py and OrloskyPupilDetectorLite.py.
 * Original code: MIT License, Copyright (c) 2024 JEOresearch.
 *
 * Tracking, gaze model and markers live in FaceUtils / FaceTrackerBase
 * (shared with MultiPersonTracker). This module follows one person: it keeps
 * the face it already tracks instead of jumping to the largest face, holds it
 * through short detection gaps, and smooths face, eye and iris positions.
 *
 * Outputs:
 *   0 "image" : input frame with optional markers (BGR).
 *   1 "gaze"  : one entry while a face is tracked (empty otherwise):
 *               x, y        gaze point on the screen, 0..1
 *               yaw, pitch  gaze angles in degrees (+yaw = right, +pitch = up)
 *               eyes        irises found this frame (0-2)
 *               calibrated  eyeball positions locked
 *               plus face fields: id, face_x, face_y, width, height,
 *               left_eye_x/_y, right_eye_x/_y (normalized 0..1)
 */

#include "EyeTrackerModule.h"
#include "../Log.h"

namespace mantle {

MODULE_DECLARE(EyeTracker, "native",
               "Webcam eye tracker for one person: finds the face, eyes and irises and estimates where the person is looking (yaw/pitch "
               "and a 0..1 screen point). Expects a color or grayscale camera image; look at the screen center and set 'calibrate' for "
               "best results. Port of JEOresearch/EyeTracker (MIT).");
MODULE_CLASSIFY(EyeTracker, "tracking", "cpu", "eyes");

EyeTrackerModule::EyeTrackerModule() : FaceTrackerBase(false) {
  MODULE_INIT();

  this->output_data = new DataStream("gaze");
  this->declareOutput(
      1, &this->output_data,
      new DataStreamInfo(
          "gaze", "gaze",
          "Gaze of the tracked person: x, y (screen 0..1), yaw, pitch (deg), eyes, calibrated, plus face box and iris positions"));
}

EyeTrackerModule::~EyeTrackerModule() {}

void EyeTrackerModule::publish(const std::vector<const Face::TrackedFace *> &people, const cv::Size &frame) {
  if(people.empty() || !people[0]->has_gaze) return;
  const Face::TrackedFace &p = *people[0];
  DataGenericContainer *g = this->newContainer(p, frame);
  // "x"/"y" of a gaze entry = screen point (face center is in face_x/face_y + width/height)
  delete g->properties["x"];
  delete g->properties["y"];
  g->properties["x"] = new Property(p.screen_x);
  g->properties["y"] = new Property(p.screen_y);
  g->properties["implements"] = new Property("pos,gaze");
  this->data.push_back(g);
}

}  // namespace mantle

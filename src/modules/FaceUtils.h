#pragma once

/*
 * Shared face / eye / iris / gaze tracking and marker rendering used by the
 * EyeTracker and MultiPersonTracker modules.
 *
 * Iris search and gaze model ported from JEOresearch/EyeTracker
 * (OrloskyPupilDetectorLite.py, Webcam3DTracker/MonitorTracking.py),
 * MIT License, Copyright (c) 2024 JEOresearch.
 */

#include <deque>
#include <string>
#include <vector>
#include "OpenCVCompat.h"
#include <opencv2/xobjdetect.hpp>  // CascadeClassifier (opencv_contrib in 5.x)

namespace mantle {

namespace Face {

// ---------------------------------------------------------------- primitives

// Equalized grayscale + BGR copy of any 1/3-channel 8-bit input.
void prepare(const cv::Mat &image, cv::Mat &color, cv::Mat &gray);

// Orlosky darkest-area search refined by threshold + largest-blob centroid.
// threshold = value added to the darkest pixel (original "addedThreshold").
bool findIris(const cv::Mat &gray, const cv::Rect &eye, int threshold, cv::Point2f &iris);

// Unit gaze direction for one eye: iris on a sphere of `radius` around `sphere`
// (x right, y down, z towards the camera).
cv::Point3f eyeDirection(const cv::Point2f &iris, const cv::Point2f &sphere, float radius);

// Direction -> yaw (+ = image right, or viewer right if mirror) / pitch (+ = up), degrees.
void gazeAngles(const cv::Point3f &dir, bool mirror, double &yaw, double &pitch);

// Yaw/pitch -> normalized screen point (0..1), range = degrees that reach the border.
void gazeToScreen(double yaw, double pitch, double yaw_range, double pitch_range, double &sx, double &sy);

// Intersection-over-union of two rectangles.
double iou(const cv::Rect2f &a, const cv::Rect2f &b);

// ---------------------------------------------------------------- tracking

struct TrackerConfig {
  int max_people = 8;
  int min_face_size = 60;
  int max_missed = 10;  // frames a person is held (and fades) without detection
  int min_age = 3;      // frames a new face must be seen before it is shown
  double match_iou = 0.2;
  double smoothing = 0.6;  // 0 = raw, 0.95 = very smooth (boxes, irises)
  bool track_eyes = true;
  int iris_threshold = 15;
  double eye_radius = 0.08;  // eyeball radius, fraction of face width
  int filter_length = 10;    // gaze direction averaging window
  bool mirror = true;
  double yaw_range = 15.0;
  double pitch_range = 5.0;
};

// A face found by another module (e.g. FaceDetector), in pixels of the current frame
struct ExternalFace {
  cv::Rect2f box;
  bool has_eyes = false;
  cv::Point2f eye[2];     // [0] = image left
  bool has_nose = false;  // nose + mouth corners (for head pose)
  cv::Point2f nose;
  cv::Point2f mouth[2];  // [0] = image left
};

struct TrackedFace {
  int id = 0;
  int age = 0;             // frames detected
  int missed = 0;          // consecutive frames without detection
  float visibility = 0.f;  // 0..1, eased in/out for drawing
  cv::Rect2f rect;         // smoothed face box (px)
  cv::Rect2f eye_box[2];   // smoothed eye regions, [0] = image left
  cv::Point2f iris[2];     // smoothed iris centers
  bool iris_valid[2] = {false, false};
  cv::Point2f sphere[2];  // eyeball centers this frame
  cv::Point2f sphere_offset[2];
  bool locked[2] = {false, false};
  int eyes = 0;  // irises found this frame
  std::deque<cv::Point3f> gaze_history;
  cv::Point3f gaze = cv::Point3f(0, 0, 1);
  bool has_gaze = false;
  double yaw = 0, pitch = 0, screen_x = 0.5, screen_y = 0.5;
  std::deque<cv::Point2f> screen_trail;
  int det = -1;  // detection index matched this frame (-1 = none)
  // optional landmark detail (EyeTracker2), drawn when present
  std::vector<cv::Point2f> eye_contour[2];  // eyelid outline, image coords
  float iris_radius[2] = {0.f, 0.f};        // px, 0 = unknown
  bool eye_closed[2] = {false, false};
  bool calibrated = false;  // set by trackers without eyeball spheres

  bool confirmed(const TrackerConfig &c) const { return age >= c.min_age; }
  bool visible() const { return missed == 0; }
};

class FaceTracker {
 public:
  FaceTracker();
  bool loadCascades(const std::string &face, const std::string &eye, std::string &error);
  bool ready() const { return !face_cascade.empty(); }
  // gray must be equalized (see prepare()). With `external` faces, those are used
  // instead of the Haar detector (and their eye landmarks place the eye regions).
  void update(const cv::Mat &gray, const TrackerConfig &cfg, bool calibrate, const std::vector<ExternalFace> *external = NULL);
  void reset();
  std::vector<TrackedFace> people;

 private:
  void detect(const cv::Mat &gray, const TrackerConfig &cfg, std::vector<cv::Rect> &out);
  void associate(const std::vector<cv::Rect> &det, const TrackerConfig &cfg);
  void updateEyes(TrackedFace &p, const cv::Mat &gray, const TrackerConfig &cfg, bool calibrate, const ExternalFace *ext);
  cv::CascadeClassifier face_cascade;
  cv::CascadeClassifier eye_cascade;
  int next_id;
  int frame;
};

// ---------------------------------------------------------------- drawing

struct MarkerStyle {
  bool face = true;      // corner-bracket face frame
  bool labels = true;    // ID / angle pill
  bool eyes = true;      // iris rings (+ eyeball when calibrated)
  bool gaze = true;      // gaze arrows
  bool hud = true;       // status panel + mini screen with gaze points
  bool show_ids = true;  // "#3" in labels (multi-person)
  std::string title;     // HUD title
};

// Draws all confirmed people onto `out` (BGR). Markers fade with visibility.
void drawMarkers(cv::Mat &out, const std::vector<TrackedFace> &people, const TrackerConfig &cfg, const MarkerStyle &style);

// Distinct color per person id.
cv::Scalar idColor(int id);

}  // namespace Face

// Following an aligned face between model runs (FaceEdit, FaceAge). Flows are
// CV_32FC2 offsets in pixels of a 512 px face, whatever the size of the images.
cv::Mat gray256(const cv::Mat &bgr);
// the image with its pixels moved by 'amount' times the flow
cv::Mat moved(const cv::Mat &crop, const cv::Mat &flow, double amount);
// where each pixel of a is in b; preset: cv::DISOpticalFlow::PRESET_*, smooth: blur of the flow (sigma)
cv::Mat flowBetween(const cv::Mat &a, const cv::Mat &b, int preset, double smooth);

}  // namespace mantle

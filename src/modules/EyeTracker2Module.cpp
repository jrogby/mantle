/*
 * EyeTracker v2 - landmark-based webcam eye tracking.
 *
 * Builds on the EyeTracker port of JEOresearch/EyeTracker (MIT License,
 * Copyright (c) 2024 JEOresearch), which relies on MediaPipe Face Mesh with
 * refine_landmarks for its iris points. This version uses the same MediaPipe
 * iris landmark network (data/models/iris_landmark.tflite, Apache License 2.0,
 * Copyright Google LLC) directly through OpenCV's DNN module:
 *
 *   1. Faces + 5 landmarks: from the 'faces' input (FaceDetector) or an
 *      internal YuNet detector. Tracking, IDs and smoothing are shared with
 *      the other face trackers (FaceUtils).
 *   2. Each eye is cropped like MediaPipe does (square, 2.3x eye width ~ 1.2x
 *      the eye distance, rotated level; the image-right eye is mirrored) and
 *      run through the iris model: 5 iris points (center + radius) and 71
 *      eye/brow contour points (0..15 = eyelid outline, 0 and 8 = corners,
 *      4 = lower lid, 12 = upper lid).
 *   3. Eye-in-head gaze: iris position relative to the eye corners, in units
 *      of eye width. Unlike measuring against the face box, this does not
 *      move when the head moves, leans or rolls.
 *   4. Head pose: yaw/pitch estimated from YuNet's nose/eye/mouth geometry,
 *      added to the eye angles (head_weight).
 *   5. Blinks: eyelid opening per eye; while an eye is closed it is ignored,
 *      while both are closed the gaze is held (no blink jumps).
 *   6. Smoothing: One-Euro filter on yaw/pitch (min_cutoff, beta); pitch is
 *      smoothed extra (pitch_smoothing) and has a small dead zone. Vertical
 *      eye angle mixes the iris position with the eyelid opening relative to
 *      the resting opening (lid_weight); it holds only when the lids are
 *      nearly shut.
 *   7. Auto calibration: the average eye/head position and lid opening over
 *      the first auto_calibrate_time seconds become 'straight ahead'; later
 *      the baseline follows slowly (auto_follow), only while looking near
 *      the center. Pressing calibrate still sets it instantly.
 *   8. Calibration: 'calibrate' while looking at the screen center stores the
 *      per-person offsets (like the original's center calibration).
 *   8. Distance: approximate camera distance from the iris size (11.7 mm).
 *
 * Outputs:
 *   0 "image" : input frame with optional markers (eyelids, irises, gaze, HUD).
 *   1 "gaze"  : list (type "gaze"), one entry per tracked person:
 *                 id, x, y (= gaze point on screen 0..1), yaw, pitch (deg),
 *                 eye_yaw, eye_pitch, head_yaw, head_pitch (deg),
 *                 left_open, right_open (eyelid opening ratio), blink (0/1),
 *                 blinks (count), distance_cm (approx.), calibrated,
 *                 face box + iris positions (normalized 0..1, same names as
 *                 MultiPersonTracker: face_x, face_y, width, height,
 *                 left_eye_x/_y, right_eye_x/_y), frame_width, frame_height.
 *   2 "source": clean input frame matching the data.
 */

#include <assert.h>
#include <cmath>
#include <algorithm>
#include <opencv2/core/utils/logger.hpp>
#include "EyeTracker2Module.h"
#include "../Log.h"
#include "../Utils.h"

namespace mantle {

MODULE_DECLARE(EyeTracker2, "native",
               "Landmark-based eye tracker (v2): YuNet faces + MediaPipe iris landmarks give precise iris centers and eyelids. Gaze = iris "
               "relative to the eye corners plus head pose, with blink handling and One-Euro smoothing. Use alone or with FaceDetector on "
               "its 'faces' input; set 'calibrate' while looking at the screen center.");
MODULE_CLASSIFY(EyeTracker2, "tracking", "onnx", "eyes");

static void et2_model_changed(Property *property, void *userdata) {
  assert(userdata != nullptr);
  static_cast<EyeTracker2Module *>(userdata)->requestModelReload();
}

static inline double clampd(double v, double lo, double hi) { return std::max(lo, std::min(hi, v)); }
static inline double deg(double r) { return r * 180.0 / CV_PI; }

double EyeTracker2Module::OneEuro::filter(double v, double rate, double min_cutoff, double beta, double d_cutoff) {
  auto alpha = [rate](double cutoff) {
    double tau = 1.0 / (2 * CV_PI * cutoff);
    return 1.0 / (1.0 + tau * rate);
  };
  if(!this->init) {
    this->init = true;
    this->x = v;
    this->dx = 0;
    return v;
  }
  double d = (v - this->x) * rate;
  double ad = alpha(d_cutoff);
  this->dx = ad * d + (1 - ad) * this->dx;
  double a = alpha(min_cutoff + beta * std::fabs(this->dx));
  this->x = a * v + (1 - a) * this->x;
  return this->x;
}

EyeTracker2Module::EyeTracker2Module() : FaceTrackerBase(true) {
  MODULE_INIT();
  this->models_loaded = false;

  this->output_data = new DataStream("gaze");
  this->declareOutput(
      1, &this->output_data,
      new DataStreamInfo(
          "gaze", "gaze",
          "Per person: gaze point x, y (0..1), yaw/pitch, eye + head angles, eyelid opening, blinks, distance, face/iris positions"));
  this->output_source = new DataStream("cv::Mat");
  this->declareOutput(2, &this->output_source,
                      new DataStreamInfo("source", "cv::Mat", "Clean input frame (3-channel BGR) matching the gaze data"));

  // base-class properties that don't apply here
  delete this->properties["iris_threshold"];
  this->properties.erase("iris_threshold");
  delete this->properties["eye_radius"];
  this->properties.erase("eye_radius");
  delete this->properties["filter_length"];
  this->properties.erase("filter_length");
  this->properties["face_source"]->setChoices("auto;haar");
  this->properties["face_source"]->set(std::string("auto"));
  // (description: auto = 'faces' input if connected, else internal YuNet)

  this->properties["max_people"] = new Property(2, "Maximum people tracked (each costs ~8 ms per frame)");
  this->properties["max_people"]->setMin(1);
  this->properties["max_people"]->setMax(16);

  this->properties["iris_model"] = new Property("data/models/iris_landmark.tflite", "MediaPipe iris landmark model (TFLite)");
  this->properties["iris_model"]->addCallback(et2_model_changed, this);
  this->properties["face_model"] =
      new Property("data/models/face_detection_yunet_2023mar.onnx", "YuNet face model, used when no 'faces' input is connected");
  this->properties["face_model"]->addCallback(et2_model_changed, this);
  this->properties["detect_width"] = new Property(320, "Internal face detection runs on a copy this wide (px)");

  this->properties["eye_gain_x"] = new Property(1.0, "Scale of horizontal eye rotation (tune with yaw_range)");
  this->properties["eye_gain_y"] = new Property(1.0, "Scale of vertical eye rotation");
  this->properties["auto_calibrate"] = new Property(true,
                                                    "Measure each person's resting gaze during the first seconds and use it as 'straight "
                                                    "ahead' (no need to press calibrate); then follow slow changes");
  this->properties["auto_calibrate_time"] = new Property(1.5, "Seconds of samples collected before the automatic baseline is set");
  this->properties["auto_follow"] =
      new Property(30.0, "After auto calibration, seconds over which the baseline follows the average gaze (0 = fixed)");
  this->properties["lid_weight"] =
      new Property(1.0, "Vertical: how much the eyelid opening counts (lids open when looking up, close when looking down; 0 = iris only)");
  this->properties["pitch_deadzone"] = new Property(0.5, "Vertical: ignore eye movements smaller than this (deg), it hides eyelid noise");
  this->properties["pitch_smoothing"] = new Property(1.5, "Vertical gaze is smoothed this much more than horizontal (1 = same)");
  this->properties["head_weight"] =
      new Property(0.5, "How much estimated head turning adds to gaze (0 = eyes only; head estimate is noisy)");
  this->properties["blink_threshold"] = new Property(0.16, "Eyelid opening (fraction of eye width) below which an eye counts as closed");
  this->properties["min_cutoff"] = new Property(1.0, "Gaze smoothing at rest (Hz; lower = steadier)");
  this->properties["beta"] = new Property(0.02, "Gaze smoothing speed response (higher = less lag on fast moves)");
  this->properties["camera_hfov"] = new Property(60.0, "Camera horizontal field of view in degrees (for distance)");

  this->properties["yaw_range"]->set(20.0);
  this->properties["pitch_range"]->set(15.0);
}

EyeTracker2Module::~EyeTracker2Module() {}

void EyeTracker2Module::stop() {
  FaceTrackerBase::stop();
  this->state.clear();
}

Face::TrackerConfig EyeTracker2Module::readConfig() {
  Face::TrackerConfig c;
  c.max_people = this->property("max_people").asInteger();
  c.min_face_size = this->property("min_face_size").asInteger();
  c.max_missed = this->property("max_missed").asInteger();
  c.smoothing = this->property("smoothing").asDouble();
  c.track_eyes = false;  // eyes are handled here with landmarks
  c.mirror = this->property("mirror").asBool();
  c.yaw_range = this->property("yaw_range").asDouble();
  c.pitch_range = this->property("pitch_range").asDouble();
  return c;
}

void EyeTracker2Module::loadModels() {
  this->models_loaded = true;
  std::string im = this->property("iris_model").asString();
  try {
    this->iris_net = cv::dnn::readNet(Utils::resolvePath(im));
  } catch(cv::Exception &e) {
    this->iris_net = cv::dnn::Net();
    LOGM(MANTLE_ERROR, "unable to load iris model " << im << ": " << e.what());
    this->setError("Unable to load iris landmark model");
  }
  std::string fm = this->property("face_model").asString();
  this->yunet.release();
  this->yunet_size = cv::Size();
  try {
    // FaceDetectorYN sets a dnn target internally: OpenCV 5 warns about it on every create
    cv::utils::logging::LogLevel lvl = cv::utils::logging::setLogLevel(cv::utils::logging::LOG_LEVEL_ERROR);
    this->yunet = cv::FaceDetectorYN::create(fm, "", cv::Size(320, 320), 0.6f, 0.3f, 5000);
    cv::utils::logging::setLogLevel(lvl);
  } catch(cv::Exception &e) {
    this->yunet.release();
    LOGM(MANTLE_WARNING, "unable to load face model " << fm << ": " << e.what());
  }
}

bool EyeTracker2Module::detectFaces(const cv::Mat &color, std::vector<Face::ExternalFace> &out) {
  if(!this->models_loaded) this->loadModels();
  if(this->yunet.empty()) return false;
  int dw = this->property("detect_width").asInteger();
  double scale = (dw > 0 && dw < color.cols) ? (double)dw / color.cols : 1.0;
  cv::Mat small;
  if(scale < 1.0)
    cv::resize(color, small, cv::Size(), scale, scale, cv::INTER_AREA);
  else
    small = color;
  if(small.size() != this->yunet_size) {
    this->yunet->setInputSize(small.size());
    this->yunet_size = small.size();
  }
  cv::Mat det;
  try {
    this->yunet->detect(small, det);
  } catch(cv::Exception &e) { return false; }
  float inv = (float)(1.0 / scale);
  for(int i = 0; i < det.rows; i++) {
    const float *r = det.ptr<float>(i);
    Face::ExternalFace f;
    f.box = cv::Rect2f(r[0] * inv, r[1] * inv, r[2] * inv, r[3] * inv);
    cv::Point2f e1(r[4] * inv, r[5] * inv), e2(r[6] * inv, r[7] * inv);
    cv::Point2f m1(r[10] * inv, r[11] * inv), m2(r[12] * inv, r[13] * inv);
    f.has_eyes = true;
    f.eye[0] = e1.x <= e2.x ? e1 : e2;
    f.eye[1] = e1.x <= e2.x ? e2 : e1;
    f.has_nose = true;
    f.nose = cv::Point2f(r[8] * inv, r[9] * inv);
    f.mouth[0] = m1.x <= m2.x ? m1 : m2;
    f.mouth[1] = m1.x <= m2.x ? m2 : m1;
    out.push_back(f);
  }
  return true;
}

// Crop one eye like MediaPipe and run the iris landmark model.
bool EyeTracker2Module::runEye(const cv::Mat &color, cv::Point2f center, float angle_deg, float side, bool flip, EyeLM &out) {
  if(this->iris_net.empty() || side < 8) return false;
  cv::Mat M = cv::getRotationMatrix2D(center, angle_deg, 64.0 / side);
  M.at<double>(0, 2) += 32 - center.x;
  M.at<double>(1, 2) += 32 - center.y;
  cv::Mat crop;
  cv::warpAffine(color, crop, M, cv::Size(64, 64), cv::INTER_LINEAR, cv::BORDER_REPLICATE);
  if(flip) cv::flip(crop, crop, 1);

  cv::Mat blob = cv::dnn::blobFromImage(crop, 1.0 / 255.0, cv::Size(64, 64), cv::Scalar(), true, false);
  cv::Mat iris, contour;
  try {
    this->iris_net.setInput(blob);
    iris = this->iris_net.forward("output_iris").reshape(1, 5).clone();
    this->iris_net.setInput(blob);
    contour = this->iris_net.forward("output_eyes_contours_and_brows").reshape(1, 71).clone();
  } catch(cv::Exception &e) {
    LOGM(MANTLE_ERROR, "iris model failed: " << e.what());
    return false;
  }

  cv::Mat Mi;
  cv::invertAffineTransform(M, Mi);
  auto toImage = [&](float x, float y) {
    if(flip) x = 64.f - x;
    return cv::Point2f((float)(Mi.at<double>(0, 0) * x + Mi.at<double>(0, 1) * y + Mi.at<double>(0, 2)),
                       (float)(Mi.at<double>(1, 0) * x + Mi.at<double>(1, 1) * y + Mi.at<double>(1, 2)));
  };

  out.iris = toImage(iris.at<float>(0, 0), iris.at<float>(0, 1));
  float r = 0;
  for(int j = 1; j < 5; j++) r += (float)cv::norm(toImage(iris.at<float>(j, 0), iris.at<float>(j, 1)) - out.iris);
  out.iris_r = r / 4;

  out.contour.clear();
  for(int j = 0; j < 16; j++) out.contour.push_back(toImage(contour.at<float>(j, 0), contour.at<float>(j, 1)));
  cv::Point2f c0 = out.contour[0], c8 = out.contour[8];
  out.corner[0] = c0.x <= c8.x ? c0 : c8;
  out.corner[1] = c0.x <= c8.x ? c8 : c0;
  float w = (float)cv::norm(out.corner[1] - out.corner[0]);
  out.aperture = w > 1 ? (float)cv::norm(out.contour[12] - out.contour[4]) / w : 0.f;
  out.valid = w > 1;
  return out.valid;
}

void EyeTracker2Module::postTrack(const cv::Mat &color, const cv::Mat &gray, const Face::TrackerConfig &cfg, bool calibrate,
                                  const std::vector<Face::ExternalFace> *ext) {
  if(!this->models_loaded) this->loadModels();

  double gx = this->property("eye_gain_x").asDouble();
  double gy = this->property("eye_gain_y").asDouble();
  double head_w = this->property("head_weight").asDouble();
  double blink_th = this->property("blink_threshold").asDouble();
  double min_cutoff = this->property("min_cutoff").asDouble();
  double beta = this->property("beta").asDouble();
  double hfov = clampd(this->property("camera_hfov").asDouble(), 10, 170);
  double focal = color.cols / 2.0 / std::tan(hfov / 2 * CV_PI / 180.0);
  int64 now = cv::getTickCount();

  // forget state of people no longer tracked
  for(std::map<int, PersonState>::iterator it = this->state.begin(); it != this->state.end();) {
    bool alive = false;
    for(size_t i = 0; i < this->tracker.people.size() && !alive; i++) alive = this->tracker.people[i].id == it->first;
    if(alive)
      ++it;
    else
      this->state.erase(it++);
  }

  for(size_t pi = 0; pi < this->tracker.people.size(); pi++) {
    Face::TrackedFace &p = this->tracker.people[pi];
    PersonState &st = this->state[p.id];
    if(!p.visible()) continue;  // hold everything while briefly lost

    const Face::ExternalFace *e = (ext && p.det >= 0 && p.det < (int)ext->size()) ? &(*ext)[p.det] : nullptr;
    const cv::Rect2f &f = p.rect;
    if(e && e->has_nose) {
      st.has_lm = true;
      st.nose = e->nose;
      st.mouth[0] = e->mouth[0];
      st.mouth[1] = e->mouth[1];
    }
    cv::Point2f eye_lm[2];
    if(e && e->has_eyes) {
      eye_lm[0] = e->eye[0];
      eye_lm[1] = e->eye[1];
    } else {
      eye_lm[0] = cv::Point2f(f.x + f.width * 0.30f, f.y + f.height * 0.40f);
      eye_lm[1] = cv::Point2f(f.x + f.width * 0.70f, f.y + f.height * 0.40f);
    }
    float d = (float)cv::norm(eye_lm[1] - eye_lm[0]);
    float angle = (float)deg(std::atan2(eye_lm[1].y - eye_lm[0].y, eye_lm[1].x - eye_lm[0].x));
    float side = 1.2f * d;

    // --- eyes
    int open_eyes = 0;
    double ex = 0, ey = 0, ap = 0;
    for(int i = 0; i < 2; i++) {
      EyeLM &lm = st.eye[i];
      // crop at this frame's detected eye position: any lag puts the eye
      // off-center in the crop, which biases the landmark model
      lm.crop_center = eye_lm[i];
      lm.has_center = true;

      EyeLM res = lm;
      if(!this->runEye(color, lm.crop_center, angle, side, i == 1, res)) {
        lm.valid = false;
        p.iris_valid[i] = false;
        p.eye_contour[i].clear();
        continue;
      }
      lm.valid = true;
      lm.iris = res.iris;
      lm.iris_r = res.iris_r;
      lm.corner[0] = res.corner[0];
      lm.corner[1] = res.corner[1];
      lm.contour = res.contour;
      lm.aperture = res.aperture;

      bool closed = lm.aperture < blink_th;
      p.eye_closed[i] = closed;
      p.iris[i] = lm.iris;
      p.iris_valid[i] = true;
      p.iris_radius[i] = lm.iris_r;
      p.eye_contour[i] = lm.contour;
      p.eye_box[i] = cv::boundingRect(lm.contour);
      if(closed) continue;

      // iris relative to the eye corners, in eye widths (head-motion invariant)
      cv::Point2f mid = (lm.corner[0] + lm.corner[1]) * 0.5f;
      cv::Point2f u = lm.corner[1] - lm.corner[0];
      float w = (float)cv::norm(u);
      u *= 1.f / w;
      cv::Point2f v(-u.y, u.x);  // points down in the image
      cv::Point2f rel = lm.iris - mid;
      ex += rel.dot(u) / w;
      ey += rel.dot(v) / w;
      ap += lm.aperture;
      open_eyes++;
    }
    p.eyes = open_eyes;

    // --- head pose from nose / eyes / mouth (rough; calibration removes the bias)
    if(e && e->has_nose && d > 1) {
      cv::Point2f u = (eye_lm[1] - eye_lm[0]) * (1.f / d);
      cv::Point2f v(-u.y, u.x);
      cv::Point2f em = (eye_lm[0] + eye_lm[1]) * 0.5f;
      cv::Point2f mm = (e->mouth[0] + e->mouth[1]) * 0.5f;
      cv::Point2f mid_line = (em + mm) * 0.5f;
      double nx = (e->nose - mid_line).dot(u) / d;                                // nose sideways offset
      double t = (e->nose - em).dot(v) / std::max(1.f, (float)(mm - em).dot(v));  // nose height between eyes and mouth
      // 5-point head pose is noisy: filter it more strongly than the eyes
      double hrate = 30.0;
      st.head_yaw = st.f_head_yaw.filter(deg(std::asin(clampd(nx / 0.55, -1, 1))), hrate, 0.3, 0.005);
      st.head_pitch = st.f_head_pitch.filter(deg(std::asin(clampd((0.5 - t) * 2.2, -1, 1))), hrate, 0.3, 0.005);
    }

    // --- distance from iris size (human iris ~11.7 mm)
    float ir = 0;
    int nir = 0;
    for(int i = 0; i < 2; i++)
      if(p.iris_valid[i] && !p.eye_closed[i]) {
        ir += p.iris_radius[i];
        nir++;
      }
    if(nir > 0 && ir > 0.5f) {
      double dist = focal * 1.17 / (2.0 * ir / nir);
      st.distance_cm = st.distance_cm > 0 ? st.distance_cm * 0.9 + dist * 0.1 : dist;
    }

    // --- blinks: hold gaze while both eyes are closed
    bool blink = open_eyes == 0 && (p.iris_valid[0] || p.iris_valid[1]);
    if(blink && !st.blink) st.blinks++;
    st.blink = blink;
    if(open_eyes == 0) continue;
    ex /= open_eyes;
    ey /= open_eyes;
    ap /= open_eyes;

    double dt = st.last_tick ? (now - st.last_tick) / cv::getTickFrequency() : 1.0 / 30;
    dt = clampd(dt, 1e-3, 0.5);
    double rate = 1.0 / dt;
    st.last_tick = now;

    if(calibrate) {
      st.eye_x0 = ex;
      st.eye_y0 = ey;
      st.ap0 = ap;
      st.head_yaw0 = st.head_yaw;
      st.head_pitch0 = st.head_pitch;
      st.calibrated = true;
      st.auto_done = true;
      st.f_yaw = OneEuro();
      st.f_pitch = OneEuro();
    } else if(this->property("auto_calibrate").asBool() && !st.blink) {
      // a person usually looks roughly at the screen/camera: their average
      // eye position is a good 'straight ahead'. Collect, then follow slowly.
      double cal_time = std::max(0.2, this->property("auto_calibrate_time").asDouble());
      if(!st.auto_done) {
        st.auto_t += dt;
        st.auto_n += 1;
        st.auto_ex += ex;
        st.auto_ey += ey;
        st.auto_ap += ap;
        st.auto_hy += st.head_yaw;
        st.auto_hp += st.head_pitch;
        st.eye_x0 = st.auto_ex / st.auto_n;
        st.eye_y0 = st.auto_ey / st.auto_n;
        st.ap0 = st.auto_ap / st.auto_n;
        st.head_yaw0 = st.auto_hy / st.auto_n;
        st.head_pitch0 = st.auto_hp / st.auto_n;
        if(st.auto_t >= cal_time) {
          st.auto_done = true;
          st.calibrated = true;
          st.f_yaw = OneEuro();
          st.f_pitch = OneEuro();
        }
      } else {
        double follow = this->property("auto_follow").asDouble();
        if(follow > 0) {
          // only correct drift while looking near the center, so a
          // deliberate look up/down/aside is not slowly cancelled
          double off2 = st.yaw * st.yaw + st.pitch * st.pitch;
          double k = (1.0 - std::exp(-dt / follow)) * std::exp(-off2 / (2 * 6.0 * 6.0));
          st.eye_x0 += (ex - st.eye_x0) * k;
          st.eye_y0 += (ey - st.eye_y0) * k;
          st.ap0 += (ap - st.ap0) * k;
          st.head_yaw0 += (st.head_yaw - st.head_yaw0) * k;
          st.head_pitch0 += (st.head_pitch - st.head_pitch0) * k;
        }
      }
    }

    // eye rotation: iris travels ~0.4 eye widths per radian
    double eye_yaw = deg(std::asin(clampd(gx * (ex - st.eye_x0) / 0.4, -1, 1)));
    // vertical is the weak axis: the iris moves only ~0.05 eye widths, so
    // combine it with the eyelid opening, which follows the eye (wider when
    // looking up, narrower when looking down) relative to the resting opening.
    double iris_pitch = deg(std::asin(clampd(-gy * (ey - st.eye_y0) / 0.25, -1, 1)));
    double lid_pitch = 0;
    if(st.ap0 > 1e-3) lid_pitch = gy * 30.0 * clampd(ap / st.ap0 - 1.0, -0.8, 0.8);
    double lw = std::max(0.0, this->property("lid_weight").asDouble());
    double eye_pitch = (iris_pitch + lw * lid_pitch) / (1.0 + 0.5 * lw);
    // hold only when the lids are nearly shut (blink starting), not when
    // they drop because you look down; fade out tiny movements (dead zone)
    bool half_closed = ap < std::max(blink_th * 1.15, st.ap0 * 0.4);
    if(half_closed)
      eye_pitch = st.last_pitch_eye;
    else {
      double dz = this->property("pitch_deadzone").asDouble();
      if(dz > 0) eye_pitch *= eye_pitch * eye_pitch / (eye_pitch * eye_pitch + dz * dz);
      st.last_pitch_eye = eye_pitch;
    }
    // head pose only counts once a baseline exists (its raw bias is large)
    double head_k = (st.calibrated || st.auto_done) ? head_w : 0.0;
    double raw_yaw = eye_yaw + head_k * (st.head_yaw - st.head_yaw0);
    double raw_pitch = eye_pitch + head_k * (st.head_pitch - st.head_pitch0);

    double ps = std::max(1.0, this->property("pitch_smoothing").asDouble());
    st.yaw = st.f_yaw.filter(raw_yaw, rate, min_cutoff, beta);
    st.pitch = st.f_pitch.filter(raw_pitch, rate, min_cutoff / ps, beta / ps);
    st.has_gaze = true;

    // write results into the shared face record (drawing + publish)
    double yaw_out = cfg.mirror ? -st.yaw : st.yaw;
    p.yaw = yaw_out;
    p.pitch = st.pitch;
    double ry = st.yaw * CV_PI / 180, rp = st.pitch * CV_PI / 180;
    p.gaze = cv::Point3f((float)(std::sin(ry) * std::cos(rp)), (float)(-std::sin(rp)), (float)(std::cos(ry) * std::cos(rp)));
    p.has_gaze = true;
    p.calibrated = st.calibrated;
    Face::gazeToScreen(p.yaw, p.pitch, cfg.yaw_range, cfg.pitch_range, p.screen_x, p.screen_y);
    p.screen_trail.push_back(cv::Point2f((float)p.screen_x, (float)p.screen_y));
    while(p.screen_trail.size() > 16) p.screen_trail.pop_front();
  }
}

void EyeTracker2Module::publish(const std::vector<const Face::TrackedFace *> &people, const cv::Size &frame) {
  for(size_t i = 0; i < people.size(); i++) {
    const Face::TrackedFace &p = *people[i];
    std::map<int, PersonState>::iterator it = this->state.find(p.id);
    if(it == this->state.end() || !it->second.has_gaze) continue;
    const PersonState &st = it->second;
    DataGenericContainer *c = this->newContainer(p, frame);
    // x/y of a gaze entry = screen point (face center is face_x/face_y + width/height)
    delete c->properties["x"];
    delete c->properties["y"];
    c->properties["x"] = new Property(p.screen_x);
    c->properties["y"] = new Property(p.screen_y);
    delete c->properties["calibrated"];
    c->properties["calibrated"] = new Property(st.calibrated);
    c->properties["implements"] = new Property("pos,gaze,face");
    c->properties["eye_yaw"] = new Property((this->property("mirror").asBool() ? -1 : 1) *
                                            (st.yaw - this->property("head_weight").asDouble() * (st.head_yaw - st.head_yaw0)));
    c->properties["eye_pitch"] = new Property(st.pitch - this->property("head_weight").asDouble() * (st.head_pitch - st.head_pitch0));
    c->properties["head_yaw"] = new Property((this->property("mirror").asBool() ? -1 : 1) * (st.head_yaw - st.head_yaw0));
    c->properties["head_pitch"] = new Property(st.head_pitch - st.head_pitch0);
    c->properties["left_open"] = new Property((double)st.eye[0].aperture);
    c->properties["right_open"] = new Property((double)st.eye[1].aperture);
    c->properties["blink"] = new Property(st.blink);
    c->properties["blinks"] = new Property(st.blinks);
    c->properties["distance_cm"] = new Property(st.distance_cm);
    if(st.has_lm) {
      // nose / mouth from the face detector, for effect modules downstream
      c->properties["nose_x"] = new Property(st.nose.x / frame.width);
      c->properties["nose_y"] = new Property(st.nose.y / frame.height);
      c->properties["mouth_left_x"] = new Property(st.mouth[0].x / frame.width);
      c->properties["mouth_left_y"] = new Property(st.mouth[0].y / frame.height);
      c->properties["mouth_right_x"] = new Property(st.mouth[1].x / frame.width);
      c->properties["mouth_right_y"] = new Property(st.mouth[1].y / frame.height);
    }
    this->data.push_back(c);
  }
}

}  // namespace mantle

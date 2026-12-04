#pragma once

#include <map>
#include "FaceTrackerBase.h"
#include <opencv2/dnn.hpp>
#include <opencv2/objdetect/face.hpp>

namespace mantle {

/*
 * EyeTracker v2: landmark-based eye tracking.
 * Faces from FaceDetector (or an internal YuNet), irises + eyelids from the
 * MediaPipe iris landmark model, gaze from the iris position relative to the
 * eye corners plus a head-pose estimate. See EyeTracker2Module.cpp.
 */
class EyeTracker2Module : public FaceTrackerBase {
 public:
  EyeTracker2Module();
  virtual ~EyeTracker2Module();
  virtual void stop();

  void requestModelReload() { this->models_loaded = false; }

 protected:
  // One-Euro filter (Casiez et al. 2012): low jitter when still, low lag when moving
  struct OneEuro {
    bool init = false;
    double x = 0, dx = 0;
    double filter(double v, double rate, double min_cutoff, double beta, double d_cutoff = 1.0);
  };

  struct EyeLM {
    bool valid = false;
    cv::Point2f iris;                  // iris center, image px
    float iris_r = 0;                  // iris radius, image px
    cv::Point2f corner[2];             // eye corners, [0] = image left
    std::vector<cv::Point2f> contour;  // 16-point eyelid outline
    float aperture = 0;                // lid opening / eye width
    cv::Point2f crop_center;           // smoothed crop center for the next frame
    bool has_center = false;
  };

  struct PersonState {
    EyeLM eye[2];
    OneEuro f_yaw, f_pitch, f_head_yaw, f_head_pitch;
    bool calibrated = false;
    double eye_x0 = 0, eye_y0 = 0, head_yaw0 = 0, head_pitch0 = 0;
    // auto calibration: resting position collected over the first seconds, then followed slowly
    double auto_t = 0, auto_n = 0, auto_ex = 0, auto_ey = 0, auto_hy = 0, auto_hp = 0, auto_ap = 0;
    double ap0 = 0;  // resting eyelid opening (baseline)
    bool auto_done = false;
    double last_pitch_eye = 0;
    bool has_lm = false;
    cv::Point2f nose, mouth[2];  // from the external face detector, passed through in the gaze output
    double head_yaw = 0, head_pitch = 0;
    double yaw = 0, pitch = 0;  // filtered combined gaze (deg, image-right/up positive)
    bool has_gaze = false;
    bool blink = false;
    int blinks = 0;
    double distance_cm = 0;
    int64 last_tick = 0;
  };

  virtual Face::TrackerConfig readConfig();
  virtual bool detectFaces(const cv::Mat &color, std::vector<Face::ExternalFace> &out);
  virtual void postTrack(const cv::Mat &color, const cv::Mat &gray, const Face::TrackerConfig &cfg, bool calibrate,
                         const std::vector<Face::ExternalFace> *ext);
  virtual void publish(const std::vector<const Face::TrackedFace *> &people, const cv::Size &frame);
  virtual std::string markerTitle() { return "Eye tracker 2"; }

  void loadModels();
  bool runEye(const cv::Mat &color, cv::Point2f center, float angle_deg, float side, bool flip, EyeLM &out);

  bool models_loaded;
  cv::dnn::Net iris_net;
  cv::Ptr<cv::FaceDetectorYN> yunet;
  cv::Size yunet_size;
  std::map<int, PersonState> state;

  MODULE_INTERNALS();
};

}  // namespace mantle

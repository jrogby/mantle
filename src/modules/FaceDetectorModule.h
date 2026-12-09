#pragma once

#include "ModelSettings.h"

#include <vector>
#include "../DataGenericContainer.h"
#include "ImageFilterModule.h"
#include <opencv2/objdetect/face.hpp>
#include "OnnxModel.h"

namespace mantle {

/*
 * Fast multi-face detector (YuNet or SCRFD CNN via ONNX Runtime/CoreML or OpenCV) with 5 facial
 * landmarks per face. Feeds EyeTracker / MultiPersonTracker through their
 * "faces" input. See FaceDetectorModule.cpp for outputs and fields.
 */
class FaceDetectorModule : public ImageFilterModule {
 public:
  virtual std::string infoText();
  FaceDetectorModule();
  virtual ~FaceDetectorModule();
  virtual void stop();

  void requestModelReload() { this->model_loaded = false; }
  void applyPreset();

 protected:
  ModelSettings msettings;  // per-model memory + profile (data/models/<model>.json)
  struct Face {
    int id;
    int age;
    int missed;
    float score;
    cv::Rect2f box;         // smoothed, full-resolution pixels
    cv::Point2f lm[5];      // smoothed (for markers): eye (image-left), eye (image-right), nose, mouth L, mouth R
    cv::Point2f lm_raw[5];  // this frame's landmarks (published: no lag for eye crops)
    cv::Point2f lm_pub[5];  // published landmarks: lm_raw through the One-Euro filter (landmark_smoothing)
    float lm_speed = 0;     // filtered landmark speed, face widths per second
    bool pub_init = false;
  };
  void filterLandmarks(Face &f, double dt);
  int64 last_tick = 0;
  long last_seq = 0;  // frame number of the previous image (loop/seek detection)

  void applyFilter(cv::Mat &image);
  virtual std::string statusText();
  // raw Nx15 detections on 'img' (see detectOnnx), empty if none
  void detectRaw(const cv::Mat &img, cv::Mat &out);
  void loadModel();
  void clearFaces();
  void track(const std::vector<Face> &detections);
  // YuNet / SCRFD through OnnxModel: same Nx15 rows as cv::FaceDetectorYN::detect
  // (x, y, w, h, 5 landmarks x/y, score), in the coordinates of 'img'
  void detectOnnx(const cv::Mat &img, cv::Mat &out);
  void decodeYuNet(std::map<std::string, cv::Mat> &o, int S, double s, float score_th, std::vector<cv::Rect2d> &boxes,
                   std::vector<float> &scores, std::vector<std::vector<float> > &rows);
  void decodeScrfd(std::map<std::string, cv::Mat> &o, int S, double s, float score_th, std::vector<cv::Rect2d> &boxes,
                   std::vector<float> &scores, std::vector<std::vector<float> > &rows);

  cv::Ptr<cv::FaceDetectorYN> detector;  // backend "opencv"
  OnnxModel net;                         // YuNet on other backends, SCRFD always
  bool model_loaded;
  cv::Size detector_size;
  std::vector<Face> tracked;
  int next_id;
  int rot_angle;
  unsigned rot_frame;  // frames since start, for periodic angle rescans  // auto_rotate: angle (deg, clockwise) that last found faces

  DataGenericList faces;
  DataStream *output_faces;
  DataStream *output_source;
  DataStream *output_mask;
  cv::Mat source;
  cv::Mat mask;

  MODULE_INTERNALS();
};

}  // namespace mantle

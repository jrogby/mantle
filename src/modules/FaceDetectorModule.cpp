/*
 * Fast multi-face detector: YuNet (Wu, Peng & Yu 2023; model MIT License,
 * Copyright (c) 2020 Shiqi Yu, from opencv_zoo) through OpenCV's
 * cv::FaceDetectorYN. Handles several faces, turned/tilted heads and partial
 * occlusion far better than Haar cascades, at a few ms per frame (detection
 * runs on a downscaled copy, see detect_width).
 *
 * Each face gets a persistent ID (greedy IoU matching) and lightly smoothed
 * box/landmarks, so it can drive EyeTracker / MultiPersonTracker directly:
 * connect "faces" -> tracker input "faces" and "source" -> tracker input
 * "image". Faces are pushed before the source frame, so the tracker always
 * receives the face data that belongs to the frame it processes.
 *
 * Outputs:
 *   0 "image"  : input frame with optional markers (box, landmarks, ID).
 *   1 "faces"  : list (type "face"), one entry per face, normalized 0..1:
 *                  id, age, score
 *                  x, y, width, height         face center and size
 *                  face_x, face_y              face top-left
 *                  left_eye_x/_y, right_eye_x/_y   eye centers (image left/right)
 *                  nose_x/_y, mouth_left_x/_y, mouth_right_x/_y
 *                  landmarks = 1, frame_width, frame_height (px)
 *   2 "source" : clean input frame (BGR) matching the face data.
 *   3 "mask"   : 1-channel segmentation mask, 255 inside faces (ellipse or box).
 */

#include <assert.h>
#include <algorithm>
#include <cmath>
#include "FaceDetectorModule.h"
#include "FaceUtils.h"
#include <opencv2/core/utils/logger.hpp>
#include <opencv2/dnn.hpp>
#include "../Log.h"

namespace mantle {

MODULE_DECLARE(FaceDetector, "native",
               "Fast CNN face detector (YuNet): finds multiple faces, including turned or tilted heads, with 5 landmarks each (eyes, nose, "
               "mouth corners) and persistent IDs. Outputs face data for EyeTracker/MultiPersonTracker ('faces' input), the clean source "
               "frame and a face segmentation mask.");

struct DetectorPreset {
  const char *name, *model, *type;
  int size;
  double score;
};

static const DetectorPreset PRESETS[] = {
    {"yunet", "data/models/face_detection_yunet_2023mar.onnx", "yunet", 640, 0.6},
    {"scrfd_640", "data/models/face_detection_scrfd_640.onnx", "scrfd", 640, 0.5},
    {"scrfd_320", "data/models/face_detection_scrfd_320.onnx", "scrfd", 320, 0.5},
    {"scrfd_160", "data/models/face_detection_scrfd_160.onnx", "scrfd", 160, 0.5},
};

static void fd_preset_changed(Property *property, void *userdata) {
  assert(userdata != nullptr);
  static_cast<FaceDetectorModule *>(userdata)->applyPreset();
}

static void fd_model_changed(Property *property, void *userdata) {
  assert(userdata != nullptr);
  static_cast<FaceDetectorModule *>(userdata)->requestModelReload();
}

FaceDetectorModule::FaceDetectorModule() : ImageFilterModule(), msettings(this, {"score_threshold", "nms_threshold"}) {
  MODULE_INIT();
  this->property("use_thread").set(true);  // CNN: run in parallel by default

  this->model_loaded = false;
  this->next_id = 1;
  this->rot_angle = 0;
  this->rot_frame = 0;

  if(this->input_infos.count(0)) this->input_infos[0]->setDescription("Camera image: color (3-channel BGR) or grayscale, 8-bit");
  if(this->output_infos.count(0)) this->output_infos[0]->setDescription("Input image with face boxes and landmarks drawn on top (BGR)");

  this->output_faces = new DataStream("face");
  this->declareOutput(
      1, &this->output_faces,
      new DataStreamInfo("faces", "face", "One entry per face: id, score, box, eye/nose/mouth landmarks (normalized 0..1)"));
  this->output_source = new DataStream("cv::Mat");
  this->declareOutput(
      2, &this->output_source,
      new DataStreamInfo("source", "cv::Mat",
                         "Clean input frame (3-channel BGR) in sync with 'faces' - feed this to the tracker's image input"));
  this->output_mask = new DataStream("cv::Mat");
  this->declareOutput(3, &this->output_mask, new DataStreamInfo("mask", "cv::Mat", "Face segmentation mask (1-channel, 255 inside faces)"));

  this->properties["detector"] =
      new Property("yunet",
                   "Face detector model. yunet: fast, the default. scrfd_*: SCRFD-10G, more accurate on small or "
                   "turned faces, slower (scrfd_320 fails to load with ONNX Runtime 1.32). custom: your own ONNX file. "
                   "Speed: yunet runs far above video rate; scrfd_640 costs several times more, smaller scrfd inputs less");
  this->properties["detector"]->setChoices("yunet;scrfd_640;scrfd_320;scrfd_160;custom");
  this->properties["model"] =
      new Property("data/models/face_detection_yunet_2023mar.onnx",
                   "Your ONNX face detector (YuNet or SCRFD format); set its type and input size under Custom model input");
  this->properties["model"]->addCallback(fd_model_changed, this);
  this->properties["model_type"] = new Property("yunet", "Output format of the model");
  this->properties["model_type"]->setChoices("yunet;scrfd");
  this->properties["model_type"]->addCallback(fd_model_changed, this);
  this->properties["input_size"] = new Property(640, "Fixed square input size of the model (px)");
  this->properties["input_size"]->setMin(32);
  this->properties["input_size"]->setMax(2048);
  this->properties["backend"] = new Property("coreml", OnnxModel::backendHelp());
  this->properties["backend"]->setChoices(OnnxModel::backendChoices());
  this->properties["backend"]->addCallback(fd_model_changed, this);
  this->properties["model_info"] = new Property("", "Loaded model: its inputs (from the file), inference engine and load time");
  this->properties["model_info"]->setReadOnly(true);
  this->properties["detector"]->addCallback(fd_preset_changed, this);
  this->properties["score_threshold"] = new Property(0.6, "Minimum confidence 0..1 for a face (lower finds more, with more false faces)");
  this->properties["score_threshold"]->addCallback(fd_model_changed, this);
  this->properties["nms_threshold"] = new Property(0.3, "Overlap above which duplicate detections are merged");
  this->properties["nms_threshold"]->addCallback(fd_model_changed, this);
  this->properties["max_faces"] = new Property(2, "Maximum number of faces reported");
  this->properties["max_faces"]->setMin(1);
  this->properties["max_faces"]->setMax(32);
  this->properties["detect_width"] = new Property(320,
                                                  "Backend opencv: run detection on a copy this wide (px) for speed, 0 = full resolution. "
                                                  "ONNX Runtime backends always use the model's fixed 640x640 input");
  this->properties["detect_width"]->setMin(0);
  this->properties["detect_width"]->setMax(1920);

  this->properties["smoothing"] =
      new Property(0.4,
                   "Steadies the face box: the drawn markers, the 'mask' output and modules that use the box (eye trackers). The face "
                   "modules (swap, restore, mask) align on the landmarks instead: see Landmark smoothing. Raise it if markers or the mask "
                   "jitter; 0 = raw boxes, 0.9 = very smooth (large moves are still followed at once). Speed: no cost");
  this->properties["smoothing"]->setLabel("Box smoothing");
  this->properties["smoothing"]->setMin(0);
  this->properties["smoothing"]->setMax(1);
  this->properties["landmark_smoothing"] =
      new Property(0.5,
                   "Steadies the landmarks the face modules align with (One-Euro filter): strong smoothing while the head is still, little "
                   "while it moves, so jitter goes without much lag. Reduces flicker of swapped/restored faces, mostly around the eyes. "
                   "0 = raw landmarks of each frame, 1 = strongest. 0.5 suits most video; raise it if the eyes still flicker on "
                   "a steady head, lower it if a fast-moving face lags. Speed: no cost");
  this->properties["landmark_smoothing"]->setLabel("Landmark smoothing (face modules)");
  this->properties["landmark_smoothing"]->setMin(0);
  this->properties["landmark_smoothing"]->setMax(1);
  this->properties["max_missed"] =
      new Property(5,
                   "How many frames a face may go undetected (behind a hand, in a fast turn) and still come back as the same face, keeping "
                   "its ID and the swap/restore state that goes with it. Not reported while missing. Raise it if IDs change after short "
                   "occlusions; lower it if a face that left is mixed up with a new one. A video loop or seek starts tracking afresh");
  this->properties["max_missed"]->setLabel("Keep lost face (frames)");
  this->properties["max_missed"]->setMin(0);
  this->properties["max_missed"]->setMax(60);

  this->properties["mask_shape"] = new Property("ellipse", "Shape of each face in the mask output");
  this->properties["mask_shape"]->setChoices("ellipse;box");
  this->properties["mask_margin"] = new Property(0.1, "Grow each face region in the mask by this fraction");

  this->properties["auto_rotate"] =
      new Property("90s",
                   "When no face is found upright, retry on rotated copies: 90s = 90, 270, 180 deg "
                   "(sideways or upside-down video), all = also +-45 deg (steeply tilted heads). "
                   "The angle that worked is tried first on the next frames. Speed: each extra angle is one more detector run, "
                   "done every 30 frames and while no face is found");
  this->properties["auto_rotate"]->setChoices("off;90s;all");

  this->properties["markers"] = new Property(true, "Draw boxes/landmarks on the image output (off = clean image)");
  this->properties["show_landmarks"] = new Property(true, "Marker: eye, nose and mouth points");
  this->properties["show_labels"] = new Property(true, "Marker: ID and confidence label");
  this->setPropertyGroup("Model", {"backend", "detector", "model"});
  this->setPropertyGroup("Model settings", {"score_threshold", "nms_threshold"});
  this->setPropertyGroup("Tracking", {"max_faces", "auto_rotate", "landmark_smoothing", "smoothing", "max_missed"});
  this->setPropertyGroup("Mask", {"mask_shape", "mask_margin"});
  this->setPropertyGroup("Display", {"markers", "show_landmarks", "show_labels"});
  this->setPropertyGroup("Custom model input", {"model_type", "input_size"});
  this->setPropertyGroup("Advanced", {"detect_width"});
  this->setPropertyGroup("Internal", {"model_info"});
  this->setPropertyShowIf("detector=custom", {"model", "model_type", "input_size"});
  this->setPropertyShowIf("backend=opencv", {"detect_width"});
  this->msettings.attach();
}

FaceDetectorModule::~FaceDetectorModule() {
  this->clearFaces();
  delete this->output_faces;
  delete this->output_source;
  delete this->output_mask;
}

void FaceDetectorModule::stop() {
  ImageFilterModule::stop();
  this->tracked.clear();
}

void FaceDetectorModule::clearFaces() {
  for(DataGenericList::iterator it = this->faces.begin(); it != this->faces.end(); it++) delete (*it);
  this->faces.clear();
}

void FaceDetectorModule::applyPreset() {
  std::string name = this->property("detector").asString();
  for(size_t i = 0; i < sizeof(PRESETS) / sizeof(PRESETS[0]); i++) {
    const DetectorPreset &p = PRESETS[i];
    if(name != p.name) continue;
    this->property("model_type").set(std::string(p.type));
    this->property("input_size").set(p.size);
    // per-model values (threshold) after the switch, if none remembered
    this->property("model").set(std::string(p.model));
    if(!this->msettings.remembered("score_threshold")) this->property("score_threshold").set(p.score);
  }
  this->requestModelReload();
  this->msettings.presetPicked();
}

void FaceDetectorModule::loadModel() {
  this->model_loaded = true;
  this->detector.release();
  this->net.release();
  this->detector_size = cv::Size();
  std::string model = this->property("model").asString();
  std::string backend = this->property("backend").asString();
  bool yunet = this->property("model_type").asString() == "yunet";
  if(!yunet) {
    // SCRFD: OnnxModel on any backend (falls back to OpenCV dnn)
    if(!this->net.load(model, backend)) this->setError("Unable to load face detection model " + model + ": " + this->net.error());
    this->property("model_info").setInfo(this->net.describe());
    return;
  }
  if(backend != "opencv" && backend.compare(0, 6, "opencl") != 0 && backend.compare(0, 4, "cuda") != 0) {
    if(this->net.load(model, backend)) {
      this->property("model_info").setInfo(this->net.describe());
      return;
    }
    LOGM(MANTLE_WARNING, "YuNet with backend " << backend << " failed (" << this->net.error() << "): using OpenCV");
  }
  try {
    // FaceDetectorYN sets a dnn target internally: OpenCV 5 warns about it on every create
    cv::utils::logging::LogLevel lvl = cv::utils::logging::setLogLevel(cv::utils::logging::LOG_LEVEL_ERROR);
    this->detector = cv::FaceDetectorYN::create(model, "", cv::Size(320, 320), (float)this->property("score_threshold").asDouble(),
                                                (float)this->property("nms_threshold").asDouble(), 5000);
    cv::utils::logging::setLogLevel(lvl);
    if(backend.compare(0, 6, "opencl") == 0 || backend.compare(0, 4, "cuda") == 0)
      LOGM(MANTLE_WARNING, "backend " << backend << " not applied to cv::FaceDetectorYN: running on CPU");
  } catch(cv::Exception &e) {
    this->detector.release();
    LOGM(MANTLE_ERROR, "unable to load face model " << model << ": " << e.what());
  }
  if(this->detector.empty()) this->setError("Unable to load face detection model");
  this->property("model_info").setInfo(this->detector.empty() ? "" : "cv::FaceDetectorYN (OpenCV, CPU)");
}

void FaceDetectorModule::detectOnnx(const cv::Mat &img, cv::Mat &out) {
  // fixed square input: fit (down only) and pad right/bottom
  const int S = std::max(32, this->property("input_size").asInteger());
  double s = std::min(1.0, std::min((double)S / img.cols, (double)S / img.rows));
  cv::Mat canvas = cv::Mat::zeros(S, S, CV_8UC3), fit;
  if(s < 1.0)
    cv::resize(img, fit, cv::Size(), s, s, cv::INTER_AREA);
  else
    fit = img;
  fit.copyTo(canvas(cv::Rect(0, 0, fit.cols, fit.rows)));

  bool yunet = this->property("model_type").asString() == "yunet";
  cv::Mat blob =
      yunet ? cv::dnn::blobFromImage(canvas)                                                                    // BGR, 0..255
            : cv::dnn::blobFromImage(canvas, 1.0 / 128, canvas.size(), cv::Scalar(127.5, 127.5, 127.5), true);  // RGB, (x-127.5)/128
  std::map<std::string, cv::Mat> o = this->net.runAll({std::make_pair(std::string(), blob)});

  float score_th = (float)this->property("score_threshold").asDouble();
  float nms_th = (float)this->property("nms_threshold").asDouble();
  std::vector<cv::Rect2d> boxes;
  std::vector<float> scores;
  std::vector<std::vector<float> > rows;
  if(yunet)
    this->decodeYuNet(o, S, s, score_th, boxes, scores, rows);
  else
    this->decodeScrfd(o, S, s, score_th, boxes, scores, rows);

  std::vector<int> keep;
  cv::dnn::NMSBoxes(boxes, scores, score_th, nms_th, keep);
  out.create((int)keep.size(), 15, CV_32F);
  for(size_t i = 0; i < keep.size(); i++) std::copy(rows[keep[i]].begin(), rows[keep[i]].end(), out.ptr<float>((int)i));
}

void FaceDetectorModule::decodeYuNet(std::map<std::string, cv::Mat> &o, int S, double s, float score_th, std::vector<cv::Rect2d> &boxes,
                                     std::vector<float> &scores, std::vector<std::vector<float> > &rows) {
  const int strides[3] = {8, 16, 32};
  for(int k = 0; k < 3; k++) {
    int st = strides[k];
    std::string sfx = "_" + std::to_string(st);
    if(!o.count("cls" + sfx) || !o.count("obj" + sfx) || !o.count("bbox" + sfx) || !o.count("kps" + sfx))
      throw std::runtime_error("unexpected YuNet outputs (need cls/obj/bbox/kps_8/16/32)");
    const float *cls = o["cls" + sfx].ptr<float>(), *obj = o["obj" + sfx].ptr<float>();
    const float *bb = o["bbox" + sfx].ptr<float>(), *kp = o["kps" + sfx].ptr<float>();
    int cols = S / st, rows_n = S / st;
    for(int r = 0; r < rows_n; r++)
      for(int c = 0; c < cols; c++) {
        int i = r * cols + c;
        float cs = std::min(1.f, std::max(0.f, cls[i])), os = std::min(1.f, std::max(0.f, obj[i]));
        float score = std::sqrt(cs * os);
        if(score < score_th) continue;
        float cx = (c + bb[i * 4 + 0]) * st, cy = (r + bb[i * 4 + 1]) * st;
        float w = std::exp(bb[i * 4 + 2]) * st, h = std::exp(bb[i * 4 + 3]) * st;
        std::vector<float> row(15);
        row[0] = (float)((cx - w / 2) / s);
        row[1] = (float)((cy - h / 2) / s);
        row[2] = (float)(w / s);
        row[3] = (float)(h / s);
        for(int n = 0; n < 5; n++) {
          row[4 + 2 * n] = (float)((kp[i * 10 + 2 * n] + c) * st / s);
          row[5 + 2 * n] = (float)((kp[i * 10 + 2 * n + 1] + r) * st / s);
        }
        row[14] = score;
        boxes.push_back(cv::Rect2d(row[0], row[1], row[2], row[3]));
        scores.push_back(score);
        rows.push_back(row);
      }
  }
}

// SCRFD (InsightFace): 3 strides x 2 anchors per cell; per stride a score
// (N x 1, sigmoid), bbox distances l,t,r,b (N x 4) and 5 keypoint offsets
// (N x 10), all in stride units from the cell's top-left corner. Output names
// vary between exports, so the heads are matched by shape.
void FaceDetectorModule::decodeScrfd(std::map<std::string, cv::Mat> &o, int S, double s, float score_th, std::vector<cv::Rect2d> &boxes,
                                     std::vector<float> &scores, std::vector<std::vector<float> > &rows) {
  const int A = 2;
  const int strides[3] = {8, 16, 32};
  for(int k = 0; k < 3; k++) {
    int st = strides[k];
    int g = S / st, N = g * g * A;
    const float *sc = nullptr, *bb = nullptr, *kp = nullptr;
    for(std::map<std::string, cv::Mat>::iterator it = o.begin(); it != o.end(); ++it) {
      const cv::Mat &m = it->second;
      int last = m.dims >= 2 ? m.size[m.dims - 1] : 1;
      if((int)m.total() / std::max(1, last) != N) continue;
      if(last == 1)
        sc = m.ptr<float>();
      else if(last == 4)
        bb = m.ptr<float>();
      else if(last == 10)
        kp = m.ptr<float>();
    }
    if(!sc || !bb || !kp)
      throw std::runtime_error("unexpected SCRFD outputs for input_size " + std::to_string(S) +
                               " (need score/bbox/kps per stride 8/16/32, 2 anchors)");
    for(int i = 0; i < N; i++) {
      float score = sc[i];
      if(score < score_th) continue;
      int cell = i / A;
      float cx = (float)((cell % g) * st), cy = (float)((cell / g) * st);
      float x1 = cx - bb[i * 4 + 0] * st, y1 = cy - bb[i * 4 + 1] * st;
      float x2 = cx + bb[i * 4 + 2] * st, y2 = cy + bb[i * 4 + 3] * st;
      std::vector<float> row(15);
      row[0] = (float)(x1 / s);
      row[1] = (float)(y1 / s);
      row[2] = (float)((x2 - x1) / s);
      row[3] = (float)((y2 - y1) / s);
      for(int n = 0; n < 5; n++) {
        row[4 + 2 * n] = (float)((cx + kp[i * 10 + 2 * n] * st) / s);
        row[5 + 2 * n] = (float)((cy + kp[i * 10 + 2 * n + 1] * st) / s);
      }
      row[14] = score;
      boxes.push_back(cv::Rect2d(row[0], row[1], row[2], row[3]));
      scores.push_back(score);
      rows.push_back(row);
    }
  }
}

// greedy IoU matching to keep IDs, with light smoothing
// One-Euro filter (Casiez et al. 2012) on the 5 landmarks of a face, sharing one
// cutoff: speed is measured in face widths per second, so it does not depend on
// the resolution
void FaceDetectorModule::filterLandmarks(Face &f, double dt) {
  double s = std::min(1.0, std::max(0.0, this->property("landmark_smoothing").asDouble()));
  if(s <= 0 || !f.pub_init) {
    for(int j = 0; j < 5; j++) f.lm_pub[j] = f.lm_raw[j];
    f.lm_speed = 0;
    f.pub_init = true;
    return;
  }
  auto alpha = [dt](double cutoff) { return 1.0 / (1.0 + 1.0 / (2 * CV_PI * cutoff * dt)); };
  float width = std::max(8.f, f.box.width);
  double move = 0;
  for(int j = 0; j < 5; j++) move += cv::norm(f.lm_raw[j] - f.lm_pub[j]);
  double speed = move / 5 / width / dt;
  f.lm_speed = (float)(f.lm_speed + alpha(1.0) * (speed - f.lm_speed));
  double min_cutoff = 4.0 * (1 - s) + 0.15 * s;    // Hz: 0.15 at full strength
  double cutoff = min_cutoff + 25.0 * f.lm_speed;  // opens up as the head moves
  float a = (float)alpha(cutoff);
  for(int j = 0; j < 5; j++) f.lm_pub[j] += (f.lm_raw[j] - f.lm_pub[j]) * a;
}

void FaceDetectorModule::track(const std::vector<Face> &det) {
  float s = (float)std::min(0.95, std::max(0.0, this->property("smoothing").asDouble()));
  std::vector<bool> used_det(det.size(), false), used_trk(this->tracked.size(), false);
  struct Pair {
    double o;
    size_t t, d;
  };
  std::vector<Pair> pairs;
  for(size_t t = 0; t < this->tracked.size(); t++)
    for(size_t d = 0; d < det.size(); d++) {
      double o = mantle::Face::iou(this->tracked[t].box, det[d].box);
      if(o > 0.2) pairs.push_back({o, t, d});
    }
  std::sort(pairs.begin(), pairs.end(), [](const Pair &a, const Pair &b) { return a.o > b.o; });
  for(size_t i = 0; i < pairs.size(); i++) {
    if(used_trk[pairs[i].t] || used_det[pairs[i].d]) continue;
    used_trk[pairs[i].t] = used_det[pairs[i].d] = true;
    Face &f = this->tracked[pairs[i].t];
    const Face &d = det[pairs[i].d];
    // follow large moves immediately, damp jitter
    float move = (float)(cv::norm((f.box.tl() + f.box.br()) * 0.5f - (d.box.tl() + d.box.br()) * 0.5f) / std::max(1.f, f.box.width));
    float k = 1.f - (move > 0.25f ? s * 0.3f : s);
    f.box = cv::Rect2f(f.box.x + (d.box.x - f.box.x) * k, f.box.y + (d.box.y - f.box.y) * k, f.box.width + (d.box.width - f.box.width) * k,
                       f.box.height + (d.box.height - f.box.height) * k);
    for(int j = 0; j < 5; j++) {
      f.lm[j] += (d.lm[j] - f.lm[j]) * k;
      f.lm_raw[j] = d.lm[j];
    }
    f.score = d.score;
    f.missed = 0;
    f.age++;
  }
  int max_missed = this->property("max_missed").asInteger();
  std::vector<Face> kept;
  for(size_t t = 0; t < this->tracked.size(); t++) {
    if(!used_trk[t]) this->tracked[t].missed++;
    if(this->tracked[t].missed <= max_missed) kept.push_back(this->tracked[t]);
  }
  for(size_t d = 0; d < det.size(); d++) {
    if(used_det[d]) continue;
    Face f = det[d];
    f.id = this->next_id++;
    f.age = 1;
    f.missed = 0;
    kept.push_back(f);
  }
  this->tracked.swap(kept);

  int64 now = cv::getTickCount();
  double dt = this->last_tick ? (now - this->last_tick) / cv::getTickFrequency() : 1.0 / 30;
  this->last_tick = now;
  dt = std::min(0.2, std::max(1.0 / 240, dt));
  for(Face &f : this->tracked)
    if(f.missed == 0) this->filterLandmarks(f, dt);
}

void FaceDetectorModule::detectRaw(const cv::Mat &img, cv::Mat &out) {
  out.release();
  try {
    if(!this->net.empty()) {
      this->detectOnnx(img, out);
    } else {
      if(img.size() != this->detector_size) {
        this->detector->setInputSize(img.size());
        this->detector_size = img.size();
      }
      this->detector->detect(img, out);
    }
  } catch(std::exception &e) { LOGM(MANTLE_ERROR, "face detection failed: " << e.what()); }
}

std::string FaceDetectorModule::statusText() {
  int a = this->rot_angle;
  return a == 0 ? "" : "rotated " + std::to_string(a > 180 ? a - 360 : a) + "\u00b0";
}

void FaceDetectorModule::applyFilter(cv::Mat &image) {
  if(!this->model_loaded) this->loadModel();
  // the video looped or was seeked back: the previous frames are not this
  // face's past, so neither smoothing nor IDs carry over the cut
  if(this->input_seq > 0 && this->input_seq < this->last_seq) {
    this->tracked.clear();
    this->last_tick = 0;
  }
  if(this->input_seq > 0) this->last_seq = this->input_seq;
  this->clearFaces();

  cv::Mat color;
  if(image.channels() == 1)
    cv::cvtColor(image, color, cv::COLOR_GRAY2BGR);
  else
    color = image;

  // detect on a downscaled copy
  std::vector<Face> det;
  if(!this->detector.empty() || !this->net.empty()) {
    int dw = this->property("detect_width").asInteger();
    double scale = (dw > 0 && dw < color.cols) ? (double)dw / color.cols : 1.0;
    if(!this->net.empty())  // fixed-size network: a smaller copy saves nothing, only loses detail
      scale = 1.0;
    cv::Mat small;
    if(scale < 1.0)
      cv::resize(color, small, cv::Size(), scale, scale, cv::INTER_AREA);
    else
      small = color;
    // Detectors also "find" upside-down or sideways faces upright, with landmarks
    // placed as if upright (eyes on the mouth): first hit is not enough. Every
    // 30 frames, or when the current angle finds nothing, try all angles and keep
    // the one with the best score; in between only the current angle runs.
    std::string ar = this->property("auto_rotate").asString();
    std::vector<int> cand = {0};
    if(ar != "off") cand.insert(cand.end(), {90, 270, 180});
    if(ar == "all") cand.insert(cand.end(), {45, 315});
    if(std::find(cand.begin(), cand.end(), this->rot_angle) == cand.end()) this->rot_angle = 0;
    bool scan = cand.size() > 1 && this->rot_frame++ % 30 == 0;
    float inv = (float)(1.0 / scale);
    int maxf = this->property("max_faces").asInteger();
    auto affine = [](double a, double b, double c, double d, double e, double f) { return cv::Mat(cv::Matx23d(a, b, c, d, e, f), true); };
    auto detectAt = [&](int angle, cv::Mat &out, cv::Mat &back) {
      cv::Mat rot;
      double W = small.cols, H = small.rows;
      if(angle == 0) {
        rot = small;
        back = affine(1, 0, 0, 0, 1, 0);
      } else if(angle == 90) {  // x' = H-1-y, y' = x
        cv::rotate(small, rot, cv::ROTATE_90_CLOCKWISE);
        back = affine(0, 1, 0, -1, 0, H - 1);
      } else if(angle == 270) {  // x' = y, y' = W-1-x
        cv::rotate(small, rot, cv::ROTATE_90_COUNTERCLOCKWISE);
        back = affine(0, -1, W - 1, 1, 0, 0);
      } else if(angle == 180) {
        cv::rotate(small, rot, cv::ROTATE_180);
        back = affine(-1, 0, W - 1, 0, -1, H - 1);
      } else {  // free angle on a canvas big enough for the whole frame
        double r = angle * CV_PI / 180, c = std::abs(std::cos(r)), sn = std::abs(std::sin(r));
        cv::Size sz((int)std::ceil(W * c + H * sn), (int)std::ceil(W * sn + H * c));
        cv::Mat fwd = cv::getRotationMatrix2D(cv::Point2f((float)(W - 1) / 2, (float)(H - 1) / 2), -angle, 1.0);
        fwd.at<double>(0, 2) += (sz.width - W) / 2;
        fwd.at<double>(1, 2) += (sz.height - H) / 2;
        cv::warpAffine(small, rot, fwd, sz, cv::INTER_LINEAR, cv::BORDER_CONSTANT);
        cv::invertAffineTransform(fwd, back);
      }
      this->detectRaw(rot, out);
    };
    auto best = [](const cv::Mat &o) {
      float m = 0;
      for(int i = 0; i < o.rows; i++) m = std::max(m, o.at<float>(i, 14));
      return m;
    };
    cv::Mat out, back;
    detectAt(this->rot_angle, out, back);
    if(scan || out.rows == 0) {
      for(int angle : cand) {
        if(angle == this->rot_angle) continue;
        cv::Mat o, bk;
        detectAt(angle, o, bk);
        if(best(o) > best(out) + 0.02f) {  // small margin: no flip-flopping on ties
          out = o;
          back = bk;
          this->rot_angle = angle;
        }
      }
    }
    {
      const double *b = back.ptr<double>(0);
      auto map = [&](float x, float y) {
        return cv::Point2f((float)(b[0] * x + b[1] * y + b[2]) * inv, (float)(b[3] * x + b[4] * y + b[5]) * inv);
      };
      for(int i = 0; i < out.rows && (int)det.size() < maxf; i++) {
        const float *r = out.ptr<float>(i);
        Face f;
        f.id = 0;
        f.age = 0;
        f.missed = 0;
        // box: bounds of the rotated box's corners
        cv::Point2f c[4] = {map(r[0], r[1]), map(r[0] + r[2], r[1]), map(r[0], r[1] + r[3]), map(r[0] + r[2], r[1] + r[3])};
        float x0 = c[0].x, x1 = c[0].x, y0 = c[0].y, y1 = c[0].y;
        for(int k = 1; k < 4; k++) {
          x0 = std::min(x0, c[k].x), x1 = std::max(x1, c[k].x);
          y0 = std::min(y0, c[k].y), y1 = std::max(y1, c[k].y);
        }
        f.box = cv::Rect2f(x0, y0, x1 - x0, y1 - y0);
        // YuNet order: right eye, left eye, nose, right mouth, left mouth (subject's sides);
        // stored as left/right of the upright face (index 0 = image left when upright),
        // so sort in the detection image, where the face is upright
        bool eye_sw = r[4] > r[6], mouth_sw = r[10] > r[12];
        f.lm[0] = eye_sw ? map(r[6], r[7]) : map(r[4], r[5]);
        f.lm[1] = eye_sw ? map(r[4], r[5]) : map(r[6], r[7]);
        f.lm[2] = map(r[8], r[9]);
        f.lm[3] = mouth_sw ? map(r[12], r[13]) : map(r[10], r[11]);
        f.lm[4] = mouth_sw ? map(r[10], r[11]) : map(r[12], r[13]);
        f.score = r[14];
        for(int j = 0; j < 5; j++) f.lm_raw[j] = f.lm[j];
        det.push_back(f);
      }
    }
  }
  this->track(det);

  // data + mask for faces seen this frame
  double W = color.cols, H = color.rows;
  cv::Mat mask = cv::Mat::zeros(color.size(), CV_8U);
  bool ellipse = this->property("mask_shape").asString() != "box";
  double margin = this->property("mask_margin").asDouble();
  for(size_t i = 0; i < this->tracked.size(); i++) {
    const Face &f = this->tracked[i];
    if(f.missed > 0) continue;
    DataGenericContainer *c = new DataGenericContainer();
    c->properties["implements"] = new Property("pos,size,face,landmarks");
    c->properties["id"] = new Property(f.id);
    c->properties["age"] = new Property(f.age);
    c->properties["score"] = new Property((double)f.score);
    c->properties["x"] = new Property((f.box.x + f.box.width / 2) / W);
    c->properties["y"] = new Property((f.box.y + f.box.height / 2) / H);
    c->properties["width"] = new Property(f.box.width / W);
    c->properties["height"] = new Property(f.box.height / H);
    c->properties["face_x"] = new Property(f.box.x / W);
    c->properties["face_y"] = new Property(f.box.y / H);
    const char *names[5][2] = {{"left_eye_x", "left_eye_y"},
                               {"right_eye_x", "right_eye_y"},
                               {"nose_x", "nose_y"},
                               {"mouth_left_x", "mouth_left_y"},
                               {"mouth_right_x", "mouth_right_y"}};
    for(int j = 0; j < 5; j++) {
      // raw landmarks: consumers crop eyes from them, smoothing would add lag
      c->properties[names[j][0]] = new Property(f.lm_pub[j].x / W);
      c->properties[names[j][1]] = new Property(f.lm_pub[j].y / H);
    }
    c->properties["landmarks"] = new Property(1);
    c->properties["frame_width"] = new Property(color.cols);
    c->properties["frame_height"] = new Property(color.rows);
    this->faces.push_back(c);

    cv::Point2f ctr(f.box.x + f.box.width / 2, f.box.y + f.box.height / 2);
    cv::Size2f sz(f.box.width * (1 + margin), f.box.height * (1 + margin));
    if(ellipse)
      cv::ellipse(mask, cv::RotatedRect(ctr, sz, 0), cv::Scalar(255), cv::FILLED, cv::LINE_AA);
    else
      cv::rectangle(mask, cv::Rect2f(ctr.x - sz.width / 2, ctr.y - sz.height / 2, sz.width, sz.height), cv::Scalar(255), cv::FILLED);
  }

  // markers
  cv::Mat out = color;
  if(this->property("markers").asBool()) {
    out = color.clone();
    float k = std::min(2.f, std::max(0.5f, out.rows / 720.f));
    bool lms = this->property("show_landmarks").asBool();
    bool labels = this->property("show_labels").asBool();
    for(size_t i = 0; i < this->tracked.size(); i++) {
      const Face &f = this->tracked[i];
      if(f.missed > 0) continue;
      cv::Scalar col = mantle::Face::idColor(f.id);
      // corner brackets
      float L = std::min(f.box.width, f.box.height) * 0.2f;
      int th = std::max(2, (int)std::lround(2.5f * k));
      cv::Point2f c[4] = {f.box.tl(), {f.box.x + f.box.width, f.box.y}, {f.box.x, f.box.y + f.box.height}, f.box.br()};
      float sx[4] = {1, -1, 1, -1}, sy[4] = {1, 1, -1, -1};
      for(int j = 0; j < 4; j++) {
        cv::line(out, c[j], c[j] + cv::Point2f(sx[j] * L, 0), col, th, cv::LINE_AA);
        cv::line(out, c[j], c[j] + cv::Point2f(0, sy[j] * L), col, th, cv::LINE_AA);
      }
      if(lms) {
        for(int j = 0; j < 5; j++) {
          cv::circle(out, f.lm[j], std::max(3, (int)(4 * k)), cv::Scalar(20, 20, 20), cv::FILLED, cv::LINE_AA);
          cv::circle(out, f.lm[j], std::max(2, (int)(3 * k)), j < 2 ? cv::Scalar(255, 255, 255) : col, cv::FILLED, cv::LINE_AA);
        }
      }
      if(labels) {
        char buf[32];
        snprintf(buf, sizeof(buf), "#%d %.0f%%", f.id, f.score * 100);
        int base = 0;
        double fs = 0.5 * k;
        cv::Size ts = cv::getTextSize(buf, cv::FONT_HERSHEY_SIMPLEX, fs, 1, &base);
        cv::Rect pill((int)f.box.x, (int)f.box.y - ts.height - (int)(12 * k), ts.width + (int)(12 * k), ts.height + (int)(8 * k));
        if(pill.y < 0) pill.y = (int)(f.box.y + f.box.height + 4 * k);
        cv::rectangle(out, pill, col, cv::FILLED, cv::LINE_AA);
        cv::putText(out, buf, cv::Point(pill.x + (int)(6 * k), pill.y + pill.height - (int)(4 * k)), cv::FONT_HERSHEY_SIMPLEX, fs,
                    cv::Scalar(20, 20, 20), 1, cv::LINE_AA);
      }
    }
  }

  // faces first, then the frame they belong to (keeps consumers in sync)
  this->output_faces->push(&this->faces);
  publishMat(this->output_source, this->source, color);
  publishMat(this->output_mask, this->mask, mask);
  this->output_source->push(&this->source);
  this->output_mask->push(&this->mask);
  *this->output_buffer = out;
}

std::string FaceDetectorModule::infoText() {
  std::string eng = (this->net.engine().empty() ? std::string(this->detector.empty() ? "" : "opencv") : this->net.engine());
  std::string base = Module::infoText();
  return eng.empty() ? base : base + " \u00b7 " + eng;
}

}  // namespace mantle

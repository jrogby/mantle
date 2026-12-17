/*
 * FaceEdit: expression and head-rotation editing with LivePortrait (Guo et
 * al. 2024, MIT; ONNX export from FaceFusion 3.0). The edits follow
 * FaceFusion's face_editor: each slider (-1..1) moves some of LivePortrait's
 * 21 implicit keypoints.
 *
 * Input 0 "image": camera image (best: FaceDetector's clean 'source').
 * Input 1 "faces": FaceDetector 'faces', better through FaceLandmarks: its
 *                  68 points are needed for eye_open / lip_open.
 *
 * Per face: align to the FFHQ template at 512 px with the landmarks spread
 * 1.5x around the nose (the crop shows the whole head), then at 256 px:
 *   feature_extractor -> appearance volume; motion_extractor -> head angles,
 *   scale, translation, expression and canonical keypoints;
 *   target keypoints = scale * (kp R^T + expression) + translation;
 *   source keypoints: the same with the edited expression and angles, plus
 *   eye/lip retargeting, then the stitcher;
 *   generator(volume, source, target) -> 512 px face, pasted back with a
 *   feathered square.
 * The models are rewritten for CoreML by scripts/optimize-liveportrait.py
 * (~0.13 s per face on an M3 Max GPU; the originals, used when the rewritten
 * files are missing, take ~1.1 s as their 3-D convolutions run on the CPU).
 *
 * They run on a worker thread. Live, a result is a few frames old, and pasting
 * an old face would freeze mouth and eyes. So the edit is kept as a change:
 * an optical flow from the face before to the face after the edit, and the
 * detail the flow cannot explain (teeth, eyelids). Every frame gets the latest
 * change applied to its own pixels. 'every_frame' runs the models for each
 * frame instead and pastes their result (video files, recording).
 */

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <future>
#include <opencv2/video.hpp>
#include "FaceEditModule.h"
#include "../Log.h"
#include "../Utils.h"

namespace mantle {

MODULE_DECLARE(FaceEdit, "native",
               "Changes facial expressions and head rotation (LivePortrait): smile, eyebrows, gaze, mouth, eye and lip opening. "
               "Connect FaceDetector 'source' and FaceLandmarks 'faces' (68 points for eye/lip opening). The models take ~0.13 s per "
               "face; live, frames in between follow the latest result. Turn on 'every_frame' for video files and recordings.");

static void fe_preset(Property *, void *userdata) { static_cast<FaceEditModule *>(userdata)->applyPreset(); }
static void fe_slider(Property *, void *userdata) { static_cast<FaceEditModule *>(userdata)->sliderChanged(); }
static void fe_model_changed(Property *property, void *userdata) { static_cast<FaceEditModule *>(userdata)->requestModelReload(); }

static const char *EDIT_NAMES[14] = {"smile",  "grim",   "pout",     "purse",    "mouth_x",    "mouth_y",  "eyebrow",
                                     "gaze_x", "gaze_y", "eye_open", "lip_open", "head_pitch", "head_yaw", "head_roll"};
static const char *EDIT_HELP[14] = {
    "Smile (+) or frown (-)",
    "Grimace: bare teeth (+) or press the lips (-)",
    "Pout: push the lips out (+) or in (-)",
    "Press the lips thin (+) or pucker them (-)",
    "Move the mouth left (-) or right (+)",
    "Move the mouth up (+) or down (-)",
    "Raise (+) or lower (-) the eyebrows",
    "Look left (-) or right (+)",
    "Look up (+) or down (-)",
    "Open (+) or close (-) the eyes (needs FaceLandmarks)",
    "Open (+) or close (-) the lips (needs FaceLandmarks)",
    "Tilt the head up (+) or down (-), up to 20 degrees",
    "Turn the head, up to 60 degrees",
    "Roll the head, up to 15 degrees",
};
enum { SMILE, GRIM, POUT, PURSE, MOUTH_X, MOUTH_Y, EYEBROW, GAZE_X, GAZE_Y, EYE_OPEN, LIP_OPEN, HEAD_PITCH, HEAD_YAW, HEAD_ROLL };

// Ready-made expressions: all sliders, in the order of EDIT_NAMES
static const struct Preset {
  const char *name;
  double v[14];
} PRESETS[] = {
    //            smile grim  pout  purse mouth_x/y   brow  gaze_x/y    eyes  lips  pitch yaw   roll
    {"smile", {0.6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
    {"big_grin", {1, 0.2, 0, 0, 0, 0, 0.3, 0, 0, 0, 0, 0, 0, 0}},
    {"sad", {-1, 0, 0.3, 0, 0, -0.4, -0.5, 0, -0.5, -0.3, 0, -0.4, 0, 0}},
    {"angry", {-0.6, 0.7, 0, 0, 0, 0, -1, 0, 0, -0.2, 0, -0.3, 0, 0}},
    {"surprised", {0, 0, 0.3, 0, 0, 0, 1, 0, 0, 1, 0.8, 0.1, 0, 0}},
    {"kiss", {0, 0, 0, -1, 0, 0, 0.3, 0, 0, -0.7, 0, 0, 0, 0.3}},
    {"smirk", {0.5, 0, 0, 0, 0.8, 0.3, 0.3, 0.4, 0, -0.2, 0, 0, 0, 0.3}},
    {"duck_face", {0.4, 0, 1, -1, 0, 0, 0.8, 0, 0, 0.3, 0, 0.3, 0, 0}},
    {"sleepy", {-0.2, 0, 0, 0, 0, 0, 0.4, 0, -0.8, -0.9, 0, -0.5, 0, 0.5}},
    {"eye_roll", {-0.4, 0, 0, 0, 0.3, 0, 0.5, 0.5, 1, 0.3, 0, 0.3, 0, 0.2}},
    {"suspicious", {-0.3, 0, 0, 0.4, -0.4, 0, -0.7, -1, 0, -0.5, 0, 0, 0.1, 0}},
    {"toothless", {0, 0, -1, 1, 0, 0, 0.3, 0, 0, 0, 0, 0, 0, 0}},
    {"crazy", {1, 1, 0, -1, 0, 0, 1, 0, 0, 1, 0.6, 0, 0, -0.6}},
};

static const char *MODEL_FILES[6] = {
    "data/models/face_edit_liveportrait_feature_extractor.onnx", "data/models/face_edit_liveportrait_motion_extractor.onnx",
    "data/models/face_edit_liveportrait_stitcher.onnx",          "data/models/face_edit_liveportrait_eye_retargeter.onnx",
    "data/models/face_edit_liveportrait_lip_retargeter.onnx",    "data/models/face_edit_liveportrait_generator.onnx",
};

// LivePortrait expression range (FaceFusion live_portrait.py): edits are clipped to it
static const float EXPR_MIN[21][3] = {
    {-2.88067125e-02f, -8.12731311e-02f, -1.70541159e-03f}, {-4.88598682e-02f, -3.32196616e-02f, -1.67431499e-04f},
    {-6.75425082e-02f, -4.28681746e-02f, -1.98950816e-04f}, {-7.23103955e-02f, -3.28503326e-02f, -7.31324719e-04f},
    {-3.87073644e-02f, -6.01546466e-02f, -5.50269964e-04f}, {-6.38048723e-02f, -2.23840728e-01f, -7.13261834e-04f},
    {-3.02710701e-02f, -3.93195450e-02f, -8.24086510e-06f}, {-2.95799859e-02f, -5.39318882e-02f, -1.74219604e-04f},
    {-2.92359516e-02f, -1.53050944e-02f, -6.30460854e-05f}, {-5.56493877e-03f, -2.34344602e-02f, -1.26858242e-04f},
    {-4.37593013e-02f, -2.77768299e-02f, -2.70503685e-02f}, {-1.76926646e-02f, -1.91676542e-02f, -1.15090821e-04f},
    {-8.34268332e-03f, -3.99775570e-03f, -3.27481248e-05f}, {-3.40162888e-02f, -2.81868968e-02f, -1.96679524e-04f},
    {-2.91855410e-02f, -3.97511162e-02f, -2.81230678e-05f}, {-1.50395725e-02f, -2.49494594e-02f, -9.42573533e-05f},
    {-1.67938769e-02f, -2.00953931e-02f, -4.00750607e-04f}, {-1.86435618e-02f, -2.48535164e-02f, -2.74416432e-02f},
    {-4.61211195e-03f, -1.21660791e-02f, -2.93173041e-04f}, {-4.10017073e-02f, -7.43824020e-02f, -4.42762971e-02f},
    {-1.90370996e-02f, -3.74363363e-02f, -1.34740388e-02f}};
static const float EXPR_MAX[21][3] = {
    {4.46682945e-02f, 7.08772913e-02f, 4.08344204e-04f}, {2.14308221e-02f, 6.15894832e-02f, 4.85319615e-05f},
    {3.02363783e-02f, 4.45043296e-02f, 1.28298725e-05f}, {3.05869691e-02f, 3.79812494e-02f, 6.57040102e-04f},
    {4.45670523e-02f, 3.97259220e-02f, 7.10966764e-04f}, {9.43699256e-02f, 9.85926315e-02f, 2.02551950e-04f},
    {1.61131397e-02f, 2.92906128e-02f, 3.44733417e-06f}, {5.23825921e-02f, 1.07065082e-01f, 6.61510974e-04f},
    {2.85718683e-03f, 8.32320191e-03f, 2.39314613e-04f}, {2.57947259e-02f, 1.60935968e-02f, 2.41853559e-05f},
    {4.90833223e-02f, 3.43903080e-02f, 3.22353356e-02f}, {1.44766076e-02f, 3.39248963e-02f, 1.42291479e-04f},
    {8.75749043e-04f, 6.82212645e-03f, 2.76097053e-05f}, {1.86958015e-02f, 3.84016186e-02f, 7.33085908e-05f},
    {2.01714113e-02f, 4.90544215e-02f, 2.34028921e-05f}, {2.46518422e-02f, 3.29151377e-02f, 3.48571630e-05f},
    {2.22457591e-02f, 1.21796541e-02f, 1.56396593e-04f}, {1.72109623e-02f, 3.01626958e-02f, 1.36556877e-02f},
    {1.83460284e-02f, 1.61141958e-02f, 2.87440169e-04f}, {3.57594155e-02f, 1.80554688e-01f, 2.75554154e-02f},
    {2.17450950e-02f, 8.66811201e-02f, 3.34241726e-02f}};

typedef float Kp[21][3];

// FaceFusion face_editor edits (numpy.interp(v, [-1, 1], [-a, a]) == a * v)
static void editExpression(Kp &e, const double *v) {
  double gx = v[GAZE_X], gy = v[GAZE_Y];
  if(gx > 0) {
    e[11][0] += 0.015 * gx;
    e[15][0] += 0.020 * gx;
  } else {
    e[11][0] += 0.020 * gx;
    e[15][0] += 0.015 * gx;
  }
  e[1][1] += 0.0025 * gy;
  e[2][1] -= 0.0025 * gy;
  e[11][1] -= 0.010 * gy;
  e[13][1] -= 0.005 * gy;
  e[15][1] -= 0.010 * gy;
  e[16][1] -= 0.005 * gy;

  double g = v[GRIM];
  if(g > 0) {
    e[17][2] -= 0.005 * g;
    e[19][2] += 0.01 * g;
    e[20][1] -= 0.06 * g;
    e[20][2] -= 0.03 * g;
  } else {
    e[19][1] -= 0.05 * g;
    e[19][2] -= 0.02 * g;
    e[20][2] -= 0.03 * g;
  }

  double mx = v[MOUTH_X], my = v[MOUTH_Y];
  e[19][0] += 0.05 * mx;
  e[20][0] += 0.04 * mx;
  if(my > 0) {
    e[19][1] -= 0.04 * my;
    e[20][1] -= 0.02 * my;
  } else {
    e[19][1] -= 0.05 * my;
    e[20][1] -= 0.04 * my;
  }

  double po = v[POUT];
  if(po > 0) {
    e[19][1] -= 0.022 * po;
    e[19][2] += 0.025 * po;
    e[20][2] -= 0.002 * po;
  } else {
    e[19][1] += 0.022 * po;
    e[19][2] += 0.025 * po;
    e[20][2] -= 0.002 * po;
  }

  double pu = v[PURSE];
  if(pu > 0) {
    e[19][1] -= 0.04 * pu;
    e[19][2] -= 0.02 * pu;
  } else {
    e[14][1] -= 0.02 * pu;
    e[17][2] += 0.01 * pu;
    e[19][2] -= 0.015 * pu;
    e[20][2] -= 0.002 * pu;
  }

  double s = v[SMILE];
  if(s > 0) {
    e[20][1] -= 0.015 * s;
    e[14][1] -= 0.025 * s;
    e[17][1] += 0.01 * s;
    e[17][2] += 0.004 * s;
    e[3][1] -= 0.0045 * s;
    e[7][1] -= 0.0045 * s;
  } else {
    e[14][1] -= 0.02 * s;
    e[17][1] += 0.003 * s;
    e[19][1] += 0.02 * s;
    e[19][2] -= 0.005 * s;
    e[20][2] += 0.01 * s;
    e[3][1] += 0.0045 * s;
    e[7][1] += 0.0045 * s;
  }

  double b = v[EYEBROW];
  if(b > 0) {
    e[1][1] += 0.015 * b;
    e[2][1] -= 0.020 * b;
  } else {
    e[1][0] -= 0.015 * b;
    e[2][0] += 0.020 * b;
    e[1][1] += 0.005 * b;
    e[2][1] -= 0.005 * b;
  }

  for(int k = 0; k < 21; k++)
    for(int c = 0; c < 3; c++) e[k][c] = std::min(EXPR_MAX[k][c], std::max(EXPR_MIN[k][c], e[k][c]));
}

// scipy Rotation.from_euler('xyz', [pitch, yaw, roll], degrees=True): Rz * Ry * Rx
static cv::Matx33d rotation(double pitch, double yaw, double roll) {
  double p = pitch * CV_PI / 180, y = yaw * CV_PI / 180, r = roll * CV_PI / 180;
  cv::Matx33d Rx(1, 0, 0, 0, std::cos(p), -std::sin(p), 0, std::sin(p), std::cos(p));
  cv::Matx33d Ry(std::cos(y), 0, std::sin(y), 0, 1, 0, -std::sin(y), 0, std::cos(y));
  cv::Matx33d Rz(std::cos(r), -std::sin(r), 0, std::sin(r), std::cos(r), 0, 0, 0, 1);
  return Rz * Ry * Rx;
}

// out = scale * (kp R^T + expr) + t
static void transformKp(const Kp &kp, const cv::Matx33d &R, const Kp &expr, double scale, const float *t, Kp &out) {
  for(int k = 0; k < 21; k++)
    for(int c = 0; c < 3; c++) {
      double s = R(c, 0) * kp[k][0] + R(c, 1) * kp[k][1] + R(c, 2) * kp[k][2];
      out[k][c] = (float)(scale * (s + expr[k][c]) + t[c]);
    }
}

static float ratio(const std::vector<cv::Point2f> &p, int top, int bottom, int left, int right) {
  return (float)(cv::norm(p[top] - p[bottom]) / (cv::norm(p[left] - p[right]) + 1e-6));
}

static float first(const std::map<std::string, cv::Mat> &o, const char *name) {
  std::map<std::string, cv::Mat>::const_iterator it = o.find(name);
  if(it == o.end() || it->second.empty()) throw std::runtime_error(std::string("motion extractor has no output '") + name + "'");
  return it->second.ptr<float>()[0];
}

static void copyKp(const std::map<std::string, cv::Mat> &o, const char *name, Kp &out) {
  std::map<std::string, cv::Mat>::const_iterator it = o.find(name);
  if(it == o.end() || it->second.total() < 63) throw std::runtime_error(std::string("motion extractor has no output '") + name + "'");
  std::memcpy(out, it->second.ptr<float>(), sizeof(Kp));
}

static cv::Mat kpMat(Kp &k) {
  int sz[3] = {1, 21, 3};
  return cv::Mat(3, sz, CV_32F, &k[0][0]);
}

FaceEditModule::FaceEditModule() : FaceFxBase() {
  MODULE_INIT();
  if(this->output_infos.count(0)) this->output_infos[0]->setDescription("Image with edited faces (3-channel BGR)");
  this->properties["backend"] = new Property("coreml_gpu", OnnxModel::backendHelp());
  this->properties["backend"]->setChoices(OnnxModel::backendChoices());
  this->properties["backend"]->addCallback(fe_model_changed, this);
  this->properties["model_info"] = new Property("", "Loaded models: engine and load time");
  this->properties["model_info"]->setReadOnly(true);
  std::string names;
  for(const Preset &p : PRESETS) names += std::string(p.name) + ";";
  this->properties["preset"] = new Property("smile", "Ready-made expression, sets all sliders; custom = your own. Speed: no cost");
  this->properties["preset"]->setChoices(names + "custom");
  this->properties["preset"]->addCallback(fe_preset, this);
  for(int i = 0; i < 14; i++) {
    this->properties[EDIT_NAMES[i]] = new Property(0.0, std::string(EDIT_HELP[i]) + ", -1..1. Speed: no cost");
    this->properties[EDIT_NAMES[i]]->setMin(-1);
    this->properties[EDIT_NAMES[i]]->setMax(1);
  }
  this->applyPreset();
  for(const char *name : EDIT_NAMES) this->properties[name]->addCallback(fe_slider, this);
  this->properties["blend"] = new Property(1.0, "Strength of the effect 0..1");
  this->properties["blend"]->setMin(0);
  this->properties["blend"]->setMax(1);
  this->properties["feather"] = new Property(0.15, "Soft edge of the pasted square, as a fraction of its size");
  this->properties["every_frame"] =
      new Property(false,
                   "Run the models on every frame, for video files and recordings: exact, ~0.13 s per face and frame. Off = live: full "
                   "frame rate, the edit follows the face between model runs");
  this->properties["max_faces"] = new Property(1, "Edit at most this many faces (largest first). Speed: each face runs the models");
  this->properties["max_faces"]->setMin(1);
  this->properties["max_faces"]->setMax(8);
  this->properties["min_face"] = new Property(48, "Skip faces narrower than this (px)");
  this->properties["min_face"]->setMin(0);
  this->setPropertyGroup("Model", {"backend", "model_info"});
  this->setPropertyGroup("Expression", {"preset", "smile", "grim", "pout", "purse", "mouth_x", "mouth_y", "eyebrow", "gaze_x", "gaze_y",
                                        "eye_open", "lip_open"});
  this->setPropertyGroup("Head", {"head_pitch", "head_yaw", "head_roll"});
  this->setPropertyGroup("Paste", {"blend", "feather", "every_frame"});
  this->setPropertyGroup("Faces", {"max_faces", "min_face"});
  this->addDebugProperties();
}

void FaceEditModule::applyPreset() {
  std::string name = this->property("preset").asString();
  for(const Preset &p : PRESETS) {
    if(name != p.name) continue;
    this->applying = true;
    for(int i = 0; i < 14; i++) this->property(EDIT_NAMES[i]).set(p.v[i]);
    this->applying = false;
  }
}

void FaceEditModule::sliderChanged() {
  if(this->applying) return;
  std::string name = this->property("preset").asString();
  for(const Preset &p : PRESETS) {
    if(name != p.name) continue;
    // callbacks fire on every set (also restoring a slot): only a real change leaves the preset
    for(int i = 0; i < 14; i++)
      if(std::fabs(this->property(EDIT_NAMES[i]).asDouble() - p.v[i]) > 1e-6) {
        this->property("preset").set("custom");
        return;
      }
  }
}

FaceEditModule::~FaceEditModule() { this->stopWorker(); }

void FaceEditModule::stop() {
  this->stopWorker();
  FaceFxBase::stop();
  std::lock_guard<std::mutex> g(this->wm);
  this->results.clear();
  this->shown_change.clear();
}

void FaceEditModule::startWorker() {
  if(this->worker.joinable()) return;
  this->quit = false;
  this->has_job = false;
  this->worker = std::thread(&FaceEditModule::workerLoop, this);
}

void FaceEditModule::stopWorker() {
  {
    std::lock_guard<std::mutex> g(this->wm);
    this->quit = true;
  }
  this->wcv.notify_all();
  if(this->worker.joinable()) this->worker.join();
}

bool FaceEditModule::loadModels() {
  this->reload = false;
  std::string backend = this->property("backend").asString(), info;
  int64 t0 = cv::getTickCount();
  bool fast = true;
  for(int i = 0; i < NMODELS; i++) {
    std::string file = MODEL_FILES[i];
    if(i == FEATURE || i == GENERATOR) {
      std::string rewritten = file.substr(0, file.size() - 5) + "_fast.onnx";
      if(std::filesystem::exists(Utils::resolvePath(rewritten)))
        file = rewritten;
      else
        fast = false;
    }
    // CoreML needs 10-40 s to load the motion extractor, the CPU runs it in 30 ms
    // (beside the feature extractor); the small nets take no time anywhere
    bool gpu = i == FEATURE || i == GENERATOR || (backend.rfind("coreml", 0) != 0 && backend != "auto");
    if(!this->nets[i].load(file, gpu ? backend : "ort_cpu")) {
      this->setError("Unable to load " + file + " (scripts/download-models.sh liveportrait): " + this->nets[i].error());
      this->nets[GENERATOR].release();
      return false;
    }
  }
  if(!fast) LOGM(MANTLE_WARNING, "original LivePortrait models, ~8x slower: run uv run scripts/optimize-liveportrait.py");
  std::string eng = this->nets[GENERATOR].engine();
  this->property("model_info")
      .setInfo(std::string("LivePortrait, 6 models") + (fast ? "" : " (slow originals, see scripts/optimize-liveportrait.py)") + ", " +
               eng + ", loaded in " + std::to_string((int)std::lround(msSince(t0))) + " ms");
  std::lock_guard<std::mutex> g(this->wm);
  this->engine_name = eng;
  this->results.clear();
  return true;
}

cv::Mat FaceEditModule::generate(const Job &j) {
  if(this->reload && !this->loadModels()) return cv::Mat();
  if(this->nets[GENERATOR].empty()) return cv::Mat();
  const double *v = j.edit.v;

  cv::Mat small;
  cv::resize(j.crop, small, cv::Size(256, 256), 0, 0, cv::INTER_AREA);
  cv::Mat blob = cv::dnn::blobFromImage(small, 1.0 / 255, small.size(), cv::Scalar(), true, false, CV_32F);
  std::future<cv::Mat> features =
      std::async(std::launch::async, [&] { return this->nets[FEATURE].run({std::make_pair(std::string(), blob)}); });
  std::map<std::string, cv::Mat> m = this->nets[MOTION].runAll({std::make_pair(std::string(), blob)});
  cv::Mat volume = features.get();
  double pitch = first(m, "pitch"), yaw = first(m, "yaw"), roll = first(m, "roll"), scale = first(m, "scale");
  float t[3];
  std::memcpy(t, m["translation"].ptr<float>(), sizeof(t));
  Kp expr, kp, target, source;
  copyKp(m, "expression", expr);
  copyKp(m, "motion_points", kp);

  transformKp(kp, rotation(pitch, yaw, roll), expr, scale, t, target);

  // edited expression and angles (FaceFusion's limits: the head may not leave
  // pitch +-30, yaw +-60, roll +-20 unless it already is further)
  editExpression(expr, v);
  double ep = pitch - 20 * v[HEAD_PITCH], ey = yaw - 60 * v[HEAD_YAW], er = roll + 15 * v[HEAD_ROLL];
  ep = std::min(std::max(30.0, pitch), std::max(std::min(-30.0, pitch), ep));
  ey = std::min(std::max(60.0, yaw), std::max(std::min(-60.0, yaw), ey));
  er = std::min(std::max(20.0, roll), std::max(std::min(-20.0, roll), er));
  transformKp(kp, rotation(ep, ey, er), expr, scale, t, source);

  // eye / lip opening: retargeting nets from the target keypoints and the current ratios
  if(j.pts68.size() == 68) {
    if(v[EYE_OPEN] != 0) {
      cv::Mat in(1, 66, CV_32F);
      std::memcpy(in.ptr<float>(), &target[0][0], 63 * sizeof(float));
      in.at<float>(63) = ratio(j.pts68, 37, 40, 39, 36);
      in.at<float>(64) = ratio(j.pts68, 43, 46, 45, 42);
      in.at<float>(65) = v[EYE_OPEN] < 0 ? 0.f : 0.6f;
      cv::Mat d = this->nets[EYE].run({std::make_pair(std::string(), in)});
      for(int k = 0; k < 63; k++) (&source[0][0])[k] += d.ptr<float>()[k] * (float)std::abs(v[EYE_OPEN]);
    }
    if(v[LIP_OPEN] != 0) {
      cv::Mat in(1, 65, CV_32F);
      std::memcpy(in.ptr<float>(), &target[0][0], 63 * sizeof(float));
      in.at<float>(63) = ratio(j.pts68, 62, 66, 54, 48);
      in.at<float>(64) = v[LIP_OPEN] < 0 ? 0.f : 1.f;
      cv::Mat d = this->nets[LIP].run({std::make_pair(std::string(), in)});
      for(int k = 0; k < 63; k++) (&source[0][0])[k] += d.ptr<float>()[k] * (float)std::abs(v[LIP_OPEN]);
    }
  }

  cv::Mat stitched = this->nets[STITCHER].run(
      {std::make_pair(std::string("source"), kpMat(source)), std::make_pair(std::string("target"), kpMat(target))});
  if(stitched.total() < 63) throw std::runtime_error("unexpected stitcher output");
  std::memcpy(&source[0][0], stitched.ptr<float>(), sizeof(Kp));

  cv::Mat out = this->nets[GENERATOR].run({std::make_pair(std::string("feature_volume"), volume),
                                           std::make_pair(std::string("source"), kpMat(source)),
                                           std::make_pair(std::string("target"), kpMat(target))});
  if(out.dims != 4 || out.size[1] != 3) throw std::runtime_error("unexpected generator output");
  int H = out.size[2], W = out.size[3];
  std::vector<cv::Mat> ch(3);
  for(int c = 0; c < 3; c++) cv::Mat(H, W, CV_32F, out.ptr<float>(0, c)).convertTo(ch[2 - c], CV_8U, 255.0);  // RGB 0..1 -> BGR
  cv::Mat face;
  cv::merge(ch, face);
  if(face.size() != j.crop.size()) cv::resize(face, face, j.crop.size(), 0, 0, cv::INTER_LINEAR);
  return face;
}

static cv::Mat gray256(const cv::Mat &bgr) {
  cv::Mat g, s;
  cv::cvtColor(bgr, g, cv::COLOR_BGR2GRAY);
  cv::resize(g, s, cv::Size(256, 256), 0, 0, cv::INTER_AREA);
  return s;
}

// the image with its pixels moved by the flow (offsets in pixels of a 512 px face)
static cv::Mat moved(const cv::Mat &crop, const cv::Mat &flow, double amount) {
  cv::Mat map, out;
  cv::resize(flow, map, crop.size(), 0, 0, cv::INTER_LINEAR);
  amount *= crop.cols / 512.0;
  for(int y = 0; y < map.rows; y++) {
    cv::Vec2f *m = map.ptr<cv::Vec2f>(y);
    for(int x = 0; x < map.cols; x++) m[x] = cv::Vec2f(x + m[x][0] * (float)amount, y + m[x][1] * (float)amount);
  }
  cv::remap(crop, out, map, cv::noArray(), cv::INTER_LINEAR, cv::BORDER_REPLICATE);
  return out;
}

// where each pixel of a is in b
static cv::Mat flowBetween(const cv::Mat &a, const cv::Mat &b, int preset, double smooth) {
  cv::Mat flow;
  cv::DISOpticalFlow::create(preset)->calc(a, b, flow);
  flow *= 512.0 / a.cols;
  cv::GaussianBlur(flow, flow, cv::Size(), smooth);
  return flow;
}

FaceEditModule::Change FaceEditModule::findChange(const cv::Mat &before, const cv::Mat &after) {
  Change c;
  c.before = gray256(before);
  c.flow = flowBetween(gray256(after), c.before, cv::DISOpticalFlow::PRESET_MEDIUM, 3);

  // The generator's picture is softer than the camera's: only clear differences
  // count as detail, or every live frame would get that softness.
  cv::Mat a, b, size;
  after.convertTo(a, CV_32F);
  moved(before, c.flow, 1).convertTo(b, CV_32F);
  c.detail = a - b;
  cv::GaussianBlur(c.detail, c.detail, cv::Size(), 1);
  cv::Mat ch[3];
  cv::split(cv::abs(c.detail), ch);
  size = cv::max(ch[0], cv::max(ch[1], ch[2]));
  cv::GaussianBlur(size, size, cv::Size(), 4);
  size = cv::min(cv::max((size - 6) / 12, 0), 1);
  cv::merge(std::vector<cv::Mat>(3, size), b);
  c.detail = c.detail.mul(b);
  return c;
}

// The change where the face is now: the head may have turned and the mouth moved
// since, which aligning by landmarks (shift, scale, roll) does not cover.
FaceEditModule::Change FaceEditModule::follow(const Change &change, const cv::Mat &crop) {
  cv::Mat to_before = flowBetween(gray256(crop), change.before, cv::DISOpticalFlow::PRESET_FAST, 4);
  Change c;
  c.flow = moved(change.flow, to_before, 1);
  c.detail = moved(change.detail, to_before, 1);
  return c;
}

cv::Mat FaceEditModule::applyChange(const cv::Mat &crop, const Change &change, double motion, double detail) {
  cv::Mat out = moved(crop, change.flow, motion);
  if(detail > 0.01) cv::scaleAdd(change.detail, detail, cv::Mat_<cv::Vec3f>(out), out);
  out.convertTo(out, CV_8U);
  return out;
}

void FaceEditModule::workerLoop() {
  std::unique_lock<std::mutex> lk(this->wm);
  while(true) {
    this->wcv.wait(lk, [this] { return this->quit || this->has_job; });
    if(this->quit) break;
    Job j = this->job;
    lk.unlock();
    int64 t0 = cv::getTickCount();
    cv::Mat face;
    Change change;
    try {
      face = this->generate(j);
      if(j.live && !face.empty()) change = findChange(j.crop, face);
    } catch(std::exception &e) {
      LOGM(MANTLE_ERROR, "LivePortrait failed: " << e.what());
      this->setError(std::string("LivePortrait failed: ") + e.what());
      this->nets[GENERATOR].release();
    }
    double ms = msSince(t0);
    lk.lock();
    if(!face.empty()) {
      Result &r = this->results[j.id];
      r.face = face;
      r.change = change;
      r.edit = j.edit;
      for(int k = 0; k < 5; k++) r.shape[k] = j.shape[k];
      r.done = j.frame;
      this->last_ms = ms;
    }
    this->has_job = false;
    this->wcv.notify_all();
  }
}

void FaceEditModule::render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t) {
  this->startWorker();
  this->frame_no++;
  const int N = 512;
  double blend = this->property("blend").asDouble();
  bool every = this->property("every_frame").asBool();
  Edit edit;
  bool any = false;
  for(int i = 0; i < 14; i++) {
    edit.v[i] = std::min(1.0, std::max(-1.0, this->property(EDIT_NAMES[i]).asDouble()));
    any = any || edit.v[i] != 0;
  }
  if(!any || blend <= 0) {
    std::lock_guard<std::mutex> g(this->wm);
    this->shown = 0;
    this->pending = 0;
    return;
  }

  std::vector<const Person *> order = this->largestFaces(people, [](const Person &p) { return p.pose_weight > 0.01; });

  const cv::Mat &paste_mask = this->featherMask(N, this->property("feather").asDouble());

  // crops: FFHQ template at 512 with the landmarks spread 1.5x around the nose
  std::vector<cv::Mat> Ms(order.size()), crops(order.size());
  for(size_t i = 0; i < order.size(); i++) {
    Person q = *order[i];
    for(int k = 0; k < 2; k++) {
      q.eye[k] = q.nose + (q.eye[k] - q.nose) * 1.5f;
      q.mouth[k] = q.nose + (q.mouth[k] - q.nose) * 1.5f;
    }
    if(!alignFace(q, "ffhq", N, Ms[i])) continue;
    cv::warpAffine(frame, crops[i], Ms[i], cv::Size(N, N), cv::INTER_LINEAR, cv::BORDER_REFLECT);
  }

  int pending = 0;
  std::unique_lock<std::mutex> lk(this->wm);
  auto submit = [&](size_t i) {
    this->job.id = order[i]->id;
    this->job.crop = crops[i];
    this->job.pts68 = order[i]->pts68;
    this->job.edit = edit;
    alignedShape(*order[i], Ms[i], N, this->job.shape);
    this->job.frame = this->frame_no;
    this->job.live = !every;
    this->has_job = true;
    this->wcv.notify_all();
  };
  for(size_t i = 0; i < order.size(); i++) {
    if(crops[i].empty()) continue;
    Result &r = this->results[order[i]->id];
    r.seen = (int)this->frame_no;
    if(every) {
      this->wcv.wait(lk, [this] { return !this->has_job || this->quit; });
      submit(i);
      this->wcv.wait(lk, [this] { return !this->has_job || this->quit; });
    } else if(r.face.empty() || !(r.edit == edit)) {
      pending++;
    }
  }
  if(!every && !this->has_job) {
    // live: the face whose result is oldest (or missing / for other slider values)
    int best = -1;
    long best_done = 0;
    for(size_t i = 0; i < order.size(); i++) {
      if(crops[i].empty()) continue;
      const Result &r = this->results[order[i]->id];
      long done = (r.face.empty() || !(r.edit == edit)) ? -1 : r.done;
      if(best < 0 || done < best_done) {
        best = (int)i;
        best_done = done;
      }
    }
    if(best >= 0) submit((size_t)best);
  }
  std::vector<std::pair<size_t, Result> > paste;
  for(size_t i = 0; i < order.size(); i++)
    if(!crops[i].empty()) {
      const Result &r = this->results[order[i]->id];
      if(!r.face.empty()) paste.push_back(std::make_pair(i, r));
    }
  for(std::map<int, Result>::iterator it = this->results.begin(); it != this->results.end();) {
    if((int)this->frame_no - it->second.seen > 60)
      this->results.erase(it++);
    else
      ++it;
  }
  for(auto it = this->shown_change.begin(); it != this->shown_change.end();)
    it = this->results.count(it->first) ? std::next(it) : this->shown_change.erase(it);
  double ms = this->last_ms;
  this->shown = (int)paste.size();
  this->pending = pending;
  lk.unlock();

  for(size_t k = 0; k < paste.size(); k++) {
    size_t i = paste[k].first;
    const Result &r = paste[k].second;
    const Person &p = *order[i];
    cv::Mat face = r.face;
    double fade = 1;
    if(r.done != this->frame_no) {
      if(r.change.flow.empty()) continue;  // from before 'every_frame' was turned off
      // the detail belongs to the expression it was made from, the motion also fits others
      cv::Point2f now[5];
      alignedShape(p, Ms[i], N, now);
      double d = 0;
      for(int q = 0; q < 5; q++) d += cv::norm(now[q] - r.shape[q]) / 5;
      auto fadeOut = [d](double from, double to) {
        double x = std::min(1.0, std::max(0.0, (d - from) / (to - from)));
        return 1 - x * x * (3 - 2 * x);
      };
      fade = fadeOut(0.06, 0.15);
      // glide to a new result within ~0.1 s instead of jumping
      Change now_change = follow(r.change, crops[i]);
      Change &c = this->shown_change[p.id];
      if(c.flow.empty()) {
        c = now_change;
      } else {
        double step = 1 - std::exp(-dt / 0.06);
        cv::addWeighted(c.flow, 1 - step, now_change.flow, step, 0, c.flow);
        cv::addWeighted(c.detail, 1 - step, now_change.detail, step, 0, c.detail);
      }
      face = applyChange(crops[i], c, fade, fadeOut(0.04, 0.1));
    }
    pasteAligned(frame, face, Ms[i], paste_mask, blend * p.pose_weight * (r.done == this->frame_no ? 1 : std::min(1.0, fade * 4)));
    if(this->debugOn())
      this->debugFace(p, Ms[i], N, r.done == this->frame_no ? DEBUG_RAN : DEBUG_REUSED,
                      "edited " + std::to_string((int)std::lround(ms)) + " ms, " + std::to_string(this->frame_no - r.done) + " frames old");
  }
}

std::string FaceEditModule::statusText() {
  std::lock_guard<std::mutex> g(this->wm);
  std::string s = std::to_string(this->shown) + (this->shown == 1 ? " face" : " faces") + " edited";
  if(this->pending) s += " · " + std::to_string(this->pending) + " waiting";
  if(this->last_ms > 0) s += " · " + std::to_string((int)std::lround(this->last_ms)) + " ms";
  return s;
}

std::string FaceEditModule::infoText() {
  std::string eng;
  {
    std::lock_guard<std::mutex> g(this->wm);
    eng = this->engine_name;
  }
  std::string base = Module::infoText();
  return eng.empty() ? base : base + " · " + eng;
}

}  // namespace mantle

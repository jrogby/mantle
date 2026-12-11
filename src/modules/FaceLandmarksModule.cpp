/*
 * FaceLandmarks: 68 facial landmarks (ibug 68 layout) per face from HRFFA
 * (High-Angle Robust Fast Face Alignment, PINTO0309, 2026; code MIT, weights
 * from the project's release). HRFFA works on a crop of the whole head, so it
 * keeps finding the face at profile and strong pitch, where 5-point detectors
 * give up, and it says per point whether it is visible.
 *
 * Use: FaceDetector (with or without its head detector) -> FaceLandmarks ->
 * face modules. A face the head detector found without a face (landmarks = 0)
 * gets its 5 points from the 68 when HRFFA sees nose and mouth; with
 * 'use_points = always' every face is aligned on HRFFA's points.
 *
 * Inputs : 0 image, 1 faces.
 * Outputs: 0 image (markers), 1 faces: the input fields, plus
 *            points68        "x y v ..." 68 x (x, y normalized, v 0 outside / 1 hidden / 2 visible)
 *            face_visible    1 if enough of the face is visible to align on
 *            landmarks = 1, the 5 points and the face box from the 68 (when filled/replaced)
 */

#include <algorithm>
#include <cmath>
#include <sstream>
#include "FaceLandmarksModule.h"
#include <opencv2/dnn.hpp>
#include "../Log.h"

namespace mantle {

MODULE_DECLARE(FaceLandmarks, "native",
               "68 face landmarks per face (HRFFA), robust to profile and strong up/down angles: fills in the eye/nose/mouth points for "
               "faces the head detector found, steadies them, and marks which points are visible.");

static void fl_model_changed(Property *property, void *userdata) { static_cast<FaceLandmarksModule *>(userdata)->requestModelReload(); }

FaceLandmarksModule::FaceLandmarksModule() : FaceAnalysisBase() {
  MODULE_INIT();
  this->properties["model"] =
      new Property("hrffa_hg0",
                   "Landmark model. hrffa_hg0: small CNN, fast; hrffa_vitt: ViT-Tiny, more accurate at extreme angles. "
                   "Speed: hg0 ~1-5 ms, vitt ~5-12 ms per face on CPU (both run on the GPU/Neural Engine with coreml)");
  this->properties["model"]->setChoices("hrffa_hg0;hrffa_vitt");
  this->properties["model"]->addCallback(fl_model_changed, this);
  this->properties["backend"] = new Property("coreml", OnnxModel::backendHelp());
  this->properties["backend"]->setChoices(OnnxModel::backendChoices());
  this->properties["backend"]->addCallback(fl_model_changed, this);
  this->properties["model_info"] = new Property("", "Loaded model: its inputs, inference engine and load time");
  this->properties["model_info"]->setReadOnly(true);
  this->properties["use_points"] =
      new Property("missing",
                   "Which faces get their eye/nose/mouth points from these landmarks. missing: only faces without points (found by the "
                   "head detector); always: every face (steadier alignment at hard angles, replaces the detector's points)");
  this->properties["use_points"]->setChoices("missing;always");
  this->properties["smoothing"] =
      new Property(0.5, "Steadies the 68 points (One-Euro filter: strong while the head is still, light while it moves). 0 = raw");
  this->properties["smoothing"]->setMin(0);
  this->properties["smoothing"]->setMax(1);
  this->properties["head_scale"] =
      new Property(1.7, "Without a head box: the crop is the face box grown by this factor (HRFFA expects the whole head)");
  this->properties["head_scale"]->setMin(1);
  this->properties["head_scale"]->setMax(3);
  this->properties["min_visible"] =
      new Property(6, "A face counts as visible (and gets 5 points) when at least this many nose and mouth points (of 29) are visible");
  this->properties["min_visible"]->setMin(0);
  this->properties["min_visible"]->setMax(29);
  this->properties["markers"] = new Property(false, "Draw the 68 points on the image output (green visible, orange hidden, red outside)");
  this->setPropertyGroup("Model", {"backend", "model"});
  this->setPropertyGroup("Landmarks", {"use_points", "smoothing", "head_scale", "min_visible"});
  this->setPropertyGroup("Display", {"markers"});
  this->setPropertyGroup("Internal", {"model_info"});
}

FaceLandmarksModule::~FaceLandmarksModule() {}

void FaceLandmarksModule::stop() {
  FaceAnalysisBase::stop();
  this->tracks.clear();
  this->last_tick = 0;
}

void FaceLandmarksModule::loadModel() {
  this->model_loaded = true;
  std::string m = this->property("model").asString();
  std::string file = m == "hrffa_vitt" ? "data/models/face_landmarks_hrffa_vitt_256.onnx" : "data/models/face_landmarks_hrffa_hg0_256.onnx";
  if(!this->net.load(file, this->property("backend").asString())) {
    this->setError("Unable to load " + file + " (scripts/download-models.sh hrffa): " + this->net.error());
    return;
  }
  this->net_size = this->net.imageSize() > 0 ? this->net.imageSize() : 256;
  this->property("model_info").setInfo(this->net.describe());
}

std::string FaceLandmarksModule::infoText() {
  std::string base = Module::infoText();
  return this->net.engine().empty() ? base : base + " · " + this->net.engine();
}

std::string FaceLandmarksModule::statusText() {
  std::ostringstream o;
  o << this->faces_in << (this->faces_in == 1 ? " face" : " faces");
  if(this->filled > 0) o << " · " << this->filled << " filled in";
  if(this->faces_in > 0) o << " · " << (int)std::lround(this->last_ms) << " ms";
  return o.str();
}

void FaceLandmarksModule::analyze(const cv::Mat &frame, DataGenericList &faces, cv::Mat &out) {
  if(!this->model_loaded) this->loadModel();
  this->filled = this->refined = 0;
  this->frame_no++;
  if(faces.empty() || this->net.empty()) return;
  const float W = (float)frame.cols, H = (float)frame.rows;
  const int S = this->net_size;

  // one square head crop per face: the head box, else the face box grown
  std::vector<cv::Mat> crops, Ts;
  std::vector<DataGenericContainer *> used;
  double hs = this->property("head_scale").asDouble();
  for(DataGenericContainer *c : faces) {
    cv::Rect2f b;
    if(has(c, "head_x") && has(c, "head_width")) {
      b = cv::Rect2f((float)(num(c, "head_x") * W), (float)(num(c, "head_y") * H), (float)(num(c, "head_width") * W),
                     (float)(num(c, "head_height") * H));
    } else if(has(c, "face_x") && has(c, "width")) {
      cv::Rect2f f((float)(num(c, "face_x") * W), (float)(num(c, "face_y") * H), (float)(num(c, "width") * W),
                   (float)(num(c, "height") * H));
      float side = std::max(f.width, f.height) * (float)hs;
      cv::Point2f ctr(f.x + f.width / 2, f.y + f.height / 2 - 0.1f * f.height);  // the head reaches higher than the chin goes down
      b = cv::Rect2f(ctr.x - side / 2, ctr.y - side / 2, side, side);
    } else {
      continue;
    }
    if(b.width < 8 || b.height < 8) continue;
    // HRFFA crop contract: long side x (1 + 2 * 0.05), centred, zero border
    float side = std::max(b.width, b.height) * 1.1f, s = S / side;
    cv::Mat T = cv::Mat(cv::Matx23d(s, 0, S / 2.0 - s * (b.x + b.width / 2), 0, s, S / 2.0 - s * (b.y + b.height / 2)), true);
    cv::Mat crop;
    cv::warpAffine(frame, crop, T, cv::Size(S, S), side > S ? cv::INTER_AREA : cv::INTER_LINEAR, cv::BORDER_CONSTANT);
    crops.push_back(crop);
    Ts.push_back(T);
    used.push_back(c);
  }
  if(crops.empty()) return;

  // students take RGB, (x / 255 - 0.5) / 0.5
  cv::Mat blob = cv::dnn::blobFromImages(crops, 1.0 / 127.5, cv::Size(S, S), cv::Scalar(127.5, 127.5, 127.5), true, false, CV_32F);
  std::map<std::string, cv::Mat> o;
  int64 t0 = cv::getTickCount();
  try {
    o = this->net.runBatch(blob);  // per face when the model has batch 1
  } catch(std::exception &e) {
    this->setError(std::string("landmark model failed: ") + e.what());
    return;
  }
  this->last_ms = (cv::getTickCount() - t0) * 1000.0 / cv::getTickFrequency();
  cv::Mat P = o.count("points") ? o["points"] : cv::Mat(), V = o.count("vis_logits") ? o["vis_logits"] : cv::Mat();
  if(P.empty() || P.total() < crops.size() * 68 * 2) {
    this->setError("unexpected landmark model output (expects 'points' [N,68,2])");
    return;
  }

  int64 now = cv::getTickCount();
  double dt = this->last_tick ? (now - this->last_tick) / cv::getTickFrequency() : 1.0 / 30;
  this->last_tick = now;
  dt = std::min(0.2, std::max(1.0 / 240, dt));
  double sm = std::min(1.0, std::max(0.0, this->property("smoothing").asDouble()));
  bool always = this->property("use_points").asString() == "always";
  int min_vis = this->property("min_visible").asInteger();
  bool draw = this->property("markers").asBool();
  if(draw) out = frame.clone();

  for(size_t i = 0; i < used.size(); i++) {
    DataGenericContainer *c = used[i];
    cv::Mat IT;
    cv::invertAffineTransform(Ts[i], IT);
    const float *pp = P.ptr<float>(0) + i * 68 * 2;
    const float *vp = V.empty() ? nullptr : V.ptr<float>(0) + i * 68 * 3;
    std::vector<cv::Point2f> pts(68);
    std::vector<int> vis(68, 2);
    for(int k = 0; k < 68; k++) {
      double x = pp[2 * k] * S, y = pp[2 * k + 1] * S;
      pts[k] = cv::Point2f((float)(IT.at<double>(0, 0) * x + IT.at<double>(0, 1) * y + IT.at<double>(0, 2)),
                           (float)(IT.at<double>(1, 0) * x + IT.at<double>(1, 1) * y + IT.at<double>(1, 2)));
      if(vp) vis[k] = (int)(std::max_element(vp + 3 * k, vp + 3 * k + 3) - (vp + 3 * k));
    }
    // One-Euro per face ID: speed in face widths per second
    int id = (int)num(c, "id", -1);
    if(id >= 0 && sm > 0) {
      Track &t = this->tracks[id];
      cv::Rect fb = cv::boundingRect(pts);
      float width = std::max(8.f, (float)fb.width);
      if(t.pts.size() != 68 || this->frame_no - t.last > 2) {
        t.pts = pts;
        t.speed = 0;
      } else {
        auto alpha = [dt](double cutoff) { return 1.0 / (1.0 + 1.0 / (2 * CV_PI * cutoff * dt)); };
        double move = 0;
        for(int k = 0; k < 68; k++) move += cv::norm(pts[k] - t.pts[k]);
        double speed = move / 68 / width / dt;
        t.speed = (float)(t.speed + alpha(1.0) * (speed - t.speed));
        double cutoff = 4.0 * (1 - sm) + 0.15 * sm + 25.0 * t.speed;
        float a = (float)alpha(cutoff);
        for(int k = 0; k < 68; k++) t.pts[k] += (pts[k] - t.pts[k]) * a;
      }
      t.last = this->frame_no;
      pts = t.pts;
    }

    int nv = 0;  // visible nose (27-35) and mouth (48-67) points
    for(int k = 27; k < 36; k++) nv += vis[k] == 2;
    for(int k = 48; k < 68; k++) nv += vis[k] == 2;
    bool visible = nv >= min_vis;
    std::ostringstream s68;
    s68.precision(5);
    for(int k = 0; k < 68; k++) s68 << (k ? " " : "") << pts[k].x / W << " " << pts[k].y / H << " " << vis[k];
    setStr(c, "points68", s68.str());
    set(c, "face_visible", visible ? 1 : 0);
    set(c, "points_visible", nv);

    bool had = num(c, "landmarks", 0) > 0;
    if(visible && (always || !had)) {
      // 5 points from the 68 (eye centres, nose tip, mouth corners), image-left first
      cv::Point2f e0(0, 0), e1(0, 0);
      for(int k = 36; k < 42; k++) e0 += pts[k] * (1.f / 6);
      for(int k = 42; k < 48; k++) e1 += pts[k] * (1.f / 6);
      cv::Point2f m0 = pts[48], m1 = pts[54];
      if(e0.x > e1.x) std::swap(e0, e1);
      if(m0.x > m1.x) std::swap(m0, m1);
      set(c, "left_eye_x", e0.x / W), set(c, "left_eye_y", e0.y / H);
      set(c, "right_eye_x", e1.x / W), set(c, "right_eye_y", e1.y / H);
      set(c, "nose_x", pts[30].x / W), set(c, "nose_y", pts[30].y / H);
      set(c, "mouth_left_x", m0.x / W), set(c, "mouth_left_y", m0.y / H);
      set(c, "mouth_right_x", m1.x / W), set(c, "mouth_right_y", m1.y / H);
      set(c, "landmarks", 1);
      if(!had) {
        // face box from the points: jaw line and brows
        cv::Rect2f fb = cv::boundingRect(pts);
        set(c, "face_x", fb.x / W), set(c, "face_y", fb.y / H);
        set(c, "width", fb.width / W), set(c, "height", fb.height / H);
        set(c, "x", (fb.x + fb.width / 2) / W), set(c, "y", (fb.y + fb.height / 2) / H);
        this->filled++;
      } else {
        this->refined++;
      }
    }
    if(draw) {
      float r = std::max(1.5f, frame.rows / 540.f);
      for(int k = 0; k < 68; k++) {
        cv::Scalar col = vis[k] == 2 ? cv::Scalar(80, 220, 80) : vis[k] == 1 ? cv::Scalar(0, 170, 255) : cv::Scalar(60, 60, 230);
        cv::circle(out, pts[k], (int)std::lround(r), col, cv::FILLED, cv::LINE_AA);
      }
    }
  }
  // forget faces not seen for a while
  for(auto it = this->tracks.begin(); it != this->tracks.end();)
    it = this->frame_no - it->second.last > 60 ? this->tracks.erase(it) : std::next(it);
}

}  // namespace mantle

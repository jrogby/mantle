/*
 * HeadPose: yaw / pitch / roll of every head, over the full circle, from
 * HFHPE (High-Angle Robust Fast Head Pose Estimation, PINTO0309, 2026; code
 * MIT) or 6DRepNet360 (Hempel et al., IEEE TIP 2024) for comparison. Works on
 * the head box (FaceDetector's head detector) or a grown face box.
 *
 * It also computes 'pose_weight' 0..1 per face: 1 while the head faces the
 * camera, fading to 0 between the yaw (and pitch) limits, with smoothing, so
 * FaceSwap / FaceRestore / FaceAge / FaceEdit fade out instead of pasting a
 * frontal face onto a profile ("a hidden swap beats a broken one").
 *
 * Inputs : 0 image, 1 faces.
 * Outputs: 0 image (axes when 'markers' is on), 1 faces with
 *            head_yaw    degrees, -180..180, 0 = facing the camera, + = turned towards the image's left
 *            head_pitch  degrees, + = looking up
 *            head_roll   degrees, + = tilted counter-clockwise in the image
 *            pose_conf   0..1 (HFHPE's von Mises kappa; 1 for 6DRepNet360)
 *            pose_weight 0..1 (see above)
 */

#include <algorithm>
#include <cmath>
#include <sstream>
#include "HeadPoseModule.h"
#include <opencv2/dnn.hpp>
#include "../Log.h"

namespace mantle {

MODULE_DECLARE(HeadPose, "native",
               "Head pose (yaw, pitch, roll) over the full circle for every face or head, and a weight that fades face effects (swap, "
               "restore, edit) out when the head turns too far.");
MODULE_CLASSIFY(HeadPose, "detection", "onnx", "head-pose");

static void hp_model_changed(Property *property, void *userdata) { static_cast<HeadPoseModule *>(userdata)->requestModelReload(); }

HeadPoseModule::HeadPoseModule() : FaceAnalysisBase() {
  MODULE_INIT();
  this->properties["model"] =
      new Property("hfhpe_hgnetv2",
                   "hfhpe_hgnetv2: HFHPE CNN 128 px over the full circle, fast on CoreML (default); hfhpe_vitt: HFHPE ViT-Tiny, "
                   "a few degrees more accurate, run it with backend ort_cpu (slow on CoreML); 6drepnet360: 6DRepNet360 (2023), for "
                   "comparison. Speed (M3 Max, per head): hgnetv2 ~2-6 ms, vitt ~22 ms on CPU, 6drepnet360 ~5 ms CoreML / 60 ms CPU");
  this->properties["model"]->setChoices("hfhpe_hgnetv2;hfhpe_vitt;6drepnet360");
  this->properties["model"]->addCallback(hp_model_changed, this);
  this->properties["backend"] = new Property("coreml", OnnxModel::backendHelp());
  this->properties["backend"]->setChoices(OnnxModel::backendChoices());
  this->properties["backend"]->addCallback(hp_model_changed, this);
  this->properties["model_info"] = new Property("", "Loaded model: its inputs, inference engine and load time");
  this->properties["model_info"]->setReadOnly(true);
  this->properties["yaw_start"] = new Property(55.0, "Effects start fading out when the head turns further than this (degrees)");
  this->properties["yaw_end"] = new Property(80.0, "Effects are off from this turn on (degrees)");
  this->properties["pitch_start"] = new Property(45.0, "Same for looking up or down: fade starts (degrees)");
  this->properties["pitch_end"] = new Property(70.0, "Same for looking up or down: off (degrees)");
  for(const char *k : {"yaw_start", "yaw_end", "pitch_start", "pitch_end"}) {
    this->properties[k]->setMin(0);
    this->properties[k]->setMax(180);
  }
  this->properties["smoothing"] =
      new Property(0.15, "Time constant (s) for smoothing the angles and the weight; uncertain frames (low confidence) count less");
  this->properties["smoothing"]->setMin(0);
  this->properties["smoothing"]->setMax(2);
  this->properties["head_scale"] = new Property(1.7, "Without a head box: the crop is the face box grown by this factor");
  this->properties["head_scale"]->setMin(1);
  this->properties["head_scale"]->setMax(3);
  this->properties["markers"] = new Property(false, "Draw the head axes and angles on the image output");
  this->setPropertyGroup("Model", {"backend", "model"});
  this->setPropertyGroup("Fade out", {"yaw_start", "yaw_end", "pitch_start", "pitch_end", "smoothing"});
  this->setPropertyGroup("Crop", {"head_scale"});
  this->setPropertyGroup("Display", {"markers"});
  this->setPropertyGroup("Internal", {"model_info"});
}

HeadPoseModule::~HeadPoseModule() {}

void HeadPoseModule::stop() {
  FaceAnalysisBase::stop();
  this->tracks.clear();
  this->last_tick = 0;
}

void HeadPoseModule::loadModel() {
  this->model_loaded = true;
  std::string m = this->property("model").asString();
  this->sixd = m == "6drepnet360";
  std::string file = this->sixd             ? "data/models/head_pose_6drepnet360.onnx"
                     : m == "hfhpe_hgnetv2" ? "data/models/head_pose_hfhpe_hgnetv2_128.onnx"
                                            : "data/models/head_pose_hfhpe_vitt_128.onnx";
  if(!this->net.load(file, this->property("backend").asString())) {
    this->setError("Unable to load " + file + " (scripts/download-models.sh pose): " + this->net.error());
    return;
  }
  this->net_size = this->net.imageSize() > 0 ? this->net.imageSize() : (this->sixd ? 224 : 128);
  this->property("model_info").setInfo(this->net.describe());
}

std::string HeadPoseModule::infoText() {
  std::string base = Module::infoText();
  return this->net.engine().empty() ? base : base + " · " + this->net.engine();
}

std::string HeadPoseModule::statusText() {
  std::ostringstream o;
  o << this->faces_in << (this->faces_in == 1 ? " head" : " heads");
  if(this->faces_in > 0) {
    o << " · yaw " << (int)std::lround(this->last_yaw) << "°";
    if(this->last_weight < 0.999) o << " · weight " << (int)std::lround(this->last_weight * 100) << "%";
    o << " · " << (int)std::lround(this->last_ms) << " ms";
  }
  return o.str();
}

static double fade(double a, double start, double end) {
  a = std::abs(a);
  if(a <= start) return 1;
  if(a >= end || end <= start) return 0;
  double t = (a - start) / (end - start);
  return 1 - t * t * (3 - 2 * t);
}

void HeadPoseModule::analyze(const cv::Mat &frame, DataGenericList &faces, cv::Mat &out) {
  if(!this->model_loaded) this->loadModel();
  this->frame_no++;
  if(faces.empty() || this->net.empty()) return;
  const float W = (float)frame.cols, H = (float)frame.rows;
  const int S = this->net_size;
  double hs = this->property("head_scale").asDouble();

  std::vector<cv::Mat> crops;
  std::vector<DataGenericContainer *> used;
  std::vector<cv::Rect2f> boxes;
  for(DataGenericContainer *c : faces) {
    cv::Rect2f b;
    if(has(c, "head_x") && has(c, "head_width")) {
      b = cv::Rect2f((float)(num(c, "head_x") * W), (float)(num(c, "head_y") * H), (float)(num(c, "head_width") * W),
                     (float)(num(c, "head_height") * H));
    } else if(has(c, "face_x") && has(c, "width")) {
      cv::Rect2f f((float)(num(c, "face_x") * W), (float)(num(c, "face_y") * H), (float)(num(c, "width") * W),
                   (float)(num(c, "height") * H));
      float side = std::max(f.width, f.height) * (float)hs;
      cv::Point2f ctr(f.x + f.width / 2, f.y + f.height / 2 - 0.1f * f.height);
      b = cv::Rect2f(ctr.x - side / 2, ctr.y - side / 2, side, side);
    } else {
      continue;
    }
    if(b.width < 8 || b.height < 8) continue;
    // HFHPE crop contract: +5% per side, square on the long side, centred, border replicated
    float m = this->sixd ? 0.f : 0.05f;
    cv::Rect2f g(b.x - b.width * m, b.y - b.height * m, b.width * (1 + 2 * m), b.height * (1 + 2 * m));
    float side = std::max(g.width, g.height), s = S / side;
    cv::Mat T = cv::Mat(cv::Matx23d(s, 0, S / 2.0 - s * (g.x + g.width / 2), 0, s, S / 2.0 - s * (g.y + g.height / 2)), true);
    cv::Mat crop;
    cv::warpAffine(frame, crop, T, cv::Size(S, S), side > S ? cv::INTER_AREA : cv::INTER_CUBIC, cv::BORDER_REPLICATE);
    crops.push_back(crop);
    used.push_back(c);
    boxes.push_back(b);
  }
  if(crops.empty()) return;

  cv::Mat blob;
  if(this->sixd) {
    // ImageNet mean/std, RGB
    blob = cv::dnn::blobFromImages(crops, 1.0 / 255, cv::Size(S, S), cv::Scalar(), true, false, CV_32F);
    const float mean[3] = {0.485f, 0.456f, 0.406f}, sd[3] = {0.229f, 0.224f, 0.225f};
    for(size_t n = 0; n < crops.size(); n++)
      for(int ch = 0; ch < 3; ch++) {
        cv::Mat plane(S, S, CV_32F, blob.ptr<float>((int)n, ch));
        plane = (plane - mean[ch]) / sd[ch];
      }
  } else {
    blob = cv::dnn::blobFromImages(crops, 1.0 / 127.5, cv::Size(S, S), cv::Scalar(127.5, 127.5, 127.5), true, false, CV_32F);
  }

  int64 t0 = cv::getTickCount();
  std::vector<cv::Mat> res;  // per face: yaw, pitch, roll (deg), conf
  try {
    std::map<std::string, cv::Mat> o = this->net.runBatch(blob);  // per face when the model has batch 1
    if(this->sixd) {
      cv::Mat a = o.begin()->second;  // yaw_pitch_roll [N,3], degrees
      for(size_t n = 0; n < crops.size(); n++) {
        const float *p = a.ptr<float>(0) + n * 3;
        res.push_back(cv::Mat(cv::Matx14d(p[0], p[1], p[2], 1.0), true));
      }
    } else {
      cv::Mat cs = o["cos_sin"], kp = o.count("kappa") ? o["kappa"] : cv::Mat();
      for(size_t n = 0; n < crops.size(); n++) {
        const float *p = cs.ptr<float>(0) + n * 6;
        double yaw = std::atan2(p[1], p[0]) * 180 / CV_PI, pitch = std::atan2(p[3], p[2]) * 180 / CV_PI,
               roll = std::atan2(p[5], p[4]) * 180 / CV_PI;
        double k = kp.empty() ? 50 : std::min({kp.ptr<float>(0)[n * 3], kp.ptr<float>(0)[n * 3 + 1], kp.ptr<float>(0)[n * 3 + 2]});
        res.push_back(cv::Mat(cv::Matx14d(yaw, pitch, roll, std::min(1.0, k / 50.0)), true));
      }
    }
  } catch(std::exception &e) {
    this->setError(std::string("head pose model failed: ") + e.what());
    return;
  }
  this->last_ms = (cv::getTickCount() - t0) * 1000.0 / cv::getTickFrequency();

  int64 now = cv::getTickCount();
  double dt = this->last_tick ? (now - this->last_tick) / cv::getTickFrequency() : 1.0 / 30;
  this->last_tick = now;
  dt = std::min(0.2, std::max(1.0 / 240, dt));
  double tau = this->property("smoothing").asDouble();
  double ys = this->property("yaw_start").asDouble(), ye = this->property("yaw_end").asDouble();
  double ps = this->property("pitch_start").asDouble(), pe = this->property("pitch_end").asDouble();
  bool draw = this->property("markers").asBool();
  if(draw) out = frame.clone();

  for(size_t n = 0; n < used.size(); n++) {
    DataGenericContainer *c = used[n];
    const double *r = res[n].ptr<double>(0);
    double ang[3] = {r[0], r[1], r[2]}, conf = r[3];
    int id = (int)num(c, "id", -1);
    double w = fade(ang[0], ys, ye) * fade(ang[1], ps, pe);
    if(id >= 0 && tau > 0) {
      // circular EMA; low-confidence frames move it less
      Track &t = this->tracks[id];
      double a = (1 - std::exp(-dt / tau)) * std::max(0.1, conf);
      if(!t.init || this->frame_no - t.last > 2) a = 1, t.init = true;
      for(int k = 0; k < 3; k++) {
        t.c[k] += (std::cos(ang[k] * CV_PI / 180) - t.c[k]) * a;
        t.s[k] += (std::sin(ang[k] * CV_PI / 180) - t.s[k]) * a;
        ang[k] = std::atan2(t.s[k], t.c[k]) * 180 / CV_PI;
      }
      w = fade(ang[0], ys, ye) * fade(ang[1], ps, pe);
      t.weight += (w - t.weight) * (a == 1 ? 1 : 1 - std::exp(-dt / tau));
      w = t.weight;
      t.last = this->frame_no;
    }
    set(c, "head_yaw", ang[0]);
    set(c, "head_pitch", ang[1]);
    set(c, "head_roll", ang[2]);
    set(c, "pose_conf", conf);
    set(c, "pose_weight", w);
    if(n == 0) this->last_yaw = ang[0], this->last_weight = w;

    if(draw) {
      // axes: R = Rroll(image) * Ryaw * Rpitch, x right cheek (red), y chin (green), z nose (blue)
      double p = ang[1] * CV_PI / 180, y = ang[0] * CV_PI / 180, rl = ang[2] * CV_PI / 180;
      cv::Matx33d Rp(1, 0, 0, 0, std::cos(p), std::sin(p), 0, -std::sin(p), std::cos(p));
      cv::Matx33d Ry(std::cos(y), 0, std::sin(y), 0, 1, 0, -std::sin(y), 0, std::cos(y));
      cv::Matx33d Rr(std::cos(rl), std::sin(rl), 0, -std::sin(rl), std::cos(rl), 0, 0, 0, 1);
      cv::Matx33d R = Rr * Ry * Rp;
      cv::Point2f ctr(boxes[n].x + boxes[n].width / 2, boxes[n].y + boxes[n].height / 2);
      float L = boxes[n].width * 0.6f;
      cv::Vec3d axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, -1}};
      cv::Scalar cols[3] = {cv::Scalar(60, 60, 230), cv::Scalar(80, 220, 80), cv::Scalar(230, 140, 40)};
      int th = std::max(2, frame.rows / 360);
      for(int k = 0; k < 3; k++) {
        cv::Vec3d v = R * axes[k];
        cv::arrowedLine(out, ctr, ctr + cv::Point2f((float)v[0], (float)v[1]) * L, cols[k], th, cv::LINE_AA, 0, 0.15);
      }
      char buf[64];
      snprintf(buf, sizeof(buf), "y%+.0f p%+.0f r%+.0f  %.0f%%", ang[0], ang[1], ang[2], w * 100);
      cv::putText(out, buf, cv::Point((int)boxes[n].x, std::max(14, (int)boxes[n].y - 6)), cv::FONT_HERSHEY_SIMPLEX,
                  std::max(0.5, frame.rows / 1440.0), cv::Scalar(255, 255, 255), std::max(1, th / 2), cv::LINE_AA);
    }
  }
  for(auto it = this->tracks.begin(); it != this->tracks.end();)
    it = this->frame_no - it->second.last > 60 ? this->tracks.erase(it) : std::next(it);
}

}  // namespace mantle

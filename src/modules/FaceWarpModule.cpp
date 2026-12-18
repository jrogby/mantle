/*
 * FaceWarp: bends faces like the filters of phone apps: no neural network of
 * its own, only FaceMesh's points and a warp of the picture.
 *
 * Input 0 "image": camera image (FaceDetector 'source').
 * Input 1 "faces": FaceMesh 'faces' (needs 'mesh478').
 *
 * Each slider places a few local warps on the mesh: grow or shrink around a
 * point, push a point aside, or twist. Every warp fades to nothing at the edge
 * of its ellipse, so the picture around the face stays in one piece. The
 * ellipses lie in the plane of the face and get narrower as the head turns.
 * The warps are added up on a coarse grid, which is scaled up to the face's
 * size and used to sample the picture once.
 */

#include <algorithm>
#include <cmath>
#include "FaceWarpModule.h"
#include "../Log.h"

namespace mantle {

MODULE_DECLARE(FaceWarp, "native",
               "Bends faces live: big eyes, slim jaw, long chin, smile, big head, swirl; ready-made ones in 'preset'. No AI model of its "
               "own, a few ms per face. Connect FaceMesh 'faces' and FaceDetector 'source'. 'trigger' can tie it to an expression, e.g. "
               "an open mouth.");
MODULE_CLASSIFY(FaceWarp, "face-fx", "cpu", "face-edit");

static void fw_preset(Property *, void *userdata) { static_cast<FaceWarpModule *>(userdata)->applyPreset(); }
static void fw_slider(Property *, void *userdata) { static_cast<FaceWarpModule *>(userdata)->sliderChanged(); }

enum { EYES, BROWS, NOSE, MOUTH, SMILE, CHEEKS, JAW, CHIN, FOREHEAD, HEAD, TWIST, SLIDERS };
static const char *NAMES[SLIDERS] = {"eyes", "brows", "nose", "mouth", "smile", "cheeks", "jaw", "chin", "forehead", "head", "twist"};
static const char *HELP[SLIDERS] = {
    "Bigger (+) or smaller (-) eyes",
    "Raise (+) or lower (-) the eyebrows",
    "Bigger (+) or smaller (-) nose",
    "Bigger (+) or smaller (-) mouth",
    "Pull the corners of the mouth up (+) or down (-)",
    "Puff up (+) or suck in (-) the cheeks",
    "Wider (+) or slimmer (-) jaw",
    "Longer (+) or shorter (-) chin",
    "Higher (+) or lower (-) forehead",
    "Bigger (+) or smaller (-) head",
    "Swirl the face to either side",
};

static const struct Preset {
  const char *name;
  double v[SLIDERS];
} PRESETS[] = {
    //              eyes  brows nose  mouth smile cheeks jaw  chin  fore  head  twist
    {"beauty", {0.25, 0.1, -0.25, 0.1, 0.1, 0, -0.35, 0, 0, 0, 0}},
    {"doll", {0.8, 0.3, -0.5, -0.3, 0.2, 0, -0.6, -0.2, 0.2, 0, 0}},
    {"baby", {0.6, 0.2, -0.5, -0.3, 0.2, 0.6, 0.3, -0.8, 0.6, 0, 0}},
    {"alien", {1, 0.5, -0.9, -0.7, 0, -0.4, -1, 0.2, 1, 0, 0}},
    {"bobblehead", {0.3, 0, 0, 0, 0.3, 0, 0, 0, 0, 1, 0}},
    {"pinhead", {0, 0, 0, 0, 0, 0, 0, 0, 0, -1, 0}},
    {"chipmunk", {0.2, 0.3, -0.3, -0.3, 0.3, 1, 0.8, -0.3, 0, 0, 0}},
    {"long_face", {-0.2, 0.4, 0.2, 0, -0.4, -0.5, -0.5, 1, 0.8, 0, 0}},
    {"big_nose", {-0.3, 0, 1, 0, 0, 0, 0, -0.2, 0, 0, 0}},
    {"big_mouth", {-0.3, 0.2, -0.3, 1, 0.5, 0, 0.3, 0, 0, 0, 0}},
    {"grin", {0.1, 0.4, 0, 0.3, 1, 0.3, 0, 0, 0, 0, 0}},
    {"grumpy", {-0.3, -1, 0.2, 0, -1, 0.2, 0.5, 0, -0.5, 0, 0}},
    {"caricature", {0.5, 0.6, 0.8, 0.5, 0.6, 0, -0.5, 0.8, -0.3, 0.4, 0}},
    {"swirl", {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}},
};

FaceWarpModule::FaceWarpModule() : FaceFxBase() {
  MODULE_INIT();
  if(this->output_infos.count(0)) this->output_infos[0]->setDescription("Image with warped faces (3-channel BGR)");
  if(this->input_infos.count(1)) this->input_infos[1]->setDescription("FaceMesh 'faces' (needs the mesh points)");
  std::string names;
  for(const Preset &p : PRESETS) names += std::string(p.name) + ";";
  this->properties["preset"] = new Property("doll", "Ready-made face, sets all sliders; custom = your own");
  this->properties["preset"]->setChoices(names + "custom");
  this->properties["preset"]->addCallback(fw_preset, this);
  for(int i = 0; i < SLIDERS; i++) {
    this->properties[NAMES[i]] = new Property(0.0, std::string(HELP[i]) + ", -1..1");
    this->properties[NAMES[i]]->setMin(-1);
    this->properties[NAMES[i]]->setMax(1);
  }
  this->applyPreset();
  for(const char *name : NAMES) this->properties[name]->addCallback(fw_slider, this);
  this->properties["strength"] = new Property(1.0, "Strength of all sliders together 0..1");
  this->properties["strength"]->setMin(0);
  this->properties["strength"]->setMax(1);
  this->setPropertyGroup(
      "Face", {"preset", "strength", "eyes", "brows", "nose", "mouth", "smile", "cheeks", "jaw", "chin", "forehead", "head", "twist"});
  this->addTriggerProperties();
}

FaceWarpModule::~FaceWarpModule() {}

void FaceWarpModule::applyPreset() {
  std::string name = this->property("preset").asString();
  for(const Preset &p : PRESETS) {
    if(name != p.name) continue;
    this->applying = true;
    for(int i = 0; i < SLIDERS; i++) this->property(NAMES[i]).set(p.v[i]);
    this->applying = false;
  }
}

void FaceWarpModule::sliderChanged() {
  if(this->applying) return;
  std::string name = this->property("preset").asString();
  for(const Preset &p : PRESETS) {
    if(name != p.name) continue;
    // callbacks fire on every set (also restoring a slot): only a real change leaves the preset
    for(int i = 0; i < SLIDERS; i++)
      if(std::fabs(this->property(NAMES[i]).asDouble() - p.v[i]) > 1e-6) {
        this->property("preset").set("custom");
        return;
      }
  }
}

std::string FaceWarpModule::statusText() {
  std::string s = std::to_string(this->shown) + (this->shown == 1 ? " face" : " faces") + " warped";
  if(this->no_mesh > 0) s += " · " + std::to_string(this->no_mesh) + " without mesh";
  return s;
}

namespace {

// One local warp: an ellipse around c with the half axes a and b
struct Warp {
  enum Kind { SCALE, SHIFT, TURN } kind;
  cv::Point2f c, a, b;
  float amount;      // SCALE: 0..1 grows, < 0 shrinks; TURN: rad at the centre
  cv::Point2f move;  // SHIFT
};

// The face's own axes in the picture, each one face width long
struct Axes {
  cv::Point2f right, up;
};

Axes axesOf(const std::vector<cv::Point3f> &m) {
  cv::Point3f r = m[454] - m[234], u = m[10] - m[152];  // side to side, chin to forehead
  float width = (float)cv::norm(r), height = (float)cv::norm(u);
  Axes x;
  x.right = cv::Point2f(r.x, r.y);
  x.up = cv::Point2f(u.x, u.y) * (width / std::max(1.f, height));
  // seen from the side the face has no width left: keep the ellipses open
  auto atLeast = [width](cv::Point2f &v, cv::Point2f other) {
    float n = (float)cv::norm(v), k = 0.4f * width;
    if(n >= k) return;
    if(n < 0.05f * width) v = other, n = std::max(1.f, (float)cv::norm(other));
    v *= k / n;
  };
  atLeast(x.right, cv::Point2f(-x.up.y, x.up.x));
  atLeast(x.up, cv::Point2f(x.right.y, -x.right.x));
  return x;
}

std::vector<Warp> warpsFor(const std::vector<cv::Point3f> &m, const double *v) {
  const Axes x = axesOf(m);
  auto at = [&m](std::initializer_list<int> points) {
    cv::Point2f sum;
    for(int k : points) sum += cv::Point2f(m[k].x, m[k].y);
    return sum * (1.f / points.size());
  };
  std::vector<Warp> w;
  // sizes in face widths
  auto scale = [&](cv::Point2f c, float rx, float ry, double value, double grow, double shrink) {
    if(value != 0) w.push_back({Warp::SCALE, c, x.right * rx, x.up * ry, (float)(value * (value > 0 ? grow : shrink)), {}});
  };
  auto shift = [&](cv::Point2f c, float r, double value, float right, float up) {
    if(value != 0) w.push_back({Warp::SHIFT, c, x.right * r, x.up * r, 0, (x.right * right + x.up * up) * (float)value});
  };
  cv::Point2f middle = at({10, 152, 234, 454});
  if(v[TWIST] != 0) w.push_back({Warp::TURN, middle, x.right * 0.85f, x.up * 0.95f, (float)(v[TWIST] * 1.6), {}});
  scale(middle, 1.15f, 1.35f, v[HEAD], 0.5, 0.8);
  scale(at({33, 133, 159, 145}), 0.25f, 0.22f, v[EYES], 0.5, 0.7);
  scale(at({263, 362, 386, 374}), 0.25f, 0.22f, v[EYES], 0.5, 0.7);
  scale(at({4, 195, 5}), 0.24f, 0.34f, v[NOSE], 0.5, 0.6);
  scale(at({61, 291, 0, 17}), 0.36f, 0.26f, v[MOUTH], 0.5, 0.6);
  scale(at({205}), 0.3f, 0.32f, v[CHEEKS], 0.4, 0.5);
  scale(at({425}), 0.3f, 0.32f, v[CHEEKS], 0.4, 0.5);
  shift(at({61}), 0.22f, v[SMILE], -0.04f, 0.09f);
  shift(at({291}), 0.22f, v[SMILE], 0.04f, 0.09f);
  shift(at({105, 66}), 0.2f, v[BROWS], 0, 0.07f);
  shift(at({334, 296}), 0.2f, v[BROWS], 0, 0.07f);
  for(int k : {58, 172, 150}) shift(at({k}), 0.32f, v[JAW], -0.1f, 0);
  for(int k : {288, 397, 379}) shift(at({k}), 0.32f, v[JAW], 0.1f, 0);
  shift(at({152}), 0.4f, v[CHIN], 0, -0.15f);
  shift(at({10}) + x.up * 0.1f, 0.42f, v[FOREHEAD], 0, 0.16f);
  return w;
}

void applyWarps(cv::Mat &frame, const std::vector<Warp> &warps) {
  // the part of the picture the ellipses reach
  std::vector<cv::Point2f> reach(warps.size());
  cv::Point2f lo(1e9f, 1e9f), hi(-1e9f, -1e9f);
  for(size_t i = 0; i < warps.size(); i++) {
    const Warp &w = warps[i];
    reach[i] = cv::Point2f(std::hypot(w.a.x, w.b.x), std::hypot(w.a.y, w.b.y));
    lo.x = std::min(lo.x, w.c.x - reach[i].x), lo.y = std::min(lo.y, w.c.y - reach[i].y);
    hi.x = std::max(hi.x, w.c.x + reach[i].x), hi.y = std::max(hi.y, w.c.y + reach[i].y);
  }
  cv::Rect box(cv::Point(cvFloor(lo.x), cvFloor(lo.y)), cv::Point(cvCeil(hi.x) + 1, cvCeil(hi.y) + 1));
  box &= cv::Rect(0, 0, frame.cols, frame.rows);
  if(box.empty()) return;

  // where each grid point takes its picture from, as an offset
  const int step = std::max(1, std::max(box.width, box.height) / 180);
  cv::Size grid((box.width + step - 1) / step, (box.height + step - 1) / step);
  cv::Mat offset(grid, CV_32FC2, cv::Scalar(0, 0)), push(grid, CV_32FC3, cv::Scalar(0, 0, 0));
  auto toGrid = [step](float p, int from) { return (p - from + 0.5f) / step - 0.5f; };
  for(size_t i = 0; i < warps.size(); i++) {
    const Warp &w = warps[i];
    const float det = w.a.x * w.b.y - w.a.y * w.b.x;
    if(std::fabs(det) < 1e-3f) continue;
    int x0 = std::max(0, cvFloor(toGrid(w.c.x - reach[i].x, box.x))),
        x1 = std::min(grid.width - 1, cvCeil(toGrid(w.c.x + reach[i].x, box.x)));
    int y0 = std::max(0, cvFloor(toGrid(w.c.y - reach[i].y, box.y))),
        y1 = std::min(grid.height - 1, cvCeil(toGrid(w.c.y + reach[i].y, box.y)));
    for(int y = y0; y <= y1; y++) {
      cv::Vec2f *o = offset.ptr<cv::Vec2f>(y);
      cv::Vec3f *q = push.ptr<cv::Vec3f>(y);
      for(int x = x0; x <= x1; x++) {
        cv::Point2f d(box.x + (x + 0.5f) * step - 0.5f - w.c.x, box.y + (y + 0.5f) * step - 0.5f - w.c.y);
        float u = (d.x * w.b.y - d.y * w.b.x) / det, v = (d.y * w.a.x - d.x * w.a.y) / det, r2 = u * u + v * v;
        if(r2 >= 1) continue;
        float f = (1 - r2) * (1 - r2);
        if(w.kind == Warp::SCALE) {
          o[x] -= cv::Vec2f(d.x, d.y) * (w.amount * f);
        } else if(w.kind == Warp::TURN) {
          float c = std::cos(w.amount * f), s = std::sin(w.amount * f);
          o[x] += cv::Vec2f(c * d.x - s * d.y - d.x, s * d.x + c * d.y - d.y);
        } else {
          q[x] += cv::Vec3f(w.move.x * f, w.move.y * f, f);
        }
      }
    }
  }
  // neighbouring pushes (along the jaw) share the work instead of adding up
  for(int y = 0; y < grid.height; y++) {
    cv::Vec2f *o = offset.ptr<cv::Vec2f>(y);
    const cv::Vec3f *q = push.ptr<cv::Vec3f>(y);
    for(int x = 0; x < grid.width; x++) {
      float k = 1 / std::max(1.f, q[x][2]);
      o[x] -= cv::Vec2f(q[x][0] * k, q[x][1] * k);
    }
  }

  cv::Mat map, out;
  cv::resize(offset, map, grid * step, 0, 0, cv::INTER_LINEAR);
  map = map(cv::Rect(0, 0, box.width, box.height));
  for(int y = 0; y < map.rows; y++) {
    cv::Vec2f *p = map.ptr<cv::Vec2f>(y);
    for(int x = 0; x < map.cols; x++) p[x] += cv::Vec2f((float)(box.x + x), (float)(box.y + y));
  }
  cv::remap(frame, out, map, cv::noArray(), cv::INTER_LINEAR, cv::BORDER_REFLECT_101);
  out.copyTo(frame(box));
}

}  // namespace

void FaceWarpModule::render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t) {
  double v[SLIDERS], strength = this->property("strength").asDouble();
  for(int i = 0; i < SLIDERS; i++) v[i] = this->property(NAMES[i]).asDouble();
  int done = 0, missing = 0;
  for(const Person &p : people) {
    if(p.mesh.empty()) {
      missing++;
      continue;
    }
    double k = strength * p.pose_weight;
    if(k < 0.005) continue;
    double now[SLIDERS];
    for(int i = 0; i < SLIDERS; i++) now[i] = std::min(1.0, std::max(-1.0, v[i])) * k;
    std::vector<Warp> warps = warpsFor(p.mesh, now);
    if(warps.empty()) continue;
    applyWarps(frame, warps);
    done++;
  }
  this->shown = done;
  this->no_mesh = missing;
}

}  // namespace mantle

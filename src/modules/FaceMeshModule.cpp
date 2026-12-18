/*
 * FaceMesh: 478 points in 3-D per face (468 on the face, 10 on the irises)
 * with MediaPipe's face landmark model (Google, Apache License 2.0; ONNX
 * conversion from visomaster-assets). ~2 ms per face on the CPU.
 *
 * The model looks at a square around the face, turned so the eyes are level.
 * On the first frame that square comes from the detector's box and eyes, after
 * that from the face's previous mesh, which is steadier.
 *
 * Inputs : 0 image, 1 faces.
 * Outputs: 0 image (with the mesh drawn), 1 faces: the input fields, plus
 *            mesh478     "x y z ..." 478 x (x, y normalized 0..1; z depth in the
 *                        unit of x, smaller is closer, 0 at the head's centre)
 *            mesh_score  0..1, how sure the model is that this is a face
 *          and with 'expressions' on, from MediaPipe's blendshape model (~0.5 ms):
 *            expr_mouth_open, expr_smile, expr_kiss, expr_brows_up,
 *            expr_blink, expr_wink   0..1
 *            blendshapes "v ..." the 52 ARKit values (order: FaceMeshData.h)
 * Triangles and contour lines: FaceMeshData.h.
 */

#include <algorithm>
#include <cmath>
#include <set>
#include <sstream>
#include "FaceMeshModule.h"
#include "FaceMeshData.h"
#include <opencv2/dnn.hpp>
#include "../Log.h"

namespace mantle {

MODULE_DECLARE(
    FaceMesh, "native",
    "3-D face mesh: 478 points per face including the irises (MediaPipe), ~2 ms per face. Draws it as lines, wireframe, points "
    "or a shaded mask, and passes the points on to other modules. Also measures expressions (smile, open mouth, wink...) that face "
    "effects can react to ('trigger'). Connect FaceDetector 'source' and 'faces'.");
MODULE_CLASSIFY(FaceMesh, "detection", "onnx", "face-detect");

static void fm_model_changed(Property *property, void *userdata) { static_cast<FaceMeshModule *>(userdata)->requestModelReload(); }

static const int SIZE = 256;                // model input
static const int EYE_OUTER[2] = {33, 263};  // outer eye corners, image left and right
static const char *EXPRESSION_MODEL = "data/models/face_mesh_mediapipe_blendshapes.onnx";
static const int LIDS[2][2] = {{159, 145}, {386, 374}};  // middle of the upper and lower lid, same order as the irises
static const char *MODEL = "data/models/face_mesh_mediapipe_478.onnx";

FaceMeshModule::FaceMeshModule() : FaceAnalysisBase() {
  MODULE_INIT();
  this->properties["backend"] = new Property("ort_cpu", OnnxModel::backendHelp() + std::string(". The CPU needs ~2 ms per face"));
  this->properties["backend"]->setChoices(OnnxModel::backendChoices());
  this->properties["backend"]->addCallback(fm_model_changed, this);
  this->properties["model_info"] = new Property("", "Loaded model: its inputs, inference engine and load time");
  this->properties["model_info"]->setReadOnly(true);
  this->properties["min_score"] = new Property(0.5, "Drop the mesh when the model is less sure than this that it sees a face");
  this->properties["min_score"]->setMin(0);
  this->properties["min_score"]->setMax(1);
  this->properties["smoothing"] =
      new Property(0.5, "Steadies the points (One-Euro filter: strong while the head is still, light while it moves). 0 = raw");
  this->properties["smoothing"]->setMin(0);
  this->properties["smoothing"]->setMax(1);

  this->properties["expressions"] = new Property(true,
                                                 "Measure expressions: mouth_open, smile, kiss, brows_up, blink, wink, each 0..1, for "
                                                 "the 'trigger' of face effects. Speed: under 1 ms per face");
  this->properties["show_values"] = new Property(false, "Draw the expression values as bars next to the face");

  this->properties["style"] = new Property("wireframe",
                                           "wireframe: all triangles; contours: eyes, brows, nose, lips and face outline; points: the 478 "
                                           "points; mask: shaded 3-D surface; off: no drawing, only the data");
  this->properties["style"]->setChoices("wireframe;contours;points;mask;off");
  this->properties["color"] = new Property("cyan", "Colour of the mesh. depth: near parts warm, far parts cold");
  this->properties["color"]->setChoices("cyan;green;gold;pink;white;depth");
  this->properties["opacity"] = new Property(0.7, "How much the mesh covers the picture 0..1");
  this->properties["opacity"]->setMin(0);
  this->properties["opacity"]->setMax(1);
  this->properties["irises"] = new Property(true, "Draw the irises too");
  this->properties["black_background"] = new Property(false, "Draw the mesh on black instead of on the picture");
  this->setPropertyGroup("Mesh", {"min_score", "smoothing", "expressions"});
  this->setPropertyGroup("Display", {"style", "color", "opacity", "irises", "black_background", "show_values"});
  this->setPropertyGroup("Internal", {"backend", "model_info"});
}

FaceMeshModule::~FaceMeshModule() {}

void FaceMeshModule::stop() {
  FaceAnalysisBase::stop();
  this->last.clear();
  this->smoother.clear();
  this->last_tick = 0;
}

void FaceMeshModule::loadModel() {
  this->model_loaded = true;
  if(!this->net.load(MODEL, this->property("backend").asString())) {
    this->setError(std::string("Unable to load ") + MODEL + " (scripts/download-models.sh mesh): " + this->net.error());
    return;
  }
  if(!this->expression_net.load(EXPRESSION_MODEL, "ort_cpu"))
    LOGM(MANTLE_WARNING,
         "no expressions, unable to load " << EXPRESSION_MODEL << " (scripts/download-models.sh mesh): " << this->expression_net.error());
  this->property("model_info").setInfo(this->net.describe());
}

std::string FaceMeshModule::infoText() {
  std::string base = Module::infoText();
  return this->net.engine().empty() ? base : base + " · " + this->net.engine();
}

std::string FaceMeshModule::statusText() {
  std::ostringstream o;
  o << this->found << (this->found == 1 ? " mesh" : " meshes");
  if(this->found < this->faces_in) o << " of " << this->faces_in << " faces";
  if(this->faces_in > 0) o << " · " << (int)std::lround(this->last_ms) << " ms";
  return o.str();
}

bool FaceMeshModule::cropFromFace(DataGenericContainer *c, float W, float H, Crop &crop) {
  if(!has(c, "face_x") || !has(c, "width")) return false;
  cv::Rect2f b((float)num(c, "face_x") * W, (float)num(c, "face_y") * H, (float)num(c, "width") * W, (float)num(c, "height") * H);
  if(b.width < 8 || b.height < 8) return false;
  crop.center = cv::Point2f(b.x + b.width / 2, b.y + b.height / 2);
  crop.side = std::max(b.width, b.height) * 1.5f;
  crop.angle = 0;
  if(num(c, "landmarks", 0) > 0 && has(c, "left_eye_x") && has(c, "right_eye_x"))
    crop.angle =
        std::atan2((float)(num(c, "right_eye_y") - num(c, "left_eye_y")) * H, (float)(num(c, "right_eye_x") - num(c, "left_eye_x")) * W);
  return true;
}

FaceMeshModule::Crop FaceMeshModule::cropFromMesh(const Mesh &m) {
  cv::Point3f eyes = m[EYE_OUTER[1]] - m[EYE_OUTER[0]];
  Crop crop;
  crop.angle = std::atan2(eyes.y, eyes.x);
  // bounding box along the eye line
  cv::Point2f u(std::cos(crop.angle), std::sin(crop.angle)), v(-u.y, u.x);
  float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
  for(const cv::Point3f &p : m) {
    float q[2] = {p.x * u.x + p.y * u.y, p.x * v.x + p.y * v.y};
    for(int k = 0; k < 2; k++) lo[k] = std::min(lo[k], q[k]), hi[k] = std::max(hi[k], q[k]);
  }
  crop.center = u * ((lo[0] + hi[0]) / 2) + v * ((lo[1] + hi[1]) / 2);
  crop.side = std::max(hi[0] - lo[0], hi[1] - lo[1]) * 1.5f;
  return crop;
}

// The mesh in the crop, in pixels of the frame; returns the score
double FaceMeshModule::run(const cv::Mat &frame, const Crop &crop, Mesh &m) {
  m.clear();
  const double s = SIZE / crop.side, cs = std::cos(crop.angle), sn = std::sin(crop.angle);
  cv::Matx23d T(s * cs, s * sn, SIZE / 2.0 - s * (cs * crop.center.x + sn * crop.center.y),  //
                -s * sn, s * cs, SIZE / 2.0 - s * (-sn * crop.center.x + cs * crop.center.y));
  cv::Mat face;
  cv::warpAffine(frame, face, T, cv::Size(SIZE, SIZE), cv::INTER_LINEAR, cv::BORDER_REPLICATE);
  cv::Mat blob = cv::dnn::blobFromImage(face, 1.0 / 255, face.size(), cv::Scalar(), true, false, CV_32F);
  std::map<std::string, cv::Mat> o;
  int64 t0 = cv::getTickCount();
  try {
    o = this->net.runAll({std::make_pair(std::string(), blob)});
  } catch(std::exception &e) {
    this->setError(std::string("face mesh model failed: ") + e.what());
    return 0;
  }
  this->last_ms = (cv::getTickCount() - t0) * 1000.0 / cv::getTickFrequency();
  const cv::Mat &P = o["Identity"], &S = o["Identity_1"];
  if(P.total() != FaceMeshData::POINTS * 3 || S.empty()) {
    this->setError("unexpected face mesh model output (expects 478 x 3 points and a score)");
    return 0;
  }
  m.resize(FaceMeshData::POINTS);
  const float *p = P.ptr<float>();
  for(int k = 0; k < FaceMeshData::POINTS; k++) {
    double x = (p[3 * k] - SIZE / 2.0) / s, y = (p[3 * k + 1] - SIZE / 2.0) / s;
    m[k] = cv::Point3f((float)(cs * x - sn * y) + crop.center.x, (float)(sn * x + cs * y) + crop.center.y, (float)(p[3 * k + 2] / s));
  }
  return 1 / (1 + std::exp(-S.ptr<float>()[0]));
}

void FaceMeshModule::analyze(const cv::Mat &frame, DataGenericList &faces, cv::Mat &out) {
  if(!this->model_loaded) this->loadModel();
  this->frame_no++;
  const std::string style = this->property("style").asString();
  if(style != "off") out = this->property("black_background").asBool() ? cv::Mat::zeros(frame.size(), frame.type()) : frame.clone();

  int64 now = cv::getTickCount();
  double dt = this->last_tick ? (now - this->last_tick) / cv::getTickFrequency() : 1.0 / 30;
  this->last_tick = now;
  dt = std::min(0.2, std::max(1.0 / 240, dt));
  if(faces.empty() || this->net.empty()) {
    this->found = 0;
    return;
  }

  const float W = (float)frame.cols, H = (float)frame.rows;
  const double smoothing = this->property("smoothing").asDouble(), min_score = this->property("min_score").asDouble();
  std::vector<Mesh> meshes;
  std::vector<DataGenericContainer *> drawn;
  for(DataGenericContainer *c : faces) {
    Crop crop;
    if(!cropFromFace(c, W, H, crop)) continue;
    int id = (int)num(c, "id", -1);
    bool tracked = false;
    auto it = this->last.find(id);
    if(it != this->last.end() && this->frame_no - it->second.frame <= 2) {
      Crop before = cropFromMesh(it->second.mesh);
      // as long as the detector agrees on the place
      if(cv::norm(before.center - crop.center) < 0.25f * crop.side && before.side > 0.5f * crop.side && before.side < 2 * crop.side) {
        crop = before;
        tracked = true;
      }
    }

    Mesh m;
    double score = this->run(frame, crop, m);
    if(score < min_score && tracked) {  // lost it: look where the detector says
      cropFromFace(c, W, H, crop);
      score = this->run(frame, crop, m);
    }
    if(m.empty()) return;  // the model failed, error is set
    set(c, "mesh_score", score);
    if(!this->expression_net.empty() && this->property("expressions").asBool()) set(c, "has_expressions", 1);
    if(score < min_score) {
      this->last.erase(id);
      continue;
    }
    this->smoother.apply(id, m, crop.side / 1.5f, smoothing, dt, this->frame_no);
    if(id >= 0) {
      this->last[id].mesh = m;
      this->last[id].frame = this->frame_no;
    }

    std::ostringstream text;
    text.precision(5);
    for(int k = 0; k < FaceMeshData::POINTS; k++) text << (k ? " " : "") << m[k].x / W << " " << m[k].y / H << " " << m[k].z / W;
    setStr(c, "mesh478", text.str());
    if(this->property("expressions").asBool() && !this->findExpressions(m, c)) return;
    meshes.push_back(m);
    drawn.push_back(c);
  }
  this->found = (int)meshes.size();
  if(style != "off")
    for(const Mesh &m : meshes) this->draw(out, m);
  if(this->property("show_values").asBool()) {
    if(style == "off") out = frame.clone();
    for(size_t k = 0; k < meshes.size(); k++) this->drawValues(out, meshes[k], drawn[k]);
  }

  this->smoother.forget(this->frame_no);
  for(auto it = this->last.begin(); it != this->last.end();)
    it = this->frame_no - it->second.frame > 60 ? this->last.erase(it) : std::next(it);
}

static const char *EXPRESSIONS[] = {"mouth_open", "smile", "kiss", "brows_up", "blink", "wink"};

bool FaceMeshModule::findExpressions(const Mesh &m, DataGenericContainer *c) {
  using namespace FaceMeshData;
  if(this->expression_net.empty()) return true;
  int size[3] = {1, 146, 2};
  cv::Mat points(3, size, CV_32F), o;
  float *p = points.ptr<float>();
  for(int k = 0; k < 146; k++) p[2 * k] = m[EXPRESSION_POINTS[k]].x, p[2 * k + 1] = m[EXPRESSION_POINTS[k]].y;
  try {
    o = this->expression_net.run({std::make_pair(std::string(), points)});
  } catch(std::exception &e) {
    this->setError(std::string("expression model failed: ") + e.what());
    return false;
  }
  if(o.total() != BLENDSHAPES) {
    this->setError("unexpected expression model output (expects 52 values)");
    return false;
  }
  const float *v = o.ptr<float>();
  std::ostringstream text;
  text.precision(3);
  for(int k = 0; k < BLENDSHAPES; k++) text << (k ? " " : "") << v[k];
  setStr(c, "blendshapes", text.str());
  set(c, "has_expressions", 1);
  const float closed = std::min(v[eyeBlinkLeft], v[eyeBlinkRight]);
  // the model's jawOpen hardly moves before the mouth is wide open: use the gap between the lips
  const double gap = cv::norm(m[13] - m[14]) / std::max(1.0, cv::norm(m[78] - m[308]));
  set(c, "expr_mouth_open", std::min(1.0, gap / 0.6));
  set(c, "expr_smile", (v[mouthSmileLeft] + v[mouthSmileRight]) / 2);
  set(c, "expr_kiss", v[mouthPucker]);
  // a relaxed face already gives 0.3-0.5
  set(c, "expr_brows_up", std::max(0.0, (std::max(v[browInnerUp], (v[browOuterUpLeft] + v[browOuterUpRight]) / 2) - 0.4) / 0.6));
  set(c, "expr_blink", closed);
  set(c, "expr_wink", std::max(v[eyeBlinkLeft], v[eyeBlinkRight]) - closed);
  return true;
}

void FaceMeshModule::drawValues(cv::Mat &out, const Mesh &m, DataGenericContainer *c) {
  if(!has(c, "has_expressions")) return;
  const double s = std::max(0.5, out.rows / 1080.0);
  const int row = cvRound(34 * s), bar = cvRound(150 * s), label = cvRound(165 * s), width = label + bar + cvRound(20 * s);
  cv::Rect2f face = cv::boundingRect([&m] {
    std::vector<cv::Point2f> q;
    for(const cv::Point3f &p : m) q.push_back(cv::Point2f(p.x, p.y));
    return q;
  }());
  // right of the face, or left of it when there is no room
  int x = cvRound(face.x + face.width * 1.15f), y = cvRound(face.y);
  if(x + width > out.cols) x = std::max(0, cvRound(face.x - face.width * 0.15f) - width);
  cv::Rect panel = cv::Rect(x, y, width, row * 6 + cvRound(12 * s)) & cv::Rect(0, 0, out.cols, out.rows);
  if(panel.empty()) return;
  out(panel) *= 0.35;
  for(int k = 0; k < 6; k++) {
    double v = std::min(1.0, std::max(0.0, num(c, (std::string("expr_") + EXPRESSIONS[k]).c_str())));
    int top = y + cvRound(6 * s) + k * row;
    cv::putText(out, EXPRESSIONS[k], cv::Point(x + cvRound(10 * s), top + cvRound(24 * s)), cv::FONT_HERSHEY_SIMPLEX, 0.7 * s,
                cv::Scalar(235, 235, 235), std::max(1, cvRound(1.5 * s)), cv::LINE_AA);
    cv::Rect full(x + label, top + cvRound(8 * s), bar, cvRound(18 * s));
    cv::rectangle(out, full, cv::Scalar(90, 90, 90), cv::FILLED);
    full.width = cvRound(bar * v);
    if(full.width > 0) cv::rectangle(out, full, v >= 0.4 ? cv::Scalar(90, 230, 90) : cv::Scalar(255, 220, 60), cv::FILLED);
  }
}

// every edge of the triangles once
static const std::vector<std::pair<int, int> > &edges() {
  static const std::vector<std::pair<int, int> > list = [] {
    std::set<std::pair<int, int> > e;
    for(const int (&t)[3] : FaceMeshData::TRIANGLES)
      for(int k = 0; k < 3; k++) e.insert(std::minmax({t[k], t[(k + 1) % 3]}));
    return std::vector<std::pair<int, int> >(e.begin(), e.end());
  }();
  return list;
}

void FaceMeshModule::draw(cv::Mat &out, const Mesh &m) {
  const std::string style = this->property("style").asString(), name = this->property("color").asString();
  const double opacity = std::min(1.0, std::max(0.0, this->property("opacity").asDouble()));
  cv::Scalar color = name == "green"  ? cv::Scalar(90, 230, 90)
                     : name == "gold" ? cv::Scalar(70, 190, 255)
                     : name == "pink" ? cv::Scalar(200, 110, 255)
                     : name == "cyan" ? cv::Scalar(255, 220, 60)
                                      : cv::Scalar(245, 245, 245);

  // draw on a copy of the face's surroundings, then mix it in
  float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f, near = 1e9f, far = -1e9f;
  for(const cv::Point3f &p : m) {
    x0 = std::min(x0, p.x), x1 = std::max(x1, p.x);
    y0 = std::min(y0, p.y), y1 = std::max(y1, p.y);
    near = std::min(near, p.z), far = std::max(far, p.z);
  }
  const float width = x1 - x0;
  cv::Rect box = cv::Rect(cv::Point((int)x0 - 8, (int)y0 - 8), cv::Point((int)x1 + 9, (int)y1 + 9)) & cv::Rect(0, 0, out.cols, out.rows);
  if(box.empty()) return;
  cv::Mat area = out(box), canvas = area.clone();

  const int SHIFT = 4;  // sub-pixel positions: 1/16 px
  std::vector<cv::Point> q(m.size());
  for(size_t k = 0; k < m.size(); k++) q[k] = cv::Point(cvRound((m[k].x - box.x) * 16), cvRound((m[k].y - box.y) * 16));
  auto colorAt = [&](float z) {
    if(name != "depth") return color;
    float t = (z - near) / std::max(1e-3f, far - near);  // 0 near .. 1 far
    return cv::Scalar(40 + 215 * t, 90 + 120 * (1 - std::fabs(2 * t - 1)), 255 - 215 * t);
  };
  const int thin = std::max(1, cvRound(width / 500)), thick = std::max(1, cvRound(width / 220));

  if(style == "wireframe") {
    for(const std::pair<int, int> &e : edges())
      cv::line(canvas, q[e.first], q[e.second], colorAt((m[e.first].z + m[e.second].z) / 2), thin, cv::LINE_AA, SHIFT);
  } else if(style == "contours") {
    for(const int (&e)[2] : FaceMeshData::CONTOURS)
      cv::line(canvas, q[e[0]], q[e[1]], colorAt((m[e[0]].z + m[e[1]].z) / 2), thick, cv::LINE_AA, SHIFT);
  } else if(style == "points") {
    for(int k = 0; k < FaceMeshData::FACE_POINTS; k++)
      cv::circle(canvas, q[k], std::max(20, cvRound(width / 130 * 16)), colorAt(m[k].z), cv::FILLED, cv::LINE_AA, SHIFT);
  } else if(style == "mask") {
    // far triangles first, so near ones cover them; light from above the camera
    struct Face {
      float z;
      const int *t;
      double light;
    };
    const cv::Point3f lamp(-0.25f, -0.45f, -0.86f);
    std::vector<Face> list;
    for(const int (&t)[3] : FaceMeshData::TRIANGLES) {
      cv::Point3f n = (m[t[1]] - m[t[0]]).cross(m[t[2]] - m[t[0]]);
      double len = std::max(1e-6, cv::norm(n)), cosine = n.dot(lamp) / len;
      if(n.z > 0) cosine = -cosine;  // always the side that faces the camera
      list.push_back({m[t[0]].z + m[t[1]].z + m[t[2]].z, t, std::max(0.0, cosine)});
    }
    std::sort(list.begin(), list.end(), [](const Face &a, const Face &b) { return a.z > b.z; });
    for(const Face &f : list) {
      cv::Point tri[3] = {q[f.t[0]], q[f.t[1]], q[f.t[2]]};
      double shine = 60 * std::pow(f.light, 12);
      cv::Scalar c = colorAt(f.z / 3) * (0.2 + 0.7 * f.light) + cv::Scalar(shine, shine, shine);
      cv::fillConvexPoly(canvas, tri, 3, c, cv::LINE_AA, SHIFT);
    }
  }
  if(this->property("irises").asBool()) {
    for(int eye = 0; eye < 2; eye++) {
      const int c = FaceMeshData::IRIS[eye];
      double r = 0;
      for(int k = 1; k <= 4; k++) r += cv::norm(q[c + k] - q[c]) / 4;
      if(cv::norm(q[LIDS[eye][0]] - q[LIDS[eye][1]]) < 0.8 * r) continue;  // closed
      cv::circle(canvas, q[c], cvRound(r), style == "mask" ? cv::Scalar(30, 30, 30) : cv::Scalar(255, 255, 255),
                 style == "mask" ? cv::FILLED : thick, cv::LINE_AA, SHIFT);
    }
  }
  cv::addWeighted(canvas, opacity, area, 1 - opacity, 0, area);
}

}  // namespace mantle

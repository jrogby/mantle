/*
 * Shared base for the face/gaze visual effect modules.
 * See FaceFxBase.h.
 */

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <sstream>
#include "FaceFxBase.h"
#include "../Log.h"

namespace mantle {

LOG_DECLARE("FaceFx");

FaceFxBase::FaceFxBase() : ImageFilterModule(), rng(0x5eed) {
  this->input_data = nullptr;
  this->in_age = 1000;
  this->last_tick = 0;
  this->time_s = 0;
  this->declareInput(1, &this->input_data,
                     new DataStreamInfo("faces", "face,gaze",
                                        "Face or gaze data: FaceDetector/MultiPersonTracker 'faces' or EyeTracker/EyeTracker2 'gaze'"));
  this->setInputType(0, "cv::Mat");
  if(this->input_infos.count(0))
    this->input_infos[0]->setDescription(
        "Camera image (3-channel BGR or grayscale, 8-bit): connect the tracker's 'source' output for an unmarked picture");
  if(this->output_infos.count(0)) this->output_infos[0]->setDescription("Effect image (3-channel BGR)");
  // rendering is heavy-ish: run next to the trackers by default
  this->property("use_thread").set(true);
}

FaceFxBase::~FaceFxBase() {}

void FaceFxBase::stop() {
  ImageFilterModule::stop();
  this->lock();
  this->in_people.clear();
  this->unlock();
  this->particles.clear();
  this->triggers.clear();
  this->last_tick = 0;
}

static double num(DataGenericContainer *c, const char *k, double def = 0) { return c->hasProperty(k) ? c->properties[k]->asDouble() : def; }

void FaceFxBase::notifyData(DataStream *input) {
  if(input == nullptr || input != this->input_data) {
    ImageFilterModule::notifyData(input);
    return;
  }
  // copy now: the producer reuses its list next frame (called under our module lock)
  std::vector<Person> people;
  long seq = 0;
  readPeople(input, people, &seq);
  this->in_people.add(seq, people);
  this->in_age = 0;
}

void FaceFxBase::applyFilter(cv::Mat &image) {
  cv::Mat frame;
  if(image.channels() == 1)
    cv::cvtColor(image, frame, cv::COLOR_GRAY2BGR);
  else
    frame = image;  // already this module's private copy (ImageFilterModule::update)

  // people from the data input (written by notifyData under our module lock)
  this->lock();
  std::vector<Person> people;
  long off = 0;
  this->in_people.pick(this->input_seq, people, &off);
  bool fresh = this->in_age++ < 15;  // drop data that stopped arriving
  this->unlock();
  if(!fresh) people.clear();
  float W = (float)frame.cols, H = (float)frame.rows;
  for(size_t i = 0; i < people.size(); i++) toPixels(people[i], W, H);

  int64 now = cv::getTickCount();
  double dt = this->last_tick ? (now - this->last_tick) / cv::getTickFrequency() : 1.0 / 30;
  dt = std::min(0.1, std::max(0.001, dt));
  this->last_tick = now;
  this->time_s += dt;

  if(this->trigger_props) this->applyTrigger(people, dt);

  this->debug_faces.clear();
  this->debug_on = this->debug_props && this->property("markers").asBool();
  this->render(frame, people, dt, this->time_s);
  if(this->debug_on) this->drawDebug(frame);
  *this->output_buffer = frame;
}

void FaceFxBase::addDebugProperties() {
  this->debug_props = true;
  this->properties["markers"] =
      new Property(false,
                   "Debug markers on the image output: aligned crop, landmarks and per-face status. Drawn into the image, so modules after "
                   "this one see them: turn on for the last face module");
  this->properties["show_crop"] =
      new Property(true, "Marker: the aligned square the model gets (green = ran, yellow = reused, gray = skipped)");
  this->properties["show_landmarks"] = new Property(true, "Marker: the 5 landmarks used to align (eyes, nose, mouth corners)");
  this->properties["show_labels"] = new Property(true, "Marker: face ID and what happened (inference ms, reused n/interval, skip reason)");
  this->setPropertyGroup("Debug", {"markers", "show_crop", "show_landmarks", "show_labels"});
}

void FaceFxBase::addTriggerProperties() {
  this->trigger_props = true;
  this->properties["trigger"] = new Property("always",
                                             "When the effect shows. always, or on an expression: mouth_open, smile, kiss, brows_up, "
                                             "blink (both eyes), wink (one eye). Expressions come from FaceMesh: connect its 'faces'");
  this->properties["trigger"]->setChoices("always;mouth_open;smile;kiss;brows_up;blink;wink");
  this->properties["trigger_mode"] =
      new Property("while", "while: the effect grows and fades with the expression; toggle: each time switches it on or off");
  this->properties["trigger_mode"]->setChoices("while;toggle");
  this->properties["trigger_level"] =
      new Property(0.4, "How strong the expression must be for the full effect 0..1. Lower = reacts sooner");
  this->properties["trigger_level"]->setMin(0.05);
  this->properties["trigger_level"]->setMax(1);
  this->setPropertyGroup("Trigger", {"trigger", "trigger_mode", "trigger_level"});
}

void FaceFxBase::applyTrigger(std::vector<Person> &people, double dt) {
  const std::string name = this->property("trigger").asString();
  bool missing = false;
  if(name != "always") {
    const bool toggle = this->property("trigger_mode").asString() == "toggle";
    const double level = std::max(0.05, this->property("trigger_level").asDouble());
    for(auto &t : this->triggers) t.second.unseen++;
    for(Person &p : people) {
      Trigger &t = this->triggers[p.id];
      t.unseen = 0;
      missing = missing || !p.has_expressions;
      auto it = p.expressions.find(name);
      double value = it == p.expressions.end() ? 0 : it->second, goal = 0;
      if(toggle) {
        if(t.armed && value >= level) {
          t.on = !t.on;
          t.armed = false;
        } else if(value < 0.5 * level) {
          t.armed = true;
        }
        goal = t.on;
      } else {
        double x = std::min(1.0, std::max(0.0, (value / level - 0.4) / 0.6));
        goal = x * x * (3 - 2 * x);
      }
      t.value += (goal - t.value) * (1 - std::exp(-dt / 0.05));
      p.trigger = t.value;
      p.pose_weight *= t.value;
    }
    for(auto it = this->triggers.begin(); it != this->triggers.end();)
      it = it->second.unseen > 60 ? this->triggers.erase(it) : std::next(it);
  }
  if(missing && !this->trigger_error) this->setError("'trigger' needs expressions: connect FaceMesh 'faces' to the 'faces' input");
  if(!missing && this->trigger_error) this->clearErrorText();
  this->trigger_error = missing;
}

void FaceFxBase::debugFace(const Person &p, const cv::Mat &M, int N, DebugState state, const std::string &note) {
  if(!this->debug_on) return;
  this->debug_faces.push_back({p, M.clone(), N, state, note});
}

void FaceFxBase::debugSkipped(const std::vector<Person> &people, const std::vector<const Person *> &used, float min_face,
                              bool need_landmarks) {
  if(!this->debug_on) return;
  for(const Person &p : people) {
    if(std::find(used.begin(), used.end(), &p) != used.end()) continue;
    std::string why;
    if(p.box.width < min_face)
      why = "too small (" + std::to_string((int)p.box.width) + " px < min_face " + std::to_string((int)min_face) + ")";
    else if(need_landmarks && !(p.has_eyes && p.has_nose && p.has_mouth))
      why = "no landmarks";
    else
      why = "over max_faces";
    this->debug_faces.push_back({p, cv::Mat(), 0, DEBUG_SKIPPED, "skipped: " + why});
  }
}

void FaceFxBase::drawDebug(cv::Mat &frame) {
  bool crop = this->property("show_crop").asBool(), lms = this->property("show_landmarks").asBool();
  bool labels = this->property("show_labels").asBool();
  float s = std::max(0.5f, frame.rows / 1080.f);
  int th = std::max(1, (int)std::lround(2 * s));
  for(const DebugFace &d : this->debug_faces) {
    cv::Scalar col = d.state == DEBUG_RAN      ? cv::Scalar(80, 220, 80)
                     : d.state == DEBUG_REUSED ? cv::Scalar(40, 210, 240)
                                               : cv::Scalar(150, 150, 150);
    cv::Point2f anchor(d.p.box.x, d.p.box.y);
    if(crop) {
      if(!d.M.empty()) {
        cv::Mat IM;
        cv::invertAffineTransform(d.M, IM);
        std::vector<cv::Point2f> sq = {{0, 0}, {(float)d.N, 0}, {(float)d.N, (float)d.N}, {0, (float)d.N}}, fq;
        cv::transform(sq, fq, IM);
        std::vector<cv::Point> poly(fq.begin(), fq.end());
        cv::polylines(frame, poly, true, col, th, cv::LINE_AA);
        cv::line(frame, fq[0], fq[1], col, th * 2, cv::LINE_AA);  // thick top edge: the crop's "up"
        anchor = fq[0];
        for(const cv::Point2f &q : fq)
          if(q.y < anchor.y) anchor = q;
      } else {
        cv::rectangle(frame, d.p.box, col, th, cv::LINE_AA);
      }
    }
    if(lms) {
      int r = std::max(2, (int)std::lround(3 * s));
      if(d.p.has_eyes)
        for(int k = 0; k < 2; k++) cv::circle(frame, d.p.eye[k], r, cv::Scalar(255, 200, 0), cv::FILLED, cv::LINE_AA);
      if(d.p.has_nose) cv::circle(frame, d.p.nose, r, cv::Scalar(0, 200, 255), cv::FILLED, cv::LINE_AA);
      if(d.p.has_mouth)
        for(int k = 0; k < 2; k++) cv::circle(frame, d.p.mouth[k], r, cv::Scalar(220, 80, 255), cv::FILLED, cv::LINE_AA);
    }
    if(labels) {
      std::string text = "#" + std::to_string(d.p.id) + " " + d.note;
      double fs = 0.75 * s;
      int base = 0;
      cv::Size ts = cv::getTextSize(text, cv::FONT_HERSHEY_SIMPLEX, fs, th, &base);
      cv::Point o((int)anchor.x, std::max(ts.height + 4, (int)anchor.y - 6));
      cv::rectangle(frame, cv::Rect(o.x - 2, o.y - ts.height - 3, ts.width + 4, ts.height + base + 5), cv::Scalar(0, 0, 0), cv::FILLED);
      cv::putText(frame, text, o, cv::FONT_HERSHEY_SIMPLEX, fs, col, std::max(1, th / 2), cv::LINE_AA);
    }
  }
}

// ---------------------------------------------------------------- helpers

void FaceFxBase::emit(cv::Point2f p, cv::Point2f v, float life, float size, cv::Vec3f color, float drag, float gravity) {
  if(this->particles.size() > 4000) return;
  Particle q;
  q.p = p;
  q.v = v;
  q.life = q.max_life = life;
  q.size = size;
  q.color = color;
  q.drag = drag;
  q.gravity = gravity;
  this->particles.push_back(q);
}

void FaceFxBase::updateParticles(double dt) {
  size_t j = 0;
  for(size_t i = 0; i < this->particles.size(); i++) {
    Particle q = this->particles[i];
    q.life -= (float)dt;
    if(q.life <= 0) continue;
    float k = std::exp(-q.drag * (float)dt);
    q.v *= k;
    q.v.y += q.gravity * (float)dt;
    q.p += q.v * (float)dt;
    this->particles[j++] = q;
  }
  this->particles.resize(j);
}

void FaceFxBase::drawParticles(cv::Mat &light, float streak) {
  for(size_t i = 0; i < this->particles.size(); i++) {
    const Particle &q = this->particles[i];
    float a = q.life / q.max_life;
    float e = a * a * (3 - 2 * a);  // smooth fade
    cv::Point2f tail = q.p - q.v * (0.025f * streak);
    int th = std::max(1, (int)std::lround(q.size * (0.4f + 0.6f * a)));
    cv::line(light, tail, q.p, sc(q.color, e), th, cv::LINE_AA);
  }
}

cv::Vec3f FaceFxBase::hsv(float h, float s, float v) {
  h = h - std::floor(h);
  float r = std::fabs(h * 6 - 3) - 1, g = 2 - std::fabs(h * 6 - 2), b = 2 - std::fabs(h * 6 - 4);
  r = std::min(1.f, std::max(0.f, r));
  g = std::min(1.f, std::max(0.f, g));
  b = std::min(1.f, std::max(0.f, b));
  return cv::Vec3f(v * ((b - 1) * s + 1), v * ((g - 1) * s + 1), v * ((r - 1) * s + 1));
}

void FaceFxBase::glowLine(cv::Mat &light, cv::Point2f a, cv::Point2f b, cv::Vec3f c, float width, float core) {
  // wide soft halo, then a hot white-ish core: bloom in addGlow does the rest
  cv::line(light, a, b, sc(c, 0.35f), std::max(1, (int)(width * 2.2f)), cv::LINE_AA);
  cv::line(light, a, b, sc(c, 0.8f), std::max(1, (int)width), cv::LINE_AA);
  cv::Vec3f hot = c * 0.4f + cv::Vec3f(1, 1, 1) * 0.6f;
  cv::line(light, a, b, sc(hot, core), std::max(1, (int)(width * 0.35f)), cv::LINE_AA);
}

void FaceFxBase::glowDot(cv::Mat &light, cv::Point2f p, cv::Vec3f c, float radius) {
  for(int i = 3; i >= 1; i--) {
    float r = radius * i / 3.f;
    cv::circle(light, p, std::max(1, (int)r), sc(c, 0.25f + 0.25f * (3 - i)), cv::FILLED, cv::LINE_AA);
  }
}

void FaceFxBase::eyeFrame(const Person &p, cv::Point2f &center, float &unit, float &angle) {
  if(p.has_eyes) {
    center = (p.eye[0] + p.eye[1]) * 0.5f;
    cv::Point2f d = p.eye[1] - p.eye[0];
    unit = std::max(4.f, (float)cv::norm(d));
    angle = std::atan2(d.y, d.x);
  } else {
    center = cv::Point2f(p.box.x + p.box.width / 2, p.box.y + p.box.height * 0.4f);
    unit = std::max(4.f, p.box.width * 0.42f);
    angle = 0;
  }
}

void FaceFxBase::addGlow(cv::Mat &frame, const cv::Mat &light, double glow, double gain) {
  // bloom: blur the light layer at low resolution (fast), add it twice at two radii
  cv::Mat small, b1, b2, up1, up2;
  cv::resize(light, small, cv::Size(), 0.25, 0.25, cv::INTER_AREA);
  cv::GaussianBlur(small, b1, cv::Size(0, 0), 2.0);
  cv::GaussianBlur(small, b2, cv::Size(0, 0), 7.0);
  cv::resize(b1, up1, light.size(), 0, 0, cv::INTER_LINEAR);
  cv::resize(b2, up2, light.size(), 0, 0, cv::INTER_LINEAR);
  cv::Mat sum = light * gain + up1 * (glow * 1.2) + up2 * (glow * 1.6);
  cv::Mat f;
  frame.convertTo(f, CV_32FC3, 1.0 / 255);
  // screen-like add: bright stays bright without hard clipping to flat white
  cv::Mat out = f + sum - f.mul(sum) * 0.5;
  out.convertTo(frame, CV_8UC3, 255);
}

// 5-point face templates, normalized to the crop size (image-left eye first:
// left eye, right eye, nose, mouth left, mouth right)
static const float TPL_FFHQ[5][2] = {
    {0.37691676f, 0.46864664f}, {0.62285697f, 0.46912813f}, {0.50123859f, 0.61331904f},
    {0.39308822f, 0.72541100f}, {0.61150205f, 0.72490465f},
};
static const float TPL_ARCFACE_128[5][2] = {
    {0.36167656f, 0.40387734f}, {0.63696719f, 0.40235469f}, {0.50019687f, 0.56044219f},
    {0.38710391f, 0.72160547f}, {0.61507734f, 0.72034453f},
};

static const float TPL_ARCFACE_112[5][2] = {
    {0.34191607f, 0.46157411f}, {0.65653393f, 0.45983393f}, {0.50022500f, 0.64050536f},
    {0.37097589f, 0.82469196f}, {0.63151696f, 0.82325089f},
};

bool FaceFxBase::alignFace(const Person &p, const std::string &tmpl, int size, cv::Mat &M) {
  if(!p.has_eyes || !p.has_nose || !p.has_mouth) return false;
  const float (*T)[2] = tmpl == "arcface_128" ? TPL_ARCFACE_128 : tmpl == "arcface_112" ? TPL_ARCFACE_112 : TPL_FFHQ;
  std::vector<cv::Point2f> src = {p.eye[0], p.eye[1], p.nose, p.mouth[0], p.mouth[1]}, dst;
  for(int i = 0; i < 5; i++) dst.push_back(cv::Point2f(T[i][0] * size, T[i][1] * size));
  M = cv::estimateAffinePartial2D(src, dst, cv::noArray(), cv::LMEDS);
  return !M.empty();
}

const cv::Mat &FaceFxBase::featherMask(int N, double feather) {
  if(this->feather_mask.cols == N && this->feather_value == feather) return this->feather_mask;
  this->feather_value = feather;
  feather = std::min(0.4, std::max(0.0, feather));
  int fpx = std::max(1, (int)std::lround(feather * N));
  cv::Mat m = cv::Mat::zeros(N, N, CV_32F);
  if(N - 2 * fpx > 0) cv::rectangle(m, cv::Rect(fpx, fpx, N - 2 * fpx, N - 2 * fpx), cv::Scalar(1), cv::FILLED);
  cv::GaussianBlur(m, m, cv::Size(0, 0), fpx * 0.5);
  return this->feather_mask = m;
}

std::vector<const FaceFxBase::Person *> FaceFxBase::largestFaces(const std::vector<Person> &people, bool (*usable)(const Person &)) {
  size_t max_faces = (size_t)std::max(1, this->property("max_faces").asInteger());
  float min_face = (float)this->property("min_face").asDouble();
  std::vector<const Person *> faces;
  for(const Person &p : people)
    if(p.box.width >= min_face && (usable == nullptr || usable(p))) faces.push_back(&p);
  std::sort(faces.begin(), faces.end(), [](const Person *a, const Person *b) { return a->box.area() > b->box.area(); });
  if(faces.size() > max_faces) faces.resize(max_faces);
  this->debugSkipped(people, faces, min_face, true);
  return faces;
}

void FaceFxBase::alignedShape(const Person &p, const cv::Mat &M, int N, cv::Point2f out[5]) {
  std::vector<cv::Point2f> src = {p.eye[0], p.eye[1], p.nose, p.mouth[0], p.mouth[1]}, dst;
  cv::transform(src, dst, M);
  for(int k = 0; k < 5; k++) out[k] = dst[k] * (1.f / N);
}

void FaceFxBase::MaskInput::read(DataStream *input) {
  input->lock();
  cv::Mat *m = static_cast<cv::Mat *>(input->getData());
  if(m != nullptr && !m->empty()) {
    // a new buffer each time: readers share the previous one without copying
    cv::Mat fresh;
    if(m->channels() == 1)
      fresh = m->clone();
    else
      cv::cvtColor(*m, fresh, cv::COLOR_BGR2GRAY);
    this->masks.add(input->getSeq(), fresh);
    this->age = 0;
  }
  input->unlock();
}

cv::Mat FaceFxBase::MaskInput::pick(long seq, cv::Size size) {
  cv::Mat mask;
  if(this->age++ < 15 && this->masks.pick(seq, mask) && mask.size() != size) mask.release();
  return mask;
}

void FaceFxBase::pasteAligned(cv::Mat &frame, const cv::Mat &face, const cv::Mat &M, const cv::Mat &soft, double blend,
                              const cv::Mat &frame_mask) {
  int N = face.cols;
  // work only on the face's bounding box in the frame
  cv::Mat IM;
  cv::invertAffineTransform(M, IM);
  std::vector<cv::Point2f> corners = {{0, 0}, {(float)N, 0}, {0, (float)N}, {(float)N, (float)N}}, fc;
  cv::transform(corners, fc, IM);
  cv::Rect roi = cv::boundingRect(fc) & cv::Rect(0, 0, frame.cols, frame.rows);
  if(roi.width <= 1 || roi.height <= 1) return;
  IM.at<double>(0, 2) -= roi.x;
  IM.at<double>(1, 2) -= roi.y;

  cv::Mat warped, mask;
  cv::warpAffine(face, warped, IM, roi.size(), cv::INTER_LINEAR, cv::BORDER_REPLICATE);
  cv::warpAffine(soft, mask, IM, roi.size(), cv::INTER_LINEAR, cv::BORDER_CONSTANT, cv::Scalar(0));
  if(!frame_mask.empty() && frame_mask.size() == frame.size()) {
    cv::Mat fm;
    frame_mask(roi).convertTo(fm, CV_32F, 1.0 / 255);
    mask = mask.mul(fm);
  }
  mask *= blend;

  cv::Mat dst = frame(roi), d32, w32, m3;
  dst.convertTo(d32, CV_32FC3);
  warped.convertTo(w32, CV_32FC3);
  cv::Mat mm[] = {mask, mask, mask};
  cv::merge(mm, 3, m3);
  cv::Mat res = d32 + (w32 - d32).mul(m3);
  res.convertTo(dst, CV_8UC3);
}

void FaceFxBase::readPeople(DataStream *input, std::vector<Person> &people, long *seq) {
  people.clear();
  input->lock();
  if(seq) *seq = input->getSeq();
  DataGenericList *list = static_cast<DataGenericList *>(input->getData());
  if(list) {
    for(size_t i = 0; i < list->size(); i++) {
      DataGenericContainer *c = (*list)[i];
      if(!c->hasProperty("face_x") || !c->hasProperty("width")) continue;
      Person p;
      // stored normalized; scaled to pixels in applyFilter
      p.id = (int)num(c, "id");
      p.box = cv::Rect2f((float)num(c, "face_x"), (float)num(c, "face_y"), (float)num(c, "width"), (float)num(c, "height"));
      p.has_eyes = c->hasProperty("left_eye_x") && c->hasProperty("right_eye_x");
      p.eye[0] = cv::Point2f((float)num(c, "left_eye_x"), (float)num(c, "left_eye_y"));
      p.eye[1] = cv::Point2f((float)num(c, "right_eye_x"), (float)num(c, "right_eye_y"));
      p.has_nose = c->hasProperty("nose_x");
      p.nose = cv::Point2f((float)num(c, "nose_x"), (float)num(c, "nose_y"));
      p.has_mouth = c->hasProperty("mouth_left_x");
      p.mouth[0] = cv::Point2f((float)num(c, "mouth_left_x"), (float)num(c, "mouth_left_y"));
      p.mouth[1] = cv::Point2f((float)num(c, "mouth_right_x"), (float)num(c, "mouth_right_y"));
      p.has_gaze = c->hasProperty("gaze_x") && c->hasProperty("yaw");
      p.gaze = cv::Point2f((float)num(c, "gaze_x", 0.5), (float)num(c, "gaze_y", 0.5));
      p.yaw = num(c, "yaw");
      p.pitch = num(c, "pitch");
      p.blink = c->hasProperty("blink") && c->properties["blink"]->asBool();
      p.pose_weight = std::min(1.0, std::max(0.0, num(c, "pose_weight", 1)));
      if(c->hasProperty("points68")) {
        // "x y v" per point, normalized
        std::istringstream ss(c->properties["points68"]->asString());
        float x, y, v;
        while(p.pts68.size() < 68 && (ss >> x >> y >> v)) p.pts68.push_back(cv::Point2f(x, y));
        if(p.pts68.size() != 68) p.pts68.clear();
      }
      if(c->hasProperty("mesh478")) {
        // "x y z" per point, normalized
        std::string text = c->properties["mesh478"]->asString();
        const char *s = text.c_str();
        char *end = nullptr;
        p.mesh.reserve(478);
        while(p.mesh.size() < 478) {
          float q[3];
          int k = 0;
          for(; k < 3; k++, s = end) {
            q[k] = std::strtof(s, &end);
            if(end == s) break;
          }
          if(k < 3) break;
          p.mesh.push_back(cv::Point3f(q[0], q[1], q[2]));
        }
        if(p.mesh.size() != 478) p.mesh.clear();
      }
      p.has_expressions = c->hasProperty("has_expressions");
      for(auto it = c->properties.lower_bound("expr_"); it != c->properties.end() && it->first.compare(0, 5, "expr_") == 0; ++it)
        p.expressions[it->first.substr(5)] = (float)it->second->asDouble();
      if(c->hasProperty("left_open")) p.openness = 0.5 * (num(c, "left_open") + num(c, "right_open"));
      people.push_back(p);
    }
  }
  input->unlock();
}

void FaceFxBase::toPixels(Person &p, float W, float H) {
  p.box = cv::Rect2f(p.box.x * W, p.box.y * H, p.box.width * W, p.box.height * H);
  for(int k = 0; k < 2; k++) p.eye[k] = cv::Point2f(p.eye[k].x * W, p.eye[k].y * H);
  p.nose = cv::Point2f(p.nose.x * W, p.nose.y * H);
  for(int k = 0; k < 2; k++) p.mouth[k] = cv::Point2f(p.mouth[k].x * W, p.mouth[k].y * H);
  for(cv::Point2f &q : p.pts68) q = cv::Point2f(q.x * W, q.y * H);
  for(cv::Point3f &q : p.mesh) q = cv::Point3f(q.x * W, q.y * H, q.z * W);
}

}  // namespace mantle

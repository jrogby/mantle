/*
 * FunhouseMirror: liquify warps that follow the face.
 *
 * Input 0 "image": camera image. Input 1 "faces": FaceDetector faces or
 * EyeTracker2 gaze (eye positions are used; mouth from FaceDetector).
 *
 * Modes (property 'mode', or cycle with a blink when 'blink_cycles' is on):
 *   bighead  - the whole head is magnified like a bobblehead
 *   alien    - huge eyes, small mouth
 *   swirl    - the face twists; turning the head drives the twist
 *   squeeze  - thin face, as in a bent mirror
 *   ripple   - rings of water ripple out from the face, moving with it
 *   wobble   - the face wobbles like jelly when you move
 *
 * The warp is a remap(): for each output pixel a source position is computed
 * from a set of smooth 'lenses' (center, radius, strength) attached to the
 * tracked landmarks. Lens positions are smoothed so the warp does not jitter.
 */

#include <cmath>
#include "FunhouseMirrorModule.h"

#include <math.h>
#include "../Log.h"

namespace mantle {

MODULE_DECLARE(FunhouseMirror, "native",
               "Fun: funhouse mirror warps that stick to your face: big head, alien eyes, swirl, squeeze, ripple, jelly wobble. Blink to "
               "switch mode. Connect FaceDetector 'faces' (or EyeTracker2 'gaze') and the tracker's 'source' image.");
MODULE_CLASSIFY(FunhouseMirror, "face-fx", "cpu", "fx");

static const char *MODES[] = {"bighead", "alien", "swirl", "squeeze", "ripple", "wobble"};
static const int N_MODES = 6;

FunhouseMirrorModule::FunhouseMirrorModule() : FaceFxBase() {
  MODULE_INIT();
  this->mode_index = 0;
  this->properties["mode"] = new Property("bighead", "Warp style");
  this->properties["mode"]->setChoices("bighead;alien;swirl;squeeze;ripple;wobble");
  this->properties["strength"] = new Property(1.0, "Warp strength (0.3 subtle .. 2 extreme)");
  this->properties["blink_cycles"] = new Property(true, "A blink switches to the next mode");
  this->properties["mirror"] = new Property(true, "Mirror the picture (natural when you look at yourself)");
}

FunhouseMirrorModule::~FunhouseMirrorModule() {}

void FunhouseMirrorModule::stop() {
  FaceFxBase::stop();
  this->smooth.clear();
}

void FunhouseMirrorModule::render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t) {
  const int W = frame.cols, H = frame.rows;
  double strength = this->property("strength").asDouble();
  std::string mode = this->property("mode").asString();
  for(int i = 0; i < N_MODES; i++)
    if(mode == MODES[i]) this->mode_index = i;

  // per-person smoothed landmarks + blink edge for mode cycling
  std::vector<Lens> lenses;
  std::map<int, Smooth> next;
  bool cycle = false;
  for(size_t i = 0; i < people.size(); i++) {
    const Person &p = people[i];
    Smooth s = this->smooth.count(p.id) ? this->smooth[p.id] : Smooth();
    cv::Point2f c;
    float unit = NAN, ang = NAN;
    eyeFrame(p, c, unit, ang);
    cv::Point2f mouth = p.has_mouth ? (p.mouth[0] + p.mouth[1]) * 0.5f : c + cv::Point2f(-std::sin(ang), std::cos(ang)) * (unit * 1.35f);
    float k = 1.f - std::exp(-(float)dt * 10.f);
    if(!s.has) {
      s.center = c;
      s.unit = unit;
      s.eye[0] = p.eye[0];
      s.eye[1] = p.eye[1];
      s.mouth = mouth;
      s.has = true;
    }
    s.vel = (c - s.center) * (1.f / (float)dt) * k + s.vel * (1.f - k);
    s.center += (c - s.center) * k;
    s.unit += (unit - s.unit) * k;
    s.eye[0] += ((p.has_eyes ? p.eye[0] : c - cv::Point2f(std::cos(ang), std::sin(ang)) * (unit * 0.5f)) - s.eye[0]) * k;
    s.eye[1] += ((p.has_eyes ? p.eye[1] : c + cv::Point2f(std::cos(ang), std::sin(ang)) * (unit * 0.5f)) - s.eye[1]) * k;
    s.mouth += (mouth - s.mouth) * k;
    bool closed = p.blink || p.openness < 0.12;
    if(closed && !s.closed) cycle = true;
    s.closed = closed;
    // wobble: a spring that lags behind the face
    s.wob_v += ((s.center - s.wob) * 180.f - s.wob_v * 6.f) * (float)dt;
    s.wob += s.wob_v * (float)dt;
    if(!s.wob_init) {
      s.wob = s.center;
      s.wob_v = cv::Point2f(0, 0);
      s.wob_init = true;
    }
    next[p.id] = s;

    float u = s.unit;
    cv::Point2f fc = s.center + cv::Point2f(-std::sin(ang), std::cos(ang)) * (u * 0.5f);  // face center
    Lens L;
    switch(this->mode_index) {
      case 0:  // bighead
        L.type = Lens::BULGE;
        L.c = fc;
        L.r = u * 2.8f;
        L.a = (float)std::min(0.85, 0.6 * strength);
        lenses.push_back(L);
        break;
      case 1:  // alien
        L.type = Lens::BULGE;
        L.a = (float)std::min(0.85, 0.6 * strength);
        L.r = u * 0.8f;
        L.c = s.eye[0];
        lenses.push_back(L);
        L.c = s.eye[1];
        lenses.push_back(L);
        L.type = Lens::BULGE;
        L.a = (float)(-0.7 * strength);
        L.r = u * 0.9f;
        L.c = s.mouth;
        lenses.push_back(L);
        break;
      case 2: {  // swirl: twist follows the head's sideways motion
        float drive = std::max(-1.f, std::min(1.f, s.vel.x / (u * 6.f)));
        L.type = Lens::SWIRL;
        L.c = fc;
        L.r = u * 2.4f;
        L.a = (float)(strength * (1.6 * std::sin(t * 1.3) + 3.0 * drive));
        lenses.push_back(L);
        break;
      }
      case 3:  // squeeze
        L.type = Lens::SQUEEZE;
        L.c = fc;
        L.r = u * 2.8f;
        L.a = (float)(0.55 * strength);
        lenses.push_back(L);
        break;
      case 4:  // ripple
        L.type = Lens::RIPPLE;
        L.c = fc;
        L.r = u * 4.0f;
        L.a = (float)(strength * u * 0.12);
        L.phase = (float)(t * 7.0);
        L.wave = u * 0.45f;
        lenses.push_back(L);
        break;
      case 5:  // wobble: a bulge whose center lags behind on a spring
        L.type = Lens::BULGE;
        L.c = s.wob;
        L.r = u * 2.4f;
        L.a = (float)std::min(0.6, 0.25 * strength);
        lenses.push_back(L);
        L.type = Lens::SHIFT;
        L.c = fc;
        L.r = u * 2.6f;
        L.shift = (s.wob - s.center) * (float)(1.2 * strength);
        lenses.push_back(L);
        break;
    }
  }
  this->smooth.swap(next);
  if(cycle && this->property("blink_cycles").asBool()) {
    this->mode_index = (this->mode_index + 1) % N_MODES;
    this->property("mode").set(std::string(MODES[this->mode_index]));
  }

  if(this->property("mirror").asBool()) {
    cv::flip(frame, frame, 1);
    for(size_t i = 0; i < lenses.size(); i++) {
      lenses[i].c.x = W - 1 - lenses[i].c.x;
      lenses[i].shift.x = -lenses[i].shift.x;
      if(lenses[i].type == Lens::SWIRL) lenses[i].a = -lenses[i].a;
    }
  }
  if(lenses.empty()) return;

  // build the map: identity, then every lens moves the sample position
  cv::Mat mx(H, W, CV_32F), my(H, W, CV_32F);
  for(int y = 0; y < H; y++) {
    float *px = mx.ptr<float>(y), *py = my.ptr<float>(y);
    for(int x = 0; x < W; x++) {
      float sx = (float)x, sy = (float)y;
      for(size_t l = 0; l < lenses.size(); l++) {
        const Lens &L = lenses[l];
        float dx = sx - L.c.x, dy = sy - L.c.y;
        float d = std::sqrt(dx * dx + dy * dy);
        float r = d / L.r;
        if(r >= 1.f || d < 1e-3f) continue;
        float fall = (1 - r * r) * (1 - r * r);  // smooth edge, wide plateau
        switch(L.type) {
          case Lens::BULGE: {
            // a > 0 magnifies (sample closer to the center), a < 0 shrinks; smooth to the edge
            float g = 1 - L.a * fall;
            if(g < 0.15f) g = 0.15f;
            sx = L.c.x + dx * g;
            sy = L.c.y + dy * g;
            break;
          }
          case Lens::SWIRL: {
            float th = L.a * fall;
            float cs = std::cos(th), sn = std::sin(th);
            sx = L.c.x + dx * cs - dy * sn;
            sy = L.c.y + dx * sn + dy * cs;
            break;
          }
          case Lens::SQUEEZE: {
            float g = 1 + L.a * fall;  // sample further out sideways = thinner
            sx = L.c.x + dx * g;
            break;
          }
          case Lens::RIPPLE: {
            float w = std::sin(d / L.wave * 2 * 3.14159f - L.phase) * L.a * fall;
            sx += dx / d * w;
            sy += dy / d * w;
            break;
          }
          case Lens::SHIFT:
            sx -= L.shift.x * fall;
            sy -= L.shift.y * fall;
            break;
        }
      }
      px[x] = sx;
      py[x] = sy;
    }
  }
  cv::Mat out;
  cv::remap(frame, out, mx, my, cv::INTER_LINEAR, cv::BORDER_REFLECT);
  frame = out;

  // mode label
  cv::putText(frame, MODES[this->mode_index], cv::Point(14, H - 14), cv::FONT_HERSHEY_SIMPLEX, 0.6, cv::Scalar(0, 0, 0), 3, cv::LINE_AA);
  cv::putText(frame, MODES[this->mode_index], cv::Point(14, H - 14), cv::FONT_HERSHEY_SIMPLEX, 0.6, cv::Scalar(255, 255, 255), 1,
              cv::LINE_AA);
}

}  // namespace mantle

/*
 * Disguise: procedurally drawn AR props that follow the head.
 *
 * Input 0 "image": camera image. Input 1 "faces": FaceDetector faces (best:
 * nose and mouth are used) or EyeTracker2 gaze (eyes only).
 *
 * Everything is drawn in a 'face frame': origin between the eyes, x along
 * the eye line, unit = eye distance. So props rotate with head tilt and
 * scale with distance. No image assets.
 *
 * Outfits (property 'outfit', each person cycles with a blink):
 *   classic - sunglasses, handlebar moustache, top hat
 *   clown   - red nose, rainbow wig, big smile
 *   cat     - ears, nose, whiskers
 *   pirate  - eye patch, bandana, earring
 *   nerd    - round glasses with tape, bow tie
 *   cyber   - glowing visor with HUD ticks
 */

#include <cmath>
#include "DisguiseModule.h"

#include <math.h>
#include "../Log.h"

namespace mantle {

MODULE_DECLARE(Disguise, "native",
               "Fun: drawn-on disguises that stick to your head and turn with it: sunglasses + moustache + top hat, clown, cat, pirate, "
               "nerd, cyber visor. Each person blinks to change outfit. Connect FaceDetector 'faces' and its 'source' image.");
MODULE_CLASSIFY(Disguise, "face-fx", "cpu", "fx");

static const char *OUTFITS[] = {"classic", "clown", "cat", "pirate", "nerd", "cyber"};
static const int N_OUTFITS = 6;

DisguiseModule::DisguiseModule() : FaceFxBase() {
  MODULE_INIT();
  this->properties["outfit"] = new Property("classic", "Outfit for new people (each person then cycles with blinks)");
  this->properties["outfit"]->setChoices("classic;clown;cat;pirate;nerd;cyber");
  this->properties["blink_cycles"] = new Property(true, "A blink switches that person to the next outfit");
  this->properties["mirror"] = new Property(true, "Mirror the picture (natural when you look at yourself)");
}

DisguiseModule::~DisguiseModule() {}

void DisguiseModule::stop() {
  FaceFxBase::stop();
  this->state.clear();
}

namespace {
struct Frame {
  cv::Point2f c;
  float u{}, cs{}, sn{};
  cv::Point P(float x, float y) const {
    return cv::Point((int)std::lround(c.x + (x * cs - y * sn) * u), (int)std::lround(c.y + (x * sn + y * cs) * u));
  }
  cv::Point2f Pf(float x, float y) const { return cv::Point2f(c.x + (x * cs - y * sn) * u, c.y + (x * sn + y * cs) * u); }
  int th(float k) const { return std::max(1, (int)(u * k)); }
  float deg() const { return std::atan2(sn, cs) * 180.f / 3.14159f; }
};

void poly(cv::Mat &img, const Frame &F, const std::vector<cv::Point2f> &pts, cv::Scalar fill, cv::Scalar edge, int th) {
  std::vector<cv::Point> q;
  for(size_t i = 0; i < pts.size(); i++) q.push_back(F.P(pts[i].x, pts[i].y));
  if(fill[3] >= 0) cv::fillPoly(img, q, fill, cv::LINE_AA);
  if(th > 0) cv::polylines(img, q, true, edge, th, cv::LINE_AA);
}

void ell(cv::Mat &img, const Frame &F, float x, float y, float rx, float ry, cv::Scalar col, int th, float extra_deg = 0, int a0 = 0,
         int a1 = 360) {
  cv::ellipse(img, F.Pf(x, y), cv::Size2f(rx * F.u, ry * F.u), F.deg() + extra_deg, a0, a1, col, th, cv::LINE_AA);
}

void line(cv::Mat &img, const Frame &F, float x0, float y0, float x1, float y1, cv::Scalar col, int th) {
  cv::line(img, F.P(x0, y0), F.P(x1, y1), col, th, cv::LINE_AA);
}
}  // namespace

void DisguiseModule::drawOutfit(cv::Mat &frame, cv::Mat &overlay, cv::Mat &light, int outfit, const Person &p, double t) {
  Frame F;
  float ang = NAN;
  eyeFrame(p, F.c, F.u, ang);
  F.cs = std::cos(ang);
  F.sn = std::sin(ang);
  // nose / mouth in face units (measured when available)
  cv::Point2f nose(0, 0.75f), mouth(0, 1.35f);
  if(p.has_nose) {
    cv::Point2f d = (p.nose - F.c) * (1.f / F.u);
    nose = cv::Point2f(d.x * F.cs + d.y * F.sn, -d.x * F.sn + d.y * F.cs);
  }
  if(p.has_mouth) {
    cv::Point2f d = ((p.mouth[0] + p.mouth[1]) * 0.5f - F.c) * (1.f / F.u);
    mouth = cv::Point2f(d.x * F.cs + d.y * F.sn, -d.x * F.sn + d.y * F.cs);
  }
  const cv::Scalar black(20, 20, 20), white(245, 245, 245), none(0, 0, 0, -1);
  float hw = 1.15f;  // half head width in units

  switch(outfit) {
    case 0: {  // classic
      // top hat
      poly(frame, F, {{-hw * 1.1f, -1.25f}, {hw * 1.1f, -1.25f}, {hw * 1.1f, -1.45f}, {-hw * 1.1f, -1.45f}}, black, black, F.th(0.03f));
      poly(frame, F, {{-hw * 0.8f, -1.35f}, {hw * 0.8f, -1.35f}, {hw * 0.8f, -3.0f}, {-hw * 0.8f, -3.0f}}, black, black, F.th(0.03f));
      poly(frame, F, {{-hw * 0.8f, -1.5f}, {hw * 0.8f, -1.5f}, {hw * 0.8f, -1.8f}, {-hw * 0.8f, -1.8f}}, cv::Scalar(30, 30, 160), none, 0);
      // sunglasses: translucent dark lenses + frame + arms
      ell(overlay, F, -0.5f, 0.02f, 0.42f, 0.3f, black, cv::FILLED);
      ell(overlay, F, 0.5f, 0.02f, 0.42f, 0.3f, black, cv::FILLED);
      ell(frame, F, -0.5f, 0.02f, 0.42f, 0.3f, black, F.th(0.06f));
      ell(frame, F, 0.5f, 0.02f, 0.42f, 0.3f, black, F.th(0.06f));
      line(frame, F, -0.1f, -0.05f, 0.1f, -0.05f, black, F.th(0.06f));
      line(frame, F, -0.92f, -0.05f, -1.4f, -0.2f, black, F.th(0.05f));
      line(frame, F, 0.92f, -0.05f, 1.4f, -0.2f, black, F.th(0.05f));
      // reflections
      line(frame, F, -0.7f, -0.12f, -0.5f, -0.2f, white, F.th(0.035f));
      line(frame, F, 0.3f, -0.12f, 0.5f, -0.2f, white, F.th(0.035f));
      // handlebar moustache
      for(int s = -1; s <= 1; s += 2) {
        ell(frame, F, s * 0.33f, nose.y + 0.32f, 0.36f, 0.14f, black, cv::FILLED, 0, s > 0 ? 180 : 0, s > 0 ? 360 : 180);
        ell(frame, F, s * 0.7f, nose.y + 0.2f, 0.12f, 0.12f, black, F.th(0.05f), 0, s > 0 ? 200 : -20, s > 0 ? 360 : 160);
      }
      break;
    }
    case 1: {  // clown
      // wig: ring of colourful curls around the top of the head
      for(int i = 0; i < 14; i++) {
        float a = -3.14159f + i * 3.14159f / 13;
        float x = std::cos(a) * hw * 1.25f, y = -0.45f + std::sin(a) * 1.35f;
        cv::Scalar c = i % 3 == 0 ? cv::Scalar(60, 60, 255) : i % 3 == 1 ? cv::Scalar(60, 220, 255) : cv::Scalar(255, 120, 60);
        ell(frame, F, x, y, 0.3f, 0.3f, c, cv::FILLED);
        ell(frame, F, x, y, 0.3f, 0.3f, black, F.th(0.02f));
      }
      // white eye patches + big smile
      ell(frame, F, -0.5f, 0, 0.36f, 0.3f, white, cv::FILLED);
      ell(frame, F, 0.5f, 0, 0.36f, 0.3f, white, cv::FILLED);
      ell(frame, F, 0, mouth.y - 0.25f, 0.85f, 0.55f, cv::Scalar(40, 40, 230), F.th(0.12f), 0, 15, 165);
      // red nose with highlight
      ell(frame, F, nose.x, nose.y, 0.3f, 0.3f, cv::Scalar(30, 30, 230), cv::FILLED);
      ell(frame, F, nose.x - 0.1f, nose.y - 0.1f, 0.08f, 0.06f, white, cv::FILLED);
      break;
    }
    case 2: {  // cat
      for(int s = -1; s <= 1; s += 2) {
        poly(frame, F, {{s * 0.5f, -1.35f}, {s * 1.25f, -1.35f}, {s * 0.95f, -2.4f}}, cv::Scalar(60, 60, 60), black, F.th(0.03f));
        poly(frame, F, {{s * 0.65f, -1.45f}, {s * 1.1f, -1.45f}, {s * 0.93f, -2.1f}}, cv::Scalar(180, 120, 255), none, 0);
        for(int w = -1; w <= 1; w++)
          line(frame, F, s * 0.25f, nose.y + 0.15f + w * 0.08f, s * 1.5f, nose.y + 0.1f + w * 0.28f, white, F.th(0.03f));
      }
      poly(frame, F, {{nose.x - 0.17f, nose.y - 0.02f}, {nose.x + 0.17f, nose.y - 0.02f}, {nose.x, nose.y + 0.2f}},
           cv::Scalar(120, 80, 220), black, F.th(0.02f));
      line(frame, F, nose.x, nose.y + 0.2f, nose.x, nose.y + 0.38f, black, F.th(0.03f));
      break;
    }
    case 3: {  // pirate
      // bandana
      poly(frame, F, {{-hw * 1.05f, -0.75f}, {hw * 1.05f, -0.75f}, {hw * 0.9f, -1.7f}, {0, -2.1f}, {-hw * 0.9f, -1.7f}},
           cv::Scalar(40, 40, 200), black, F.th(0.03f));
      poly(frame, F, {{hw * 1.0f, -0.8f}, {hw * 1.5f, -1.2f}, {hw * 1.7f, -0.6f}, {hw * 1.2f, -0.45f}}, cv::Scalar(40, 40, 200), black,
           F.th(0.03f));
      for(int i = 0; i < 9; i++) ell(frame, F, -hw * 0.9f + i * hw * 0.225f, -1.1f - 0.05f * (i % 2), 0.06f, 0.06f, white, cv::FILLED);
      // eye patch on the image-right eye + strap around the head
      line(frame, F, -hw * 1.1f, -0.55f, 0.5f, -0.3f, black, F.th(0.05f));
      line(frame, F, 0.5f, -0.3f, hw * 1.15f, -0.1f, black, F.th(0.05f));
      ell(frame, F, 0.5f, 0.05f, 0.42f, 0.36f, black, cv::FILLED);
      // earring
      ell(frame, F, -hw * 1.1f, 0.55f, 0.14f, 0.16f, cv::Scalar(40, 200, 240), F.th(0.04f));
      break;
    }
    case 4: {  // nerd
      ell(frame, F, -0.5f, 0.02f, 0.4f, 0.4f, cv::Scalar(30, 30, 30), F.th(0.09f));
      ell(frame, F, 0.5f, 0.02f, 0.4f, 0.4f, cv::Scalar(30, 30, 30), F.th(0.09f));
      ell(overlay, F, -0.5f, 0.02f, 0.4f, 0.4f, cv::Scalar(255, 240, 200), cv::FILLED);
      ell(overlay, F, 0.5f, 0.02f, 0.4f, 0.4f, cv::Scalar(255, 240, 200), cv::FILLED);
      line(frame, F, -0.1f, -0.05f, 0.1f, -0.05f, cv::Scalar(30, 30, 30), F.th(0.08f));
      poly(frame, F, {{-0.14f, -0.18f}, {0.14f, -0.18f}, {0.14f, 0.06f}, {-0.14f, 0.06f}}, white, none, 0);  // tape
      line(frame, F, -0.9f, -0.02f, -1.4f, -0.15f, cv::Scalar(30, 30, 30), F.th(0.06f));
      line(frame, F, 0.9f, -0.02f, 1.4f, -0.15f, cv::Scalar(30, 30, 30), F.th(0.06f));
      // bow tie at the chin
      float by = mouth.y + 0.75f;
      poly(frame, F, {{-0.08f, by}, {-0.6f, by - 0.3f}, {-0.6f, by + 0.3f}}, cv::Scalar(40, 40, 200), black, F.th(0.025f));
      poly(frame, F, {{0.08f, by}, {0.6f, by - 0.3f}, {0.6f, by + 0.3f}}, cv::Scalar(40, 40, 200), black, F.th(0.025f));
      ell(frame, F, 0, by, 0.12f, 0.14f, cv::Scalar(40, 40, 200), cv::FILLED);
      ell(frame, F, 0, by, 0.12f, 0.14f, black, F.th(0.025f));
      break;
    }
    case 5: {  // cyber visor (glowing)
      cv::Vec3f cyan(1.0f, 0.85f, 0.2f);
      float pulse = 0.8f + 0.2f * (float)std::sin(t * 5);
      std::vector<cv::Point> vis = {F.P(-1.2f, -0.28f), F.P(1.2f, -0.28f), F.P(1.3f, 0.1f),
                                    F.P(1.0f, 0.34f),   F.P(-1.0f, 0.34f), F.P(-1.3f, 0.1f)};
      cv::fillPoly(overlay, vis, cv::Scalar(120, 70, 10), cv::LINE_AA);
      cv::polylines(light, vis, true, sc(cyan, pulse), F.th(0.05f), cv::LINE_AA);
      // scanning bar inside the visor
      float sx = (float)std::fmod(t * 1.4, 2.0) - 1.f;
      cv::line(light, F.P(sx * 1.1f, -0.22f), F.P(sx * 1.1f, 0.28f), sc(cyan, 0.9f), F.th(0.04f), cv::LINE_AA);
      for(int i = -4; i <= 4; i++) cv::line(light, F.P(i * 0.25f, 0.3f), F.P(i * 0.25f, 0.36f), sc(cyan, 0.6f), 1, cv::LINE_AA);
      // temple lights + earpiece
      glowDot(light, F.Pf(-1.3f, 0.1f), cyan * pulse, F.u * 0.12f);
      glowDot(light, F.Pf(1.3f, 0.1f), cyan * pulse, F.u * 0.12f);
      cv::line(light, F.P(1.3f, 0.1f), F.P(1.55f, 0.35f), sc(cyan, 0.5f), F.th(0.03f), cv::LINE_AA);
      // circuit lines on the cheek
      cv::line(light, F.P(0.8f, 0.5f), F.P(0.95f, 0.9f), sc(cyan, 0.5f), 1, cv::LINE_AA);
      cv::line(light, F.P(0.95f, 0.9f), F.P(0.7f, 1.2f), sc(cyan, 0.5f), 1, cv::LINE_AA);
      glowDot(light, F.Pf(0.7f, 1.2f), cyan * pulse, F.u * 0.05f);
      break;
    }
  }
}

void DisguiseModule::render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t) {
  std::string def = this->property("outfit").asString();
  int def_i = 0;
  for(int i = 0; i < N_OUTFITS; i++)
    if(def == OUTFITS[i]) def_i = i;
  bool mirror = this->property("mirror").asBool();

  std::map<int, State> next;
  bool any_light = false;
  for(size_t i = 0; i < people.size(); i++) {
    const Person &p = people[i];
    State s = this->state.count(p.id) ? this->state[p.id] : State();
    if(!s.has) {
      s.outfit = def_i;
      s.has = true;
    }
    bool closed = p.blink || p.openness < 0.12;
    if(closed && !s.closed && this->property("blink_cycles").asBool()) s.outfit = (s.outfit + 1) % N_OUTFITS;
    s.closed = closed;
    if(s.outfit == 5) any_light = true;
    next[p.id] = s;
  }
  this->state.swap(next);

  // pass 1: translucent parts (lenses, visor) into an overlay, blended at 65%
  cv::Mat overlay = frame.clone();
  cv::Mat dummy(1, 1, CV_8UC3), dummyf(1, 1, CV_32FC3);
  for(size_t i = 0; i < people.size(); i++) this->drawOutfit(dummy, overlay, dummyf, this->state[people[i].id].outfit, people[i], t);
  cv::addWeighted(overlay, 0.65, frame, 0.35, 0, frame);
  // pass 2: opaque parts + glow straight onto the picture
  cv::Mat light = any_light ? cv::Mat::zeros(frame.size(), CV_32FC3) : dummyf;
  for(size_t i = 0; i < people.size(); i++) this->drawOutfit(frame, dummy, light, this->state[people[i].id].outfit, people[i], t);
  if(any_light) addGlow(frame, light, 1.0);
  if(mirror) cv::flip(frame, frame, 1);
}

}  // namespace mantle

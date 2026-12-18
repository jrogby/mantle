/*
 * LaserEyes: laser beams shoot from each person's eyes in the direction they
 * look.
 *
 * Input 0 "image": camera image (best: the tracker's clean 'source').
 * Input 1 "faces": gaze from EyeTracker2/EyeTracker (beams follow the gaze),
 *                  or faces from FaceDetector (eyes glow; beams follow the
 *                  head direction estimated from the nose).
 *
 * - Beams charge up while the eyes are open (charge_time) and reset on a
 *   blink, with a flash.
 * - Looking straight into the camera gives a pulsing lens flare instead of
 *   a beam (the beam would point at the viewer).
 * - Sparks fly where a beam leaves the frame; embers drift along the beam.
 * - All light goes to an additive layer that gets a two-radius bloom.
 */

#include <cmath>
#include "LaserEyesModule.h"
#include "../Log.h"

namespace mantle {

MODULE_DECLARE(LaserEyes, "native",
               "Fun: glowing laser beams shoot from the eyes in the direction the person looks. Beams charge while the eyes are open, a "
               "blink resets them with a flash, sparks fly where they hit the frame edge. Connect EyeTracker2 'gaze' (or FaceDetector "
               "'faces') and the tracker's 'source' image.");
MODULE_CLASSIFY(LaserEyes, "face-fx", "cpu", "fx");

LaserEyesModule::LaserEyesModule() : FaceFxBase() {
  MODULE_INIT();
  this->properties["color"] = new Property("red", "Beam color");
  this->properties["color"]->setChoices("red;cyan;green;magenta;gold;rainbow");
  this->properties["darken"] = new Property(0.35, "Darken the camera image so the beams pop (0 = off, 1 = black)");
  this->properties["beam_width"] = new Property(9.0, "Beam thickness in pixels (scaled with face size)");
  this->properties["charge_time"] = new Property(0.6, "Seconds of open eyes to reach full power");
  this->properties["sparks"] = new Property(true, "Sparks where the beam hits the frame edge");
  this->properties["glow"] = new Property(1.0, "Bloom strength");
  this->properties["auto_center"] = new Property(
      true, "Treat each person's average gaze over the last seconds as 'straight ahead' (works without calibrating the eye tracker)");
  this->properties["straight_flare"] =
      new Property(0.12, "Below this gaze strength (looking at the camera) show a lens flare instead of a beam");
  this->addTriggerProperties();
}

LaserEyesModule::~LaserEyesModule() {}

void LaserEyesModule::stop() {
  FaceFxBase::stop();
  this->state.clear();
}

static cv::Vec3f beamColor(const std::string &name, double t, int id) {
  if(name == "cyan") return cv::Vec3f(1.0f, 0.85f, 0.2f);
  if(name == "green") return cv::Vec3f(0.3f, 1.0f, 0.35f);
  if(name == "magenta") return cv::Vec3f(1.0f, 0.25f, 1.0f);
  if(name == "gold") return cv::Vec3f(0.2f, 0.75f, 1.0f);
  if(name == "rainbow") {
    float h = (float)(t * 0.25 + id * 0.37);
    h -= std::floor(h);
    float r = std::fabs(h * 6 - 3) - 1, g = 2 - std::fabs(h * 6 - 2), b = 2 - std::fabs(h * 6 - 4);
    return cv::Vec3f(std::min(1.f, std::max(0.f, b)), std::min(1.f, std::max(0.f, g)), std::min(1.f, std::max(0.f, r)));
  }
  return cv::Vec3f(0.15f, 0.2f, 1.0f);  // red (BGR)
}

// where a ray from p in direction d leaves the frame
static cv::Point2f exitPoint(cv::Point2f p, cv::Point2f d, cv::Size s) {
  float t = 1e9f;
  if(d.x > 1e-6f) t = std::min(t, (s.width - 1 - p.x) / d.x);
  if(d.x < -1e-6f) t = std::min(t, -p.x / d.x);
  if(d.y > 1e-6f) t = std::min(t, (s.height - 1 - p.y) / d.y);
  if(d.y < -1e-6f) t = std::min(t, -p.y / d.y);
  if(t > 1e8f) t = 0;
  return p + d * std::max(0.f, t);
}

void LaserEyesModule::render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t) {
  std::string cname = this->property("color").asString();
  double darken = this->property("darken").asDouble();
  double bw = this->property("beam_width").asDouble();
  double charge_time = std::max(0.05, this->property("charge_time").asDouble());
  bool sparks = this->property("sparks").asBool();
  double flare_th = this->property("straight_flare").asDouble();

  if(this->property("trigger").asString() != "always") {
    double most = 0;
    for(const Person &p : people) most = std::max(most, p.trigger);
    darken *= most;
  }
  if(darken > 0) {
    // dark, slightly cool image: the light is the star
    frame.convertTo(frame, -1, 1.0 - std::min(0.95, darken), 0);
  }
  cv::Mat light = cv::Mat::zeros(frame.size(), CV_32FC3);

  std::map<int, Beam> next;
  for(size_t i = 0; i < people.size(); i++) {
    const Person &p = people[i];
    if(!p.has_eyes || p.trigger < 0.02) continue;
    Beam b = this->state.count(p.id) ? this->state[p.id] : Beam();
    cv::Vec3f col = beamColor(cname, t, p.id);
    float scale = std::max(0.5f, p.box.width / 160.f);

    // beam direction in the image
    cv::Point2f d(0, 0);
    if(p.has_gaze) {
      double yaw = p.yaw, pitch = p.pitch;
      if(this->property("auto_center").asBool()) {
        if(!b.has_base) {
          b.base_yaw = yaw;
          b.base_pitch = pitch;
          b.has_base = true;
        }
        double kb = 1.0 - std::exp(-dt / 4.0);
        b.base_yaw += (yaw - b.base_yaw) * kb;
        b.base_pitch += (pitch - b.base_pitch) * kb;
        yaw -= b.base_yaw;
        pitch -= b.base_pitch;
      }
      // eye rotation is small: amplify so a glance sweeps the beam
      d = cv::Point2f((float)std::sin(std::min(80.0, std::max(-80.0, yaw * 2.5)) * CV_PI / 180),
                      (float)-std::sin(std::min(80.0, std::max(-80.0, pitch * 2.5)) * CV_PI / 180));
    } else if(p.has_nose) {
      // head direction: nose offset from the eye midpoint, relative to a frontal face
      cv::Point2f em = (p.eye[0] + p.eye[1]) * 0.5f;
      float ed = std::max(1.f, (float)cv::norm(p.eye[1] - p.eye[0]));
      cv::Point2f n = (p.nose - em) * (1.f / ed);
      d = cv::Point2f(n.x * 2.0f, (n.y - 0.65f) * 2.0f);
    }
    // smooth the direction a bit (beams are long: small jitter = big sweep at the edge)
    float k = 1.f - std::exp(-(float)dt * 14.f);
    b.dir = b.has ? b.dir + (d - b.dir) * k : d;
    b.has = true;

    // charge while open, reset on blink with a flash
    bool closed = p.blink || p.openness < 0.12;
    if(closed) {
      if(b.charge > 0.3f) b.flash = 1.f;
      b.charge = 0;
    } else {
      b.charge = std::min(1.f, b.charge + (float)(dt / charge_time));
    }
    b.flash = std::max(0.f, b.flash - (float)dt * 3.f);

    float power = b.charge * b.charge * (3 - 2 * b.charge) * (float)p.trigger;
    float pulse = 0.85f + 0.15f * (float)std::sin(t * 31 + p.id);
    float strength = (float)cv::norm(b.dir);

    for(int e = 0; e < 2; e++) {
      // FaceMesh's irises are more exact than the detector's eyes
      cv::Point2f o = p.mesh.empty() ? p.eye[e] : cv::Point2f(p.mesh[468 + 5 * e].x, p.mesh[468 + 5 * e].y);
      // eye glow: always on, grows with charge
      glowDot(light, o, col * (0.5f + power) * (float)p.trigger, (6.f + 10.f * power) * scale);
      glowDot(light, o, cv::Vec3f(1, 1, 1) * (0.6f + 0.4f * power) * (float)p.trigger, 2.5f * scale);
      if(closed) continue;

      if(strength < flare_th || power < 0.05f) {
        // looking into the lens: starburst flare
        float r = (18.f + 30.f * power) * scale * pulse;
        for(int a = 0; a < 4; a++) {
          double ang = a * CV_PI / 4 + t * 0.6;
          cv::Point2f v((float)std::cos(ang), (float)std::sin(ang));
          float len = r * (a % 2 ? 1.0f : 2.2f);
          glowLine(light, o - v * len, o + v * len, col * power, 2.f * scale, 0.8f);
        }
        glowDot(light, o, col * power * 0.8f, r * 0.6f);
        continue;
      }

      cv::Point2f dir = b.dir * (1.f / strength);
      cv::Point2f end = exitPoint(o, dir, frame.size());
      float w = (float)bw * scale * (0.35f + 0.65f * power) * pulse;
      glowLine(light, o, end, col * (0.4f + 0.8f * power), w, 1.f);

      if(sparks && power > 0.4f) {
        // sparks at the impact point, embers along the beam
        int n = (int)(6 * power);
        for(int s = 0; s < n; s++) {
          double a = std::atan2(-dir.y, -dir.x) + this->rng.uniform(-1.3, 1.3);
          float sp = (float)this->rng.uniform(150.0, 520.0) * scale;
          cv::Vec3f c = col * 0.5f + cv::Vec3f(0.6f, 0.8f, 1.0f) * 0.6f;
          emit(end, cv::Point2f((float)std::cos(a), (float)std::sin(a)) * sp, (float)this->rng.uniform(0.25, 0.7), 2.f * scale, c, 2.5f,
               600.f * scale);
        }
        if(this->rng.uniform(0.f, 1.f) < 0.5f) {
          float u = this->rng.uniform(0.1f, 0.9f);
          cv::Point2f pp = o + (end - o) * u;
          emit(pp, cv::Point2f(this->rng.uniform(-20.f, 20.f), this->rng.uniform(-60.f, -10.f)) * scale, 0.8f, 1.5f * scale, col, 0.8f,
               0.f);
        }
        glowDot(light, end, col * (0.6f + 0.4f * pulse), 14.f * scale * power);
      }
    }

    // blink flash: a ring + burst
    if(b.flash > 0) {
      cv::Point2f em = (p.eye[0] + p.eye[1]) * 0.5f;
      float r = (1.f - b.flash) * p.box.width * 1.4f;
      cv::circle(light, em, std::max(1, (int)r), sc(col, b.flash * 1.2f), std::max(1, (int)(6 * scale)), cv::LINE_AA);
      if(b.flash > 0.95f)
        for(int s = 0; s < 40; s++) {
          double a = this->rng.uniform(0.0, 2 * CV_PI);
          emit(em, cv::Point2f((float)std::cos(a), (float)std::sin(a)) * this->rng.uniform(100.f, 400.f) * scale, 0.6f, 2.f * scale, col,
               2.f, 0.f);
        }
    }
    next[p.id] = b;
  }
  this->state.swap(next);

  this->updateParticles(dt);
  this->drawParticles(light, 1.4f);
  addGlow(frame, light, this->property("glow").asDouble());
}

}  // namespace mantle

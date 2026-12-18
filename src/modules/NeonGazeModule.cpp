/*
 * NeonGaze: paint with your eyes.
 *
 * Input 0 "image": camera image (best: the tracker's clean 'source').
 * Input 1 "faces": EyeTracker2/EyeTracker gaze (brush = where you look on
 *                  the screen), or FaceDetector faces (brush = your nose).
 *
 * - Each person paints a neon ribbon in their own hue; the hue drifts over
 *   time and the stroke gets thinner the faster it moves (like a pen).
 * - The painting slowly fades (fade), so it is a living light trail.
 * - A blink fires a firework: a particle burst plus an expanding shockwave.
 * - The light layer is bloomed and laid over a darkened (mirrored) camera.
 */

#include <cmath>
#include "NeonGazeModule.h"
#include "../Log.h"

namespace mantle {

MODULE_DECLARE(NeonGaze, "native",
               "Fun: paint glowing neon light trails with your gaze (or your nose with FaceDetector). Each person gets their own colour, "
               "the painting slowly fades, a blink fires a particle firework with a shockwave. Connect EyeTracker2 'gaze' (or FaceDetector "
               "'faces') and the tracker's 'source' image.");
MODULE_CLASSIFY(NeonGaze, "face-fx", "cpu", "fx");

NeonGazeModule::NeonGazeModule() : FaceFxBase() {
  MODULE_INIT();
  this->properties["fade"] = new Property(0.6, "How fast the painting fades (0 = keep forever, 1 = very fast)");
  this->properties["brush"] = new Property(10.0, "Brush size in pixels");
  this->properties["darken"] = new Property(0.6, "Darken the camera image (0 = off, 1 = black)");
  this->properties["mirror"] = new Property(true, "Mirror the picture (natural when you look at yourself)");
  this->properties["fireworks"] = new Property(true, "Particle firework when you blink");
  this->properties["smoothing"] = new Property(0.5, "Brush smoothing (0 = raw, 1 = very smooth)");
  this->properties["glow"] = new Property(1.2, "Bloom strength");
  this->properties["auto_center"] = new Property(
      true, "Treat each person's average gaze over the last seconds as the screen centre (works without calibrating the eye tracker)");
  this->properties["reach"] = new Property(2.0, "auto_center: how far the brush moves for a given eye movement");
  this->properties["clear"] = new Property(false, "Set to clear the painting");
}

NeonGazeModule::~NeonGazeModule() {}

void NeonGazeModule::stop() {
  FaceFxBase::stop();
  this->brushes.clear();
  this->canvas.release();
  this->waves.clear();
}

void NeonGazeModule::render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t) {
  const int W = frame.cols, H = frame.rows;
  bool mirror = this->property("mirror").asBool();
  double fade = this->property("fade").asDouble();
  float brush = (float)this->property("brush").asDouble() * std::max(0.6f, H / 480.f);
  double smoothing = std::min(0.98, std::max(0.0, this->property("smoothing").asDouble()));

  if(mirror) cv::flip(frame, frame, 1);
  double darken = this->property("darken").asDouble();
  if(darken > 0) frame.convertTo(frame, -1, 1.0 - std::min(0.97, darken), 0);

  if(this->canvas.size() != frame.size() || this->property("clear").asBool()) {
    this->canvas = cv::Mat::zeros(frame.size(), CV_32FC3);
    if(this->property("clear").asBool()) this->property("clear").set(false);
  }
  // fade the painting (time based, frame rate independent)
  if(fade > 0) this->canvas *= std::exp(-dt * fade * 1.5);

  std::map<int, Brush> next;
  for(size_t i = 0; i < people.size(); i++) {
    const Person &p = people[i];
    Brush b = this->brushes.count(p.id) ? this->brushes[p.id] : Brush();
    cv::Point2f target;
    if(p.has_gaze) {
      cv::Point2f g = p.gaze;
      if(this->property("auto_center").asBool()) {
        if(!b.has_base) {
          b.base = g;
          b.has_base = true;
        }
        b.base += (g - b.base) * (float)(1.0 - std::exp(-dt / 5.0));
        float reach = (float)this->property("reach").asDouble();
        g = cv::Point2f(0.5f, 0.5f) + (g - b.base) * reach;
        g.x = std::min(0.98f, std::max(0.02f, g.x));
        g.y = std::min(0.98f, std::max(0.02f, g.y));
      }
      // gaze point is on the viewer's screen; the picture is mirrored like a screen view
      float gx = mirror ? g.x : 1.f - g.x;
      target = cv::Point2f(gx * W, g.y * H);
    } else if(p.has_nose) {
      target = mirror ? cv::Point2f(W - 1 - p.nose.x, p.nose.y) : p.nose;
    } else {
      cv::Point2f c(p.box.x + p.box.width / 2, p.box.y + p.box.height / 2);
      target = mirror ? cv::Point2f(W - 1 - c.x, c.y) : c;
    }

    if(!b.has) {
      b.pos = b.prev = target;
      b.hue = (float)(p.id * 0.27);
      b.has = true;
    }
    float k = (float)(1.0 - std::pow(smoothing, dt * 30.0));
    b.prev = b.pos;
    b.pos += (target - b.pos) * k;
    b.hue += (float)dt * 0.06f;

    bool closed = p.blink || p.openness < 0.12;
    cv::Vec3f col = hsv(b.hue, 0.85f, 1.f);
    float speed = (float)cv::norm(b.pos - b.prev) / (float)dt;
    if(!closed) {
      // thinner when fast, like ink
      float w = brush * (0.45f + 0.55f / (1.f + speed / 600.f));
      cv::line(this->canvas, b.prev, b.pos, sc(col, 0.55f), std::max(1, (int)(w * 1.8f)), cv::LINE_AA);
      cv::line(this->canvas, b.prev, b.pos, sc(col * 0.3f + cv::Vec3f(1, 1, 1) * 0.7f, 0.9f), std::max(1, (int)(w * 0.5f)), cv::LINE_AA);
      // stardust along fast strokes
      if(speed > 150 && this->rng.uniform(0.f, 1.f) < 0.7f) {
        cv::Point2f v = (b.pos - b.prev) * (1.f / std::max(1e-3f, (float)cv::norm(b.pos - b.prev)));
        cv::Point2f n(-v.y, v.x);
        emit(b.pos, n * this->rng.uniform(-90.f, 90.f) - v * 40.f, 0.9f, 1.5f, hsv(b.hue + 0.1f, 0.6f, 1.f), 1.2f, 0.f);
      }
    }
    // firework on blink (rising edge)
    if(closed && !b.closed && this->property("fireworks").asBool()) {
      for(int s = 0; s < 90; s++) {
        double a = this->rng.uniform(0.0, 2 * CV_PI);
        float sp = this->rng.uniform(80.f, 520.f);
        emit(b.pos, cv::Point2f((float)std::cos(a), (float)std::sin(a)) * sp, this->rng.uniform(0.6f, 1.4f), 2.2f,
             hsv(b.hue + this->rng.uniform(-0.08f, 0.08f), 0.7f, 1.f), 1.6f, 120.f);
      }
      Wave w;
      w.p = b.pos;
      w.age = 0;
      w.color = col;
      this->waves.push_back(w);
    }
    b.closed = closed;
    next[p.id] = b;
  }
  this->brushes.swap(next);

  // live light: canvas + particles + shockwaves + cursors
  cv::Mat light = this->canvas.clone();
  this->updateParticles(dt);
  this->drawParticles(light, 1.0f);
  std::vector<Wave> keep;
  for(size_t i = 0; i < this->waves.size(); i++) {
    Wave w = this->waves[i];
    w.age += (float)dt;
    if(w.age > 0.8f) continue;
    float a = w.age / 0.8f;
    float r = 20 + a * 0.35f * std::max(W, H);
    cv::circle(light, w.p, (int)r, sc(w.color, (1 - a) * 1.2f), std::max(1, (int)(6 * (1 - a))), cv::LINE_AA);
    keep.push_back(w);
  }
  this->waves.swap(keep);
  for(std::map<int, Brush>::iterator it = this->brushes.begin(); it != this->brushes.end(); it++) {
    const Brush &b = it->second;
    cv::Vec3f col = hsv(b.hue, 0.85f, 1.f);
    float pulse = 0.75f + 0.25f * (float)std::sin(t * 6 + it->first);
    cv::circle(light, b.pos, (int)(brush * 1.4f), sc(col, 0.8f * pulse), 2, cv::LINE_AA);
    glowDot(light, b.pos, col * pulse, brush * 0.6f);
  }

  addGlow(frame, light, this->property("glow").asDouble());
}

}  // namespace mantle

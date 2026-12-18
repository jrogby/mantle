/*
 * ParticleMirror: your portrait as thousands of living particles.
 *
 * Input 0 "image": camera image. Input 1 "faces": faces or gaze (optional;
 * without it the particles only follow the picture).
 *
 * A grid of particles (one per 'spacing' pixels) each has a home position
 * and takes its colour from the camera at that home. Springs pull them
 * home; the spot you look at (or your nose) pushes them away like a hand in
 * water; moving your head drags them along (flow); a blink blows the whole
 * picture apart and it reassembles. Particles are drawn as small additive
 * squares, so dense areas glow.
 */

#include <cmath>
#include "ParticleMirrorModule.h"
#include "../Log.h"

namespace mantle {

MODULE_DECLARE(
    ParticleMirror, "native",
    "Fun: your picture as ~20,000 living particles: they scatter from the spot you look at, flow with your head movement and explode when "
    "you blink, then reassemble. Connect EyeTracker2 'gaze' (or FaceDetector 'faces') and the tracker's 'source' image.");
MODULE_CLASSIFY(ParticleMirror, "face-fx", "cpu", "fx");

ParticleMirrorModule::ParticleMirrorModule() : FaceFxBase() {
  MODULE_INIT();
  this->properties["spacing"] = new Property(4, "Pixels between particles (smaller = more particles, slower)");
  this->properties["spacing"]->setMin(2);
  this->properties["spacing"]->setMax(12);
  this->properties["push_radius"] = new Property(0.18, "Radius of the push around the gaze point (fraction of the height)");
  this->properties["push_force"] = new Property(1.0, "Strength of the push");
  this->properties["spring"] = new Property(1.0, "How strongly particles return home (0.3 floaty .. 3 stiff)");
  this->properties["flow"] = new Property(1.0, "How much head movement drags particles along");
  this->properties["blink_explodes"] = new Property(true, "A blink blows the picture apart");
  this->properties["mirror"] = new Property(true, "Mirror the picture");
  this->properties["size"] = new Property(2, "Particle size in pixels");
  this->properties["size"]->setMin(1);
  this->properties["size"]->setMax(4);
}

ParticleMirrorModule::~ParticleMirrorModule() {}

void ParticleMirrorModule::stop() {
  FaceFxBase::stop();
  this->dots.clear();
  this->people_prev.clear();
}

void ParticleMirrorModule::render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t) {
  const int W = frame.cols, H = frame.rows;
  int sp = this->property("spacing").asInteger();
  bool mirror = this->property("mirror").asBool();
  float push_r = (float)this->property("push_radius").asDouble() * H;
  float push_f = (float)this->property("push_force").asDouble();
  float spring = (float)this->property("spring").asDouble();
  float flow = (float)this->property("flow").asDouble();
  int psize = this->property("size").asInteger();
  if(mirror) cv::flip(frame, frame, 1);

  // (re)build the grid
  int nx = W / sp, ny = H / sp;
  if((int)this->dots.size() != nx * ny || this->grid_w != nx) {
    this->dots.resize(nx * ny);
    for(int y = 0; y < ny; y++)
      for(int x = 0; x < nx; x++) {
        Dot &d = this->dots[y * nx + x];
        d.home = cv::Point2f(x * sp + sp / 2.f, y * sp + sp / 2.f);
        d.p = d.home;
        d.v = cv::Point2f(0, 0);
      }
    this->grid_w = nx;
  }

  // forces from people: push at gaze/nose, flow from head velocity, blink explosion
  std::vector<cv::Point2f> push;
  std::vector<cv::Point2f> flow_c;
  std::vector<cv::Point2f> flow_v;
  std::vector<float> flow_r;
  bool explode = false;
  std::map<int, Prev> next;
  for(size_t i = 0; i < people.size(); i++) {
    const Person &p = people[i];
    cv::Point2f fc(p.box.x + p.box.width / 2, p.box.y + p.box.height / 2);
    if(mirror) fc.x = W - 1 - fc.x;
    cv::Point2f spot;
    if(p.has_gaze)
      spot = cv::Point2f((mirror ? p.gaze.x : 1 - p.gaze.x) * W, p.gaze.y * H);
    else if(p.has_nose)
      spot = cv::Point2f(mirror ? W - 1 - p.nose.x : p.nose.x, p.nose.y);
    else
      spot = fc;
    Prev pr = this->people_prev.count(p.id) ? this->people_prev[p.id] : Prev();
    if(pr.has) {
      cv::Point2f v = (fc - pr.center) * (1.f / (float)dt);
      pr.vel += (v - pr.vel) * 0.5f;
      flow_c.push_back(fc);
      flow_v.push_back(pr.vel);
      flow_r.push_back(p.box.width * 1.3f);
      pr.spot += (spot - pr.spot) * 0.5f;
    } else {
      pr.spot = spot;
      pr.has = true;
    }
    pr.center = fc;
    push.push_back(pr.spot);
    bool closed = p.blink || p.openness < 0.12;
    if(closed && !pr.closed && this->property("blink_explodes").asBool()) explode = true;
    pr.closed = closed;
    next[p.id] = pr;
  }
  this->people_prev.swap(next);

  // integrate
  float k_spring = 40.f * spring, damp = std::exp(-4.5f * (float)dt);
  float fdt = (float)dt;
  for(size_t i = 0; i < this->dots.size(); i++) {
    Dot &d = this->dots[i];
    cv::Point2f a = (d.home - d.p) * k_spring;
    for(size_t j = 0; j < push.size(); j++) {
      cv::Point2f r = d.p - push[j];
      float dist2 = r.x * r.x + r.y * r.y;
      if(dist2 < push_r * push_r && dist2 > 1) {
        float dist = std::sqrt(dist2);
        float f = (1 - dist / push_r);
        a += r * (f * f * 2600.f * push_f / dist);
      }
    }
    for(size_t j = 0; j < flow_c.size(); j++) {
      cv::Point2f r = d.p - flow_c[j];
      float dist2 = r.x * r.x + r.y * r.y;
      if(dist2 < flow_r[j] * flow_r[j]) {
        float f = 1 - std::sqrt(dist2) / flow_r[j];
        a += flow_v[j] * (f * 6.f * flow);
      }
    }
    if(explode) {
      float ang = this->rng.uniform(0.f, 6.2832f);
      d.v += cv::Point2f(std::cos(ang), std::sin(ang)) * this->rng.uniform(300.f, 900.f);
    }
    d.v = (d.v + a * fdt) * damp;
    d.p += d.v * fdt;
  }

  // draw: colour from the camera at the home position, additive squares on black
  cv::Mat out = cv::Mat::zeros(H, W, CV_8UC3);
  for(size_t i = 0; i < this->dots.size(); i++) {
    const Dot &d = this->dots[i];
    int hx = (int)d.home.x, hy = (int)d.home.y;
    if(hx < 0 || hy < 0 || hx >= W || hy >= H) continue;
    cv::Vec3b c = frame.at<cv::Vec3b>(hy, hx);
    // moving particles glow brighter (energy)
    float e = std::min(1.5f, 1.f + (std::fabs(d.v.x) + std::fabs(d.v.y)) / 400.f);
    int x0 = (int)d.p.x - psize / 2, y0 = (int)d.p.y - psize / 2;
    for(int yy = y0; yy < y0 + psize; yy++) {
      if(yy < 0 || yy >= H) continue;
      cv::Vec3b *row = out.ptr<cv::Vec3b>(yy);
      for(int xx = x0; xx < x0 + psize; xx++) {
        if(xx < 0 || xx >= W) continue;
        cv::Vec3b &o = row[xx];
        o[0] = (uchar)std::min(255, o[0] + (int)(c[0] * e));
        o[1] = (uchar)std::min(255, o[1] + (int)(c[1] * e));
        o[2] = (uchar)std::min(255, o[2] + (int)(c[2] * e));
      }
    }
  }
  // soft gaze cursor
  for(size_t j = 0; j < push.size(); j++) cv::circle(out, push[j], (int)push_r, cv::Scalar(90, 90, 90), 1, cv::LINE_AA);
  frame = out;
}

}  // namespace mantle

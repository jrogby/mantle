/*
 * Shared face / eye / iris / gaze tracking and marker rendering. See FaceUtils.h.
 * Iris search and gaze model ported from JEOresearch/EyeTracker (MIT License,
 * Copyright (c) 2024 JEOresearch).
 */

#include <cmath>
#include <cstdio>
#include <algorithm>
#include "FaceUtils.h"
#include <opencv2/video/tracking.hpp>
#include "../Utils.h"

namespace mantle {

namespace Face {

// ======================================================================
// primitives
// ======================================================================

void prepare(const cv::Mat &image, cv::Mat &color, cv::Mat &gray) {
  if(image.channels() == 1) {
    gray = image.clone();
    cv::cvtColor(image, color, cv::COLOR_GRAY2BGR);
  } else {
    cv::cvtColor(image, gray, cv::COLOR_BGR2GRAY);
    color = image;
  }
  cv::equalizeHist(gray, gray);
}

bool findIris(const cv::Mat &gray, const cv::Rect &eye, int threshold, cv::Point2f &iris) {
  // drop the top ~30% of the eye box (eyebrow) and a small margin on the sides
  cv::Rect r(eye.x + eye.width / 10, eye.y + eye.height * 3 / 10, eye.width * 8 / 10, eye.height * 6 / 10);
  r &= cv::Rect(0, 0, gray.cols, gray.rows);
  if(r.width < 8 || r.height < 6) return false;

  cv::Mat roi;
  cv::GaussianBlur(gray(r), roi, cv::Size(5, 5), 0);

  // darkest area: sum over a search window, scaled to the eye size
  // (original: 20px window, 10px stride on a 640x480 IR eye image)
  int search = std::max(3, r.width / 6);
  int step = std::max(1, search / 3);
  cv::Mat integral;
  cv::integral(roi, integral, CV_32S);
  long best = -1;
  cv::Point darkest(r.width / 2, r.height / 2);
  for(int y = 0; y + search <= roi.rows; y += step) {
    for(int x = 0; x + search <= roi.cols; x += step) {
      long sum = integral.at<int>(y + search, x + search) - integral.at<int>(y, x + search) - integral.at<int>(y + search, x) +
                 integral.at<int>(y, x);
      if(best < 0 || sum < best) {
        best = sum;
        darkest = cv::Point(x + search / 2, y + search / 2);
      }
    }
  }

  // threshold at darkest value + threshold, keep only a square around the darkest point
  double darkest_val = roi.at<uchar>(darkest);
  cv::Mat bin;
  cv::threshold(roi, bin, darkest_val + threshold, 255, cv::THRESH_BINARY_INV);
  int half = std::max(search, r.width / 4);
  cv::Mat mask = cv::Mat::zeros(bin.size(), CV_8U);
  cv::rectangle(mask, cv::Rect(darkest.x - half, darkest.y - half, half * 2, half * 2), cv::Scalar(255), cv::FILLED);
  bin &= mask;

  std::vector<std::vector<cv::Point>> contours;
  cv::findContours(bin, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);
  double best_area = 0;
  cv::Point2f center((float)darkest.x, (float)darkest.y);
  for(size_t i = 0; i < contours.size(); i++) {
    double area = cv::contourArea(contours[i]);
    if(area <= best_area) continue;
    cv::Moments m = cv::moments(contours[i]);
    if(m.m00 <= 0) continue;
    best_area = area;
    center = cv::Point2f((float)(m.m10 / m.m00), (float)(m.m01 / m.m00));
  }

  iris = center + cv::Point2f((float)r.x, (float)r.y);
  return true;
}

cv::Point3f eyeDirection(const cv::Point2f &iris, const cv::Point2f &sphere, float radius) {
  float dx = iris.x - sphere.x;
  float dy = iris.y - sphere.y;
  float dz2 = radius * radius - dx * dx - dy * dy;
  float dz = std::sqrt(std::max(dz2, 0.01f * radius * radius));
  cv::Point3f d(dx, dy, dz);
  return d * (1.f / (float)cv::norm(d));
}

void gazeAngles(const cv::Point3f &dir, bool mirror, double &yaw, double &pitch) {
  yaw = std::atan2(dir.x, dir.z) * 180.0 / CV_PI;
  pitch = std::atan2(-dir.y, dir.z) * 180.0 / CV_PI;
  if(mirror) yaw = -yaw;
}

void gazeToScreen(double yaw, double pitch, double yaw_range, double pitch_range, double &sx, double &sy) {
  sx = std::min(1.0, std::max(0.0, (yaw + yaw_range) / (2 * yaw_range)));
  sy = std::min(1.0, std::max(0.0, (pitch_range - pitch) / (2 * pitch_range)));
}

double iou(const cv::Rect2f &a, const cv::Rect2f &b) {
  double inter = (a & b).area();
  double uni = a.area() + b.area() - inter;
  return uni > 0 ? inter / uni : 0.0;
}

static inline float lerp(float a, float b, float t) { return a + (b - a) * t; }

static cv::Rect2f lerpRect(const cv::Rect2f &a, const cv::Rect2f &b, float t) {
  return cv::Rect2f(lerp(a.x, b.x, t), lerp(a.y, b.y, t), lerp(a.width, b.width, t), lerp(a.height, b.height, t));
}

// ======================================================================
// tracking
// ======================================================================

FaceTracker::FaceTracker() : next_id(1), frame(0) {}

bool FaceTracker::loadCascades(const std::string &face, const std::string &eye, std::string &error) {
  error.clear();
  if(!this->face_cascade.load(Utils::resolvePath(face))) {
    error = "unable to load face cascade: " + face;
    return false;
  }
  if(!this->eye_cascade.load(Utils::resolvePath(eye))) error = "unable to load eye cascade: " + eye + " (using face proportions)";
  return true;
}

void FaceTracker::reset() { this->people.clear(); }

void FaceTracker::detect(const cv::Mat &gray, const TrackerConfig &cfg, std::vector<cv::Rect> &out) {
  cv::Rect frame_rect(0, 0, gray.cols, gray.rows);
  std::vector<cv::Rect> all;

  // 1. local search around every tracked person (like MediaPipe's tracking
  //    mode): stays on the same face, is cheap, and tolerates more variation
  bool any_missing = false;
  for(size_t i = 0; i < this->people.size(); i++) {
    const TrackedFace &p = this->people[i];
    if(p.missed > 0) any_missing = true;
    float grow = p.missed > 0 ? 2.2f : 1.6f;
    cv::Point2f c(p.rect.x + p.rect.width / 2, p.rect.y + p.rect.height / 2);
    cv::Rect roi(cv::Point((int)(c.x - p.rect.width * grow / 2), (int)(c.y - p.rect.height * grow / 2)),
                 cv::Size((int)(p.rect.width * grow), (int)(p.rect.height * grow)));
    roi &= frame_rect;
    int minsz = std::max(cfg.min_face_size / 2, (int)(p.rect.width * 0.6f));
    int maxsz = std::min(std::min(roi.width, roi.height), (int)(p.rect.width * 1.6f));
    if(roi.width < minsz || roi.height < minsz || maxsz <= minsz) continue;
    std::vector<cv::Rect> found;
    this->face_cascade.detectMultiScale(gray(roi), found, 1.08, 3, 0, cv::Size(minsz, minsz), cv::Size(maxsz, maxsz));
    for(size_t k = 0; k < found.size(); k++) all.push_back(found[k] + roi.tl());
  }

  // 2. full-frame scan: when nobody is tracked, someone was lost, room for
  //    more people, or periodically to pick up newcomers
  bool room = (int)this->people.size() < cfg.max_people;
  if(this->people.empty() || any_missing || (room && this->frame % 5 == 0)) {
    std::vector<cv::Rect> found;
    this->face_cascade.detectMultiScale(gray, found, 1.1, 4, 0, cv::Size(cfg.min_face_size, cfg.min_face_size));
    all.insert(all.end(), found.begin(), found.end());
  }

  // non-maximum suppression (largest first)
  std::sort(all.begin(), all.end(), [](const cv::Rect &a, const cv::Rect &b) { return a.area() > b.area(); });
  out.clear();
  for(size_t i = 0; i < all.size(); i++) {
    bool dup = false;
    for(size_t k = 0; k < out.size() && !dup; k++)
      dup = iou(cv::Rect2f(all[i]), cv::Rect2f(out[k])) > 0.3 || (all[i] & out[k]).area() > 0.7 * std::min(all[i].area(), out[k].area());
    if(!dup) out.push_back(all[i]);
    if((int)out.size() >= cfg.max_people * 2) break;
  }
}

void FaceTracker::associate(const std::vector<cv::Rect> &det, const TrackerConfig &cfg) {
  float smooth = (float)std::min(0.95, std::max(0.0, cfg.smoothing));
  std::vector<bool> det_used(det.size(), false);
  std::vector<bool> person_used(this->people.size(), false);
  for(size_t p = 0; p < this->people.size(); p++) this->people[p].det = -1;

  // candidate pairs: IoU first, center distance as fallback for fast motion
  struct Pair {
    double score;
    size_t p, d;
  };
  std::vector<Pair> pairs;
  for(size_t p = 0; p < this->people.size(); p++) {
    const cv::Rect2f &r = this->people[p].rect;
    cv::Point2f pc(r.x + r.width / 2, r.y + r.height / 2);
    for(size_t d = 0; d < det.size(); d++) {
      cv::Rect2f dr(det[d]);
      double o = iou(r, dr);
      if(o >= cfg.match_iou) {
        pairs.push_back({1.0 + o, p, d});
        continue;
      }
      cv::Point2f dc(dr.x + dr.width / 2, dr.y + dr.height / 2);
      double dist = cv::norm(pc - dc) / std::max(1.f, r.width);
      if(dist < 0.8) pairs.push_back({1.0 - dist, p, d});
    }
  }
  std::sort(pairs.begin(), pairs.end(), [](const Pair &a, const Pair &b) { return a.score > b.score; });

  for(size_t i = 0; i < pairs.size(); i++) {
    const Pair &m = pairs[i];
    if(person_used[m.p] || det_used[m.d]) continue;
    person_used[m.p] = det_used[m.d] = true;
    TrackedFace &p = this->people[m.p];
    cv::Rect2f d(det[m.d]);
    // adaptive smoothing: follow big moves quickly, damp small jitter strongly
    cv::Point2f pc(p.rect.x + p.rect.width / 2, p.rect.y + p.rect.height / 2);
    cv::Point2f dc(d.x + d.width / 2, d.y + d.height / 2);
    float move = (float)(cv::norm(pc - dc) / std::max(1.f, p.rect.width));
    float s = move > 0.25f ? smooth * 0.3f : (move > 0.1f ? smooth * 0.7f : smooth);
    p.rect = lerpRect(p.rect, d, 1.f - s);
    p.det = (int)m.d;
    p.missed = 0;
    p.age++;
  }

  // unmatched people: count misses; unconfirmed ones (likely false positives) go at once
  std::vector<TrackedFace> kept;
  for(size_t p = 0; p < this->people.size(); p++) {
    TrackedFace &t = this->people[p];
    if(!person_used[p]) t.missed++;
    bool drop = t.missed > cfg.max_missed || (!t.confirmed(cfg) && t.missed > 1);
    if(!drop) kept.push_back(t);
  }
  this->people.swap(kept);

  // unmatched detections: new (unconfirmed) people
  for(size_t d = 0; d < det.size(); d++) {
    if(det_used[d] || (int)this->people.size() >= cfg.max_people) continue;
    TrackedFace p;
    p.id = this->next_id++;
    p.rect = cv::Rect2f(det[d]);
    p.det = (int)d;
    p.age = 1;
    this->people.push_back(p);
  }
}

void FaceTracker::updateEyes(TrackedFace &p, const cv::Mat &gray, const TrackerConfig &cfg, bool calibrate, const ExternalFace *ext) {
  cv::Rect face = cv::Rect(p.rect) & cv::Rect(0, 0, gray.cols, gray.rows);
  p.eyes = 0;
  if(face.width < 20 || face.height < 20) return;

  float smooth = (float)std::min(0.95, std::max(0.0, cfg.smoothing));
  float fw = p.rect.width;
  float radius = (float)cfg.eye_radius * fw;
  const cv::Rect2f &f = p.rect;

  // eye regions: standard face proportions on the smoothed face box,
  // refined towards Haar eye detections when available
  cv::Rect2f target[2] = {
      cv::Rect2f(f.x + f.width * 0.13f, f.y + f.height * 0.22f, f.width * 0.32f, f.height * 0.25f),
      cv::Rect2f(f.x + f.width * 0.55f, f.y + f.height * 0.22f, f.width * 0.32f, f.height * 0.25f),
  };
  if(ext && ext->has_eyes) {
    // landmark eyes (e.g. YuNet): center the eye regions on them
    float ew = f.width * 0.30f, eh = f.width * 0.22f;
    for(int i = 0; i < 2; i++) target[i] = cv::Rect2f(ext->eye[i].x - ew / 2, ext->eye[i].y - eh * 0.6f, ew, eh);
  } else if(!this->eye_cascade.empty()) {
    cv::Rect upper(face.x, face.y, face.width, face.height * 6 / 10);
    upper &= cv::Rect(0, 0, gray.cols, gray.rows);
    if(upper.width >= 16 && upper.height >= 16) {
      std::vector<cv::Rect> found;
      this->eye_cascade.detectMultiScale(gray(upper), found, 1.1, 3, 0, cv::Size(face.width / 8, face.width / 8),
                                         cv::Size(face.width / 2, face.width / 2));
      for(size_t i = 0; i < found.size(); i++) {
        cv::Rect2f e(found[i] + upper.tl());
        int side = (e.x + e.width / 2 < f.x + f.width / 2) ? 0 : 1;
        if((e & target[side]).area() > 0) target[side] = lerpRect(target[side], e, 0.5f);
      }
    }
  }

  cv::Point3f dir_sum(0, 0, 0);
  for(int i = 0; i < 2; i++) {
    p.eye_box[i] = (p.eye_box[i].area() <= 0) ? target[i] : lerpRect(p.eye_box[i], target[i], 1.f - smooth);

    cv::Point2f raw;
    if(!findIris(gray, cv::Rect(p.eye_box[i]), cfg.iris_threshold, raw)) continue;
    // irises need to stay responsive: lighter smoothing, and snap on large jumps (saccades)
    float jump = (float)(cv::norm(raw - p.iris[i]) / std::max(1.f, p.eye_box[i].width));
    float s = smooth * (jump > 0.35f ? 0.2f : 0.6f);
    p.iris[i] = p.iris_valid[i] ? p.iris[i] + (raw - p.iris[i]) * (1.f - s) : raw;
    p.iris_valid[i] = true;

    if(calibrate) {
      p.sphere_offset[i] = cv::Point2f((p.iris[i].x - f.x) / fw, (p.iris[i].y - f.y) / fw);
      p.locked[i] = true;
    }
    if(p.locked[i])
      p.sphere[i] = cv::Point2f(f.x + p.sphere_offset[i].x * fw, f.y + p.sphere_offset[i].y * fw);
    else
      p.sphere[i] = cv::Point2f(p.eye_box[i].x + p.eye_box[i].width / 2, p.eye_box[i].y + p.eye_box[i].height / 2);
    dir_sum += eyeDirection(p.iris[i], p.sphere[i], radius);
    p.eyes++;
  }
  if(calibrate) p.gaze_history.clear();
  if(p.eyes == 0) return;

  // gaze: average both eyes, then a moving average (original: filter_length)
  p.gaze_history.push_back(dir_sum * (1.f / p.eyes));
  size_t flen = (size_t)std::max(1, cfg.filter_length);
  while(p.gaze_history.size() > flen) p.gaze_history.pop_front();
  cv::Point3f avg(0, 0, 0);
  for(size_t i = 0; i < p.gaze_history.size(); i++) avg += p.gaze_history[i];
  p.gaze = avg * (1.f / (float)p.gaze_history.size());
  p.has_gaze = true;

  gazeAngles(p.gaze, cfg.mirror, p.yaw, p.pitch);
  gazeToScreen(p.yaw, p.pitch, cfg.yaw_range, cfg.pitch_range, p.screen_x, p.screen_y);
  p.screen_trail.push_back(cv::Point2f((float)p.screen_x, (float)p.screen_y));
  while(p.screen_trail.size() > 16) p.screen_trail.pop_front();
}

void FaceTracker::update(const cv::Mat &gray, const TrackerConfig &cfg, bool calibrate, const std::vector<ExternalFace> *external) {
  this->frame++;
  std::vector<cv::Rect> det;
  if(external) {
    for(size_t i = 0; i < external->size() && (int)det.size() < cfg.max_people * 2; i++) det.push_back(cv::Rect((*external)[i].box));
  } else {
    if(this->face_cascade.empty()) return;
    this->detect(gray, cfg, det);
  }
  this->associate(det, cfg);

  for(size_t i = 0; i < this->people.size(); i++) {
    TrackedFace &p = this->people[i];
    const ExternalFace *ext = (external && p.det >= 0 && p.det < (int)external->size()) ? &(*external)[p.det] : nullptr;
    if(p.visible() && cfg.track_eyes)
      this->updateEyes(p, gray, cfg, calibrate, ext);
    else if(!p.visible())
      p.eyes = 0;  // hold last gaze while briefly lost

    // ease visibility: fade in when (re)found, fade out while missing
    float target = p.visible() ? 1.f : std::max(0.f, 1.f - (float)p.missed / (float)(cfg.max_missed + 1));
    if(!p.confirmed(cfg)) target = 0.f;
    p.visibility = lerp(p.visibility, target, 0.35f);
  }
}

// ======================================================================
// drawing
// ======================================================================

cv::Scalar idColor(int id) {
  // BGR, saturated but not neon; readable on video
  static const cv::Scalar palette[] = {
      cv::Scalar(246, 190, 40),   // azure
      cv::Scalar(90, 210, 120),   // green
      cv::Scalar(60, 170, 255),   // amber
      cv::Scalar(230, 120, 200),  // violet
      cv::Scalar(90, 110, 255),   // coral
      cv::Scalar(220, 220, 80),   // teal
      cv::Scalar(140, 200, 255),  // peach
      cv::Scalar(255, 150, 120),  // periwinkle
  };
  return palette[(id > 0 ? id - 1 : 0) % (sizeof(palette) / sizeof(palette[0]))];
}

// Markers are drawn into a color layer plus an alpha mask, then blended once,
// so they can be translucent and fade per person without per-shape blends.
class Painter {
 public:
  Painter(const cv::Mat &base) {
    layer = base.clone();
    mask = cv::Mat::zeros(base.size(), CV_8U);
  }
  float k = 1.f;  // scale relative to 720p
  float opacity = 1.f;

  cv::Scalar a(float alpha) const { return cv::Scalar(std::min(255.f, 255.f * alpha * opacity)); }

  void line(cv::Point2f p1, cv::Point2f p2, cv::Scalar c, float th, float alpha = 1.f) {
    int t = std::max(1, (int)std::lround(th * k));
    cv::line(layer, p1, p2, c, t, cv::LINE_AA);
    cv::line(mask, p1, p2, a(alpha), t, cv::LINE_AA);
  }
  void circle(cv::Point2f c0, float r, cv::Scalar c, float th, float alpha = 1.f) {
    int t = th < 0 ? cv::FILLED : std::max(1, (int)std::lround(th * k));
    cv::circle(layer, c0, std::max(1, (int)std::lround(r)), c, t, cv::LINE_AA);
    cv::circle(mask, c0, std::max(1, (int)std::lround(r)), a(alpha), t, cv::LINE_AA);
  }
  void arrow(cv::Point2f p1, cv::Point2f p2, cv::Scalar c, float th, float alpha = 1.f) {
    int t = std::max(1, (int)std::lround(th * k));
    cv::arrowedLine(layer, p1, p2, c, t, cv::LINE_AA, 0, 0.22);
    cv::arrowedLine(mask, p1, p2, a(alpha), t, cv::LINE_AA, 0, 0.22);
  }
  void roundRect(cv::Rect2f r, float rad, cv::Scalar c, float alpha) {
    rad = std::min(rad, std::min(r.width, r.height) / 2);
    cv::Rect inner((int)(r.x + rad), (int)r.y, (int)(r.width - 2 * rad), (int)r.height);
    cv::Rect inner2((int)r.x, (int)(r.y + rad), (int)r.width, (int)(r.height - 2 * rad));
    for(cv::Mat *m : {&layer, &mask}) {
      cv::Scalar col = (m == &layer) ? c : a(alpha);
      cv::rectangle(*m, inner, col, cv::FILLED);
      cv::rectangle(*m, inner2, col, cv::FILLED);
      cv::Point2f cs[4] = {{r.x + rad, r.y + rad},
                           {r.x + r.width - rad, r.y + rad},
                           {r.x + rad, r.y + r.height - rad},
                           {r.x + r.width - rad, r.y + r.height - rad}};
      for(int i = 0; i < 4; i++) cv::circle(*m, cs[i], (int)rad, col, cv::FILLED, cv::LINE_AA);
    }
  }
  // returns text size
  cv::Size text(const std::string &s, cv::Point2f org, float scale, cv::Scalar c, int weight = 1, float alpha = 1.f) {
    float sc = scale * k;
    int th = std::max(1, (int)std::lround(weight * k));
    cv::putText(layer, s, org, cv::FONT_HERSHEY_SIMPLEX, sc, c, th, cv::LINE_AA);
    cv::putText(mask, s, org, cv::FONT_HERSHEY_SIMPLEX, sc, a(alpha), th, cv::LINE_AA);
    int base = 0;
    return cv::getTextSize(s, cv::FONT_HERSHEY_SIMPLEX, sc, th, &base);
  }
  static cv::Size measure(const std::string &s, float sc, int th) {
    int base = 0;
    return cv::getTextSize(s, cv::FONT_HERSHEY_SIMPLEX, sc, th, &base);
  }
  void blendInto(cv::Mat &out) {
    cv::Mat w1, w2;
    mask.convertTo(w1, CV_32F, 1.0 / 255.0);
    w2 = 1.0 - w1;
    cv::blendLinear(layer, out, w1, w2, out);
  }

  cv::Mat layer, mask;
};

static cv::Scalar textOn(const cv::Scalar &bg) {
  double lum = 0.114 * bg[0] + 0.587 * bg[1] + 0.299 * bg[2];
  return lum > 150 ? cv::Scalar(30, 30, 30) : cv::Scalar(255, 255, 255);
}

static void drawPerson(Painter &pt, const TrackedFace &p, const TrackerConfig &cfg, const MarkerStyle &st) {
  cv::Scalar col = idColor(p.id);
  const cv::Rect2f &r = p.rect;
  float k = pt.k;

  if(st.face) {
    // soft fill + corner brackets
    pt.roundRect(r, 10 * k, col, 0.07f);
    float L = std::min(r.width, r.height) * 0.22f;
    cv::Point2f c[4] = {r.tl(), {r.x + r.width, r.y}, {r.x, r.y + r.height}, r.br()};
    float sx[4] = {1, -1, 1, -1}, sy[4] = {1, 1, -1, -1};
    for(int i = 0; i < 4; i++) {
      pt.line(c[i], c[i] + cv::Point2f(sx[i] * L, 0), col, 3.f);
      pt.line(c[i], c[i] + cv::Point2f(0, sy[i] * L), col, 3.f);
    }
  }

  bool gaze_ok = p.has_gaze;
  cv::Point2f eye_mid(r.x + r.width / 2, r.y + r.height * 0.36f);
  if(p.iris_valid[0] && p.iris_valid[1]) eye_mid = (p.iris[0] + p.iris[1]) * 0.5f;

  if(st.eyes) {
    for(int i = 0; i < 2; i++) {
      // eyelid outline from landmarks
      const std::vector<cv::Point2f> &ct = p.eye_contour[i];
      if(ct.size() >= 3) {
        for(size_t j = 0; j < ct.size(); j++) pt.line(ct[j], ct[(j + 1) % ct.size()], cv::Scalar(255, 255, 255), 1.f, 0.55f);
      }
      if(!p.iris_valid[i] || p.eye_closed[i]) continue;
      float ir = p.iris_radius[i] > 0 ? p.iris_radius[i] : std::max(3.f, r.width * 0.035f);
      if(p.locked[i]) pt.circle(p.sphere[i], (float)cfg.eye_radius * r.width, col, 1.f, 0.45f);
      pt.circle(p.iris[i], ir + 2 * k, cv::Scalar(20, 20, 20), 1.f, 0.5f);  // dark outline
      pt.circle(p.iris[i], ir, cv::Scalar(255, 255, 255), 2.f, 0.95f);
      pt.circle(p.iris[i], std::max(1.5f, ir * 0.3f), col, -1, 1.f);
    }
  }

  if(st.gaze && gaze_ok) {
    cv::Point2f ray(p.gaze.x / std::max(p.gaze.z, 0.25f), p.gaze.y / std::max(p.gaze.z, 0.25f));
    float len = r.width * 0.9f;
    cv::Point2f tip = eye_mid + ray * len;
    pt.line(eye_mid, tip, cv::Scalar(20, 20, 20), 6.f, 0.35f);  // shadow
    pt.arrow(eye_mid, tip, col, 3.f, 0.95f);
  }

  if(st.labels) {
    char buf[64];
    std::string s;
    if(st.show_ids) {
      snprintf(buf, sizeof(buf), "#%d", p.id);
      s = buf;
    }
    if(gaze_ok) {
      snprintf(buf, sizeof(buf), "%s%+.0f / %+.0f deg", s.empty() ? "" : "  ", p.yaw, p.pitch);
      s += buf;
    }
    if(p.locked[0] || p.locked[1] || p.calibrated) s += "  *";
    if(!s.empty()) {
      float sc = 0.55f;
      cv::Size ts = Painter::measure(s, sc * k, std::max(1, (int)std::lround(k)));
      float padx = 8 * k, pady = 6 * k;
      cv::Rect2f pill(r.x, r.y - ts.height - 2 * pady - 6 * k, ts.width + 2 * padx, ts.height + 2 * pady);
      if(pill.y < 2) pill.y = r.y + r.height + 6 * k;  // no room above: put it below
      pt.roundRect(pill, pill.height / 2, col, 0.9f);
      pt.text(s, cv::Point2f(pill.x + padx, pill.y + pady + ts.height), sc, textOn(col), 1);
    }
  }
}

static void drawHud(Painter &pt, const cv::Size &sz, const std::vector<const TrackedFace *> &shown, const TrackerConfig &cfg,
                    const MarkerStyle &st) {
  float k = pt.k;
  cv::Scalar panel(28, 28, 28);

  // status panel (top-left)
  char buf[96];
  std::string line2;
  if(shown.empty())
    line2 = "searching...";
  else if(shown.size() == 1 && !st.show_ids) {
    const TrackedFace *p = shown[0];
    if(p->has_gaze) {
      snprintf(buf, sizeof(buf), "yaw %+.1f  pitch %+.1f", p->yaw, p->pitch);
      line2 = buf;
    } else
      line2 = "face found";
    if(!(p->locked[0] || p->locked[1] || p->calibrated)) line2 += "  (not calibrated)";
  } else {
    snprintf(buf, sizeof(buf), "%d %s", (int)shown.size(), shown.size() == 1 ? "person" : "people");
    line2 = buf;
  }
  std::string title = st.title.empty() ? "Tracker" : st.title;
  cv::Size t1 = Painter::measure(title, 0.5f * k, std::max(1, (int)std::lround(k)));
  cv::Size t2 = Painter::measure(line2, 0.6f * k, std::max(1, (int)std::lround(k)));
  float pad = 10 * k;
  cv::Rect2f box(12 * k, 12 * k, std::max(t1.width, t2.width) + 2 * pad, t1.height + t2.height + 3 * pad);
  pt.roundRect(box, 8 * k, panel, 0.6f);
  pt.text(title, cv::Point2f(box.x + pad, box.y + pad + t1.height), 0.5f, cv::Scalar(170, 170, 170), 1);
  pt.text(line2, cv::Point2f(box.x + pad, box.y + 2 * pad + t1.height + t2.height), 0.6f, cv::Scalar(255, 255, 255), 1);

  // mini screen with each person's gaze point + short trail (bottom-right)
  bool any_gaze = false;
  for(size_t i = 0; i < shown.size(); i++) any_gaze = any_gaze || shown[i]->has_gaze;
  if(!any_gaze) return;
  float mw = std::max(120.f, sz.width * 0.2f), mh = mw * 9 / 16;
  cv::Rect2f scr(sz.width - mw - 14 * k, sz.height - mh - 14 * k, mw, mh);
  pt.roundRect(scr, 8 * k, panel, 0.55f);
  cv::Point2f cc(scr.x + mw / 2, scr.y + mh / 2);
  pt.line(cc - cv::Point2f(6 * k, 0), cc + cv::Point2f(6 * k, 0), cv::Scalar(200, 200, 200), 1.f, 0.4f);
  pt.line(cc - cv::Point2f(0, 6 * k), cc + cv::Point2f(0, 6 * k), cv::Scalar(200, 200, 200), 1.f, 0.4f);
  for(size_t i = 0; i < shown.size(); i++) {
    const TrackedFace *p = shown[i];
    if(!p->has_gaze) continue;
    cv::Scalar col = idColor(p->id);
    float opacity = pt.opacity;
    pt.opacity = opacity * p->visibility;
    cv::Point2f prev;
    for(size_t j = 0; j < p->screen_trail.size(); j++) {
      cv::Point2f q(scr.x + p->screen_trail[j].x * mw, scr.y + p->screen_trail[j].y * mh);
      if(j > 0) {
        float t = (float)j / p->screen_trail.size();
        pt.line(prev, q, col, 1.f + 2.f * t, 0.15f + 0.6f * t);
      }
      prev = q;
    }
    cv::Point2f dot(scr.x + (float)p->screen_x * mw, scr.y + (float)p->screen_y * mh);
    pt.circle(dot, 7 * k, cv::Scalar(255, 255, 255), -1, 0.9f);
    pt.circle(dot, 5 * k, col, -1, 1.f);
    pt.opacity = opacity;
  }
}

void drawMarkers(cv::Mat &out, const std::vector<TrackedFace> &people, const TrackerConfig &cfg, const MarkerStyle &style) {
  Painter pt(out);
  pt.k = std::min(2.f, std::max(0.5f, out.rows / 720.f));

  std::vector<const TrackedFace *> shown;
  for(size_t i = 0; i < people.size(); i++) {
    const TrackedFace &p = people[i];
    if(!p.confirmed(cfg) || p.visibility < 0.02f) continue;
    shown.push_back(&p);
    pt.opacity = p.visibility;
    drawPerson(pt, p, cfg, style);
  }
  pt.opacity = 1.f;
  if(style.hud) drawHud(pt, out.size(), shown, cfg, style);
  pt.blendInto(out);
}

}  // namespace Face

cv::Mat gray256(const cv::Mat &bgr) {
  cv::Mat g, s;
  cv::cvtColor(bgr, g, cv::COLOR_BGR2GRAY);
  cv::resize(g, s, cv::Size(256, 256), 0, 0, cv::INTER_AREA);
  return s;
}

// the image with its pixels moved by the flow (offsets in pixels of a 512 px face)
cv::Mat moved(const cv::Mat &crop, const cv::Mat &flow, double amount) {
  cv::Mat map, out;
  cv::resize(flow, map, crop.size(), 0, 0, cv::INTER_LINEAR);
  amount *= crop.cols / 512.0;
  for(int y = 0; y < map.rows; y++) {
    cv::Vec2f *m = map.ptr<cv::Vec2f>(y);
    for(int x = 0; x < map.cols; x++) m[x] = cv::Vec2f(x + m[x][0] * (float)amount, y + m[x][1] * (float)amount);
  }
  cv::remap(crop, out, map, cv::noArray(), cv::INTER_LINEAR, cv::BORDER_REPLICATE);
  return out;
}

// where each pixel of a is in b
cv::Mat flowBetween(const cv::Mat &a, const cv::Mat &b, int preset, double smooth) {
  cv::Mat flow;
  cv::DISOpticalFlow::create(preset)->calc(a, b, flow);
  flow *= 512.0 / a.cols;
  cv::GaussianBlur(flow, flow, cv::Size(), smooth);
  return flow;
}

}  // namespace mantle

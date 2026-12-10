#include <algorithm>
#include <cmath>
#include "Projection.h"

namespace mantle {
namespace vr {

static const double kDeg = M_PI / 180.0;

Proj projFromString(const std::string &s) {
  if(s == "fisheye") return PROJ_FISHEYE;
  if(s == "equisolid" || s == "fisheye_equisolid") return PROJ_EQUISOLID;
  if(s == "flat") return PROJ_FLAT;
  return PROJ_EQUIRECT;
}

Layout layoutFromString(const std::string &s) {
  if(s == "sbs") return LAYOUT_SBS;
  if(s == "sbs_rl") return LAYOUT_SBS_RL;
  if(s == "tb") return LAYOUT_TB;
  return LAYOUT_MONO;
}

static double flatTanY(const Lens &l, double w, double h) {
  return l.vfov > 0 ? std::tan(l.vfov * kDeg / 2) : std::tan(l.hfov * kDeg / 2) * h / w;
}

// vertical radius of the image circle in pixels
static double radiusY(const Lens &l, double w, double h) { return l.ry > 0 ? l.ry * h : l.rx * w; }

bool toRay(const Lens &l, double w, double h, double px, double py, cv::Vec3d &ray) {
  double x = 2 * px / w - 1, y = 2 * py / h - 1;
  if(l.proj == PROJ_EQUIRECT) {
    double phi = x * l.hfov * kDeg / 2, lam = y * l.vfov * kDeg / 2;
    ray = cv::Vec3d(std::cos(lam) * std::sin(phi), std::sin(lam), std::cos(lam) * std::cos(phi));
    return std::fabs(x) <= 1 && std::fabs(y) <= 1;
  }
  if(l.proj == PROJ_FLAT) {
    ray = cv::normalize(cv::Vec3d(x * std::tan(l.hfov * kDeg / 2), y * flatTanY(l, w, h), 1));
    return std::fabs(x) <= 1 && std::fabs(y) <= 1;
  }
  double u = (px - l.cx * w) / (l.rx * w), v = (py - l.cy * h) / radiusY(l, w, h);
  double rho = std::hypot(u, v);
  double half = l.hfov * kDeg / 2;
  double th = l.proj == PROJ_FISHEYE ? rho * half : 2 * std::asin(std::min(1.0, rho * std::sin(half / 2)));
  double dx = rho > 1e-12 ? u / rho : 0, dy = rho > 1e-12 ? v / rho : 0;
  ray = cv::Vec3d(std::sin(th) * dx, std::sin(th) * dy, std::cos(th));
  return rho <= 1;
}

bool fromRay(const Lens &l, double w, double h, const cv::Vec3d &r0, double &px, double &py) {
  cv::Vec3d r = cv::normalize(r0);
  if(l.proj == PROJ_EQUIRECT) {
    double phi = std::atan2(r[0], r[2]), lam = std::asin(std::max(-1.0, std::min(1.0, r[1])));
    double x = phi / (l.hfov * kDeg / 2), y = lam / (l.vfov * kDeg / 2);
    px = (x + 1) / 2 * w, py = (y + 1) / 2 * h;
    return std::fabs(x) <= 1 && std::fabs(y) <= 1;
  }
  if(l.proj == PROJ_FLAT) {
    if(r[2] <= 1e-9) return false;
    double x = r[0] / r[2] / std::tan(l.hfov * kDeg / 2), y = r[1] / r[2] / flatTanY(l, w, h);
    px = (x + 1) / 2 * w, py = (y + 1) / 2 * h;
    return std::fabs(x) <= 1 && std::fabs(y) <= 1;
  }
  double half = l.hfov * kDeg / 2;
  double th = std::acos(std::max(-1.0, std::min(1.0, r[2])));
  if(th > half + 1e-9) return false;
  double rho = l.proj == PROJ_FISHEYE ? th / half : std::sin(th / 2) / std::sin(half / 2);
  double n = std::hypot(r[0], r[1]);
  double dx = n > 1e-12 ? r[0] / n : 0, dy = n > 1e-12 ? r[1] / n : 0;
  px = l.cx * w + rho * dx * l.rx * w;
  py = l.cy * h + rho * dy * radiusY(l, w, h);
  return rho <= 1;
}

double pixelsPerRadian(const Lens &l, double w, double h, double px, double py) {
  cv::Vec3d a, b, c;
  if(!toRay(l, w, h, px, py, a)) return 0;
  toRay(l, w, h, px + 1, py, b);
  toRay(l, w, h, px, py + 1, c);
  double ang = std::max(std::acos(std::min(1.0, a.dot(b))), std::acos(std::min(1.0, a.dot(c))));
  return ang > 1e-12 ? 1.0 / ang : 0;
}

int eyeRects(Layout layout, const Lens &lens, int W, int H, Eye eyes[2]) {
  for(int i = 0; i < 2; i++) eyes[i].lens = lens;
  if(layout == LAYOUT_SBS || layout == LAYOUT_SBS_RL) {
    double hw = W / 2.0;
    int left = layout == LAYOUT_SBS ? 0 : 1;  // sbs_rl: the left eye is on the right half
    eyes[0].x = left * hw, eyes[1].x = (1 - left) * hw;
    for(int i = 0; i < 2; i++) eyes[i].y = 0, eyes[i].w = hw, eyes[i].h = H;
    return 2;
  }
  if(layout == LAYOUT_TB) {
    double hh = H / 2.0;
    for(int i = 0; i < 2; i++) eyes[i].x = 0, eyes[i].y = i * hh, eyes[i].w = W, eyes[i].h = hh;
    return 2;
  }
  eyes[0].x = eyes[0].y = 0, eyes[0].w = W, eyes[0].h = H;
  return 1;
}

int eyeAt(const Eye *eyes, int count, double fx, double fy) {
  for(int i = 0; i < count; i++)
    if(fx >= eyes[i].x && fx < eyes[i].x + eyes[i].w && fy >= eyes[i].y && fy < eyes[i].y + eyes[i].h) return i;
  return -1;
}

cv::Vec3d cellToRay(const Crop &c, double x, double y) {
  double u = 2 * x / c.cell - 1, v = 2 * y / c.cell - 1;
  return cv::normalize(c.R * cv::Vec3d(u * c.tan_half, v * c.tan_half, 1));
}

bool rayToCell(const Crop &c, const cv::Vec3d &ray, double &x, double &y) {
  cv::Vec3d cam = c.R.t() * ray;
  if(cam[2] <= 1e-9) return false;
  double u = cam[0] / cam[2] / c.tan_half, v = cam[1] / cam[2] / c.tan_half;
  x = (u + 1) / 2 * c.cell, y = (v + 1) / 2 * c.cell;
  return std::fabs(u) <= 1 && std::fabs(v) <= 1;
}

bool frameToCell(const CropSet &s, const Crop &c, double fx, double fy, double &x, double &y) {
  const Eye &e = s.eyes[c.eye];
  cv::Vec3d ray;
  toRay(e.lens, e.w, e.h, fx - e.x, fy - e.y, ray);  // landmarks slightly outside the lens image still map
  rayToCell(c, ray, x, y);
  cv::Vec3d cam = c.R.t() * ray;
  return cam[2] > 1e-9;
}

bool cellToFrame(const CropSet &s, const Crop &c, double x, double y, double &fx, double &fy) {
  const Eye &e = s.eyes[c.eye];
  double px, py;
  if(!fromRay(e.lens, e.w, e.h, cellToRay(c, x, y), px, py)) return false;
  fx = px + e.x, fy = py + e.y;
  return true;
}

cv::Rect cellBounds(const CropSet &s, const Crop &c) {
  const Eye &e = s.eyes[c.eye];
  double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30;
  const int n = 24;
  for(int side = 0; side < 4; side++)
    for(int i = 0; i <= n; i++) {
      double t = (double)i / n * c.cell, x, y;
      if(side == 0) x = t, y = 0;
      if(side == 1) x = t, y = c.cell;
      if(side == 2) x = 0, y = t;
      if(side == 3) x = c.cell, y = t;
      double fx, fy;
      if(!cellToFrame(s, c, x, y, fx, fy)) continue;
      x0 = std::min(x0, fx), y0 = std::min(y0, fy), x1 = std::max(x1, fx), y1 = std::max(y1, fy);
    }
  if(x1 < x0) return cv::Rect();
  cv::Rect r((int)std::floor(x0) - 1, (int)std::floor(y0) - 1, (int)std::ceil(x1 - x0) + 3, (int)std::ceil(y1 - y0) + 3);
  return r & cv::Rect((int)e.x, (int)e.y, (int)std::lround(e.w), (int)std::lround(e.h));
}

cv::Matx33d lookAt(const cv::Vec3d &forward, const cv::Vec3d &right) {
  cv::Vec3d z = cv::normalize(forward);
  cv::Vec3d x = right - z * right.dot(z);
  if(cv::norm(x) < 1e-9) x = cv::Vec3d(0, 1, 0).cross(z);  // right parallel to forward: level horizon
  x = cv::normalize(x);
  cv::Vec3d y = z.cross(x);  // y down
  return cv::Matx33d(x[0], y[0], z[0], x[1], y[1], z[1], x[2], y[2], z[2]);
}

}  // namespace vr
}  // namespace mantle

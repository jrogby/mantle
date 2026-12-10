#include <algorithm>
#include <cmath>
#include <cstdio>
#include <opencv2/features.hpp>
#include "Probe.h"

namespace mantle {
namespace vr {

std::string layoutName(Layout l) {
  switch(l) {
    case LAYOUT_SBS:
      return "sbs";
    case LAYOUT_SBS_RL:
      return "sbs_rl";
    case LAYOUT_TB:
      return "tb";
    default:
      return "mono";
  }
}

std::string projName(Proj p) {
  switch(p) {
    case PROJ_FISHEYE:
      return "fisheye";
    case PROJ_EQUISOLID:
      return "equisolid";
    case PROJ_FLAT:
      return "flat";
    default:
      return "equirect";
  }
}

namespace {

double ncc(const cv::Mat &a, const cv::Mat &b) {
  cv::Mat fa, fb;
  a.convertTo(fa, CV_32F);
  b.convertTo(fb, CV_32F);
  fa -= cv::mean(fa)[0];
  fb -= cv::mean(fb)[0];
  double den = std::sqrt(fa.dot(fa) * fb.dot(fb));
  return den > 0 ? fa.dot(fb) / den : 0;
}

double median(std::vector<double> v) {
  if(v.empty()) return 0;
  std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
  return v[v.size() / 2];
}

// epipolar error of matched rays for the baseline along x: (rl x R rr) . x
double epipolarError(const std::vector<cv::Vec3d> &rl, const std::vector<cv::Vec3d> &rr) {
  cv::Matx33d R = cv::Matx33d::eye();
  std::vector<double> err(rl.size());
  double cut = 1e30;
  for(int it = 0; it < 4; it++) {
    cv::Matx33d A = cv::Matx33d::zeros();
    cv::Vec3d b(0, 0, 0);
    for(size_t i = 0; i < rl.size(); i++) {
      cv::Vec3d r = R * rr[i];
      double e = rl[i][1] * r[2] - rl[i][2] * r[1];
      err[i] = std::fabs(e);
      if(err[i] > cut) continue;  // outlier (wrong match, or a near point)
      cv::Vec3d J;
      for(int k = 0; k < 3; k++) {
        cv::Vec3d ek(0, 0, 0);
        ek[k] = 1;
        cv::Vec3d d = ek.cross(r);  // d(R r) for a small rotation about axis k
        J[k] = rl[i][1] * d[2] - rl[i][2] * d[1];
      }
      A += J * J.t();
      b += J * e;
    }
    cut = 3 * median(err) + 1e-9;
    cv::Vec3d w;
    if(!cv::solve(A, -b, w, cv::DECOMP_CHOLESKY)) break;
    cv::Matx33d dR;
    cv::Rodrigues(w, dR);
    R = dR * R;
  }
  for(size_t i = 0; i < rl.size(); i++) {
    cv::Vec3d r = R * rr[i];
    err[i] = std::fabs(rl[i][1] * r[2] - rl[i][2] * r[1]);
  }
  return median(err);
}

double stereoError(const Lens &l, double w, double h, const std::vector<cv::Point2f> &pl, const std::vector<cv::Point2f> &pr) {
  std::vector<cv::Vec3d> rl, rr;
  for(size_t i = 0; i < pl.size(); i++) {
    cv::Vec3d a, b;
    if(!toRay(l, w, h, pl[i].x, pl[i].y, a) || !toRay(l, w, h, pr[i].x, pr[i].y, b)) continue;
    rl.push_back(a), rr.push_back(b);
  }
  if(rl.size() < 30) return 1e30;
  return epipolarError(rl, rr);
}

}  // namespace

ProbeResult probe(const std::vector<cv::Mat> &frames_in) {
  ProbeResult res;
  std::vector<cv::Mat> gray;
  for(const cv::Mat &f : frames_in) {
    if(f.empty()) continue;
    double k = std::min(1.0, 1440.0 / f.cols);
    cv::Mat g, s;
    cv::cvtColor(f, g, f.channels() == 4 ? cv::COLOR_BGRA2GRAY : cv::COLOR_BGR2GRAY);
    cv::resize(g, s, cv::Size(), k, k, cv::INTER_AREA);
    gray.push_back(s);
  }
  if(gray.empty()) return res;
  int W = gray[0].cols, H = gray[0].rows;

  // layout: the two views of a stereo frame are nearly the same picture
  double sbs = 0, tb = 0;
  for(const cv::Mat &g : gray) {
    cv::Mat a, b;
    cv::resize(g(cv::Rect(0, 0, W / 2, H)), a, cv::Size(180, 180), 0, 0, cv::INTER_AREA);
    cv::resize(g(cv::Rect(W / 2, 0, W / 2, H)), b, cv::Size(180, 180), 0, 0, cv::INTER_AREA);
    sbs += ncc(a, b);
    cv::resize(g(cv::Rect(0, 0, W, H / 2)), a, cv::Size(180, 90), 0, 0, cv::INTER_AREA);
    cv::resize(g(cv::Rect(0, H / 2, W, H / 2)), b, cv::Size(180, 90), 0, 0, cv::INTER_AREA);
    tb += ncc(a, b);
  }
  sbs /= gray.size(), tb /= gray.size();
  res.layout = LAYOUT_MONO;
  if(sbs >= 0.5 && sbs > tb + 0.1)
    res.layout = LAYOUT_SBS;
  else if(tb >= 0.5 && tb > sbs + 0.1)
    res.layout = LAYOUT_TB;

  Eye eyes[2];
  int ne = eyeRects(res.layout, Lens(), W, H, eyes);
  cv::Rect er((int)eyes[0].x, (int)eyes[0].y, (int)eyes[0].w, (int)eyes[0].h);
  double ew = er.width, eh = er.height;

  // lens: black outside the picture (over all frames) = fisheye image circle
  cv::Mat mx = gray[0](er).clone();
  for(size_t i = 1; i < gray.size(); i++) cv::max(mx, gray[i](er), mx);
  cv::Mat valid = mx > 18;
  double frac = cv::countNonZero(valid) / (double)valid.total();
  Lens &l = res.lens;
  std::string circle;
  if(frac < 0.97) {
    std::vector<std::vector<cv::Point> > cnts;
    cv::findContours(valid, cnts, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_NONE);
    size_t best = 0;
    for(size_t i = 1; i < cnts.size(); i++)
      if(cv::contourArea(cnts[i]) > cv::contourArea(cnts[best])) best = i;
    std::vector<cv::Point2f> pts;
    if(!cnts.empty())
      for(const cv::Point &p : cnts[best])
        if(p.x > 2 && p.y > 2 && p.x < ew - 3 && p.y < eh - 3) pts.push_back(cv::Point2f((float)p.x, (float)p.y));
    if(pts.size() >= 20) {
      cv::RotatedRect el = cv::fitEllipse(pts);
      double ang = std::fmod(std::fabs(el.angle), 180.0);
      double ax = el.size.width, ay = el.size.height;
      if(std::fabs(ang - 90) < 10)
        std::swap(ax, ay);
      else if(ang > 10 && ang < 170)
        ax = ay = (ax + ay) / 2;  // tilted: treat as round
      l.proj = PROJ_FISHEYE;
      l.cx = el.center.x / ew, l.cy = el.center.y / eh;
      l.rx = ax / 2 / ew, l.ry = ay / 2 / eh;
      l.hfov = l.vfov = 180;
      res.vr = true;
      char b[96];
      snprintf(b, sizeof(b), "circle %.2fx%.2f at (%.2f, %.2f)", 2 * l.rx, 2 * l.ry * eh / ew, l.cx, l.cy);
      circle = b;
    }
  }
  if(l.proj != PROJ_FISHEYE) {
    double aspect = ew / eh;
    if(ne == 2 || std::fabs(aspect - 2) < 0.05) {
      l.proj = PROJ_EQUIRECT;
      res.vr = true;
      if(std::fabs(aspect - 2) < 0.1)
        l.hfov = 360, l.vfov = 180;
      else
        l.hfov = 180, l.vfov = std::min(180.0, 180.0 / aspect);
    } else {
      l.proj = PROJ_FLAT;
      l.hfov = 60, l.vfov = 0;
    }
  }

  // stereo: eye order and (fisheye) FOV from matched points
  if(ne == 2) {
    cv::Ptr<cv::SIFT> sift = cv::SIFT::create(2500);
    std::vector<cv::Point2f> pl, pr;
    cv::BFMatcher bf(cv::NORM_L2);
    cv::Rect rr((int)eyes[1].x, (int)eyes[1].y, er.width, er.height);
    for(size_t f = 0; f < gray.size() && f < 3; f++) {
      std::vector<cv::KeyPoint> ka, kb;
      cv::Mat da, db;
      sift->detectAndCompute(gray[f](er), valid, ka, da);
      sift->detectAndCompute(gray[f](rr), cv::noArray(), kb, db);
      if(da.empty() || db.empty()) continue;
      std::vector<std::vector<cv::DMatch> > m;
      bf.knnMatch(da, db, m, 2);
      for(auto &mm : m) {
        if(mm.size() < 2 || mm[0].distance > 0.7 * mm[1].distance) continue;
        cv::Point2f a = ka[mm[0].queryIdx].pt, b = kb[mm[0].trainIdx].pt;
        if(std::fabs(a.y - b.y) < 0.05 * eh) pl.push_back(a), pr.push_back(b);
      }
    }
    res.matches = (int)pl.size();
    if(pl.size() >= 50) {
      std::vector<double> dx;
      for(size_t i = 0; i < pl.size(); i++) dx.push_back(pl[i].x - pr[i].x);
      if(res.layout == LAYOUT_SBS && median(dx) < -0.004 * ew) {
        res.layout = LAYOUT_SBS_RL;  // near things sit further right in the left eye
        std::swap(pl, pr);
      }
      if(pl.size() > 4000) {
        std::vector<cv::Point2f> a, b;
        for(size_t i = 0; i < pl.size(); i += pl.size() / 4000 + 1) a.push_back(pl[i]), b.push_back(pr[i]);
        pl.swap(a), pr.swap(b);
      }
      auto err = [&](double fov) {
        Lens t = l;
        if(t.proj == PROJ_EQUIRECT) {
          t.vfov = t.vfov * fov / t.hfov;
          t.hfov = fov;
        } else
          t.hfov = t.vfov = fov;
        return stereoError(t, ew, eh, pl, pr);
      };
      if(l.proj == PROJ_FISHEYE) {
        double best = 180, be = 1e30;
        for(double f = 120; f <= 260; f += 5) {
          double e = err(f);
          if(e < be) be = e, best = f;
        }
        for(double f = best - 4; f <= best + 4; f += 1) {
          double e = err(f);
          if(e < be) be = e, best = f;
        }
        l.hfov = l.vfov = best;
        double around = (err(best - 20) + err(best + 20)) / 2;
        res.fov_conf = std::max(0.0, std::min(1.0, 2 * (1 - be / around)));
      } else if(l.proj == PROJ_EQUIRECT) {
        // the size gives the FOV; stereo only confirms it
        double e0 = err(l.hfov), around = (err(l.hfov - 20) + err(l.hfov + 20)) / 2;
        res.fov_conf = std::max(0.0, std::min(1.0, 2 * (1 - e0 / around)));
      }
    }
  }

  char b[256];
  std::string conf = res.fov_conf >= 0.6 ? "high" : res.fov_conf >= 0.3 ? "medium" : "low";
  if(!res.vr)
    snprintf(b, sizeof(b), "2D video (flat, fov unknown)");
  else if(l.proj == PROJ_FISHEYE)
    snprintf(b, sizeof(b), "%s · fisheye · %s · fov ≈ %.0f° (%s confidence, %d matches)", layoutName(res.layout).c_str(), circle.c_str(),
             l.hfov, conf.c_str(), res.matches);
  else
    snprintf(b, sizeof(b), "%s · equirect %.0f°x%.0f°%s", layoutName(res.layout).c_str(), l.hfov, l.vfov,
             ne == 2 ? (res.fov_conf >= 0.3 ? " · stereo check ok" : " · stereo check unsure") : "");
  res.summary = b;
  res.ok = true;
  return res;
}

}  // namespace vr
}  // namespace mantle

#pragma once

#include <map>
#include <vector>
#include "OpenCVCompat.h"

namespace mantle {

/*
 * Steadies the landmarks of each face (One-Euro filter): strong while the face
 * is still, light while it moves, so there is no visible lag.
 * P: cv::Point2f or cv::Point3f, in pixels.
 */
template <class P>
class PointSmoother {
 public:
  // amount 0 (raw) .. 1; width: the face's width in pixels, dt: seconds since the last frame
  void apply(int id, std::vector<P> &pts, float width, double amount, double dt, long frame) {
    if(id < 0 || amount <= 0) return;
    Track &t = this->tracks[id];
    width = std::max(8.f, width);
    if(t.pts.size() != pts.size() || frame - t.last > 2) {
      t.pts = pts;
      t.speed = 0;
    } else {
      auto alpha = [dt](double cutoff) { return 1.0 / (1.0 + 1.0 / (2 * CV_PI * cutoff * dt)); };
      double move = 0;
      for(size_t k = 0; k < pts.size(); k++) move += cv::norm(pts[k] - t.pts[k]);
      double speed = move / pts.size() / width / dt;  // face widths per second
      t.speed += alpha(1.0) * (speed - t.speed);
      float a = (float)alpha(4.0 * (1 - amount) + 0.15 * amount + 25.0 * t.speed);
      for(size_t k = 0; k < pts.size(); k++) t.pts[k] += (pts[k] - t.pts[k]) * a;
    }
    t.last = frame;
    pts = t.pts;
  }
  // drop faces not seen for a while
  void forget(long frame) {
    for(auto it = this->tracks.begin(); it != this->tracks.end();)
      it = frame - it->second.last > 60 ? this->tracks.erase(it) : std::next(it);
  }
  void clear() { this->tracks.clear(); }

 private:
  struct Track {
    std::vector<P> pts;
    double speed = 0;
    long last = 0;
  };
  std::map<int, Track> tracks;
};

}  // namespace mantle

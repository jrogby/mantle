#pragma once

#include "FaceFxBase.h"

namespace mantle {

/* Fun: paint neon light trails with your gaze. See NeonGazeModule.cpp. */
class NeonGazeModule : public FaceFxBase {
 public:
  NeonGazeModule();
  virtual ~NeonGazeModule();
  virtual void stop();

 protected:
  struct Brush {
    bool has = false;
    bool closed = false;
    cv::Point2f pos, prev;
    float hue = 0;
    bool has_base = false;
    cv::Point2f base;  // auto_center: running average gaze point
  };
  struct Wave {
    cv::Point2f p;
    float age;
    cv::Vec3f color;
  };
  virtual void render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t);
  std::map<int, Brush> brushes;
  std::vector<Wave> waves;
  cv::Mat canvas;  // CV_32FC3 persistent painting

  MODULE_INTERNALS();
};

}  // namespace mantle

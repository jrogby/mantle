#pragma once

#include "FaceFxBase.h"

namespace mantle {

/* Fun: laser beams from the eyes, aimed by the gaze. See LaserEyesModule.cpp. */
class LaserEyesModule : public FaceFxBase {
 public:
  LaserEyesModule();
  virtual ~LaserEyesModule();
  virtual void stop();

 protected:
  struct Beam {
    bool has = false;
    cv::Point2f dir;
    float charge = 0;
    float flash = 0;
    bool has_base = false;
    double base_yaw = 0, base_pitch = 0;  // auto_center: running 'straight ahead'
  };
  virtual void render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t);
  std::map<int, Beam> state;

  MODULE_INTERNALS();
};

}  // namespace mantle

#pragma once

#include "FaceFxBase.h"

namespace mantle {

/* Fun: liquify warps attached to the face. See FunhouseMirrorModule.cpp. */
class FunhouseMirrorModule : public FaceFxBase {
 public:
  FunhouseMirrorModule();
  virtual ~FunhouseMirrorModule();
  virtual void stop();

 protected:
  struct Lens {
    enum Type { BULGE, SWIRL, SQUEEZE, RIPPLE, SHIFT } type = BULGE;
    cv::Point2f c;
    float r = 1, a = 1, phase = 0, wave = 1;
    cv::Point2f shift;
  };
  struct Smooth {
    bool has = false, closed = false, wob_init = false;
    cv::Point2f center, eye[2], mouth, vel, wob, wob_v;
    float unit = 10;
  };
  virtual void render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t);
  std::map<int, Smooth> smooth;
  int mode_index;

  MODULE_INTERNALS();
};

}  // namespace mantle

#pragma once

#include <vector>
#include "FaceFxBase.h"

namespace mantle {

// Bends the face along its mesh: big eyes, slim jaw, long chin, smile, swirl.
// See FaceWarpModule.cpp.
class FaceWarpModule : public FaceFxBase {
 public:
  FaceWarpModule();
  virtual ~FaceWarpModule();
  virtual std::string statusText();
  void applyPreset();    // preset -> sliders
  void sliderChanged();  // sliders edited by hand -> preset "custom"

 protected:
  virtual void render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t);

 private:
  bool applying = false;
  int shown = 0, no_mesh = 0;

  MODULE_INTERNALS();
};

}  // namespace mantle

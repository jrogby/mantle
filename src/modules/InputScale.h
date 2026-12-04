#pragma once

/*
 * Shared "scale" property for source modules (Camera, Video, Image):
 * downscale frames at the source so the whole pipeline processes fewer pixels.
 */

#include <string>
#include "OpenCVCompat.h"
#include "../Property.h"

namespace mantle {

#define MANTLE_INPUT_SCALE_CHOICES "100%;50%;25%"

static inline Property *inputScaleProperty() {
  Property *p = new Property("100%", "Downscale frames at the source for faster processing (100%, 50% or 25%)");
  p->setChoices(MANTLE_INPUT_SCALE_CHOICES);
  return p;
}

static inline double inputScaleFactor(const std::string &v) {
  if(v.compare(0, 2, "50") == 0 || v == "0.5") return 0.5;
  if(v.compare(0, 2, "25") == 0 || v == "0.25") return 0.25;
  return 1.0;
}

// dst = src scaled (shares src's data when the factor is 1)
static inline void inputScale(const cv::Mat &src, cv::Mat &dst, double f) {
  if(f >= 1.0 || src.empty()) {
    dst = src;
    return;
  }
  cv::resize(src, dst, cv::Size(), f, f, cv::INTER_AREA);
}

}  // namespace mantle

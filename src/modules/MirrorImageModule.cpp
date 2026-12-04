
#include "MirrorImageModule.h"
#include "../Log.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers

namespace mantle {

MODULE_DECLARE(
    MirrorImage, "native",
    "Flips the image around the x axis, the y axis or both. Works on any image; useful when the camera sees the surface from behind.");

MirrorImageModule::MirrorImageModule() : ImageFilterModule() {
  MODULE_INIT();

  this->properties["mirrorAxis"] = new Property("x", "Flip axis: x, y or both");
}

MirrorImageModule::~MirrorImageModule() {}

int MirrorImageModule::toCvType(const std::string &axis) {
  if(axis == "x") return 0;
  if(axis == "y") return 1;
  if(axis == "both") return -1;

  LOGM(MANTLE_ERROR, "unsupported axis: " << axis);
  this->setError("Unsuported mirror axis");
  return 0;
}

void MirrorImageModule::applyFilter(cv::Mat &image) {
  cv::flip(image, *this->output_buffer, this->toCvType(this->property("mirrorAxis").asString()));
}

}  // namespace mantle

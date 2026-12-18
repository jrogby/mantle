#include "TransformModule.h"
#include "../Log.h"
#include "../Property.h"

#include <algorithm>

namespace mantle {

MODULE_DECLARE(
    Transform, "native",
    "Crops an image to a rectangle and flips it. Use it to ignore borders outside the tracking area, or when the camera sees the "
    "surface from behind. For GPU frames use GpuTransform.");
MODULE_CLASSIFY(Transform, "filter", "gpu", "filter");

TransformModule::TransformModule() {
  MODULE_INIT();
  this->properties["left"] = new Property(0, "Left edge of the region (px)");
  this->properties["top"] = new Property(0, "Top edge of the region (px)");
  this->properties["width"] = new Property(0, "Width of the region (px, 0 = up to the right edge)");
  this->properties["height"] = new Property(0, "Height of the region (px, 0 = down to the bottom edge)");
  this->properties["mirrorAxis"] = new Property("none", "Flip around this axis: x = upside down, y = left to right");
  this->properties["mirrorAxis"]->setChoices("none;x;y;both");
  for(const char *name : {"left", "top", "width", "height"}) {
    this->properties[name]->setMin(0);
    this->addFilterParameter(name);
  }
  this->addFilterParameter("mirrorAxis");
}

void TransformModule::applyFilter(cv::Mat &image) {
  // always at least one pixel
  int left = std::min(std::max(0, this->property("left").asInteger()), image.cols - 1);
  int top = std::min(std::max(0, this->property("top").asInteger()), image.rows - 1);
  int width = this->property("width").asInteger(), height = this->property("height").asInteger();
  if(width <= 0 || width > image.cols - left) width = image.cols - left;
  if(height <= 0 || height > image.rows - top) height = image.rows - top;
  cv::Mat region = image(cv::Rect(left, top, width, height));

  std::string axis = this->property("mirrorAxis").asString();
  if(axis == "x" || axis == "y" || axis == "both")
    cv::flip(region, *this->output_buffer, axis == "x" ? 0 : axis == "y" ? 1 : -1);
  else
    region.copyTo(*this->output_buffer);
}

}  // namespace mantle

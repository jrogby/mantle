
#include <map>
#include <utility>
#include <assert.h>
#include "DistanceTransformModule.h"
#include "../Log.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers

namespace mantle {

MODULE_DECLARE(
    DistanceTransform, "native",
    "Replaces each non-zero pixel with its distance to the nearest zero (black) pixel, scaled to 8-bit. Expects a binary image (color "
    "input is converted to grayscale) and outputs a 1-channel image; useful to find centers of thick regions such as a palm.");
MODULE_CLASSIFY(DistanceTransform, "filter", "cpu", "filter");

DistanceTransformModule::DistanceTransformModule() : ImageFilterModule() {
  MODULE_INIT();

  // The factor by which the resulting image is scaled (for visibility)
  this->properties["scale"] = new Property(5, "Multiplier from distance (px) to output brightness");
  this->properties["scale"]->setMin(1);
  this->properties["scale"]->setMax(255);
  this->properties["mask_size"] = new Property("5", "Distance mask size: 3, 5 or Precise");
  this->properties["mask_size"]->setChoices("3;5;Precise");
  this->properties["metric"] = new Property("L2", "Distance metric used for the transform");
  this->properties["metric"]->setChoices("L2;L1;L12;Fair;Welsch");
}

DistanceTransformModule::~DistanceTransformModule() {}

void DistanceTransformModule::allocateBuffers() {
  cv::Mat *src = static_cast<cv::Mat *>(this->input->getData());
  if(src == nullptr) return;
  // Formats required by cv::distanceTransform:
  // Converted version of the input img
  this->converted = new cv::Mat(src->size(), CV_8UC1);
  // The img that will contain the actual distances
  this->dist = new cv::Mat(src->size(), CV_32FC1);
  this->output_buffer = new cv::Mat(src->size(), CV_8UC1);
  LOG(MANTLE_DEBUG, "allocated output buffer for DistanceTransform module.");
}

int DistanceTransformModule::toCvType(const std::string &metric) {
  if(metric == "L2") return cv::DIST_L2;
  if(metric == "L1") return cv::DIST_L1;
  if(metric == "L12") return cv::DIST_L12;
  if(metric == "Fair") return cv::DIST_FAIR;
  if(metric == "Welsch") return cv::DIST_WELSCH;

  this->setError("Unsupported distance metric");
  return 0;
}

int DistanceTransformModule::toCvMaskSize(const std::string &mask_size) {
  if(mask_size == "3") return 3;
  if(mask_size == "5") return 5;
  if(mask_size == "Precise") return cv::DIST_MASK_PRECISE;

  this->setError("Unsupported mask size for distance transform");
  return 0;
}

void DistanceTransformModule::applyFilter(cv::Mat &image) {
  // Convert to grayscale if needed
  if(image.channels() == 3)
    cv::cvtColor(image, *this->converted, cv::COLOR_BGR2GRAY);
  else
    image.copyTo(*this->converted);

  cv::distanceTransform(*this->converted, *this->dist, this->toCvType(this->property("metric").asString()),
                        this->toCvMaskSize(this->property("mask_size").asString()));
  // In order to actually see something in the output, we have to scale the
  // result for visibility.
  this->dist->convertTo(*this->output_buffer, CV_8U, this->property("scale").asInteger(), 0);
}

}  // namespace mantle

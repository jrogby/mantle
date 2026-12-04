
#include "RoiModule.h"
#include "../Log.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers

namespace mantle {

MODULE_DECLARE(Roi, "native",
               "Crops the image to a rectangular region of interest given by left, top, width and height (clamped to the image). Works on "
               "any image; use it to ignore borders outside the tracking area.");

RoiModule::RoiModule() : ImageFilterModule() {
  MODULE_INIT();

  // declare properties
  this->properties["left"] = new Property(20, "Left edge of the region (px)");
  this->properties["top"] = new Property(10, "Top edge of the region (px)");
  this->properties["width"] = new Property(200, "Width of the region (px)");
  this->properties["height"] = new Property(100, "Height of the region (px)");
}

RoiModule::~RoiModule() {}

void RoiModule::applyFilter(cv::Mat &image) {
  int left = this->property("left").asInteger(), top = this->property("top").asInteger(), width = this->property("width").asInteger(),
      height = this->property("height").asInteger();

  if(left < 0) left = 0;
  if(left > image.cols) left = image.cols;
  if(top < 0) top = 0;
  if(top > image.rows) top = image.rows;
  if(width < 0) width = 0;
  if((left + width) > image.cols) width = image.cols - left;
  if(height < 0) height = 0;
  if((top + height) > image.rows) height = image.rows - top;

  // Extract ROI from source image
  cv::Rect roi(left, top, width, height);
  cv::Mat roi_mat = image(roi);

  // Copy to output buffer (assuming it's already allocated with correct size)
  roi_mat.copyTo(*this->output_buffer);
}

}  // namespace mantle

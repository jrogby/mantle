#include "LevelsModule.h"
#include "../Log.h"
#include "../Property.h"

namespace mantle {

MODULE_DECLARE(Levels, "native",
               "Changes the brightness of an 8-bit image, in this order: multiply by 'amplification', spread the histogram over the full "
               "range ('equalize', better contrast), invert. Works on gray and color images.");
MODULE_CLASSIFY(Levels, "filter", "cpu", "filter");

LevelsModule::LevelsModule() {
  MODULE_INIT();
  this->properties["amplification"] = new Property(1.0, "Gain: every pixel times this, clipped (1.0 = unchanged)");
  this->properties["equalize"] = new Property(false, "Equalize the histogram (color images: of the brightness only)");
  this->properties["invert"] = new Property(false, "255 - value: dark becomes bright, e.g. for dark objects before BlobFinder");
  this->addFilterParameter("amplification");
  this->addFilterParameter("equalize");
  this->addFilterParameter("invert");
}

void LevelsModule::applyFilter(cv::Mat &image) {
  double gain = this->property("amplification").asDouble();
  if(gain != 1.0) image.convertTo(image, -1, gain, 0);
  if(this->property("equalize").asBool()) {
    if(image.channels() == 1) {
      cv::equalizeHist(image, image);
    } else {
      cv::Mat ycrcb, luma;
      cv::cvtColor(image, ycrcb, cv::COLOR_BGR2YCrCb);
      cv::extractChannel(ycrcb, luma, 0);
      cv::equalizeHist(luma, luma);
      cv::insertChannel(luma, ycrcb, 0);
      cv::cvtColor(ycrcb, image, cv::COLOR_YCrCb2BGR);
    }
  }
  if(this->property("invert").asBool()) cv::bitwise_not(image, image);
  *this->output_buffer = image;
}

}  // namespace mantle

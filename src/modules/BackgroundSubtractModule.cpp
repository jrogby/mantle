
#include <assert.h>
#include "BackgroundSubtractModule.h"
#include "../Log.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers

namespace mantle {

MODULE_DECLARE(
    BackgroundSubtract, "native",
    "Subtracts a stored background frame from each incoming image so only changes remain. The next frame is stored as background whenever "
    "'recapture' is set; with 'toggle' a new background is captured every other frame. The output is black for a frame that becomes the "
    "background.");
MODULE_CLASSIFY(BackgroundSubtract, "filter", "cpu", "filter, blobs");

BackgroundSubtractModule::BackgroundSubtractModule() {
  MODULE_INIT();
  this->properties["recapture"] = new Property(true, "Store the next frame as the new background");
  this->properties["toggle"] = new Property(false, "Recapture the background on every second frame");
  this->properties["absolute"] = new Property(false, "Use absolute difference instead of clipped subtraction");
}

void BackgroundSubtractModule::stop() {
  ImageFilterModule::stop();
  this->background.release();
  this->property("recapture").set(true);
}

void BackgroundSubtractModule::applyFilter(cv::Mat &image) {
  bool other = this->background.size() != image.size() || this->background.type() != image.type();
  if(other || this->property("recapture").asBool()) {
    this->background = image.clone();
    this->property("recapture").set(false);
    *this->output_buffer = cv::Mat::zeros(image.size(), image.type());
    return;
  }
  if(this->property("absolute").asBool())
    cv::absdiff(image, this->background, *this->output_buffer);
  else
    cv::subtract(image, this->background, *this->output_buffer);
  if(this->property("toggle").asBool()) this->property("recapture").set(true);
}

}  // namespace mantle

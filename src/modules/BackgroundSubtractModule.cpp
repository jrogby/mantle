
#include <assert.h>
#include "BackgroundSubtractModule.h"
#include "../Log.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers

namespace mantle {

MODULE_DECLARE(
    BackgroundSubtract, "native",
    "Subtracts a stored background frame from each incoming image so only changes remain. The next frame is stored as background whenever "
    "'recapture' is set; with 'toggle' a new background is captured every other frame. Grayscale input yields output on the image8 port.");

BackgroundSubtractModule::BackgroundSubtractModule() : ImageFilterModule8() {
  MODULE_INIT();

  this->bg_buffer = nullptr;

  // declare properties
  this->properties["recapture"] = new Property(true, "Store the next frame as the new background");
  this->properties["toggle"] = new Property(false, "Recapture the background on every second frame");
  this->properties["absolute"] = new Property(false, "Use absolute difference instead of clipped subtraction");
}

BackgroundSubtractModule::~BackgroundSubtractModule() {}

void BackgroundSubtractModule::stop() {
  ImageFilterModule::stop();

  if(this->output_buffer != nullptr) {
    delete this->output_buffer;
    this->output_buffer = nullptr;
    this->output_buffer = nullptr;
  }
  if(this->bg_buffer != nullptr) {
    delete this->bg_buffer;
    this->bg_buffer = nullptr;
    this->bg_buffer = nullptr;
  }

  // reset state
  this->property("recapture").set(true);
}

void BackgroundSubtractModule::allocateBuffers() {
  ImageFilterModule8::allocateBuffers();
  if(this->output_buffer == nullptr) return;
  LOGM(MANTLE_DEBUG, "Allocating background buffer for background substraction");
  if(this->bg_buffer != nullptr) delete this->bg_buffer;
  this->bg_buffer = nullptr;
  this->bg_buffer = new cv::Mat(this->output_buffer->size(), this->output_buffer->type());
}

void BackgroundSubtractModule::applyFilter(cv::Mat &image) {
  assert(this->bg_buffer != nullptr);
  assert(this->output_buffer != nullptr);

  // check for recapture
  if(this->property("recapture").asBool()) {
    image.copyTo(*this->bg_buffer);
    this->property("recapture").set(false);
    LOGM(MANTLE_TRACE, "recaptured background");
  } else {
    if(this->property("absolute").asBool()) {
      // do absolute difference
      cv::absdiff(image, *this->bg_buffer, *this->output_buffer);
    } else {
      // do subtraction
      cv::subtract(image, *this->bg_buffer, *this->output_buffer);
    }
    // check for next frame to recapture
    this->property("recapture").set(this->property("toggle").asBool());
  }
}

}  // namespace mantle

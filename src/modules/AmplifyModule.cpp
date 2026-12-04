
#include "AmplifyModule.h"
#include "../Log.h"
#include "OpenCVCompat.h"  // OpenCV 5.x headers

namespace mantle {

MODULE_DECLARE(Amplify, "native",
               "Multiplies every pixel value by 'amplification' (p = p * amp, clipped to the valid range). Works on images of any channel "
               "count; use it to brighten or darken an image before thresholding.");

AmplifyModule::AmplifyModule() : ImageFilterModule() {
  MODULE_INIT();
  this->properties["amplification"] = new Property(0.2, "Gain factor applied to every pixel (1.0 = unchanged)");
}

AmplifyModule::~AmplifyModule() {}

void AmplifyModule::applyFilter(cv::Mat &image) {
  // Amplify the image by multiplying with a scalar
  double amp = this->property("amplification").asDouble();
  image.convertTo(*this->output_buffer, -1, amp, 0);
}

}  // namespace mantle

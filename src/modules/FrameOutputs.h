#pragma once

#include <algorithm>

#include "../DataStream.h"
#include "../Frame.h"
#include "OpenCVCompat.h"

namespace mantle {

// The two outputs of a GPU module: the result as a Frame, and as a BGR image
// that is converted only when something is connected to it.
struct FrameOutputs {
  DataStream *frame = new DataStream("Frame");
  DataStream *image = new DataStream("cv::Mat");

  FrameOutputs() = default;
  FrameOutputs(const FrameOutputs &) = delete;
  FrameOutputs &operator=(const FrameOutputs &) = delete;
  ~FrameOutputs() {
    delete this->frame;
    delete this->image;
  }

  // proxy: longest side of the image in pixels (0: full size)
  void publish(const FramePtr &result, int proxy = 0) {
    this->frame->lock();
    this->last_frame = result;
    this->frame->unlock();
    this->frame->push(&this->last_frame);
    if(this->image->getObserverCount() == 0) return;
    double scale = proxy > 0 ? std::min(1.0, (double)proxy / std::max(result->width(), result->height())) : 1.0;
    cv::Mat bgr = result->bgr(scale);
    this->image->lock();
    this->last_image = bgr;
    this->image->unlock();
    if(!bgr.empty()) this->image->push(&this->last_image);
  }

 private:
  FramePtr last_frame;
  cv::Mat last_image;
};

}  // namespace mantle

#pragma once

/*
 * Frame: a decoded video frame in GPU-shared memory (IOSurface-backed
 * CVPixelBuffer, NV12). On Apple silicon CPU and GPU share that memory, so
 * the frame is never copied to reach Metal.
 *
 * Streams of type "Frame" carry a FramePtr* (copy the shared_ptr under the
 * stream lock). Modules that work on cv::Mat call bgr(): one Metal pass
 * converts (and optionally scales) into memory the returned cv::Mat owns,
 * cached per scale, so every consumer shares one conversion.
 */

#include <map>
#include <memory>
#include <mutex>
#include "OpenCVCompat.h"

namespace mantle {

class Frame {
 public:
  // takes a reference on pixel_buffer (a CVPixelBufferRef)
  Frame(void *pixel_buffer, double pts_sec);
  ~Frame();
  Frame(const Frame &) = delete;
  Frame &operator=(const Frame &) = delete;

  int width() const { return this->w; }
  int height() const { return this->h; }
  double pts() const { return this->pts_sec; }    // presentation time (s)
  void *pixelBuffer() const { return this->pb; }  // CVPixelBufferRef

  // BGR 8-bit image, scale in (0, 1]: converted on the GPU once, then shared.
  // Empty if the conversion failed. Do not modify the returned pixels.
  cv::Mat bgr(double scale = 1.0);

  // New BGRA frame (GPU memory) of ow x oh: output pixel centre (u, v) in
  // 0..1 samples this frame at (m[0]*u + m[1]*v + m[2], m[3]*u + m[4]*v + m[5]),
  // also in 0..1. Box-filtered when shrinking. Null on failure.
  std::shared_ptr<Frame> render(const float m[6], int ow, int oh);

 private:
  void *pb;
  int w, h;
  double pts_sec;
  std::mutex mtx;
  std::map<int, cv::Mat> cache;  // key: scale in 1/1000
};

typedef std::shared_ptr<Frame> FramePtr;

// Full-resolution BGRA frame: 'full' where mask is 0, the processed proxy
// (BGR, any smaller size, scaled up) where it is 255, blended in between.
// mask: CV_8U, any size, covering the whole frame. Null on failure.
FramePtr compositeProxy(const FramePtr &full, const cv::Mat &proxy_bgr, const cv::Mat &mask);

// cv::Mat whose memory Metal can use without copying (page-aligned, page-rounded)
cv::Mat gpuSharedMat(int rows, int cols, int type);

}  // namespace mantle

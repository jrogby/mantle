#pragma once

/* Synthetic frames for the GPU tests (gpu_frames.mm). */

#include <functional>
#include "Frame.h"

namespace mantle {
namespace test {

void requireGpu();  // SKIPs the test without a Metal device

enum Matrix { BT601, BT709, BT2020 };

// video range YCbCr in 8-bit code units (10-bit: code * 4), constant per 2x2 pixels
typedef std::function<cv::Vec3d(int x, int y)> YuvAt;
FramePtr yuvFrame(int w, int h, bool ten_bit, Matrix m, const YuvAt &at);
FramePtr bgraFrame(const cv::Mat &bgr);
// flat grey x420 frame, signal 0..1
FramePtr greyFrame(double signal);

// reference conversion in double precision, rounded to 8 bits
cv::Vec3b yuvToBgr(const cv::Vec3d &yuv, Matrix m);

}  // namespace test
}  // namespace mantle

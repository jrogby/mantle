#import <CoreVideo/CoreVideo.h>
#include "GpuContext.h"
#include "gpu_frames.h"
#include "test.h"

namespace mantle {
namespace test {

void requireGpu() {
  if(!gpuAvailable()) SKIP("no Metal device");
}

static CVPixelBufferRef newBuffer(int w, int h, OSType format) {
  NSDictionary *attrs = @{
    (id)kCVPixelBufferIOSurfacePropertiesKey : @{},
    (id)kCVPixelBufferMetalCompatibilityKey : @YES,
  };
  CVPixelBufferRef pb = nullptr;
  CVPixelBufferCreate(kCFAllocatorDefault, w, h, format, (CFDictionaryRef)attrs, &pb);
  if(pb == nullptr) throw std::runtime_error("CVPixelBufferCreate failed");
  return pb;
}

static FramePtr wrap(CVPixelBufferRef pb) {
  FramePtr f = std::make_shared<Frame>((void *)pb, 0.0);
  CVPixelBufferRelease(pb);
  return f;
}

FramePtr yuvFrame(int w, int h, bool ten_bit, Matrix m, const YuvAt &at) {
  CVPixelBufferRef pb =
      newBuffer(w, h, ten_bit ? kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange : kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange);
  CVBufferSetAttachment(pb, kCVImageBufferYCbCrMatrixKey,
                        m == BT601    ? kCVImageBufferYCbCrMatrix_ITU_R_601_4
                        : m == BT2020 ? kCVImageBufferYCbCrMatrix_ITU_R_2020
                                      : kCVImageBufferYCbCrMatrix_ITU_R_709_2,
                        kCVAttachmentMode_ShouldPropagate);
  CVPixelBufferLockBaseAddress(pb, 0);
  for(int plane = 0; plane < 2; plane++) {
    uint8_t *base = (uint8_t *)CVPixelBufferGetBaseAddressOfPlane(pb, plane);
    size_t stride = CVPixelBufferGetBytesPerRowOfPlane(pb, plane);
    int div = plane + 1, n = plane + 1;  // luma: 1 value per pixel; chroma: 2 values per 2x2
    for(int y = 0; y < h / div; y++)
      for(int x = 0; x < w / div; x++) {
        cv::Vec3d v = at(x * div, y * div);
        for(int c = 0; c < n; c++) {
          double code = v[plane + c];
          if(ten_bit)
            ((uint16_t *)(base + y * stride))[x * n + c] = (uint16_t)(std::lround(code * 4) << 6);
          else
            base[y * stride + x * n + c] = (uint8_t)std::lround(code);
        }
      }
  }
  CVPixelBufferUnlockBaseAddress(pb, 0);
  return wrap(pb);
}

FramePtr bgraFrame(const cv::Mat &bgr) {
  CVPixelBufferRef pb = newBuffer(bgr.cols, bgr.rows, kCVPixelFormatType_32BGRA);
  CVPixelBufferLockBaseAddress(pb, 0);
  cv::Mat dst(bgr.rows, bgr.cols, CV_8UC4, CVPixelBufferGetBaseAddress(pb), CVPixelBufferGetBytesPerRow(pb));
  cv::cvtColor(bgr, dst, cv::COLOR_BGR2BGRA);
  CVPixelBufferUnlockBaseAddress(pb, 0);
  return wrap(pb);
}

FramePtr greyFrame(double signal) {
  return yuvFrame(16, 16, true, BT2020, [=](int, int) { return cv::Vec3d(16 + 219 * signal, 128, 128); });
}

cv::Vec3b yuvToBgr(const cv::Vec3d &yuv, Matrix m) {
  // from the standards' luma weights, not the kernels' coefficients
  double kr = m == BT601 ? 0.299 : m == BT2020 ? 0.2627 : 0.2126;
  double kb = m == BT601 ? 0.114 : m == BT2020 ? 0.0593 : 0.0722;
  double y = (yuv[0] - 16) / 219, cb = (yuv[1] - 128) / 224, cr = (yuv[2] - 128) / 224;
  double r = y + 2 * (1 - kr) * cr, b = y + 2 * (1 - kb) * cb;
  double g = (y - kr * r - kb * b) / (1 - kr - kb);
  return cv::Vec3b(cv::saturate_cast<uchar>(b * 255), cv::saturate_cast<uchar>(g * 255), cv::saturate_cast<uchar>(r * 255));
}

}  // namespace test
}  // namespace mantle

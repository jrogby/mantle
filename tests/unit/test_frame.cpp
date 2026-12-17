/* Frame kernels: NV12 / x420 / BGRA -> BGR, scaling, affine render, proxy composite. */

#include "gpu_frames.h"
#include "test.h"

using namespace mantle;
using namespace mantle::test;

namespace {

// 8 x 8 patches of 16 px, colours spread over the legal YCbCr range
cv::Vec3d patch(int x, int y) {
  int i = x / 16, j = y / 16;
  return cv::Vec3d(16 + (i * 8 + j) * 219.0 / 63, 128 + (i - 3.5) * 24, 128 + (j - 3.5) * 24);
}

cv::Vec3d rounded(const cv::Vec3d &v, double q) {
  return cv::Vec3d(std::lround(v[0] * q) / q, std::lround(v[1] * q) / q, std::lround(v[2] * q) / q);
}

int maxDiff(const cv::Vec3b &a, const cv::Vec3b &b) {
  int d = 0;
  for(int c = 0; c < 3; c++) d = std::max(d, std::abs(a[c] - b[c]));
  return d;
}

void checkPatches(bool ten_bit) {
  requireGpu();
  for(Matrix m : {BT601, BT709, BT2020}) {
    FramePtr f = yuvFrame(128, 128, ten_bit, m, patch);
    cv::Mat img = f->bgr();
    CHECK(img.size() == cv::Size(128, 128) && img.type() == CV_8UC3);
    if(img.empty()) return;
    for(int j = 0; j < 8; j++)
      for(int i = 0; i < 8; i++) {
        int x = i * 16 + 8, y = j * 16 + 8;
        cv::Vec3b want = yuvToBgr(rounded(patch(x, y), ten_bit ? 4 : 1), m), got = img.at<cv::Vec3b>(y, x);
        CHECK_MSG(maxDiff(got, want) <= 1, "matrix " << m << " patch " << i << "," << j << ": " << got << " vs " << want);
      }
  }
}

}  // namespace

TEST(frame_nv12_to_bgr) { checkPatches(false); }

TEST(frame_x420_to_bgr) { checkPatches(true); }

TEST(frame_bgra_is_exact_and_cached) {
  requireGpu();
  cv::Mat src(50, 70, CV_8UC3);
  cv::randu(src, 0, 256);
  FramePtr f = bgraFrame(src);
  cv::Mat a = f->bgr();
  CHECK_EQ(cv::norm(a, src, cv::NORM_INF), 0.0);
  CHECK_MSG(f->bgr().data == a.data, "second call converts again");
}

TEST(frame_downscale_averages) {
  requireGpu();
  // one pixel checkerboard: a box filter gives flat grey, point sampling gives black or white
  cv::Mat src(64, 64, CV_8UC3);
  for(int y = 0; y < 64; y++)
    for(int x = 0; x < 64; x++) src.at<cv::Vec3b>(y, x) = (x + y) % 2 ? cv::Vec3b(255, 255, 255) : cv::Vec3b(0, 0, 0);
  cv::Mat half = bgraFrame(src)->bgr(0.5);
  CHECK(half.size() == cv::Size(32, 32));
  double lo, hi;
  cv::minMaxLoc(half.reshape(1), &lo, &hi);
  CHECK_MSG(lo >= 126 && hi <= 129, "range " << lo << ".." << hi);
}

TEST(frame_render_crop_and_rotate) {
  requireGpu();
  cv::Mat src(40, 60, CV_8UC3);
  cv::randu(src, 0, 256);
  FramePtr f = bgraFrame(src);
  const float crop[6] = {0.5f, 0, 0.25f, 0, 0.5f, 0.5f};  // x 15..45, y 20..40
  FramePtr c = f->render(crop, 30, 20);
  CHECK(c != nullptr);
  if(c) CHECK(cv::norm(c->bgr(), src(cv::Rect(15, 20, 30, 20)), cv::NORM_INF) <= 1);
  const float rot[6] = {0, 1, 0, -1, 0, 1};  // 90 degrees clockwise
  FramePtr r = f->render(rot, 40, 60);
  cv::Mat want;
  cv::rotate(src, want, cv::ROTATE_90_CLOCKWISE);
  CHECK(r != nullptr);
  if(r) CHECK(cv::norm(r->bgr(), want, cv::NORM_INF) <= 1);
  CHECK(f->render(crop, 0, 20) == nullptr);
}

TEST(frame_composite_proxy) {
  requireGpu();
  for(bool ten_bit : {false, true}) {
    FramePtr full = yuvFrame(128, 128, ten_bit, BT709, patch);
    cv::Mat proxy(32, 32, CV_8UC3, cv::Scalar(10, 200, 90));
    cv::Mat mask(64, 64, CV_8UC1, cv::Scalar(0));
    mask.colRange(32, 64).setTo(255);
    FramePtr out = compositeProxy(full, proxy, mask);
    CHECK(out != nullptr);
    if(!out) continue;
    cv::Mat img = out->bgr(), base = full->bgr();
    // the mask's edge is interpolated: leave one mask pixel (2 px) on both sides
    CHECK(cv::norm(img.colRange(0, 62), base.colRange(0, 62), cv::NORM_INF) <= 1);
    CHECK(cv::norm(img.colRange(66, 128), cv::Mat(128, 62, CV_8UC3, cv::Scalar(10, 200, 90)), cv::NORM_INF) <= 1);
    CHECK_MSG(compositeProxy(full, proxy, cv::Mat()) == nullptr, "empty mask");
  }
}

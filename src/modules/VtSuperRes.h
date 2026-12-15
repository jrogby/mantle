#pragma once

#include <memory>
#include <string>
#include <vector>
#include <opencv2/core.hpp>

namespace mantle {

/*
 * VtSuperRes: Apple's built-in video upscalers (VideoToolbox VTFrameProcessor,
 * macOS 26+), behind a plain C++ interface.
 *   QUALITY:     VTSuperResolutionScaler, multi-frame (previous input and
 *                output feed the next frame), model downloaded by the OS on
 *                first use.
 *   LOW_LATENCY: VTLowLatencySuperResolutionScaler, single frame, real time,
 *                small inputs only.
 */
class VtSuperRes {
 public:
  enum Kind { QUALITY, LOW_LATENCY };
  VtSuperRes();
  ~VtSuperRes();

  static bool supported(Kind kind);
  // scale factors the scaler offers for this input size, e.g. {2, 4}
  static std::vector<float> scaleFactors(Kind kind, int width, int height);
  // QUALITY: input size limits do not apply; LOW_LATENCY: max / min input size
  static void sizeLimits(Kind kind, cv::Size &min_size, cv::Size &max_size);

  // start a session for frames of this size; scale is snapped to the nearest
  // supported factor (see scale()). false + error() on failure.
  bool start(Kind kind, int width, int height, float scale);
  void stop();
  bool started() const;
  Kind kind() const { return this->kind_; }
  cv::Size inputSize() const { return this->in_size; }
  float scale() const { return this->scale_; }

  // QUALITY only: the OS model is not downloaded yet. Starts the download;
  // modelStatus() reports the progress.
  bool modelReady();
  std::string modelStatus();

  // upscale one BGR 8UC3 frame (the next one in presentation order) -> BGR
  bool process(const cv::Mat &bgr, cv::Mat &out);
  void resetSequence();  // next frame does not follow the previous one (seek)
  const std::string &error() const { return this->err; }

 private:
  struct Impl;
  std::unique_ptr<Impl> impl;
  Kind kind_ = LOW_LATENCY;
  cv::Size in_size;
  float scale_ = 0;
  std::string err;
};

}  // namespace mantle

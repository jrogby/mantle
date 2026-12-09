#pragma once

#include "ModelSettings.h"

#include "FaceFxBase.h"

namespace mantle {

/*
 * FaceMask: per-face soft masks (box and/or ONNX occlusion model) in frame
 * space, e.g. to keep hands/hair when pasting restored faces.
 * See FaceMaskModule.cpp.
 */
class FaceMaskModule : public FaceFxBase {
 public:
  virtual std::string infoText();
  FaceMaskModule();
  virtual ~FaceMaskModule();
  virtual void stop();

  void requestModelReload() { this->model_loaded = false; }
  void applyPreset();

 protected:
  ModelSettings msettings;  // per-model memory + profile (data/models/<model>.json)
  virtual void render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t);
  void loadModel();
  cv::Mat boxMask(int size);
  cv::Mat occlusionMask(const cv::Mat &crop);

  OnnxModel net;
  bool model_loaded;
  DataStream *output_mask;
  cv::Mat mask;  // published mask, 8UC1 frame size

  MODULE_INTERNALS();
};

}  // namespace mantle

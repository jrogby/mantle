#pragma once

#include "ModelSettings.h"

#include <map>
#include "FaceFxBase.h"

namespace mantle {

/*
 * FaceRestore: runs an ONNX face restoration network (GFPGAN, CodeFormer,
 * GPEN, RestoreFormer, ...) on each face given by FaceDetector and pastes the
 * restored face back into the frame. See FaceRestoreModule.cpp.
 */
class FaceRestoreModule : public FaceFxBase {
 public:
  virtual std::string infoText();
  FaceRestoreModule();
  virtual ~FaceRestoreModule();
  virtual void stop();
  virtual void notifyData(DataStream *input);

  void requestModelReload() { this->model_loaded = false; }
  void applyPreset();

 protected:
  ModelSettings msettings;  // per-model memory + profile (data/models/<model>.json)
  struct Cached {
    cv::Mat face;    // restored face, aligned space, 8UC3 BGR (input_size x input_size)
    int frames = 0;  // frames since the face was last restored
    int seen = 0;    // frame counter value when the person was last present
  };

  virtual void render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t);
  void loadModel();
  cv::Mat restore(const cv::Mat &crop);
  void paste(cv::Mat &frame, const cv::Mat &face, const cv::Mat &M, double blend, const cv::Mat &frame_mask);

  OnnxModel net;
  bool model_loaded;
  int frame_no;
  std::map<int, Cached> cache;
  cv::Mat paste_mask;  // feathered mask in aligned space, 32FC1
  int paste_mask_size;

  DataStream *input_mask;
  BySeq<cv::Mat> in_mask;  // frame masks from input 2 (8UC1) by frame number, copied in notifyData
  int in_mask_age;

  MODULE_INTERNALS();
};

}  // namespace mantle

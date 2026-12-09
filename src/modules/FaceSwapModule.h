#pragma once

#include "ModelSettings.h"

#include <map>
#include "FaceFxBase.h"

namespace mantle {

/*
 * FaceSwap: replaces each face given by FaceDetector with a source identity
 * (inswapper-style ONNX model + ArcFace recognizer). See FaceSwapModule.cpp.
 */
class FaceSwapModule : public FaceFxBase {
 public:
  virtual std::string infoText();
  FaceSwapModule();
  virtual ~FaceSwapModule();
  virtual void stop();
  virtual void notifyData(DataStream *input);

  void requestModelReload() { this->model_loaded = false; }
  void requestSourceReload() { this->source_dirty = true; }
  void applyPreset();

 protected:
  ModelSettings msettings;  // per-model memory + profile (data/models/<model>.json)
  struct Target {
    cv::Mat face;        // swapped face, aligned 128 space, 8UC3 BGR
    cv::Mat latent;      // identity this face was swapped to (1 x 512) - redo on change
    cv::Mat embedding;   // own ArcFace embedding (swap_people mode)
    int frames = 0;      // frames since the face was last swapped
    int emb_frames = 0;  // frames since the embedding was computed
    int seen = 0;
    cv::Scalar cm_shift, cm_scale;  // colour match (LAB), smoothed over frames
    bool cm_valid = false;
  };

  virtual void render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t);
  void loadModels();
  void loadSourceImage();
  cv::Mat embed(const cv::Mat &frame, const Person &p);      // normalized ArcFace embedding, 1 x 512
  cv::Mat toLatent(const cv::Mat &embedding);                // embedding * emap, normalized
  cv::Mat swap(const cv::Mat &crop, const cv::Mat &latent);  // 128x128 8UC3 BGR

  OnnxModel swapper;
  OnnxModel recognizer;
  cv::Mat emap;  // 512 x 512, from the swapper's last initializer
  bool model_loaded;
  bool source_dirty;

  cv::Mat source_latent;  // 1 x 512 (empty = no source yet)
  int frame_no;
  std::map<int, Target> targets;
  cv::Mat paste_mask;
  cv::Mat cm_weight;  // face-centre region (aligned space) the colour stats are taken from
  cv::Mat colorMatch(const cv::Mat &face, const cv::Mat &orig, Target &tg, double strength);
  int paste_mask_key;

  void updateLiveSource();  // source = input

  DataStream *input_mask;
  DataStream *input_src_image;  // 3: live source frame (e.g. camera FaceDetector 'source')
  DataStream *input_src_faces;  // 4: live source faces
  cv::Mat src_frame;
  std::vector<Person> src_people;  // normalized
  int src_age;                     // frames since the source frame arrived
  int src_frames;                  // frames since the identity was last refreshed
  cv::Mat src_embedding;           // smoothed, normalized
  BySeq<cv::Mat> in_mask;          // frame masks from input 2 (8UC1) by frame number
  int in_mask_age;

  MODULE_INTERNALS();
};

}  // namespace mantle

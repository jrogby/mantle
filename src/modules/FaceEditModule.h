#pragma once

#include <atomic>
#include <condition_variable>
#include <map>
#include <mutex>
#include <thread>
#include "FaceFxBase.h"

namespace mantle {

/*
 * FaceEdit: changes expressions (smile, eyebrows, gaze, mouth, eye/lip
 * opening) and head rotation with LivePortrait. ~1 s per face, so it runs on
 * a worker thread. See FaceEditModule.cpp.
 */
class FaceEditModule : public FaceFxBase {
 public:
  FaceEditModule();
  virtual ~FaceEditModule();
  virtual void stop();
  virtual std::string statusText();
  virtual std::string infoText();
  void requestModelReload() { this->reload = true; }

 protected:
  virtual void render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t);

 private:
  struct Edit {
    double v[14] = {0};  // slider values, in the order of EDIT_NAMES
    bool operator==(const Edit &o) const {
      for(int i = 0; i < 14; i++)
        if(v[i] != o.v[i]) return false;
      return true;
    }
  };
  struct Job {
    int id = 0;
    cv::Mat crop;                    // 512 x 512 BGR
    std::vector<cv::Point2f> pts68;  // frame px, may be empty
    Edit edit;
    cv::Point2f shape[5];  // landmarks in aligned space (0..1)
    long frame = 0;
  };
  struct Result {
    cv::Mat face;  // edited 512 x 512 BGR
    Edit edit;
    cv::Point2f shape[5];
    long done = 0;
    int seen = 0;
  };

  void startWorker();
  void stopWorker();
  void workerLoop();
  bool loadModels();                 // worker thread
  cv::Mat generate(const Job &job);  // worker thread

  enum { FEATURE, MOTION, STITCHER, EYE, LIP, GENERATOR, NMODELS };
  OnnxModel nets[NMODELS];
  std::atomic<bool> reload{true};
  std::string engine_name;

  std::thread worker;
  std::mutex wm;
  std::condition_variable wcv;
  bool quit = false, has_job = false;
  Job job;
  std::map<int, Result> results;
  double last_ms = 0;

  long frame_no = 0;
  cv::Mat paste_mask;
  int paste_mask_key = 0;
  int shown = 0, pending = 0;

  MODULE_INTERNALS();
};

}  // namespace mantle

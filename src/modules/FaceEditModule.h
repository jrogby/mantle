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
 * opening) and head rotation with LivePortrait, on a worker thread. Between
 * model runs the latest change is applied to each frame. See FaceEditModule.cpp.
 */
class FaceEditModule : public FaceFxBase {
 public:
  FaceEditModule();
  virtual ~FaceEditModule();
  virtual void stop();
  virtual std::string statusText();
  virtual std::string infoText();
  void requestModelReload() { this->reload = true; }
  void applyPreset();
  void sliderChanged();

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
    bool live = false;  // the change is needed too
  };
  // an edit as a change of the face it was made from, to apply to later frames
  struct Change {
    cv::Mat before;  // 256 x 256 gray: the face the edit was made from
    cv::Mat flow;    // 256 x 256 CV_32FC2: where each pixel comes from (offset in 512 px)
    cv::Mat detail;  // 512 x 512 CV_32FC3: what moving pixels cannot give (teeth, eyelids, shading)
  };
  struct Result {
    cv::Mat face;   // edited 512 x 512 BGR
    Change change;  // live: what the edit did to the face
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
  static Change findChange(const cv::Mat &before, const cv::Mat &after);
  static Change follow(const Change &change, const cv::Mat &crop);
  static cv::Mat applyChange(const cv::Mat &crop, const Change &change, double motion, double detail);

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
  std::map<int, Change> shown_change;  // render(): glides from one result to the next
  double last_ms = 0;

  bool applying = false;  // a preset is setting the sliders
  long frame_no = 0;
  int shown = 0, pending = 0;

  MODULE_INTERNALS();
};

}  // namespace mantle

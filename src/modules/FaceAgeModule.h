#pragma once

#include <atomic>
#include <condition_variable>
#include <map>
#include <mutex>
#include <thread>
#include "FaceFxBase.h"

namespace mantle {

/*
 * FaceAge: makes faces older or younger with FRAN (face re-aging network).
 * FRAN takes ~0.5-1 s per face, so it runs on a worker thread. See FaceAgeModule.cpp.
 */
class FaceAgeModule : public FaceFxBase {
 public:
  FaceAgeModule();
  virtual ~FaceAgeModule();
  virtual void stop();
  virtual std::string statusText();
  virtual std::string infoText();
  void requestModelReload() { this->reload = true; }

 protected:
  virtual void render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t);

 private:
  struct Result {
    cv::Mat aged;        // aged face, aligned space, 8UC3 BGR (1024 x 1024)
    cv::Mat delta;       // aged - original crop, 16SC3 (difference mode)
    cv::Mat delta_live;  // delta faded out over eyes and mouth (keep_live)
    float dir[2] = {0, 0};
    cv::Point2f shape[5];  // the face's landmarks in aligned space (0..1) when it was aged
    long done = 0;         // frame counter when the job was submitted
    int seen = 0;          // frame counter when the face was last present
  };
  struct Job {
    int id = 0;
    cv::Mat crop;
    float dir[2] = {0, 0};
    cv::Point2f shape[5];
    long frame = 0;
  };

  void startWorker();
  void stopWorker();
  void workerLoop();
  bool loadModel();             // worker thread
  cv::Mat infer(const Job &j);  // worker thread: aged crop or empty

  OnnxModel net;
  cv::Mat live_mask;  // worker thread: 32FC3, 0 over eyes and mouth
  std::atomic<bool> reload{true};
  std::string engine_name;

  std::thread worker;
  std::mutex wm;
  std::condition_variable wcv;
  bool quit = false, has_job = false, busy = false;
  Job job;
  std::map<int, Result> results;  // by face id, under wm
  double last_ms = 0;             // under wm

  long frame_no = 0;
  cv::Mat paste_mask;
  int paste_mask_key = 0;
  int shown = 0, pending = 0;

  MODULE_INTERNALS();
};

}  // namespace mantle

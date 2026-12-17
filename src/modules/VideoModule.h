#pragma once

#include <atomic>
#include <mutex>
#include <string>
#include "../Module.h"
#include "OpenCVCompat.h"
#include "../Frame.h"

namespace mantle {

class VideoModule : public Module {
 public:
  VideoModule();
  virtual ~VideoModule();

  virtual void start();
  virtual void stop();
  virtual void update();
  virtual void poll();
  bool openVideo();  // (re)open 'filename'; false if it cannot be played

  // for VideoWriter's audio pass-through
  std::string playingFile() const { return this->playing; }
  double positionSeconds() const { return this->pos_sec; }  // of the last pushed frame
  double sourceFps() const { return this->src_fps; }

  // export (a VideoWriter records this pipeline): every frame is processed
  // and recorded, frames overlap in the pipeline (see Module::export_mode)
  // up to a few frames ahead of the writer, and the video does not loop.
  void frameRecorded(long seq) {
    long c = this->recorded_seq;
    while(seq > c && !this->recorded_seq.compare_exchange_weak(c, seq)) {}
  }
  bool allRecorded() const { return this->recorded_seq >= this->pos_frame; }
  bool ended() const { return this->at_end; }
  long frameCount() const { return this->numframes; }
  long framePos() const { return this->pos_frame; }  // 1-based index of the last pushed frame

  virtual std::string statusText();
  virtual double progress();

  // transport (GUI / API, applied on the next update, also while paused):
  // show frame n (1-based), or move by delta frames
  void requestSeek(long n) { this->req_seek = std::max(1L, n); }
  void requestStep(int delta) { this->req_step += delta; }
  long inFrame();   // first frame of the range (1 if no in point)
  long outFrame();  // last frame of the range (frame count if no out point)
  bool hasFile() const { return this->video != nullptr || this->vt != nullptr; }
  bool isExporting() const { return this->exporting; }
  bool hasRange();                                         // an in or out point is set
  long exportFirst() const { return this->export_first; }  // first frame of the running export

 private:
  DataStream *stream;
  DataStream *fstream;  // "Frame" output: decoded frames in GPU-shared memory
  bool exportRunning();
  bool readNext(cv::Mat &bgr, FramePtr &fr, bool may_loop);  // false at the end
  bool seekTo(long n, cv::Mat &bgr, FramePtr &fr);           // read frame n (1-based)
  void publish(const cv::Mat &bgr, const FramePtr &fr, double now);
  void convert(const FramePtr &fr, cv::Mat &bgr);  // GPU frame -> 'video' image (scale, proxy)
  std::atomic<long> req_seek{0};
  std::atomic<long> export_first{0};
  std::atomic<int> req_step{0};
  class VtDecoder *vt = nullptr;  // hardware decoder (null: OpenCV is used)  // a VideoWriter in this pipeline is recording

  std::atomic<long> numframes{0};
  cv::VideoCapture *video;
  std::atomic<double> pos_sec{0};
  std::atomic<long> pos_frame{0};
  std::atomic<long> recorded_seq{0};  // last frame the writer received
  std::atomic<bool> at_end{false};
  std::atomic<bool> exporting{false};
  double pushed_at;  // time of the last push (export timeout)
  double next_due;   // real-time playback: time the next frame is due
  std::atomic<double> src_fps{0};
  std::string playing;
  std::mutex info_mtx;
  std::string range_info;  // source dynamic range for the status line (info_mtx)
  cv::Mat frame;           // must outlive update(): the stream holds a pointer to it
  FramePtr frame_out;      // pushed on fstream (the stream holds a pointer to it)
  FramePtr held_frame;
  cv::Mat held;  // last frame read, re-pushed while paused
  long held_gen = -1;
  bool repushHeld();  // paused: push the held frame again if a refresh was requested

  MODULE_INTERNALS();
};

}  // namespace mantle

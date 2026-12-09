#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

#include "../Module.h"
#include "OpenCVCompat.h"
#include "../Frame.h"

namespace mantle {

class DataStream;
class VideoModule;
class VtEncoder;

/*
 * VideoWriter: records the incoming image stream to a video file.
 * Encoding runs on its own thread; see VideoWriterModule.cpp.
 */
class VideoWriterModule : public Module {
 public:
  VideoWriterModule();
  virtual ~VideoWriterModule();

  virtual void start();
  virtual void stop();
  virtual void update();
  virtual void poll();
  virtual void notifyData(DataStream *stream);
  virtual std::string statusText();
  virtual double progress();
  virtual double processTime();

  void recordChanged();
  bool isRecording() const { return this->recording_flag; }

 private:
  // a queued frame: an image (copied) or a GPU frame (shared, never copied)
  struct Item {
    cv::Mat mat;
    FramePtr frame;
  };
  bool openWriter(const cv::Size &size, bool gpu);  // worker thread; gpu: frames are Frames
  void closeWriter();                               // worker thread
  bool writeFrame(const cv::Mat &frame);            // worker thread
  bool writeItem(const Item &item);                 // worker thread
  void worker();
  void startRecording();
  void stopRecording();
  void finishRecording();  // end of the source video: close the file in the background
  VideoModule *sourceVideo();
  std::string expandFilename() const;
  void findAudioSource();
  void muxAudio();  // worker thread, after closeWriter

  DataStream *input;

  // writer state (worker thread only)
  FILE *pipe;               // ffmpeg + VideoToolbox
  cv::VideoWriter *writer;  // OpenCV (AVFoundation / FFmpeg)
  VtEncoder *vt;            // AVFoundation on GPU frames (no copy)
  cv::Size size;
  std::string path;
  std::string engine;

  // audio pass-through from a Video module (captured at the first frame)
  bool src_checked;
  std::string audio_src;
  double audio_offset;
  double src_fps;
  bool src_loop;

  // frame queue
  std::thread thread;
  std::mutex mtx;
  std::condition_variable cv;
  std::deque<Item> queue;
  bool running;
  bool recording;
  std::atomic<bool> recording_flag{false};  // = recording, readable without the lock
  std::atomic<bool> busy{false};            // worker thread alive (encoding / closing)
  std::atomic<bool> failed_flag{false};
  std::atomic<long> frames_written{0};
  std::atomic<long> frames_dropped{0};
  std::atomic<long> frames_received{0};
  std::atomic<double> encode_time{0};  // average convert + encode time per frame (s), worker thread
  long last_seq{};                     // frame number of the last received frame (export)
  long start_frame;                    // source video frame the recording started at (0-based)
  long total_frames;                   // frames to record (file source), 0 = unknown
  double rec_start;                    // time of the first frame
  std::string last_path;               // shown once the file is closed

  MODULE_INTERNALS();
};

}  // namespace mantle

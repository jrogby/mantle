
#include <algorithm>
#include <sstream>

#include "OpenCVCompat.h"  // OpenCV 5.x headers

#include "VideoModule.h"
#include "InputScale.h"
#include "../DataStream.h"
#include "../Log.h"
#include "../Pipeline.h"
#include "../Utils.h"
#include "VideoWriterModule.h"

namespace mantle {

MODULE_DECLARE(Video, "native",
               "Plays a video file frame by frame as a pipeline source, optionally looping at the end. Output is a 3-channel BGR image.");

static void videoFileChanged(Property *prop, void *inst) {
  VideoModule *m = static_cast<VideoModule *>(inst);
  // switch videos while running (e.g. a file chosen or dropped in the GUI)
  if(m->isStarted()) m->openVideo();
}

VideoModule::VideoModule() : Module(MANTLE_MODULE_OUTPUT) {
  MODULE_INIT();

  this->video = nullptr;
  this->pushed_at = 0;
  this->next_due = 0;
  this->stream = new DataStream("cv::Mat");

  // declare outputs
  this->declareOutput(0, &this->stream, new DataStreamInfo("video", "cv::Mat", "Video frames (3-channel BGR, 8-bit)"));

  // declare properties
  this->properties["filename"] = new Property("", "Path of the video file to play");
  this->properties["filename"]->addCallback(videoFileChanged, this);
  this->properties["loop"] = new Property(
      true, "Restart the video when it reaches the end (never while a VideoWriter records: the recording ends with the video)");
  this->properties["realtime"] = new Property(true,
                                              "Play at the file's frame rate; off = as fast as the pipeline goes. While a VideoWriter "
                                              "records, every frame is processed regardless");
  this->properties["scale"] = inputScaleProperty();
}

VideoModule::~VideoModule() {
  if(this->stream != nullptr) delete this->stream;
}

bool VideoModule::openVideo() {
  if(this->video != nullptr) {
    this->video->release();
    delete this->video;
    this->video = nullptr;
  }

  std::string filename = this->property("filename").asString();
  if(filename.empty()) {
    LOGM(MANTLE_ERROR, "no filename specified for video module");
    this->setError("No video file set");
    return false;
  }

  cv::VideoCapture *v = new cv::VideoCapture(Utils::resolvePath(filename));
  if(!v->isOpened()) {
    LOGM(MANTLE_ERROR, "could not load video: " << filename);
    this->setError("Unable to open video file");
    delete v;
    return false;
  }
  this->video = v;
  this->numframes = static_cast<int>(this->video->get(cv::CAP_PROP_FRAME_COUNT));
  this->src_fps = this->video->get(cv::CAP_PROP_FPS);
  this->pos_sec = 0;
  this->pos_frame = 0;
  this->recorded_seq = 0;
  this->at_end = false;
  this->next_due = 0;
  this->held.release();
  this->playing = filename;
  LOGM(MANTLE_INFO, "playing " << filename);
  return true;
}

void VideoModule::start() {
  LOGM(MANTLE_TRACE, "start video");
  this->openVideo();
  Module::start();
}

void VideoModule::stop() {
  if(this->exporting) {
    Module::export_mode = false;
    this->exporting = false;
  }
  Module::stop();
  if(this->video != nullptr) {
    LOGM(MANTLE_TRACE, "release video");
    this->video->release();
    delete this->video;
    this->video = nullptr;
  }
}

bool VideoModule::exportRunning() {
  Pipeline *pipeline = dynamic_cast<Pipeline *>(this->owner);
  if(pipeline == nullptr) return false;
  for(unsigned int i = 0; i < pipeline->size(); i++) {
    VideoWriterModule *w = dynamic_cast<VideoWriterModule *>(pipeline->getModule(i));
    if(w != nullptr && w->isRecording() && !w->isBypassed()) return true;
  }
  return false;
}

bool VideoModule::repushHeld() {
  if(this->held.empty() || this->held_gen == Module::refresh_gen) return false;
  this->held_gen = Module::refresh_gen;
  // a copy: downstream modules must not change the held frame
  this->stream->lock();
  this->frame = this->held.clone();
  this->stream->unlock();
  Module::setCurrentSeq(this->pos_frame);
  this->stream->push(&this->frame);
  return true;
}

void VideoModule::update() {
  if(Module::paused && this->video != nullptr) {
    double now = Utils::time();
    this->pushed_at = now;  // no export timeout while paused
    this->next_due = now;   // resume without catching up
    if(!this->repushHeld()) this->statsNoFrame();
    return;
  }
  if(this->video == nullptr || this->at_end) {
    this->statsNoFrame();  // no (valid) file, or played to the end
    return;
  }

  double now = Utils::time();
  bool paced = this->exportRunning();
  if(paced && !this->exporting) {
    // export starts: frame numbers restart, every frame gets processed
    this->recorded_seq = this->pos_frame.load();
    Module::export_epoch++;
    Module::export_mode = true;
  } else if(!paced && this->exporting)
    Module::export_mode = false;
  this->exporting = paced;
  if(paced) {
    // export: the pipeline itself holds the next frame back until the
    // first module took the previous one (Module::runUpdate); here the
    // number of frames between this source and the writer is bounded
    const long depth = 8;
    if(this->pos_frame - this->recorded_seq >= depth) {
      // safety net if no frame reaches the writer (e.g. it is not
      // connected downstream); the first frames wait for models to load
      double limit = this->recorded_seq <= 0 ? 120 : 20;
      if(now - this->pushed_at < limit) {
        this->statsNoFrame();
        return;
      }
      LOGM(MANTLE_WARNING, "frame " << this->recorded_seq + 1 << " did not reach the VideoWriter within " << limit << " s, continuing");
      this->recorded_seq = this->pos_frame.load();
    }
  } else if(this->property("realtime").asBool() && this->src_fps > 0 && this->src_fps <= 1000) {
    if(now < this->next_due) {
      this->statsNoFrame();
      return;
    }
    // next frame one period later; after a stall, don't race to catch up
    this->next_due = std::max(this->next_due + 1.0 / this->src_fps, now - 0.1);
  }

  cv::Mat captured;
  bool ok = this->video->read(captured) && !captured.empty();
  if(!ok && !paced && this->property("loop").asBool() && this->pos_frame > 0) {
    this->video->set(cv::CAP_PROP_POS_FRAMES, 0);
    ok = this->video->read(captured) && !captured.empty();
  }
  if(!ok) {
    LOGM(MANTLE_INFO, "end of video " << this->playing << " (" << this->pos_frame << " frames)");
    this->at_end = true;
    this->statsNoFrame();
    return;
  }

  this->pos_sec = this->video->get(cv::CAP_PROP_POS_MSEC) / 1000.0;
  this->pos_frame = (long)this->video->get(cv::CAP_PROP_POS_FRAMES);
  inputScale(captured, captured, inputScaleFactor(this->property("scale").asString()));
  // swap in the new frame under the stream lock so readers never see a half-updated Mat
  this->stream->lock();
  this->frame = captured;
  this->stream->unlock();
  this->held = captured;
  this->held_gen = Module::refresh_gen;
  this->pushed_at = now;
  Module::setCurrentSeq(this->pos_frame);  // frame number carried by the push
  this->stream->push(&this->frame);
}

std::string VideoModule::statusText() {
  if(this->video == nullptr) return "";
  std::ostringstream oss;
  if(Module::paused)
    oss << "paused · ";
  else if(this->at_end)
    oss << "ended · ";
  else if(this->exporting)
    oss << "export · ";
  oss << "frame " << this->pos_frame;
  if(this->numframes > 0) oss << " / " << this->numframes;
  return oss.str();
}

double VideoModule::progress() {
  if(this->video == nullptr || this->numframes <= 0) return -1;
  return std::min(1.0, (double)this->pos_frame / (double)this->numframes);
}

void VideoModule::poll() {
  this->notifyUpdate();
  Module::poll();
}

}  // namespace mantle

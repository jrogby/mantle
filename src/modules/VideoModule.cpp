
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
#include "VtDecoder.h"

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
  this->fstream = new DataStream("Frame");

  // declare outputs
  this->declareOutput(0, &this->stream, new DataStreamInfo("video", "cv::Mat", "Video frames (3-channel BGR, 8-bit)"));
  this->declareOutput(1, &this->fstream,
                      new DataStreamInfo("frame", "Frame",
                                         "Decoded frames in GPU memory (NV12, no copy; decoder = videotoolbox only). The 'video' "
                                         "output is only converted when something is connected to it"));

  // declare properties
  this->properties["filename"] = new Property("", "Path of the video file to play");
  this->properties["filename"]->addCallback(videoFileChanged, this);
  this->properties["loop"] = new Property(
      true, "Restart the video when it reaches the end (never while a VideoWriter records: the recording ends with the video)");
  this->properties["realtime"] = new Property(true,
                                              "Play at the file's frame rate; off = as fast as the pipeline goes. While a VideoWriter "
                                              "records, every frame is processed regardless");
  this->properties["speed"] = new Property("1",
                                           "Playback speed when realtime is on: below 1 = slow motion (e.g. 0.25 to inspect "
                                           "flicker and edges frame by frame), above 1 = faster");
  this->properties["speed"]->setChoices("0.1;0.25;0.5;1;2");
  this->properties["scale"] = inputScaleProperty();
  this->properties["proxy"] = new Property("off",
                                           "Cap the longest side of the 'video' image (the GPU 'frame' output stays full size): process a "
                                           "proxy, then put the result back at full resolution with ProxyComposite. Smaller sources are "
                                           "not changed");
  this->properties["proxy"]->setChoices("off;3840;2560;1920");
  this->properties["decoder"] = new Property("videotoolbox",
                                             "videotoolbox = Apple hardware decoder, frames stay in GPU memory and are converted/scaled "
                                             "on the GPU (8K capable, almost no CPU); opencv = FFmpeg software decoding on the CPU");
  this->properties["decoder"]->setChoices("videotoolbox;opencv");
  this->properties["decoder"]->addCallback(videoFileChanged, this);
}

VideoModule::~VideoModule() {
  delete this->vt;
  if(this->stream != nullptr) delete this->stream;
  if(this->fstream != nullptr) delete this->fstream;
}

bool VideoModule::openVideo() {
  if(this->video != nullptr) {
    this->video->release();
    delete this->video;
    this->video = nullptr;
  }
  delete this->vt;
  this->vt = nullptr;

  std::string filename = this->property("filename").asString();
  if(filename.empty()) {
    LOGM(MANTLE_ERROR, "no filename specified for video module");
    this->setError("No video file set");
    return false;
  }

  std::string path = Utils::resolvePath(filename);
  if(this->property("decoder").asString() == "videotoolbox") {
    VtDecoder *d = new VtDecoder();
    if(d->open(path)) {
      this->vt = d;
      this->numframes = d->frameCount();
      this->src_fps = d->fps();
      LOGM(MANTLE_INFO, "hardware decoding " << d->width() << "x" << d->height() << " @ " << d->fps() << " fps");
    } else {
      LOGM(MANTLE_WARNING, "hardware decoder cannot play " << filename << " (" << d->error() << "): using OpenCV");
      delete d;
    }
  }
  if(this->vt == nullptr) {
    cv::VideoCapture *v = new cv::VideoCapture(path);
    if(!v->isOpened()) {
      LOGM(MANTLE_ERROR, "could not load video: " << filename);
      this->setError("Unable to open video file " + filename);
      delete v;
      return false;
    }
    this->video = v;
    this->numframes = static_cast<int>(this->video->get(cv::CAP_PROP_FRAME_COUNT));
    this->src_fps = this->video->get(cv::CAP_PROP_FPS);
  }
  this->pos_sec = 0;
  this->pos_frame = 0;
  this->recorded_seq = 0;
  this->at_end = false;
  this->next_due = 0;
  this->held.release();
  this->held_frame.reset();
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
  delete this->vt;
  this->vt = nullptr;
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
  if((this->held.empty() && !this->held_frame) || this->held_gen == Module::refresh_gen) return false;
  this->held_gen = Module::refresh_gen;
  Module::setCurrentSeq(this->pos_frame);
  if(!this->held.empty()) {
    // a copy: downstream modules must not change the held frame
    this->stream->lock();
    this->frame = this->held.clone();
    this->stream->unlock();
    this->stream->push(&this->frame);
  }
  if(this->held_frame) {
    this->fstream->lock();
    this->frame_out = this->held_frame;
    this->fstream->unlock();
    this->fstream->push(&this->frame_out);
  }
  return true;
}

bool VideoModule::readNext(cv::Mat &bgr, FramePtr &fr, bool may_loop) {
  double scale = inputScaleFactor(this->property("scale").asString());
  int proxy = atoi(this->property("proxy").asString().c_str());  // "off" -> 0
  if(this->vt != nullptr) {
    fr = this->vt->read();
    if(!fr && may_loop && this->pos_frame > 0 && this->vt->rewind()) {
      this->pos_frame = 0;
      fr = this->vt->read();
    }
    if(!fr) return false;
    this->pos_sec = fr->pts();
    this->pos_frame++;
    // convert only for consumers of the cv::Mat output (one GPU pass, scale included)
    if(this->stream->getObserverCount() > 0) {
      if(proxy > 0) scale = std::min(scale, (double)proxy / std::max(fr->width(), fr->height()));
      bgr = fr->bgr(scale);
      if(bgr.empty()) this->setError("GPU frame conversion failed");
    }
    return true;
  }
  bool ok = this->video->read(bgr) && !bgr.empty();
  if(!ok && may_loop && this->pos_frame > 0) {
    this->video->set(cv::CAP_PROP_POS_FRAMES, 0);
    ok = this->video->read(bgr) && !bgr.empty();
  }
  if(!ok) return false;
  this->pos_sec = this->video->get(cv::CAP_PROP_POS_MSEC) / 1000.0;
  this->pos_frame = (long)this->video->get(cv::CAP_PROP_POS_FRAMES);
  if(proxy > 0) scale = std::min(scale, (double)proxy / std::max(bgr.cols, bgr.rows));
  inputScale(bgr, bgr, scale);
  return true;
}

void VideoModule::update() {
  bool open = this->video != nullptr || this->vt != nullptr;
  if(Module::paused && open) {
    double now = Utils::time();
    this->pushed_at = now;  // no export timeout while paused
    this->next_due = now;   // resume without catching up
    if(!this->repushHeld()) this->statsNoFrame();
    return;
  }
  if(!open || this->at_end) {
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
    double speed = atof(this->property("speed").asString().c_str());
    if(!(speed > 0)) speed = 1;
    this->next_due = std::max(this->next_due + 1.0 / (this->src_fps * speed), now - 0.1);
  }

  cv::Mat captured;
  FramePtr fr;
  bool ok = this->readNext(captured, fr, !paced && this->property("loop").asBool());
  if(!ok) {
    LOGM(MANTLE_INFO, "end of video " << this->playing << " (" << this->pos_frame << " frames)");
    this->at_end = true;
    this->statsNoFrame();
    return;
  }

  // swap in the new frame under the stream lock so readers never see a half-updated Mat
  this->stream->lock();
  this->frame = captured;
  this->stream->unlock();
  this->held = captured;
  this->held_frame = fr;
  this->held_gen = Module::refresh_gen;
  this->pushed_at = now;
  Module::setCurrentSeq(this->pos_frame);  // frame number carried by the push
  if(!captured.empty()) this->stream->push(&this->frame);
  if(fr) {
    this->fstream->lock();
    this->frame_out = fr;
    this->fstream->unlock();
    this->fstream->push(&this->frame_out);
  }
}

std::string VideoModule::statusText() {
  if(this->video == nullptr && this->vt == nullptr) return "";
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
  if((this->video == nullptr && this->vt == nullptr) || this->numframes <= 0) return -1;
  return std::min(1.0, (double)this->pos_frame / (double)this->numframes);
}

void VideoModule::poll() {
  this->notifyUpdate();
  Module::poll();
}

}  // namespace mantle

/*
 * VideoWriter: records the incoming image stream to a video file.
 *
 * Codecs ('codec' property; 1080p throughput piped to ffmpeg on an M3 Max):
 *   h264, hevc  VideoToolbox hardware encoders (~250 fps), 'bitrate' honoured
 *   prores      VideoToolbox ProRes ('prores_profile': proxy .. 4444, ~250 fps)
 *   mjpeg       Motion JPEG, intra-only, quick to scrub/edit (~350 fps)
 *   utvideo     lossless, fast (~270 fps), large files
 *   ffv1        lossless, smaller files, more CPU (~290 fps)
 *   raw         uncompressed BGR, no encoding at all (~330 fps, limited by the
 *               disk: ~6 MB per 1080p frame)
 * The container follows the codec: a filename extension the codec cannot be
 * stored in is replaced (.mp4 for H.264/HEVC, .mov for ProRes/MJPEG/UtVideo/
 * raw, .mkv for FFV1).
 *
 * GPU frames (input type Frame, e.g. Video's 'frame' output or GpuTransform)
 * are handed to VideoToolbox through AVAssetWriter for h264, hevc and prores:
 * no copy and no CPU colour conversion (VtEncoder). Other codecs get them
 * converted to images on the GPU.
 *
 * Encoders for h264/hevc ('encoder' property; the other codecs always use ffmpeg):
 *   videotoolbox  frames are piped to ffmpeg using the VideoToolbox hardware
 *                 encoders. Needs ffmpeg.
 *   avfoundation  OpenCV's AVFoundation writer (AVAssetWriter, also hardware
 *                 encoded on Apple silicon).
 *   software      OpenCV's FFmpeg writer (CPU), portable fallback.
 * If the chosen encoder cannot be opened the next one in that order is tried.
 *
 * Frames are copied into a small queue and encoded on a worker thread, so the
 * pipeline never waits for the encoder; when the queue is full, frames are
 * dropped (and counted). The output size is fixed by the first frame (rounded
 * down to even); later frames of another size are resized to it.
 *
 * 'filename' is passed through strftime, so the default writes a new
 * timestamped file per recording.
 *
 * Sound: when the pipeline plays a video file (Video module) that has an audio
 * track and 'audio' is on (default), the recording gets that sound: once the
 * file is closed, ffmpeg muxes the source's audio, starting at the position
 * the video was at when recording began, into it (video copied, audio AAC).
 * With 'fps' set to 0 the source frame rate is used, which keeps picture and
 * sound in sync; for a file source frames are never dropped (the pipeline
 * waits for the encoder instead). Toggling 'record' while running closes the
 * file and starts a new one.
 */

#include <cassert>
#include <csignal>
#include <sstream>
#include <ctime>
#include <sys/stat.h>
#include <unistd.h>

#include "VideoWriterModule.h"
#include "../DataStream.h"
#include "../Log.h"
#include "../Pipeline.h"
#include "../Utils.h"
#include "VideoModule.h"
#include "VtEncoder.h"

namespace mantle {

MODULE_DECLARE(VideoWriter, "native",
               "Records the incoming image to a video file (H.264, HEVC or ProRes). Uses the Apple VideoToolbox hardware encoders via "
               "ffmpeg, or AVFoundation; encoding runs on its own thread so the pipeline is not slowed down.");

static void recordChangedCallback(Property *prop, void *inst) { static_cast<VideoWriterModule *>(inst)->recordChanged(); }

VideoWriterModule::VideoWriterModule() : Module(MANTLE_MODULE_INPUT) {
  MODULE_INIT();

  this->input = nullptr;
  this->pipe = nullptr;
  this->writer = nullptr;
  this->vt = nullptr;
  this->running = false;
  this->recording = false;
  this->start_frame = 0;
  this->total_frames = 0;
  this->rec_start = 0;
  this->src_checked = false;
  this->audio_offset = 0;
  this->src_fps = 0;
  this->src_loop = false;

  this->declareInput(0, &this->input,
                     new DataStreamInfo("image", "cv::Mat,Frame",
                                        "Image to record (color or grayscale), or GPU frames: those are encoded by VideoToolbox "
                                        "without any copy (h264, hevc, prores)"));

  this->properties["filename"] = new Property("recordings/mantle-%Y%m%d-%H%M%S.mp4",
                                              "Output file; strftime codes (%Y%m%d-%H%M%S...) are expanded when a recording starts. The "
                                              "extension is changed when the codec needs another container");
  this->properties["record"] = new Property(true, "Record while the pipeline runs; toggling it while running starts a new file");
  this->properties["record"]->addCallback(recordChangedCallback, this);
  // bypass closes the file; un-bypass starts a new one (like toggling 'record')
  this->properties["bypass"]->addCallback(recordChangedCallback, this);
  this->properties["encoder"] = new Property("videotoolbox",
                                             "For h264/hevc: videotoolbox = ffmpeg + Apple hardware encoder, avfoundation = AVAssetWriter "
                                             "(hardware), software = OpenCV FFmpeg (CPU). Other codecs always use ffmpeg");
  this->properties["encoder"]->setChoices("videotoolbox;avfoundation;software");
  this->properties["codec"] =
      new Property("h264",
                   "h264/hevc = small files (hardware; h264 up to 4096x2304, larger frames are recorded as hevc), prores = editing "
                   "(hardware), mjpeg = fast intra-only, utvideo = lossless + fast, ffv1 = "
                   "lossless + smaller, raw = uncompressed (fastest, ~6 MB per 1080p frame). The file extension is adapted to the codec");
  this->properties["codec"]->setChoices("h264;hevc;prores;mjpeg;utvideo;ffv1;raw");
  this->properties["prores_profile"] = new Property("standard", "ProRes flavour: proxy < lt < standard < hq < 4444 (quality and size)");
  this->properties["prores_profile"]->setChoices("proxy;lt;standard;hq;4444");
  this->properties["fps"] = new Property(0.0, "Frame rate written to the file; 0 = the source video's rate (30 for cameras)");
  this->properties["fps"]->setMin(0);
  this->properties["fps"]->setMax(240);
  this->properties["bitrate"] = new Property(12000, "Target bitrate in kbit/s (h264/hevc)");
  this->properties["bitrate"]->setMin(500);
  this->properties["bitrate"]->setMax(200000);
  this->properties["audio"] = new Property(true, "Copy the sound of the source video file (Video module) into the recording");
  this->properties["queue"] = new Property(8, "Max frames waiting for the encoder before frames are dropped");
  this->properties["queue"]->setMin(1);
  this->properties["queue"]->setMax(120);
}

VideoWriterModule::~VideoWriterModule() { this->stopRecording(); }

void VideoWriterModule::start() {
  Module::start();
  if(this->property("record").asBool() && !this->property("bypass").asBool()) this->startRecording();
}

void VideoWriterModule::stop() {
  this->stopRecording();
  Module::stop();
}

void VideoWriterModule::update() {
  // frames are queued in notifyData(); update() only runs per received
  // frame so the module gets frame statistics like the others
}

VideoModule *VideoWriterModule::sourceVideo() {
  Pipeline *pipeline = dynamic_cast<Pipeline *>(this->owner);
  if(pipeline == nullptr) return nullptr;
  for(unsigned int i = 0; i < pipeline->size(); i++) {
    VideoModule *v = dynamic_cast<VideoModule *>(pipeline->getModule(i));
    if(v != nullptr && !v->playingFile().empty()) return v;
  }
  return nullptr;
}

void VideoWriterModule::poll() {
  Module::poll();
  // the source video played to the end: everything is queued, close the file
  if(this->recording_flag && this->frames_received > 0) {
    VideoModule *v = this->sourceVideo();
    if(v != nullptr && v->ended() && v->allRecorded()) {
      LOGM(MANTLE_INFO, "source video ended, finishing " << this->path);
      this->finishRecording();
    }
  }
}

std::string VideoWriterModule::statusText() {
  std::ostringstream oss;
  long n = this->frames_received;
  if(this->failed_flag) return "failed, see log";
  if(this->recording_flag) {
    if(n == 0) return "REC waiting for frames";
    double elapsed = Utils::time() - this->rec_start;
    double fps = elapsed > 0.5 ? (n - 1) / elapsed : 0;
    oss << "REC " << n;
    if(this->total_frames > 0) {
      oss << " / " << this->total_frames << " · " << (int)(100.0 * n / this->total_frames) << "%";
      if(fps > 0) {
        long eta = (long)((this->total_frames - n) / fps);
        char buf[32];
        snprintf(buf, sizeof(buf), " · ETA %ld:%02ld", eta / 60, eta % 60);
        oss << buf;
      }
    } else
      oss << " frames";
    if(this->frames_dropped > 0) oss << " · " << this->frames_dropped << " dropped";
    return oss.str();
  }
  if(this->busy) return "writing file…";
  std::string saved;
  {
    std::lock_guard<std::mutex> lk(this->mtx);
    saved = this->last_path;
  }
  if(!saved.empty()) {
    size_t slash = saved.rfind('/');
    oss << "saved " << (slash == std::string::npos ? saved : saved.substr(slash + 1)) << " (" << this->frames_written << " frames)";
    return oss.str();
  }
  return "";
}

double VideoWriterModule::processTime() {
  // the work happens on the worker thread: frame conversion + encoding
  // (including waiting for ffmpeg when the encoder can't keep up)
  return this->stats.average_process_time + this->encode_time;
}

double VideoWriterModule::progress() {
  if(this->total_frames <= 0 || this->frames_received == 0) return -1;
  if(!this->recording_flag && !this->busy) return 1;
  return std::min(1.0, (double)this->frames_received / (double)this->total_frames);
}

void VideoWriterModule::recordChanged() {
  if(!this->isStarted()) return;
  this->stopRecording();
  if(this->property("record").asBool() && !this->property("bypass").asBool()) this->startRecording();
}

void VideoWriterModule::startRecording() {
  if(this->thread.joinable()) {
    if(this->running) return;
    this->thread.join();  // previous recording finished at the end of the video
  }
  {
    std::lock_guard<std::mutex> lk(this->mtx);
    this->queue.clear();
    this->running = true;
    this->recording = true;
    this->recording_flag = true;
    this->failed_flag = false;
    this->busy = true;
    this->frames_written = 0;
    this->frames_dropped = 0;
    this->frames_received = 0;
    this->last_seq = 0;
    this->encode_time = 0;
    this->total_frames = 0;
    this->start_frame = 0;
    this->last_path.clear();
    this->src_checked = false;
    this->audio_src.clear();
  }
  this->thread = std::thread(&VideoWriterModule::worker, this);
}

void VideoWriterModule::finishRecording() {
  {
    std::lock_guard<std::mutex> lk(this->mtx);
    this->recording = false;
    this->recording_flag = false;
    this->running = false;  // the worker drains the queue, then closes the file
  }
  this->cv.notify_all();
}

void VideoWriterModule::stopRecording() {
  // frames already queued are still written: the file ends at the last frame
  this->finishRecording();
  if(this->thread.joinable()) this->thread.join();
}

void VideoWriterModule::notifyData(DataStream *input) {
  assert(input == this->input);
  {
    std::lock_guard<std::mutex> lk(this->mtx);
    if(!this->recording) return;
  }
  VideoModule *video = this->sourceVideo();
  long seq = this->input->getSeq();                                        // = source video frame index (1-based)
  if(video != nullptr && Module::paused && !video->isExporting()) return;  // browsing while paused: not recorded
  if(video != nullptr && video->hasRange() &&
     (!video->isExporting() || (seq > 0 && (seq < video->exportFirst() || seq > video->outFrame()))))
    return;  // recording a range: only its frames (not those still in flight from before)
  if(!this->src_checked) {
    // the worker reads these only after this frame is queued
    this->findAudioSource();
    // the source may be a few frames ahead of this frame: start the sound at this frame
    if(seq > 0 && this->src_fps > 0 && !this->audio_src.empty()) this->audio_offset = (seq - 1) / this->src_fps;
    this->src_checked = true;
    this->rec_start = Utils::time();
    // frame numbers are the source video's frame index (1-based)
    this->start_frame = seq > 0 ? seq - 1 : video != nullptr ? std::max(0L, video->framePos() - 1) : 0;
    long last = video != nullptr ? (video->hasRange() ? video->outFrame() : video->frameCount()) : 0;
    this->total_frames = last > 0 ? std::max(1L, last - this->start_frame) : 0;
    LOGM(MANTLE_INFO, "recording starts at frame " << seq);
  }

  Item frame;
  this->input->lock();
  if(this->input->getFormat() == "Frame") {
    if(this->input->getData() != nullptr) frame.frame = *static_cast<FramePtr *>(this->input->getData());  // shared, no copy
  } else {
    cv::Mat *src = static_cast<cv::Mat *>(this->input->getData());
    if(src != nullptr && !src->empty()) frame.mat = src->clone();
  }
  this->input->unlock();
  if(Module::export_mode && this->last_seq > 0 && seq != this->last_seq + 1)
    LOGM(MANTLE_WARNING,
         "export: frame " << seq << " follows frame " << this->last_seq << (seq <= this->last_seq ? " (repeated)" : " (frames missing)"));
  if(seq > 0) this->last_seq = seq;
  if(frame.mat.empty() && !frame.frame) {
    if(video != nullptr) video->frameRecorded(seq);
    return;
  }

  size_t max = (size_t)std::max(1, (int)this->property("queue").asInteger());
  {
    std::unique_lock<std::mutex> lk(this->mtx);
    if(this->src_fps > 0) {
      // file source: nothing is lost by waiting, and a dropped frame
      // would put the copied sound out of sync
      this->cv.wait(lk, [&] { return !this->recording || this->queue.size() < max; });
    }
    if(this->recording) {
      if(this->queue.size() >= max)
        this->frames_dropped++;
      else {
        this->queue.push_back(frame);
        this->frames_received++;
      }
    }
  }
  this->cv.notify_one();
  // export: the source may read its next frame now
  if(video != nullptr) video->frameRecorded(seq);
  this->notifyUpdate();
}

void VideoWriterModule::worker() {
  bool failed = false;
  for(;;) {
    Item frame;
    {
      std::unique_lock<std::mutex> lk(this->mtx);
      this->cv.wait(lk, [this] { return !this->running || !this->queue.empty(); });
      if(this->queue.empty()) break;  // stopped and drained
      frame = this->queue.front();
      this->queue.pop_front();
    }
    this->cv.notify_all();  // room in the queue
    if(failed) continue;
    if(this->pipe == nullptr && this->writer == nullptr && this->vt == nullptr) {
      cv::Size full = frame.frame ? cv::Size(frame.frame->width(), frame.frame->height()) : frame.mat.size();
      cv::Size sz(full.width & ~1, full.height & ~1);
      if(sz.width < 2 || sz.height < 2 || !this->openWriter(sz, (bool)frame.frame)) {
        failed = true;
        this->failed_flag = true;
        std::lock_guard<std::mutex> lk(this->mtx);
        this->recording = false;
        this->recording_flag = false;
        this->queue.clear();
        continue;
      }
    }
    double t0 = Utils::time();
    bool ok = this->writeItem(frame);
    double dt = Utils::time() - t0;
    // smoothed over ~1 s of frames, like the other modules' 1 s averages
    double prev = this->encode_time;
    this->encode_time = prev > 0 ? prev * 0.95 + dt * 0.05 : dt;
    if(!ok) {
      LOGM(MANTLE_ERROR, "write failed, recording stopped: " << this->path);
      this->setError("Video write failed");
      failed = true;
      this->failed_flag = true;
      std::lock_guard<std::mutex> lk(this->mtx);
      this->recording = false;
      this->recording_flag = false;
      this->queue.clear();
      continue;
    }
    this->frames_written++;
  }
  bool had = this->frames_written > 0;
  this->closeWriter();
  if(had && !failed) this->muxAudio();
  if(had && !failed) {
    std::lock_guard<std::mutex> lk(this->mtx);
    this->last_path = this->path;
  }
  this->busy = false;
}

// The Video module feeding this pipeline, if any: its file, the position the
// recording starts at and its frame rate.
void VideoWriterModule::findAudioSource() {
  this->audio_src.clear();
  this->src_fps = 0;
  Pipeline *pipeline = dynamic_cast<Pipeline *>(this->owner);
  if(pipeline == nullptr) return;
  for(unsigned int i = 0; i < pipeline->size(); i++) {
    VideoModule *v = dynamic_cast<VideoModule *>(pipeline->getModule(i));
    if(v == nullptr || v->playingFile().empty()) continue;
    this->src_fps = v->sourceFps();
    this->src_loop = false;  // the video does not loop while recording
    if(this->property("audio").asBool()) {
      this->audio_src = v->playingFile();
      this->audio_offset = std::max(0.0, v->positionSeconds());
    }
    return;
  }
}

static std::string findFfmpeg();
static std::string shellQuote(const std::string &s);

static bool hasAudio(const std::string &ffmpeg, const std::string &file) {
  std::string probe = ffmpeg.substr(0, ffmpeg.rfind('/') + 1) + "ffprobe";
  if(access(probe.c_str(), X_OK) != 0) return true;  // cannot tell: let the optional map in muxAudio decide
  std::string cmd = probe + " -v error -select_streams a -show_entries stream=index -of csv=p=0 " + shellQuote(file) + " 2>/dev/null";
  FILE *p = popen(cmd.c_str(), "r");
  if(p == nullptr) return true;
  char buf[64];
  bool any = fgets(buf, sizeof(buf), p) != nullptr;
  pclose(p);
  return any;
}

void VideoWriterModule::muxAudio() {
  if(this->audio_src.empty() || this->path.empty()) return;
  std::string ffmpeg = findFfmpeg();
  if(ffmpeg.empty()) {
    LOGM(MANTLE_WARNING, "recording has no sound: adding audio needs ffmpeg (brew install ffmpeg)");
    return;
  }
  if(!hasAudio(ffmpeg, this->audio_src)) return;  // silent source

  size_t dot = this->path.rfind('.');
  size_t slash = this->path.rfind('/');
  std::string tmp = (dot != std::string::npos && (slash == std::string::npos || dot > slash))
                        ? this->path.substr(0, dot) + ".with-audio" + this->path.substr(dot)
                        : this->path + ".with-audio.mp4";

  std::ostringstream cmd;
  cmd << ffmpeg << " -hide_banner -loglevel error -nostdin -y"
      << " -i " << shellQuote(this->path);
  if(this->src_loop) cmd << " -stream_loop -1";
  cmd << " -ss " << this->audio_offset << " -i " << shellQuote(this->audio_src)
      << " -map 0:v:0 -map '1:a:0?' -c:v copy -c:a aac -b:a 192k -shortest"
      << " " << shellQuote(tmp);
  int rc = system(cmd.str().c_str());
  if(rc != 0) {
    unlink(tmp.c_str());
    LOGM(MANTLE_WARNING, "unable to add sound from " << this->audio_src << " (ffmpeg status " << rc << ")");
    return;
  }
  if(rename(tmp.c_str(), this->path.c_str()) != 0) {
    unlink(tmp.c_str());
    LOGM(MANTLE_WARNING, "unable to replace " << this->path << " with the version with sound");
    return;
  }
  LOGM(MANTLE_INFO, "added sound from " << this->audio_src << " (from " << this->audio_offset << " s) to " << this->path);
}

std::string VideoWriterModule::expandFilename() const {
  std::string fmt = const_cast<VideoWriterModule *>(this)->property("filename").asString();
  if(fmt.empty()) fmt = "recordings/mantle-%Y%m%d-%H%M%S.mp4";
  char buf[1024];
  time_t now = time(nullptr);
  struct tm tmv{};
  localtime_r(&now, &tmv);
  if(strftime(buf, sizeof(buf), fmt.c_str(), &tmv) == 0) return fmt;
  return buf;
}

static void makeParentDirs(const std::string &path) {
  for(size_t i = 1; i < path.size(); i++) {
    if(path[i] == '/') mkdir(path.substr(0, i).c_str(), 0755);
  }
}

static std::string shellQuote(const std::string &s) {
  std::string out = "'";
  for(char c : s) {
    if(c == '\'')
      out += "'\\''";
    else
      out += c;
  }
  return out + "'";
}

static std::string findFfmpeg() {
  const char *candidates[] = {"/opt/homebrew/bin/ffmpeg", "/usr/local/bin/ffmpeg", "/usr/bin/ffmpeg"};
  for(const char *c : candidates) {
    if(access(c, X_OK) == 0) return c;
  }
  return "";
}

// Containers each codec can be written to (first = default)
static std::string fixContainer(const std::string &path, const std::string &codec) {
  std::vector<std::string> ok;
  if(codec == "h264" || codec == "hevc")
    ok = {"mp4", "mov", "m4v", "mkv"};
  else if(codec == "ffv1")
    ok = {"mkv", "avi"};
  else  // prores, mjpeg, utvideo, raw
    ok = {"mov", "mkv", "avi"};
  size_t dot = path.rfind('.');
  size_t slash = path.rfind('/');
  bool has_ext = dot != std::string::npos && (slash == std::string::npos || dot > slash);
  std::string ext = has_ext ? path.substr(dot + 1) : "";
  for(char &c : ext) c = (char)tolower(c);
  for(const std::string &e : ok) {
    if(e == ext) return path;
  }
  return (has_ext ? path.substr(0, dot) : path) + "." + ok[0];
}

bool VideoWriterModule::openWriter(const cv::Size &sz, bool gpu) {
  std::string encoder = this->property("encoder").asString();
  std::string codec = this->property("codec").asString();
  // H.264 (level 5.2) stops at 4096x2304; the hardware encoder refuses larger
  // frames (e.g. 4320x2160 VR): HEVC handles up to 8K
  if(codec == "h264" && (sz.width > 4096 || sz.height > 2304)) {
    LOGM(MANTLE_WARNING, "h264 cannot encode " << sz.width << "x" << sz.height << " (max 4096x2304): recording hevc instead");
    codec = "hevc";
  }

  this->size = sz;
  std::string wanted = this->expandFilename();
  this->path = fixContainer(wanted, codec);
  if(this->path != wanted) LOGM(MANTLE_INFO, codec << " cannot be stored in " << wanted << ", writing " << this->path);
  makeParentDirs(this->path);
  double fps = this->property("fps").asDouble();
  if(fps <= 0) fps = this->src_fps > 0 && this->src_fps <= 240 ? this->src_fps : 30;
  int bitrate = (int)this->property("bitrate").asInteger();

  if(gpu && vtEncoderCodec(codec)) {
    // GPU frames: straight to VideoToolbox, no copy, no CPU conversion
    VtEncoder *e = new VtEncoder();
    if(e->open(this->path, sz.width, sz.height, fps, codec, bitrate, this->property("prores_profile").asString())) {
      this->vt = e;
      this->engine = "VideoToolbox " + codec + " (GPU frames, no copy)";
      LOGM(MANTLE_INFO,
           "recording " << sz.width << "x" << sz.height << " @ " << fps << " fps to " << this->path << " (" << this->engine << ")");
      return true;
    }
    LOGM(MANTLE_WARNING, "VideoToolbox cannot record GPU frames (" << e->error() << "): converting them to images");
    delete e;
  }

  // try the chosen encoder first, then the others; only h264/hevc have
  // alternatives to ffmpeg
  std::vector<std::string> order;
  if(codec != "h264" && codec != "hevc") encoder = "videotoolbox";
  order.push_back(encoder);
  for(const char *e : {"videotoolbox", "avfoundation", "software"}) {
    if(encoder != e && (codec == "h264" || codec == "hevc")) order.push_back(e);
  }

  for(const std::string &e : order) {
    if(e == "videotoolbox") {
      std::string ffmpeg = findFfmpeg();
      if(ffmpeg.empty()) {
        LOGM(MANTLE_WARNING, "videotoolbox encoder needs ffmpeg (brew install ffmpeg)");
        continue;
      }
      std::ostringstream cmd;
      cmd << ffmpeg << " -hide_banner -loglevel error -nostdin -y"
          << " -f rawvideo -pix_fmt bgr24 -s " << sz.width << "x" << sz.height << " -r " << fps << " -i -";
      std::string vcodec;
      if(codec == "prores") {
        vcodec = "prores_videotoolbox";
        std::string profile = this->property("prores_profile").asString();
        if(profile != "proxy" && profile != "lt" && profile != "hq" && profile != "4444") profile = "standard";
        cmd << " -c:v " << vcodec << " -profile:v " << profile;
      } else if(codec == "mjpeg") {
        vcodec = "mjpeg";
        cmd << " -c:v mjpeg -q:v 3 -pix_fmt yuvj420p";
      } else if(codec == "utvideo") {
        vcodec = "utvideo";
        cmd << " -c:v utvideo";  // lossless RGB
      } else if(codec == "ffv1") {
        vcodec = "ffv1";
        cmd << " -c:v ffv1 -level 3 -slices 24 -threads 0";
      } else if(codec == "raw") {
        vcodec = "rawvideo";
        cmd << " -c:v rawvideo";  // the frames as they are
      } else {
        // no -realtime: it caps VideoToolbox at ~90 fps (1080p)
        vcodec = codec == "hevc" ? "hevc_videotoolbox" : "h264_videotoolbox";
        cmd << " -c:v " << vcodec << " -b:v " << bitrate << "k -pix_fmt yuv420p";
        if(codec == "hevc") cmd << " -tag:v hvc1";  // QuickTime-playable HEVC
      }
      cmd << " " << shellQuote(this->path);
      // a dead ffmpeg must give EPIPE on write, not kill the process
      signal(SIGPIPE, SIG_IGN);
      this->pipe = popen(cmd.str().c_str(), "w");
      if(this->pipe == nullptr) {
        LOGM(MANTLE_WARNING, "unable to start ffmpeg: " << cmd.str());
        continue;
      }
      setvbuf(this->pipe, nullptr, _IOFBF, 1 << 20);  // fewer, larger writes to ffmpeg
      this->engine = "ffmpeg " + vcodec;
    } else {
      int api = e == "avfoundation" ? cv::CAP_AVFOUNDATION : cv::CAP_FFMPEG;
      std::vector<std::string> fourccs;
      if(codec == "hevc")
        fourccs = {"hvc1", "hev1"};
      else
        fourccs = {"avc1", "mp4v"};
      for(const std::string &f : fourccs) {
        cv::VideoWriter *w = new cv::VideoWriter();
        bool ok = false;
        try {
          ok = w->open(this->path, api, cv::VideoWriter::fourcc(f[0], f[1], f[2], f[3]), fps, sz, true);
        } catch(std::exception &ex) { LOGM(MANTLE_WARNING, e << " writer: " << ex.what()); }
        if(ok) {
          this->writer = w;
          this->engine = (e == "avfoundation" ? "AVFoundation " : "OpenCV FFmpeg ") + f;
          break;
        }
        delete w;
      }
      if(this->writer == nullptr) {
        LOGM(MANTLE_WARNING, "unable to open " << e << " writer for " << this->path);
        continue;
      }
    }
    if(e != encoder) LOGM(MANTLE_WARNING, encoder << " encoder unavailable, using " << this->engine);
    LOGM(MANTLE_INFO,
         "recording " << sz.width << "x" << sz.height << " @ " << fps << " fps to " << this->path << " (" << this->engine << ")");
    return true;
  }

  LOGM(MANTLE_ERROR, "no video encoder could be opened for " << this->path);
  this->setError("Unable to open video writer");
  return false;
}

bool VideoWriterModule::writeItem(const Item &item) {
  if(this->vt != nullptr) {
    if(!item.frame) return true;  // an image while recording GPU frames (input changed): skipped
    if(this->vt->write(item.frame)) return true;
    LOGM(MANTLE_ERROR, "VideoToolbox: " << this->vt->error());
    return false;
  }
  // image encoders: GPU frames are converted on the GPU first
  return this->writeFrame(item.frame ? item.frame->bgr(1.0) : item.mat);
}

bool VideoWriterModule::writeFrame(const cv::Mat &in) {
  cv::Mat frame = in;
  if(frame.depth() != CV_8U) frame.convertTo(frame, CV_8U, frame.depth() == CV_32F || frame.depth() == CV_64F ? 255.0 : 1.0);
  if(frame.channels() == 1)
    cv::cvtColor(frame, frame, cv::COLOR_GRAY2BGR);
  else if(frame.channels() == 4)
    cv::cvtColor(frame, frame, cv::COLOR_BGRA2BGR);
  if(frame.size() != this->size) {
    if(frame.cols == this->size.width + 1 || frame.rows == this->size.height + 1)
      frame = frame(cv::Rect(0, 0, this->size.width, this->size.height));
    else
      cv::resize(frame, frame, this->size, 0, 0, cv::INTER_AREA);
  }
  if(!frame.isContinuous()) frame = frame.clone();

  if(this->pipe != nullptr) {
    size_t n = frame.total() * frame.elemSize();
    return fwrite(frame.data, 1, n, this->pipe) == n;
  }
  if(this->writer != nullptr) {
    this->writer->write(frame);
    return true;
  }
  return false;
}

void VideoWriterModule::closeWriter() {
  bool had = this->pipe != nullptr || this->writer != nullptr || this->vt != nullptr;
  if(this->vt != nullptr) {
    if(!this->vt->close()) LOGM(MANTLE_WARNING, "VideoToolbox: " << this->vt->error() << " for " << this->path);
    delete this->vt;
    this->vt = nullptr;
  }
  if(this->pipe != nullptr) {
    int rc = pclose(this->pipe);  // waits for ffmpeg to finish the file
    this->pipe = nullptr;
    if(rc != 0) LOGM(MANTLE_WARNING, "ffmpeg exited with status " << rc << " for " << this->path);
  }
  if(this->writer != nullptr) {
    this->writer->release();
    delete this->writer;
    this->writer = nullptr;
  }
  if(had)
    LOGM(MANTLE_INFO, "recording closed: " << this->path << " (last frame " << this->last_seq << ", " << this->frames_written << " frames, "
                                           << this->frames_dropped << " dropped)");
}

}  // namespace mantle

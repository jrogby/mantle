/*
 * SuperResolution: video upscaling.
 *
 * Presets (property 'preset'):
 *   vt_super_resolution  VideoToolbox VTSuperResolutionScaler (macOS 26): Apple's
 *                        multi-frame upscaler, model downloaded by the OS on first use
 *   vt_low_latency       VTLowLatencySuperResolutionScaler: real time, small inputs only
 *                        (Apple scalers: bigger inputs are shrunk to their limits:
 *                        quality 1920x1080, low latency 1280x1280)
 *   realesr_general_x4v3 Real-ESRGAN compact (SRVGG), fast, BSD-3
 *   realesrgan_x4plus / realesrgan_x2plus   Real-ESRGAN RRDBNet, BSD-3
 *   bsrgan_x4 / bsrgan_x2                   BSRGAN RRDBNet, smoother, Apache-2.0
 *   ultrasharp_x4 / ultramix_smooth_x4      community ESRGAN fine-tunes, CC BY-NC-SA
 *   tspan_animeup_x2     TSPAN temporal SPAN (5-frame window, 2 frames latency),
 *                        2x-AnimeUp weights: trained on anime, CC BY-NC-SA
 *   realbasicvsr_x4      RealBasicVSR (recurrent, both directions inside a 10-frame
 *                        clip, 256 px tiles), Apache-2.0; ~7 frames latency
 *   custom               your own ONNX file: single-frame [N,3,H,W] or TSPAN-style
 *                        [N,3*frames,H,W]
 *
 * ONNX models run in square tiles ('tile' px, 'overlap' px of context on each
 * side that is cut away again), RGB 0..1 in and out. CoreML needs fixed sizes:
 * the tile size is compiled into the model, so changing it recompiles once.
 * Temporal models (TSPAN, RealBasicVSR) emit frames late; each output keeps the
 * frame number of the input frame it shows, so later modules stay in sync.
 * 'scale' resizes the result to input x scale (0 = the model's own factor);
 * 'max_input' shrinks big inputs first (speed).
 */

#include <assert.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <opencv2/imgproc.hpp>
#include "SuperResolutionModule.h"
#include "VtSuperRes.h"
#include "../Log.h"

namespace mantle {

MODULE_DECLARE(SuperResolution, "native",
               "Upscales video: Apple's VideoToolbox super resolution (quality or low latency), or ONNX upscalers (Real-ESRGAN, "
               "BSRGAN, UltraSharp, UltraMix) and temporal video models (TSPAN, RealBasicVSR) for steadier detail over time. Most "
               "models take seconds per 1080p frame: use them on video files and recordings, or shrink the input with max_input.");
MODULE_CLASSIFY(SuperResolution, "filter", "onnx", "upscale");

struct SrPreset {
  const char *name;
  SuperResolutionModule::Kind kind;
  const char *model;
  int scale;    // model's own factor (VT: default request)
  int tile;     // default tile px; fixed for RealBasicVSR
  int overlap;  // default overlap px
  int frames;   // input frames per run
};

static const SrPreset PRESETS[] = {
    {"vt_super_resolution", SuperResolutionModule::VT_QUALITY, "vt:super_resolution", 4, 0, 0, 1},
    {"vt_low_latency", SuperResolutionModule::VT_LOW_LATENCY, "vt:low_latency", 2, 0, 0, 1},
    {"realesr_general_x4v3", SuperResolutionModule::SINGLE, "data/models/upscale_realesr_general_x4v3.onnx", 4, 256, 16, 1},
    {"realesrgan_x4plus", SuperResolutionModule::SINGLE, "data/models/upscale_realesrgan_x4plus.onnx", 4, 256, 16, 1},
    {"realesrgan_x2plus", SuperResolutionModule::SINGLE, "data/models/upscale_realesrgan_x2plus.onnx", 2, 256, 16, 1},
    {"bsrgan_x4", SuperResolutionModule::SINGLE, "data/models/upscale_bsrgan_x4.onnx", 4, 256, 16, 1},
    {"bsrgan_x2", SuperResolutionModule::SINGLE, "data/models/upscale_bsrgan_x2.onnx", 2, 256, 16, 1},
    {"ultrasharp_x4", SuperResolutionModule::SINGLE, "data/models/upscale_ultrasharp_x4.onnx", 4, 256, 16, 1},
    {"ultramix_smooth_x4", SuperResolutionModule::SINGLE, "data/models/upscale_ultramix_smooth_x4.onnx", 4, 256, 16, 1},
    {"tspan_animeup_x2", SuperResolutionModule::TSPAN, "data/models/upscale_tspan_animeup_x2.onnx", 2, 256, 32, 5},
    {"realbasicvsr_x4", SuperResolutionModule::RBVSR, "data/models/upscale_realbasicvsr_x4_t10.onnx", 4, 256, 24, 10},
};

static const SrPreset *findPreset(const std::string &name) {
  for(const SrPreset &p : PRESETS)
    if(name == p.name) return &p;
  return nullptr;
}

static void sr_reload(Property *, void *userdata) { static_cast<SuperResolutionModule *>(userdata)->requestReload(); }
static void sr_preset(Property *, void *userdata) { static_cast<SuperResolutionModule *>(userdata)->applyPreset(); }

SuperResolutionModule::SuperResolutionModule()
    : ImageFilterModule(), msettings(this, {"tile", "overlap", "scale", "max_input"}), vt(new VtSuperRes()) {
  MODULE_INIT();
  if(this->output_infos.count(0))
    this->output_infos[0]->setDescription("Upscaled image (BGR); temporal models emit frames a few frames late");

  this->properties["preset"] =
      new Property("realesr_general_x4v3",
                   "Upscaler. vt_super_resolution: Apple's multi-frame upscaler (macOS 26, best on a Mac, ~150 ms per 720p frame, model "
                   "downloaded once, 4x, inputs up to 1920x1080). vt_low_latency: Apple's real-time upscaler, inputs up to 1280x1280. "
                   "Bigger inputs are shrunk to fit the Apple scalers. realesr_general_x4v3: fast ONNX, "
                   "~0.5 s per 1080p frame. realesrgan / bsrgan / ultrasharp / ultramix: heavy ESRGAN class, ~8 s per 1080p frame at 4x "
                   "(bsrgan smoother, ultrasharp sharpest; ultrasharp/ultramix non-commercial). tspan_animeup_x2: temporal, steady over "
                   "time, trained on anime. realbasicvsr_x4: temporal, real-world video, ~4 s per 1080p frame. custom: your own ONNX file");
  std::string choices;
  for(const SrPreset &p : PRESETS) choices += std::string(p.name) + ";";
  this->properties["preset"]->setChoices(choices + "custom");
  this->properties["preset"]->addCallback(sr_preset, this);

  this->properties["model"] =
      new Property(PRESETS[2].model, "Your ONNX upscaler (RGB 0..1, input [N,3,H,W], or [N,3*frames,H,W] for arch tspan)");
  this->properties["model"]->addCallback(sr_reload, this);
  this->properties["arch"] = new Property(
      "single", "single: one frame in, one out. tspan: a window of 'frames' frames stacked on the channels, the middle frame out");
  this->properties["arch"]->setChoices("single;tspan");
  this->properties["arch"]->addCallback(sr_reload, this);
  this->properties["frames"] = new Property(5, "arch tspan: frames per window (odd)");
  this->properties["frames"]->setMin(3);
  this->properties["frames"]->setMax(15);
  this->properties["frames"]->addCallback(sr_reload, this);
  this->properties["backend"] = new Property("coreml", OnnxModel::backendHelp());
  this->properties["backend"]->setChoices(OnnxModel::backendChoices());
  this->properties["backend"]->addCallback(sr_reload, this);
  this->properties["model_info"] = new Property("", "Loaded model: engine, fixed sizes and load time");
  this->properties["model_info"]->setReadOnly(true);
  this->properties["vt_model"] = new Property("", "State of Apple's upscaler model (downloaded by macOS on first use)");
  this->properties["vt_model"]->setReadOnly(true);

  this->properties["tile"] =
      new Property(256,
                   "The frame is upscaled in square tiles of this size (px of input). Bigger tiles: fewer seams and calls, more memory. "
                   "Changing it recompiles the CoreML model once. Speed: about the same per pixel");
  this->properties["tile"]->setMin(64);
  this->properties["tile"]->setMax(1024);
  this->properties["tile"]->addCallback(sr_reload, this);
  this->properties["overlap"] =
      new Property(16, "Context around each tile (px), cut away after upscaling: hides tile seams. Speed: more tiles");
  this->properties["overlap"]->setMin(0);
  this->properties["overlap"]->setMax(128);
  this->properties["scale"] =
      new Property(0.0,
                   "Output size = input size x scale. 0: the model's own factor. Apple scalers: the nearest factor they offer. ONNX: the "
                   "result is resized (e.g. a 4x model to 2x often looks cleaner than a 2x model)");
  this->properties["scale"]->setMin(0);
  this->properties["scale"]->setMax(8);
  this->properties["scale"]->addCallback(sr_reload, this);
  this->properties["max_input"] = new Property(
      0, "Shrink the input first so its long side is at most this (px), 0 = off. Speed: time grows with the input's pixel count");
  this->properties["max_input"]->setMin(0);
  this->properties["max_input"]->setMax(8192);

  this->setPropertyGroup("Model", {"backend", "preset", "model", "model_info", "vt_model"});
  this->setPropertyGroup("Custom model input", {"arch", "frames"});
  this->setPropertyGroup("Tiles", {"tile", "overlap"});
  this->setPropertyGroup("Output", {"scale", "max_input"});
  this->setPropertyShowIf("preset=custom", {"model", "arch"});
  this->setPropertyShowIf("arch=tspan", {"frames"});
  this->setPropertyShowIf("preset!=vt_super_resolution|vt_low_latency", {"backend", "model_info", "overlap"});
  this->setPropertyShowIf("preset!=vt_super_resolution|vt_low_latency|realbasicvsr_x4", {"tile"});
  this->setPropertyShowIf("preset=vt_super_resolution", {"vt_model"});
  this->property("use_thread").set(true);  // slow: keep the rest of the pipeline flowing
  this->msettings.attach();
}

SuperResolutionModule::~SuperResolutionModule() {}

void SuperResolutionModule::stop() {
  ImageFilterModule::stop();
  this->vt->stop();
  this->net.release();
  this->reload = true;
  this->resetSequence();
}

void SuperResolutionModule::applyPreset() {
  const SrPreset *p = findPreset(this->property("preset").asString());
  if(p) {
    this->property("model").set(std::string(p->model));  // msettings: remembers/restores per-model tuning
    if(!this->msettings.remembered("tile") && p->tile) this->property("tile").set(p->tile);
    if(!this->msettings.remembered("overlap")) this->property("overlap").set(p->overlap);
    if(p->kind == RBVSR) this->property("tile").set(p->tile);  // compiled into the model
  }
  this->requestReload();
  this->msettings.presetPicked();
}

SuperResolutionModule::Kind SuperResolutionModule::kind() const {
  const SrPreset *p = findPreset(const_cast<SuperResolutionModule *>(this)->property("preset").asString());
  if(p) return p->kind;
  return const_cast<SuperResolutionModule *>(this)->property("arch").asString() == "tspan" ? TSPAN : SINGLE;
}

void SuperResolutionModule::resetSequence() {
  this->window.clear();
  this->ready.clear();
  this->next_index = 0;
  if(this->vt) this->vt->resetSequence();
}

bool SuperResolutionModule::load(const cv::Size &size) {
  this->reload = false;
  this->resetSequence();
  this->vt->stop();
  this->net.release();
  this->note.clear();
  this->model_scale = 0;
  this->last_out = cv::Size();
  this->last_ms = 0;
  this->last_tiles = 0;
  Kind k = this->kind();
  this->loaded_kind = k;
  this->loaded_size = size;
  const SrPreset *p = findPreset(this->property("preset").asString());
  double scale = this->property("scale").asDouble();

  if(k == VT_QUALITY || k == VT_LOW_LATENCY) {
    VtSuperRes::Kind vk = k == VT_QUALITY ? VtSuperRes::QUALITY : VtSuperRes::LOW_LATENCY;
    if(!VtSuperRes::supported(vk)) {
      this->setError("Apple's super resolution scaler is not available on this Mac (needs macOS 26)");
      return false;
    }
    cv::Size mn, mx;
    VtSuperRes::sizeLimits(vk, mn, mx);
    if(size.width < mn.width || size.height < mn.height) {
      this->setError(std::string(p ? p->name : "this scaler") + " needs at least " + std::to_string(mn.width) + "x" +
                     std::to_string(mn.height) + " px input, got " + std::to_string(size.width) + "x" + std::to_string(size.height));
      return false;
    }
    float want = scale > 0 ? (float)scale : (float)(p ? p->scale : 2);
    if(!this->vt->start(vk, size.width, size.height, want)) {
      this->setError("Apple super resolution: " + this->vt->error());
      return false;
    }
    std::string facs;
    for(float f : VtSuperRes::scaleFactors(vk, size.width, size.height)) facs += (facs.empty() ? "" : ", ") + cv::format("%g", f);
    this->model_scale = (int)std::lround(this->vt->scale());
    this->property("model_info").setInfo("");
    this->note = cv::format("x%g (offers %s)", this->vt->scale(), facs.c_str());
    return true;
  }

  int tile = k == RBVSR ? 256 : this->property("tile").asInteger();
  std::string file = this->property("model").asString();
  std::map<std::string, int64_t> dims = {{"height", tile}, {"width", tile},     {"h", tile},
                                         {"w", tile},      {"in_height", tile}, {"in_width", tile}};
  if(!this->net.load(file, this->property("backend").asString(), dims)) {
    this->setError("Unable to load " + file + " (scripts/download-models.sh upscale): " + this->net.error());
    this->property("model_info").setInfo("");
    return false;
  }
  this->loaded_tile = tile;
  this->property("model_info").setInfo(this->net.describe());
  return true;
}

std::vector<cv::Mat> SuperResolutionModule::runTiled(const std::vector<cv::Mat> &win) {
  const int T = this->loaded_tile;
  const int O = std::min(this->property("overlap").asInteger(), T / 4);
  const int step = T - 2 * O;
  const int W = win[0].cols, H = win[0].rows, F = (int)win.size();
  const int nout = this->loaded_kind == RBVSR ? F : 1;
  // pad so every tile (with its context) lies inside the image
  int border = T;
  int bt = std::min(H, W) > border ? cv::BORDER_REFLECT_101 : cv::BORDER_REPLICATE;
  std::vector<cv::Mat> pad(F);
  for(int f = 0; f < F; f++) cv::copyMakeBorder(win[f], pad[f], border, border, border, border, bt);

  std::vector<cv::Mat> outs;
  int S = this->model_scale;
  std::vector<float> buf((size_t)F * 3 * T * T);
  int tiles = 0;
  for(int y = 0; y < H; y += step)
    for(int x = 0; x < W; x += step) {
      cv::Rect r(x - O + border, y - O + border, T, T);
      for(int f = 0; f < F; f++) {
        cv::Mat rgb, fl;
        cv::cvtColor(pad[f](r), rgb, cv::COLOR_BGR2RGB);
        rgb.convertTo(fl, CV_32FC3, 1.0 / 255);
        std::vector<cv::Mat> planes;
        for(int c = 0; c < 3; c++) planes.push_back(cv::Mat(T, T, CV_32F, &buf[((size_t)f * 3 + c) * T * T]));
        cv::split(fl, planes);
      }
      cv::Mat blob;
      if(this->loaded_kind == RBVSR) {
        int sz[5] = {1, F, 3, T, T};
        blob = cv::Mat(5, sz, CV_32F, buf.data());
      } else {
        int sz[4] = {1, 3 * F, T, T};
        blob = cv::Mat(4, sz, CV_32F, buf.data());
      }
      cv::Mat o = this->net.run({std::make_pair(std::string(), blob)});
      int OT = o.size[o.dims - 1];
      if(S == 0) {
        S = OT / T;
        if(S < 1 || S * T != OT) throw std::runtime_error(cv::format("output tile %d px is not a multiple of the input tile %d px", OT, T));
        this->model_scale = S;
      }
      if(outs.empty())
        for(int f = 0; f < nout; f++) outs.push_back(cv::Mat(H * S, W * S, CV_8UC3));
      int w = std::min(step, W - x), h = std::min(step, H - y);
      for(int f = 0; f < nout; f++) {
        std::vector<cv::Mat> ch(3);
        for(int c = 0; c < 3; c++) {
          float *p = o.ptr<float>() + ((size_t)f * 3 + (2 - c)) * OT * OT;  // RGB -> BGR
          cv::Mat(OT, OT, CV_32F, p)(cv::Rect(O * S, O * S, w * S, h * S)).convertTo(ch[c], CV_8U, 255.0);
        }
        cv::merge(ch, outs[f](cv::Rect(x * S, y * S, w * S, h * S)));
      }
      tiles++;
    }
  this->last_tiles = tiles;
  return outs;
}

bool SuperResolutionModule::process(const cv::Mat &in, long seq, cv::Mat &out, long &out_seq) {
  // a seek (frame numbers going back or jumping) breaks the temporal context
  if(seq > 0 && this->last_seq > 0 && (seq <= this->last_seq || seq > this->last_seq + 30)) this->resetSequence();
  this->last_seq = seq;

  cv::Mat src = in;
  int max_in = this->property("max_input").asInteger();
  if(max_in > 0 && std::max(src.cols, src.rows) > max_in) {
    double f = (double)max_in / std::max(src.cols, src.rows);
    cv::resize(in, src, cv::Size(std::max(1, (int)std::lround(in.cols * f)), std::max(1, (int)std::lround(in.rows * f))), 0, 0,
               cv::INTER_AREA);
  }
  if(src.channels() == 1)
    cv::cvtColor(src, src, cv::COLOR_GRAY2BGR);
  else if(src.channels() == 4)
    cv::cvtColor(src, src, cv::COLOR_BGRA2BGR);

  bool vtk = this->kind() == VT_QUALITY || this->kind() == VT_LOW_LATENCY;
  std::string shrunk;
  if(vtk) {
    // Apple scalers refuse inputs over their limits (quality: 1920x1080): fit the input into them
    cv::Size mn, mx;
    VtSuperRes::sizeLimits(this->kind() == VT_QUALITY ? VtSuperRes::QUALITY : VtSuperRes::LOW_LATENCY, mn, mx);
    if(src.cols > mx.width || src.rows > mx.height) {
      double f = std::min((double)mx.width / src.cols, (double)mx.height / src.rows);
      cv::Size fit(std::max(2, (int)(src.cols * f) & ~1), std::max(2, (int)(src.rows * f) & ~1));
      cv::Mat r;
      cv::resize(src, r, fit, 0, 0, cv::INTER_AREA);
      src = r;
      shrunk = cv::format("input shrunk to %dx%d (scaler limit %dx%d)", fit.width, fit.height, mx.width, mx.height);
    }
    if(src.cols % 2 || src.rows % 2) src = src(cv::Rect(0, 0, src.cols & ~1, src.rows & ~1)).clone();  // 4:2:0 buffers: even sizes
  }
  // Apple scalers are configured for one frame size; ONNX tiles take any size
  if(this->reload || this->kind() != this->loaded_kind || (vtk && src.size() != this->loaded_size)) {
    if(!this->load(src.size())) return false;
  }
  if(!vtk && this->net.empty()) return false;
  if(vtk && this->vt->inputSize() != src.size()) return false;  // load failed: keep its error
  int64 t0 = cv::getTickCount();
  cv::Mat res;
  out_seq = seq;
  try {
    switch(this->loaded_kind) {
      case VT_QUALITY:
      case VT_LOW_LATENCY:
        if(!this->vt->process(src, res)) {
          std::string st = this->vt->modelStatus();
          this->property("vt_model").setInfo(st);
          if(!this->vt->error().empty())
            this->setError("Apple super resolution: " + this->vt->error());
          else
            this->note = "model " + st;
          return false;
        }
        this->property("vt_model").setInfo(this->vt->modelStatus());
        this->note = cv::format("x%g", this->vt->scale());
        if(!shrunk.empty()) this->note += " · " + shrunk;
        break;
      case SINGLE:
        res = this->runTiled({src})[0];
        break;
      case TSPAN: {
        // window of n frames centred on the output frame, mirrored at the start
        const SrPreset *p = findPreset(this->property("preset").asString());
        int n = p ? p->frames : (this->property("frames").asInteger() | 1);
        int half = n / 2;
        if(!this->window.empty() && this->window.back().img.size() != src.size()) this->window.clear();
        this->window.push_back({src, seq});
        while((int)this->window.size() > n) this->window.pop_front();
        int have = (int)this->window.size();
        if(have <= half) {
          this->note = "filling the frame window";
          return false;
        }
        // output = frame 'half' positions before the newest (or earlier, at the start)
        int c = std::max(0, have - 1 - half);
        std::vector<cv::Mat> win;
        for(int i = c - half; i <= c + half; i++) {
          int j = i < 0 ? -i : i;  // mirror at the start
          j = std::min(j, have - 1);
          win.push_back(this->window[j].img);
        }
        res = this->runTiled(win)[0];
        out_seq = this->window[c].seq;
        this->note = "latency " + std::to_string(have - 1 - c) + " frames";
        break;
      }
      case RBVSR: {
        // clips of 10 frames, advancing by 5: frames 2..6 of each clip go out
        // (the first clip also gives 0..1), so every frame sees context on both sides
        const int N = 10, HOP = 5;
        if(!this->window.empty() && this->window.back().img.size() != src.size()) this->resetSequence();
        this->window.push_back({src, seq});
        if((int)this->window.size() == N) {
          std::vector<cv::Mat> clip;
          for(const Frame &f : this->window) clip.push_back(f.img);
          std::vector<cv::Mat> up = this->runTiled(clip);
          int from = this->next_index == 0 ? 0 : 2;
          for(int i = from; i <= 6; i++) this->ready.push_back({up[i], this->window[i].seq});
          for(int i = 0; i < HOP; i++) this->window.pop_front();
          this->next_index += HOP;
          this->last_ms = (cv::getTickCount() - t0) * 1000.0 / cv::getTickFrequency();
        }
        if(this->ready.empty()) {
          this->note = "collecting a 10-frame clip";
          return false;
        }
        res = this->ready.front().img;
        out_seq = this->ready.front().seq;
        this->ready.pop_front();
        this->note = std::to_string(this->ready.size()) + " upscaled frames queued";
        break;
      }
    }
  } catch(std::exception &e) {
    LOGM(MANTLE_ERROR, "super resolution failed: " << e.what());
    this->setError(std::string("Super resolution failed: ") + e.what());
    this->net.release();
    return false;
  }
  if(this->loaded_kind != RBVSR) this->last_ms = (cv::getTickCount() - t0) * 1000.0 / cv::getTickFrequency();

  // output size: input x scale (ONNX), the scaler's own size (Apple)
  double scale = this->property("scale").asDouble();
  if(!vtk && scale > 0) {
    cv::Size want((int)std::lround(in.cols * scale), (int)std::lround(in.rows * scale));
    if(want != res.size() && want.width > 0 && want.height > 0) {
      cv::Mat r;
      cv::resize(res, r, want, 0, 0, want.width < res.cols ? cv::INTER_AREA : cv::INTER_CUBIC);
      res = r;
    }
  }
  this->last_in = in.size();
  this->last_out = res.size();
  out = res;
  return true;
}

void SuperResolutionModule::update() {
  DataStream *in = this->input;
  if(in == nullptr) return;
  cv::Mat src;
  long seq = 0;
  in->lock();
  if(in->getData() != nullptr) {
    src = static_cast<cv::Mat *>(in->getData())->clone();
    seq = in->getSeq();
  }
  in->unlock();
  this->inputsCopied();
  if(src.empty() || this->output_buffer == nullptr) return;
  cv::Mat out;
  long out_seq = 0;
  if(!this->process(src, seq, out, out_seq)) return;  // nothing to emit (yet)
  publishMat(this->output_dispatcher, *this->output_buffer, out);
  if(out_seq > 0) Module::setCurrentSeq(out_seq);
  this->output_dispatcher->push(this->output_buffer);
}

std::string SuperResolutionModule::statusText() {
  if(this->last_out.empty()) return this->note;
  std::string s = cv::format("%dx%d -> %dx%d", this->last_in.width, this->last_in.height, this->last_out.width, this->last_out.height);
  if(this->last_tiles && this->loaded_kind != VT_QUALITY && this->loaded_kind != VT_LOW_LATENCY)
    s += " · " + std::to_string(this->last_tiles) + " tiles";
  s += " · " + std::to_string((int)std::lround(this->last_ms)) + " ms";
  if(!this->note.empty()) s += " · " + this->note;
  return s;
}

std::string SuperResolutionModule::infoText() {
  std::string eng = this->loaded_kind == VT_QUALITY || this->loaded_kind == VT_LOW_LATENCY ? "VideoToolbox" : this->net.engine();
  std::string base = Module::infoText();
  return eng.empty() ? base : base + " · " + eng;
}

}  // namespace mantle

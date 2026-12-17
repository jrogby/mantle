/*
 * ToneMap: HDR -> SDR for GPU frames. The source colour (PQ / HLG / SDR,
 * BT.2020 / P3 / BT.709, HDR10 metadata) comes from the frame's tags (Video
 * with hdr = keep), the tone mapping runs in one Metal pass (ToneMapGpu).
 *
 * Exposure: 'exposure' in stops, always applied; with metering on, an
 * automatic exposure (log-average scene luminance brought to mid grey,
 * smoothed over 'adapt' seconds, snapped at scene cuts) plus 'compensation'
 * is added. The curves roll off towards the source peak: tagged (MaxCLL,
 * mastering display), set, or measured per scene ('dynamic').
 */

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <sstream>
#include "ToneMapModule.h"
#include "InputScale.h"
#include "../DataStream.h"
#include "../Log.h"

namespace mantle {

MODULE_DECLARE(ToneMap, "native",
               "Tone maps HDR video (HDR10/PQ, HLG, Dolby Vision base layer) to SDR on the GPU: exposure in f-stops, automatic "
               "exposure with compensation, tone curves (BT.2390, Hable, ACES, AgX, Reinhard, Mobius) and looks as presets. Input: "
               "Video's 'frame' output with hdr = keep; outputs an SDR GPU frame and a BGR image.");

namespace {

const char *kOps = "none;reinhard;hable;aces;agx;bt2390;mobius";

struct Preset {
  const char *name, *op, *mode;
  double exposure;
  const char *metering;
  double compensation, contrast, saturation;
  bool dynamic;
  double knee;
  const char *about;
};

// looks; each writes the tone parameters (changing one afterwards selects 'custom')
const Preset kPresets[] = {
    {"natural", "bt2390", "maxrgb", 0.0, "off", 0.0, 1.0, 1.0, true, 0.3,
     "BT.2390 EETF: SDR range kept as graded, highlights rolled off to the scene peak, colours kept (maxRGB)"},
    {"filmic", "hable", "rgb", 0.5, "off", 0.0, 1.0, 1.05, true, 0.3,
     "Hable (Uncharted 2) filmic curve, per channel: soft shoulder, highlights desaturate"},
    {"aces", "aces", "rgb", 0.6, "off", 0.0, 1.0, 1.0, false, 0.3, "ACES RRT + ODT fit: cinematic contrast, warm highlights"},
    {"agx", "agx", "rgb", 0.6, "off", 0.0, 1.0, 1.0, false, 0.3, "AgX base: very smooth highlight roll-off towards white, gentle colours"},
    {"punchy", "agx", "rgb", 0.6, "off", 0.0, 1.35, 1.4, false, 0.3, "AgX with Blender's Punchy look: more contrast and saturation"},
    {"bright", "reinhard", "luma", 0.0, "center", 0.3, 1.0, 1.1, true, 0.3,
     "Automatic exposure (centre-weighted) with an extended Reinhard curve: lifts dark HDR footage"},
    {"soft", "mobius", "maxrgb", 0.0, "off", 0.0, 0.9, 1.0, true, 0.5,
     "Mobius: linear to half of SDR white, then a long soft shoulder; low contrast"},
};

int choiceIndex(const std::string &list, const std::string &v) {
  std::istringstream ss(list);
  std::string item;
  for(int i = 0; std::getline(ss, item, ';'); i++)
    if(item == v) return i;
  return -1;
}

void tm_preset(Property *, void *userdata) { static_cast<ToneMapModule *>(userdata)->applyPreset(); }
void tm_param(Property *, void *userdata) { static_cast<ToneMapModule *>(userdata)->paramChanged(); }

}  // namespace

ToneMapModule::ToneMapModule() : Module(MANTLE_MODULE_INPUT | MANTLE_MODULE_OUTPUT) {
  MODULE_INIT();
  this->input = nullptr;
  this->fout = new DataStream("Frame");
  this->mout = new DataStream("cv::Mat");
  this->declareInput(0, &this->input,
                     new DataStreamInfo("frame", "Frame", "GPU frames: Video's 'frame' output with hdr = keep (SDR frames pass too)"));
  this->declareOutput(0, &this->fout,
                      new DataStreamInfo("frame", "Frame", "SDR frames in GPU memory (BGRA, BT.709), e.g. for VideoWriter"));
  this->declareOutput(1, &this->mout,
                      new DataStreamInfo("image", "cv::Mat", "SDR frames as BGR image (converted when connected; see proxy)"));

  std::string names;
  std::ostringstream about;
  for(const Preset &p : kPresets) {
    names += std::string(p.name) + ";";
    about << p.name << " = " << p.about << "; ";
  }
  this->properties["preset"] = new Property("natural", "Look: " + about.str() + "custom = your own settings below");
  this->properties["preset"]->setChoices(names + "custom");
  this->properties["preset"]->addCallback(tm_preset, this);

  this->properties["operator"] = new Property("bt2390",
                                              "Tone curve: bt2390 = ITU-R BT.2390 EETF (broadcast reference); hable = filmic; aces = ACES "
                                              "fit; agx = AgX; reinhard = extended Reinhard (white at the peak); mobius = linear, then "
                                              "soft; none = clip");
  this->properties["operator"]->setChoices(kOps);
  this->properties["mode"] = new Property("maxrgb",
                                          "How the curve treats colour: maxrgb = scale by the brightest channel (keeps hue and "
                                          "saturation, never clips); luma = by luminance (most saturated, can clip); rgb = each "
                                          "channel (highlights desaturate towards white, filmic)");
  this->properties["mode"]->setChoices("maxrgb;luma;rgb");
  this->properties["knee"] = new Property(0.3, "Mobius: where the roll-off starts, relative to SDR white (0.01..0.95)");
  this->properties["contrast"] = new Property(1.0, "Contrast around mid grey before the curve (1 = unchanged); agx: the look's power");
  this->properties["contrast"]->setMin(0);
  this->properties["contrast"]->setMax(3);
  this->properties["saturation"] = new Property(1.0, "Saturation after the curve (1 = unchanged, 0 = grey); agx: the look's saturation");
  this->properties["saturation"]->setMin(0);
  this->properties["saturation"]->setMax(3);

  this->properties["exposure"] = new Property(0.0, "Exposure in f-stops (EV): +1 doubles the light, -1 halves it");
  this->properties["exposure"]->setMin(-8);
  this->properties["exposure"]->setMax(8);
  this->properties["metering"] = new Property("off",
                                              "Automatic exposure: brings the scene's log-average luminance to mid grey. average = whole "
                                              "frame; center = centre-weighted; center_sbs = centre of each half (side-by-side VR); "
                                              "off = manual");
  this->properties["metering"]->setChoices("off;average;center;center_sbs");
  this->properties["compensation"] = new Property(0.0, "Exposure compensation in EV on top of the automatic exposure");
  this->properties["compensation"]->setMin(-4);
  this->properties["compensation"]->setMax(4);
  this->properties["adapt"] = new Property(1.0, "Seconds the automatic exposure and the measured peak take to adapt (0 = at once)");
  this->properties["adapt"]->setMin(0);
  this->properties["adapt"]->setMax(10);
  this->properties["auto_range"] = new Property(3.0, "Limit of the automatic exposure in stops, up or down");
  this->properties["auto_range"]->setMin(0);
  this->properties["auto_range"]->setMax(8);

  this->properties["source"] = new Property("auto", "Source transfer: auto = from the frame's tags; pq, hlg or sdr to override wrong tags");
  this->properties["source"]->setChoices("auto;pq;hlg;sdr");
  this->properties["peak"] = new Property(0,
                                          "Source peak in nits the curves roll off to; 0 = auto: HDR10 metadata (MaxCLL, mastering "
                                          "display), else 1000 (PQ), hlg_peak (HLG)");
  this->properties["peak"]->setMin(0);
  this->properties["peak"]->setMax(10000);
  this->properties["dynamic"] = new Property(true, "Measure the peak per scene instead (smoothed): dark scenes keep their contrast");
  this->properties["sdr_white"] = new Property(203.0,
                                               "Nits shown as SDR white: HDR reference white is 203 (BT.2408); lower = brighter "
                                               "picture, more highlight compression");
  this->properties["sdr_white"]->setMin(50);
  this->properties["sdr_white"]->setMax(1000);
  this->properties["hlg_peak"] = new Property(1000.0, "HLG: peak of the display the picture is rendered for (sets the HLG system gamma)");
  this->properties["hlg_peak"]->setMin(400);
  this->properties["hlg_peak"]->setMax(4000);

  this->properties["gamut"] = new Property("compress",
                                           "BT.2020 / P3 colours outside BT.709: compress = desaturate just enough (keeps hue); clip = "
                                           "cut the channels");
  this->properties["gamut"]->setChoices("compress;clip");
  this->properties["output"] = new Property("bt1886", "Output encoding: bt1886 = video (gamma 2.4); srgb = computer displays and images");
  this->properties["output"]->setChoices("bt1886;srgb");
  this->properties["proxy"] = new Property("off",
                                           "Cap the longest side of the 'image' output (the 'frame' output stays full size), as Video's "
                                           "proxy");
  this->properties["proxy"]->setChoices("off;3840;2560;1920");

  for(const char *k : {"operator", "mode", "knee", "contrast", "saturation", "exposure", "metering", "compensation", "dynamic"})
    this->properties[k]->addCallback(tm_param, this);

  this->setPropertyGroup("Tone curve", {"operator", "mode", "knee", "contrast", "saturation"});
  this->setPropertyGroup("Exposure", {"exposure", "metering", "compensation", "adapt", "auto_range"});
  this->setPropertyGroup("Source", {"source", "peak", "dynamic", "sdr_white", "hlg_peak"});
  this->setPropertyGroup("Output", {"gamut", "output", "proxy"});
  this->setPropertyShowIf("operator=mobius", {"knee"});
  this->setPropertyShowIf("operator=reinhard|hable|bt2390|mobius", {"mode"});
  this->setPropertyShowIf("metering!=off", {"compensation", "adapt", "auto_range"});
  this->setPropertyShowIf("source!=pq|sdr", {"hlg_peak"});
  this->applyPreset();
}

ToneMapModule::~ToneMapModule() {
  delete this->fout;
  delete this->mout;
}

void ToneMapModule::applyPreset() {
  std::string name = this->property("preset").asString();
  for(const Preset &p : kPresets) {
    if(name != p.name) continue;
    this->applying = true;
    this->property("operator").set(p.op);
    this->property("mode").set(p.mode);
    this->property("exposure").set(p.exposure);
    this->property("metering").set(p.metering);
    this->property("compensation").set(p.compensation);
    this->property("contrast").set(p.contrast);
    this->property("saturation").set(p.saturation);
    this->property("dynamic").set(p.dynamic);
    this->property("knee").set(p.knee);
    this->applying = false;
    return;
  }
}

void ToneMapModule::paramChanged() {
  if(this->applying) return;
  std::string name = this->property("preset").asString();
  for(const Preset &p : kPresets) {
    if(name != p.name) continue;
    // callbacks fire on every set (also restoring a slot): only a real change leaves the preset
    auto same = [this](const char *k, double v) { return std::fabs(this->property(k).asDouble() - v) < 1e-6; };
    bool match = this->property("operator").asString() == p.op && this->property("mode").asString() == p.mode &&
                 this->property("metering").asString() == p.metering && this->property("dynamic").asBool() == p.dynamic &&
                 same("exposure", p.exposure) && same("compensation", p.compensation) && same("contrast", p.contrast) &&
                 same("saturation", p.saturation) && same("knee", p.knee);
    if(!match) this->property("preset").set("custom");
    return;
  }
}

void ToneMapModule::notifyData(DataStream *source) { this->notifyUpdate(); }

void ToneMapModule::update() {
  DataStream *in = this->input;
  if(in == nullptr) return;
  FramePtr src;
  in->lock();
  if(in->getData() != nullptr) src = *static_cast<FramePtr *>(in->getData());
  in->unlock();
  this->inputsCopied();
  if(!src) return;
  auto t0 = std::chrono::steady_clock::now();

  ToneSource cs = toneSourceOf(src);
  std::string force = this->property("source").asString();
  if(force == "pq") cs.transfer = ToneSource::PQ;
  if(force == "hlg") cs.transfer = ToneSource::HLG;
  if(force == "sdr") cs.transfer = ToneSource::SDR;
  if(force != "auto" && force != "sdr" && cs.primaries == ToneSource::BT709) cs.primaries = ToneSource::BT2020;

  ToneParams tp;
  tp.op = std::max(0, choiceIndex(kOps, this->property("operator").asString()));
  std::string mode = this->property("mode").asString();
  tp.mode = mode == "rgb" ? ToneParams::RGB : mode == "luma" ? ToneParams::LUMA : ToneParams::MAXRGB;
  tp.gamut = this->property("gamut").asString() == "clip" ? 0 : 1;
  tp.output = this->property("output").asString() == "srgb" ? 1 : 0;
  tp.sdr_white = (float)this->property("sdr_white").asDouble();
  tp.hlg_peak = (float)this->property("hlg_peak").asDouble();
  tp.knee = (float)this->property("knee").asDouble();
  tp.contrast = (float)this->property("contrast").asDouble();
  tp.saturation = (float)this->property("saturation").asDouble();

  // static peak: set, tagged, or the format's usual peak
  double peak = this->property("peak").asDouble();
  std::string peak_from = "set";
  if(peak <= 0) {
    if(cs.transfer == ToneSource::PQ && cs.max_cll > 0)
      peak = cs.max_cll, peak_from = "MaxCLL";
    else if(cs.transfer == ToneSource::PQ && cs.mastering_max > 0)
      peak = cs.mastering_max, peak_from = "mastering";
    else if(cs.transfer == ToneSource::PQ)
      peak = 1000, peak_from = "default";
    else if(cs.transfer == ToneSource::HLG)
      peak = tp.hlg_peak, peak_from = "hlg_peak";
    else
      peak = tp.sdr_white, peak_from = "SDR";
  }

  // scene statistics for metering and dynamic peak
  std::string metering = this->property("metering").asString();
  bool dynamic = this->property("dynamic").asBool() && cs.transfer != ToneSource::SDR;
  double dt = this->last_pts >= 0 ? src->pts() - this->last_pts : -1;
  this->last_pts = src->pts();
  bool jump = dt <= 0 || dt > 1.0;  // seek, loop or first frame
  if(jump) dt = 1.0 / 30;
  double adapt = std::max(0.0, this->property("adapt").asDouble());
  double alpha = adapt > 0 ? 1 - std::exp(-dt / adapt) : 1.0;
  if(metering != "off" || dynamic) {
    const int gw = 128, gh = 72;
    std::vector<float> st;
    if(toneStats(src, cs, tp, gw, gh, st)) {
      double sw = 0, sl = 0;
      std::vector<float> peaks(gw * gh);
      for(int y = 0; y < gh; y++)
        for(int x = 0; x < gw; x++) {
          double u = (x + 0.5) / gw, v = (y + 0.5) / gh, w = 1;
          if(metering == "center_sbs") u = std::fmod(u * 2, 1.0);
          if(metering == "center" || metering == "center_sbs")
            w = std::exp(-((u - 0.5) * (u - 0.5) + (v - 0.5) * (v - 0.5)) / (2 * 0.18 * 0.18));
          sl += w * std::log2(std::max(0.01f, st[(y * gw + x) * 2]));
          sw += w;
          peaks[y * gw + x] = st[(y * gw + x) * 2 + 1];
        }
      double key = sl / sw;  // log2 nits
      bool cut = jump || !this->have_state || std::fabs(key - this->last_key) > 2.0;
      this->last_key = key;
      double range = std::max(0.0, this->property("auto_range").asDouble());
      double target = std::log2(0.18 * tp.sdr_white) - key;  // log-average -> mid grey
      target = std::max(-range, std::min(range, target));
      this->auto_ev = cut ? target : this->auto_ev + (target - this->auto_ev) * alpha;
      // robust peak: 99.9th percentile of the cells' peaks
      size_t k = (size_t)(peaks.size() * 0.999);
      std::nth_element(peaks.begin(), peaks.begin() + k, peaks.end());
      double p = std::max((double)tp.sdr_white, std::min(10000.0, (double)peaks[k]));
      double fast = 1 - std::exp(-dt / 0.1);  // brighter: follow within ~0.1 s
      this->scene_peak = cut ? p : this->scene_peak + (p - this->scene_peak) * (p > this->scene_peak ? fast : alpha);
      this->have_state = true;
    }
  }
  if(dynamic && this->have_state) peak = this->scene_peak, peak_from = "scene";
  tp.peak = (float)peak;

  double ev = this->property("exposure").asDouble();
  if(metering != "off") ev += this->auto_ev + this->property("compensation").asDouble();
  tp.exposure = (float)std::exp2(ev);

  FramePtr out = toneMap(src, cs, tp);
  if(!out) {
    this->setError("GPU tone mapping failed (NV12, x420 or BGRA frames only)");
    return;
  }
  this->fout->lock();
  this->out_frame = out;
  this->fout->unlock();
  this->fout->push(&this->out_frame);
  if(this->mout->getObserverCount() > 0) {
    int proxy = atoi(this->property("proxy").asString().c_str());  // "off" -> 0
    double scale = proxy > 0 ? std::min(1.0, (double)proxy / std::max(out->width(), out->height())) : 1.0;
    cv::Mat img = out->bgr(scale);
    this->mout->lock();
    this->out_mat = img;
    this->mout->unlock();
    if(!img.empty()) this->mout->push(&this->out_mat);
  }
  this->ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();

  std::ostringstream oss;
  oss << cs.name() << " · peak " << (int)std::lround(peak) << " nits (" << peak_from << ")";
  if(std::fabs(ev) > 0.005) oss << " · EV " << std::showpos << std::fixed << std::setprecision(1) << ev;
  std::lock_guard<std::mutex> lk(this->info_mtx);
  this->info = oss.str();
}

std::string ToneMapModule::statusText() {
  std::lock_guard<std::mutex> lk(this->info_mtx);
  if(this->info.empty()) return "";
  std::ostringstream oss;
  oss << this->info << " · " << std::fixed << std::setprecision(1) << this->ms.load() << " ms";
  return oss.str();
}

}  // namespace mantle

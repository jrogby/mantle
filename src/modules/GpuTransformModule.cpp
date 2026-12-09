/*
 * GpuTransform: crop -> rotate -> flip -> resize of a Frame in one Metal
 * pass (Frame::render). Output frames stay in GPU memory (BGRA IOSurface);
 * the image output is converted only when something is connected to it.
 */

#include <cmath>
#include "GpuTransformModule.h"
#include "../DataStream.h"
#include "../Log.h"

namespace mantle {

MODULE_DECLARE(GpuTransform, "native",
               "Crops, rotates (90° steps), flips and resizes video frames on the GPU in a single pass, without copying them to the "
               "CPU. Input and 'frame' output are GPU frames (from Video with decoder = videotoolbox); the 'image' output is a BGR "
               "cv::Mat, converted only when connected.");

GpuTransformModule::GpuTransformModule() : Module(MANTLE_MODULE_INPUT | MANTLE_MODULE_OUTPUT) {
  MODULE_INIT();
  this->input = nullptr;
  this->fout = new DataStream("Frame");
  this->mout = new DataStream("cv::Mat");
  this->declareInput(0, &this->input, new DataStreamInfo("frame", "Frame", "GPU frames (e.g. Video's 'frame' output)"));
  this->declareOutput(0, &this->fout, new DataStreamInfo("frame", "Frame", "Transformed frames in GPU memory (BGRA)"));
  this->declareOutput(1, &this->mout, new DataStreamInfo("image", "cv::Mat", "Transformed frames as BGR image (converted when connected)"));

  this->properties["crop_x"] = new Property(0.0, "Crop: left edge, fraction of the width (0..1)");
  this->properties["crop_y"] = new Property(0.0, "Crop: top edge, fraction of the height (0..1)");
  this->properties["crop_w"] = new Property(1.0, "Crop: width, fraction of the width (0..1)");
  this->properties["crop_h"] = new Property(1.0, "Crop: height, fraction of the height (0..1)");
  this->properties["rotate"] = new Property("0", "Clockwise rotation in degrees, applied after the crop");
  this->properties["rotate"]->setChoices("0;90;180;270");
  this->properties["flip"] = new Property("none", "Mirror the result");
  this->properties["flip"]->setChoices("none;horizontal;vertical;both");
  this->properties["width"] = new Property(0, "Output width in pixels (0 = from height, or crop size)");
  this->properties["height"] = new Property(0, "Output height in pixels (0 = from width, or crop size)");
}

GpuTransformModule::~GpuTransformModule() {
  delete this->fout;
  delete this->mout;
}

void GpuTransformModule::notifyData(DataStream *source) { this->notifyUpdate(); }

// 3x3 affine helpers on normalized coordinates (row-major, last row 0 0 1)
namespace {
struct Aff {
  double a, b, c, d, e, f;  // x' = a x + b y + c, y' = d x + e y + f
};
Aff mul(const Aff &p, const Aff &q) {  // p after q
  return {p.a * q.a + p.b * q.d, p.a * q.b + p.b * q.e, p.a * q.c + p.b * q.f + p.c,
          p.d * q.a + p.e * q.d, p.d * q.b + p.e * q.e, p.d * q.c + p.e * q.f + p.f};
}
}  // namespace

void GpuTransformModule::layout(int w, int h, float m[6], int &ow, int &oh) {
  auto clamp01 = [](double v) { return std::min(1.0, std::max(0.0, v)); };
  double cx = clamp01(this->property("crop_x").asDouble()), cy = clamp01(this->property("crop_y").asDouble());
  double cw = std::max(1e-3, std::min(1.0 - cx, this->property("crop_w").asDouble()));
  double ch = std::max(1e-3, std::min(1.0 - cy, this->property("crop_h").asDouble()));
  int rot = this->property("rotate").asInteger();
  std::string flip = this->property("flip").asString();

  // output (u, v) -> undo flip -> undo rotation -> crop -> source (all 0..1)
  Aff unflip = {1, 0, 0, 0, 1, 0};
  if(flip == "horizontal" || flip == "both") unflip.a = -1, unflip.c = 1;
  if(flip == "vertical" || flip == "both") unflip.e = -1, unflip.f = 1;
  Aff unrot = {1, 0, 0, 0, 1, 0};               // 0
  if(rot == 90) unrot = {0, 1, 0, -1, 0, 1};    // (v, 1-u)
  if(rot == 180) unrot = {-1, 0, 1, 0, -1, 1};  // (1-u, 1-v)
  if(rot == 270) unrot = {0, -1, 1, 1, 0, 0};   // (1-v, u)
  Aff crop = {cw, 0, cx, 0, ch, cy};
  Aff t = mul(crop, mul(unrot, unflip));
  m[0] = t.a, m[1] = t.b, m[2] = t.c, m[3] = t.d, m[4] = t.e, m[5] = t.f;

  // natural output size: crop in pixels, swapped by 90/270
  double nw = cw * w, nh = ch * h;
  if(rot == 90 || rot == 270) std::swap(nw, nh);
  int pw = this->property("width").asInteger(), ph = this->property("height").asInteger();
  if(pw > 0 && ph > 0)
    ow = pw, oh = ph;
  else if(pw > 0)
    ow = pw, oh = (int)std::lround(pw * nh / nw);
  else if(ph > 0)
    oh = ph, ow = (int)std::lround(ph * nw / nh);
  else
    ow = (int)std::lround(nw), oh = (int)std::lround(nh);
  ow = std::max(1, std::min(16384, ow));
  oh = std::max(1, std::min(16384, oh));
}

void GpuTransformModule::update() {
  DataStream *in = this->input;
  if(in == nullptr) return;
  FramePtr src;
  in->lock();
  if(in->getData() != nullptr) src = *static_cast<FramePtr *>(in->getData());
  in->unlock();
  this->inputsCopied();
  if(!src) return;

  float m[6];
  int ow, oh;
  this->layout(src->width(), src->height(), m, ow, oh);
  FramePtr out = src->render(m, ow, oh);
  if(!out) {
    this->setError("GPU transform failed");
    return;
  }
  this->fout->lock();
  this->out_frame = out;
  this->fout->unlock();
  this->fout->push(&this->out_frame);
  if(this->mout->getObserverCount() > 0) {
    cv::Mat img = out->bgr(1.0);
    this->mout->lock();
    this->out_mat = img;
    this->mout->unlock();
    if(!img.empty()) this->mout->push(&this->out_mat);
  }
}

}  // namespace mantle

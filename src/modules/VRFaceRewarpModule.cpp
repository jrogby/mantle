/*
 * VRFaceRewarp: the inverse of VRFaceUnwarp. Every frame pixel a face view
 * covers is mapped through the same virtual camera into the processed atlas
 * and blended in, in one Metal pass over the full-resolution frame. The
 * output is a full-resolution GPU frame (VideoWriter encodes it without a
 * copy); the image output is converted only when connected.
 *
 * Only the face area is replaced, so the rest of the frame keeps its original
 * pixels (no resampling blur): an ellipse around the face (face_scale), or
 * FaceMask's mask on the atlas when connected; both with a soft edge.
 *
 * Inputs : 0 atlas (processed), 1 crops (VRFaceUnwarp 'crops'), 2 mask (optional, atlas size)
 * Outputs: 0 frame (Frame), 1 image (cv::Mat, when connected)
 */

#include <cmath>
#include <sstream>
#include "VRFaceRewarpModule.h"
#include "../DataStream.h"
#include "../Log.h"
#include "../vr/VrGpu.h"

namespace mantle {

MODULE_DECLARE(VRFaceRewarp, "native",
               "VR video: puts the processed face views of VRFaceUnwarp back into the full-resolution frame, with soft edges, on the "
               "GPU. Only the faces are replaced; the output is a full-resolution GPU frame for VideoWriter.");

VRFaceRewarpModule::VRFaceRewarpModule() : Module(MANTLE_MODULE_INPUT | MANTLE_MODULE_OUTPUT) {
  MODULE_INIT();
  this->in_atlas = this->in_crops = this->in_mask = nullptr;
  this->fout = new DataStream("Frame");
  this->mout = new DataStream("cv::Mat");
  // each crop set holds its source frame (a GPU buffer) until its processed
  // atlas comes back: enough for ~0.6 s of face-model latency at 50 fps
  this->crops.max_items = 32;
  this->masks.max_items = 32;
  this->declareInput(0, &this->in_atlas,
                     new DataStreamInfo("atlas", "cv::Mat", "The atlas after processing (e.g. FaceSwap / FaceRestore)"));
  this->declareInput(1, &this->in_crops, new DataStreamInfo("crops", "VRCrops", "VRFaceUnwarp 'crops'"));
  this->declareInput(2, &this->in_mask,
                     new DataStreamInfo("mask", "cv::Mat", "Optional: which atlas pixels to put back (FaceMask 'mask' on the atlas)"));
  this->declareOutput(0, &this->fout, new DataStreamInfo("frame", "Frame", "Full-resolution result in GPU memory"));
  this->declareOutput(1, &this->mout, new DataStreamInfo("image", "cv::Mat", "Full-resolution result as image (converted when connected)"));

  this->properties["face_scale"] =
      new Property(1.5, "Without a mask: size of the replaced ellipse around each face, as a multiple of the face box");
  this->properties["face_scale"]->setMin(1);
  this->properties["face_scale"]->setMax(4);
  this->properties["feather"] = new Property(0.06, "Soft edge, as a fraction of the face view's size");
  this->properties["feather"]->setMin(0);
  this->properties["feather"]->setMax(1);
  this->properties["blend"] = new Property(1.0, "Mix of the processed faces over the original (0 = original)");
  this->properties["blend"]->setMin(0);
  this->properties["blend"]->setMax(1);
}

VRFaceRewarpModule::~VRFaceRewarpModule() {
  delete this->fout;
  delete this->mout;
}

void VRFaceRewarpModule::stop() {
  Module::stop();
  std::lock_guard<std::mutex> lk(this->mtx);
  this->crops.clear();
  this->masks.clear();
}

void VRFaceRewarpModule::notifyData(DataStream *source) {
  if(source == this->in_crops) {
    vr::CropSetPtr c;
    source->lock();
    if(source->getData() != nullptr) c = *static_cast<vr::CropSetPtr *>(source->getData());
    long seq = source->getSeq();
    source->unlock();
    if(c) {
      std::lock_guard<std::mutex> lk(this->mtx);
      this->crops.add(seq, c);
    }
    return;
  }
  if(source == this->in_mask) {
    cv::Mat m;
    source->lock();
    if(source->getData() != nullptr) m = static_cast<cv::Mat *>(source->getData())->clone();  // the producer may reuse its buffer
    long seq = source->getSeq();
    source->unlock();
    if(!m.empty()) {
      std::lock_guard<std::mutex> lk(this->mtx);
      this->masks.add(seq, m);
    }
    return;
  }
  this->notifyUpdate();  // atlas: put it back
}

// Blend weights at 1/kWScale of the atlas resolution: they are smooth, and the
// GPU samples them bilinearly. Cells are multiples of 128 px, so they divide.
static const int kWScale = 4;

cv::Mat VRFaceRewarpModule::weights(const vr::CropSet &s, const cv::Mat &mask) {
  cv::Mat w = cv::Mat::zeros(s.atlas_h / kWScale, s.atlas_w / kWScale, CV_8U);
  if(s.crops.empty()) return w;
  int S = s.crops[0].cell / kWScale;
  double feather = std::min(0.3, std::max(0.0, this->property("feather").asDouble()));
  double fpx = feather * S;
  int key = S * 1000 + (int)std::lround(fpx * 10);
  if(this->ramp_key != key) {
    // soft border of a cell: the view's edge never shows as a seam
    this->ramp_key = key;
    this->cell_ramp = cv::Mat::zeros(S, S, CV_32F);
    int in = std::max(1, (int)std::lround(fpx));
    if(S - 2 * in > 0) cv::rectangle(this->cell_ramp, cv::Rect(in, in, S - 2 * in, S - 2 * in), cv::Scalar(1), cv::FILLED);
    if(fpx > 0.5) cv::GaussianBlur(this->cell_ramp, this->cell_ramp, cv::Size(), fpx * 0.5);
  }
  double scale = this->property("face_scale").asDouble();
  double blend = std::min(1.0, std::max(0.0, this->property("blend").asDouble()));
  bool use_mask = !mask.empty() && mask.cols == s.atlas_w && mask.rows == s.atlas_h && mask.type() == CV_8UC1;
  for(const vr::Crop &c : s.crops) {
    if(c.cell / kWScale != S || c.cell % kWScale != 0) continue;
    cv::Rect cell(c.cell_x / kWScale, c.cell_y / kWScale, S, S);
    if((cell & cv::Rect(0, 0, w.cols, w.rows)) != cell) continue;
    cv::Mat face;
    if(use_mask) {
      cv::Mat small;
      cv::resize(mask(cv::Rect(c.cell_x, c.cell_y, c.cell, c.cell)), small, cv::Size(S, S), 0, 0, cv::INTER_AREA);
      small.convertTo(face, CV_32F, 1.0 / 255);
    } else {
      face = cv::Mat::zeros(S, S, CV_32F);
      if(c.face_box.width <= 0) continue;
      float k = 1.0f / kWScale;
      cv::Point2f ctr((c.face_box.x + c.face_box.width / 2) * k, (c.face_box.y + c.face_box.height / 2) * k);
      cv::ellipse(face, cv::RotatedRect(ctr, cv::Size2f(c.face_box.width * k * (float)scale, c.face_box.height * k * (float)scale), 0),
                  cv::Scalar(1), cv::FILLED, cv::LINE_AA);
      if(fpx > 0.5) cv::GaussianBlur(face, face, cv::Size(), fpx * 0.5);
    }
    cv::Mat m = face.mul(this->cell_ramp) * (255.0 * blend);
    m.convertTo(w(cell), CV_8U);
  }
  return w;
}

void VRFaceRewarpModule::update() {
  DataStream *in = this->in_atlas;
  if(in == nullptr) return;
  cv::Mat atlas;
  in->lock();
  if(in->getData() != nullptr) atlas = static_cast<cv::Mat *>(in->getData())->clone();  // the producer may reuse its buffer
  long seq = in->getSeq();
  in->unlock();

  vr::CropSetPtr cs;
  cv::Mat mask;
  long off = 0;
  {
    std::lock_guard<std::mutex> lk(this->mtx);
    this->crops.pick(seq, cs, &off);
    if(this->in_mask != nullptr) this->masks.pick(seq, mask);
  }
  this->inputsCopied();
  if(atlas.empty() || !cs) return;
  if(atlas.type() != CV_8UC3) {
    this->setError("atlas must be a 3-channel BGR image");
    return;
  }
  if(off != 0 || atlas.cols != cs->atlas_w || atlas.rows != cs->atlas_h) {
    this->unmatched++;  // the atlas of a frame whose crops are gone (or another size): skip it
    return;
  }

  FramePtr out;
  this->pasted = (int)cs->crops.size();
  if(cs->crops.empty()) {
    out = cs->frame;  // no face: the source frame as it is
  } else {
    out = vr::gpuRewarp(*cs, atlas, this->weights(*cs, mask));
    if(!out) {
      this->setError("GPU rewarp failed");
      return;
    }
  }
  Module::setCurrentSeq(seq);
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

std::string VRFaceRewarpModule::statusText() {
  std::ostringstream oss;
  oss << this->pasted << (this->pasted == 1 ? " face" : " faces") << " put back";
  if(this->unmatched > 0) oss << " · " << this->unmatched << " unmatched";
  return oss.str();
}

}  // namespace mantle

/*
 * ProxyComposite: large sources (e.g. 8K) are processed on a proxy (Video's
 * 'proxy' setting); this module puts the result back at full resolution.
 *
 * Where the processed proxy differs from the original proxy (found on a
 * coarse grid, then grown and feathered) the processed pixels are scaled up;
 * everywhere else the full-resolution pixels are kept. One Metal pass, the
 * output is a full-resolution GPU frame (e.g. for VideoWriter, no copy).
 *
 * The processed proxy arrives later than the source frame. Its frame number
 * is only a hint (a module combining an image with newer face data stamps
 * the newer number), so the source frame is the one, among the frames up to
 * that number, whose proxy matches the processed image best on a coarse grid.
 */

#include <cmath>
#include <sstream>
#include "ProxyCompositeModule.h"
#include "../DataStream.h"
#include "../Log.h"

namespace mantle {

MODULE_DECLARE(ProxyComposite, "native",
               "Puts the result of processing a proxy (Video 'proxy' setting) back into the full-resolution frame: changed areas "
               "come from the processed proxy, scaled up and blended with soft edges; the rest keeps full resolution. Runs on the "
               "GPU; the output is a full-resolution GPU frame for VideoWriter.");

static const size_t kPendingMax = 48;  // source frames kept while their proxy is processed

ProxyCompositeModule::ProxyCompositeModule() : Module(MANTLE_MODULE_INPUT | MANTLE_MODULE_OUTPUT) {
  MODULE_INIT();
  this->in_full = this->in_proxy = this->in_processed = nullptr;
  this->fout = new DataStream("Frame");
  this->mout = new DataStream("cv::Mat");
  this->declareInput(0, &this->in_full, new DataStreamInfo("full", "Frame", "Full-resolution source frame (Video 'frame')"));
  this->declareInput(1, &this->in_proxy, new DataStreamInfo("proxy", "cv::Mat", "The proxy as the source made it (Video 'video')"));
  this->declareInput(2, &this->in_processed, new DataStreamInfo("processed", "cv::Mat", "The proxy after processing"));
  this->declareOutput(0, &this->fout, new DataStreamInfo("frame", "Frame", "Full-resolution result in GPU memory"));
  this->declareOutput(1, &this->mout, new DataStreamInfo("image", "cv::Mat", "Full-resolution result as image (converted when connected)"));

  this->properties["threshold"] = new Property(3, "A pixel counts as changed when a channel differs by more than this (0..255)");
  this->properties["grow"] = new Property(8, "Grow the changed area by this many proxy pixels");
  this->properties["feather"] = new Property(12, "Soft edge width in proxy pixels");
}

ProxyCompositeModule::~ProxyCompositeModule() {
  delete this->fout;
  delete this->mout;
}

void ProxyCompositeModule::pairSource() {
  if(!this->last_full || this->last_full_seq != this->last_proxy_seq || this->last_proxy.empty()) return;
  if(!this->pending.empty() && this->pending.back().seq == this->last_full_seq) return;
  this->pending.push_back({this->last_full_seq, this->last_full, this->last_proxy});
  while(this->pending.size() > kPendingMax) this->pending.pop_front();
}

void ProxyCompositeModule::notifyData(DataStream *source) {
  if(source == this->in_full) {
    FramePtr f;
    source->lock();
    if(source->getData() != nullptr) f = *static_cast<FramePtr *>(source->getData());
    long seq = source->getSeq();
    source->unlock();
    std::lock_guard<std::mutex> lk(this->mtx);
    this->last_full = f;
    this->last_full_seq = seq;
    this->pairSource();
    return;
  }
  if(source == this->in_proxy) {
    cv::Mat m;
    source->lock();
    if(source->getData() != nullptr) m = *static_cast<cv::Mat *>(source->getData());  // shared: the source never changes it
    long seq = source->getSeq();
    source->unlock();
    std::lock_guard<std::mutex> lk(this->mtx);
    this->last_proxy = m;
    this->last_proxy_seq = seq;
    this->pairSource();
    return;
  }
  this->notifyUpdate();  // processed proxy: composite it
}

void ProxyCompositeModule::update() {
  DataStream *in = this->in_processed;
  if(in == nullptr) return;
  cv::Mat processed;
  in->lock();
  if(in->getData() != nullptr) processed = static_cast<cv::Mat *>(in->getData())->clone();
  long seq = in->getSeq();
  in->unlock();
  this->inputsCopied();
  if(processed.empty()) return;
  if(processed.type() != CV_8UC3) {
    this->setError("processed input must be a 3-channel BGR image");
    return;
  }

  // candidates: the newest frames numbered up to seq (the video may have looped)
  std::vector<Pending> cands;
  {
    std::lock_guard<std::mutex> lk(this->mtx);
    for(auto it = this->pending.rbegin(); it != this->pending.rend() && cands.size() < 6; ++it)
      if(it->seq <= seq && it->seq > seq - 6) cands.push_back(*it);
  }
  if(cands.empty()) {
    this->missed++;
    return;
  }
  // best match on a coarse grid (cheap): the processed image differs from
  // its own source only where it was changed
  const int step = 4;
  cv::Mat a, b;
  cv::resize(processed, a, cv::Size(), 1.0 / step, 1.0 / step, cv::INTER_NEAREST);
  size_t best = 0;
  double best_score = 1e30;
  for(size_t i = 0; i < cands.size(); i++) {
    if(cands[i].proxy.size() != processed.size()) continue;
    cv::Mat c, d;
    cv::resize(cands[i].proxy, c, a.size(), 0, 0, cv::INTER_NEAREST);
    cv::absdiff(a, c, d);
    // count changed cells, not the sum: the replaced faces weigh the same for every candidate
    cv::Mat g;
    cv::cvtColor(d, g, cv::COLOR_BGR2GRAY);
    double score = cv::countNonZero(g > 3);
    if(score < best_score) best_score = score, best = i;
  }
  Pending src = cands[best];
  if(src.proxy.size() != processed.size()) {
    this->setError("processed image must have the proxy's size");
    return;
  }
  {
    // older frames can no longer be needed
    std::lock_guard<std::mutex> lk(this->mtx);
    while(!this->pending.empty() && this->pending.front().seq<src.seq &&this->pending.front().seq> src.seq - 1000)
      this->pending.pop_front();
  }

  // changed area on the same coarse grid, grown and feathered
  cv::resize(src.proxy, b, a.size(), 0, 0, cv::INTER_NEAREST);
  cv::Mat diff, mask;
  cv::absdiff(a, b, diff);
  cv::Mat ch[3];
  cv::split(diff, ch);
  cv::max(ch[0], ch[1], mask);
  cv::max(mask, ch[2], mask);
  cv::threshold(mask, mask, (double)this->property("threshold").asInteger(), 255, cv::THRESH_BINARY);
  int grow = std::max(0, (int)this->property("grow").asInteger()) / step;
  if(grow > 0) cv::dilate(mask, mask, cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(2 * grow + 1, 2 * grow + 1)));
  int feather = std::max(0, (int)this->property("feather").asInteger()) / step;
  if(feather > 0) cv::GaussianBlur(mask, mask, cv::Size(), feather / 2.0 + 0.5);
  this->changed = cv::countNonZero(mask) / (double)mask.total();

  FramePtr out = this->changed > 0 ? compositeProxy(src.full, processed, mask) : src.full;  // nothing changed: the source as is
  if(!out) {
    this->setError("GPU composite failed");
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

std::string ProxyCompositeModule::statusText() {
  std::ostringstream oss;
  oss << (int)std::lround(this->changed * 100) << "% replaced";
  if(this->missed > 0) oss << " · " << this->missed << " unmatched";
  return oss.str();
}

}  // namespace mantle

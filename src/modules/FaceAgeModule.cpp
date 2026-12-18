/*
 * FaceAge: face re-aging with FRAN (Zoss et al., "Production-Ready Face
 * Re-Aging for Visual Effects", 2022; ONNX export from FaceFusion 3.6, MIT).
 *
 * Input 0 "image": camera image (best: FaceDetector's clean 'source').
 * Input 1 "faces": FaceDetector / FaceLandmarks / HeadPose 'faces' (needs the
 *                  5 landmarks). HeadPose's pose_weight fades the effect out
 *                  as the head turns away.
 *
 * Per face: align to the FFHQ template at 1024 px, run FRAN with
 * direction = [age, target_age] / 100, warp back and blend with a feathered
 * square. 'quality' picks a one-pass rewrite of the model made by
 * scripts/optimize-face-age.py (768 or 1024 px, 70-130 ms per face) or the
 * original (nine passes, ~0.5 s). The aging, not the picture, is scaled up to
 * 1024 px, so skin detail stays the camera's. It runs on a worker thread:
 *   - live input ('every_frame' off): faces are aged in turn; each frame pastes the
 *     latest result of its face, moved along with the face (optical flow);
 *   - 'every_frame' on (video files, recording): every frame waits for the model.
 * 'apply' = difference adds (aged - original) to the current face, so the
 * live mouth and eyes stay; 'face' pastes the aged face itself.
 *
 * There is no age estimation: set 'age' to the person's real age.
 */

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <opencv2/video/tracking.hpp>
#include "FaceAgeModule.h"
#include "FaceUtils.h"
#include "../Log.h"
#include "../Utils.h"

namespace mantle {

MODULE_DECLARE(FaceAge, "native",
               "Makes faces older or younger (FRAN re-aging network). Set the person's age and the target age. Connect FaceDetector "
               "'source' and 'faces' (or FaceLandmarks / HeadPose 'faces'). Live, the aged look updates about ten times "
               "per second; turn on 'every_frame' for video files and recordings.");
MODULE_CLASSIFY(FaceAge, "face-fx", "onnx", "face-edit");

static void fa_model_changed(Property *property, void *userdata) { static_cast<FaceAgeModule *>(userdata)->requestModelReload(); }

static const int FRAN_SIZE = 1024;

FaceAgeModule::FaceAgeModule() : FaceFxBase() {
  MODULE_INIT();
  if(this->output_infos.count(0)) this->output_infos[0]->setDescription("Image with re-aged faces (3-channel BGR)");
  this->properties["model"] = new Property("data/models/face_age_fran.onnx", "FRAN ONNX model (1x3x1024x1024 'target' + 'direction')");
  this->properties["model"]->addCallback(fa_model_changed, this);
  this->properties["quality"] =
      new Property("fast",
                   "fast: one pass at 768 px; full: one pass at 1024 px, about half the speed, finer wrinkles; original: "
                   "the model as published, nine passes, ~0.5 s per face. fast and full need the files from "
                   "scripts/optimize-face-age.py (else the original runs)");
  this->properties["quality"]->setChoices("fast;full;original");
  this->properties["quality"]->addCallback(fa_model_changed, this);
  this->properties["backend"] = new Property("coreml_fp16", OnnxModel::backendHelp());
  this->properties["backend"]->setChoices(OnnxModel::backendChoices());
  this->properties["backend"]->addCallback(fa_model_changed, this);
  this->properties["model_info"] = new Property("", "Loaded model: its inputs, inference engine and load time");
  this->properties["model_info"]->setReadOnly(true);

  this->properties["age"] = new Property(30, "The person's real age (there is no age estimation)");
  this->properties["age"]->setMin(1);
  this->properties["age"]->setMax(100);
  this->properties["target_age"] = new Property(70, "Age to turn the face into. Speed: no cost");
  this->properties["target_age"]->setMin(1);
  this->properties["target_age"]->setMax(100);
  this->properties["apply"] =
      new Property("difference",
                   "difference: add the aging (aged - original) to the current face, so live expressions stay; face: paste the aged "
                   "face itself (sharper, but the expression lags the model on live input)");
  this->properties["apply"]->setChoices("difference;face");
  this->properties["keep_live"] =
      new Property(true,
                   "difference, live: fade the aging out over the eyes and mouth while the result is older than the frame, so a moving "
                   "mouth leaves no ghost outline (eyes and lips then look their real age)");
  this->properties["blend"] = new Property(1.0, "Strength of the effect 0..1");
  this->properties["blend"]->setMin(0);
  this->properties["blend"]->setMax(1);
  this->properties["feather"] = new Property(0.12, "Soft edge of the pasted face square, as a fraction of its size");
  this->properties["every_frame"] = new Property(false,
                                                 "Wait for the model on every frame: for video files and recordings (each frame then takes "
                                                 "~0.1 s per face). Off = live: frames keep flowing and each face's aged look updates when "
                                                 "the model gets to it");
  this->properties["max_faces"] = new Property(1, "Age at most this many faces (largest first). Speed: each face runs the model");
  this->properties["max_faces"]->setMin(1);
  this->properties["max_faces"]->setMax(8);
  this->properties["min_face"] = new Property(48, "Skip faces narrower than this (px)");
  this->properties["min_face"]->setMin(0);
  this->setPropertyGroup("Model", {"quality", "backend", "model", "model_info"});
  this->setPropertyGroup("Age", {"age", "target_age", "apply", "keep_live", "blend", "feather", "every_frame"});
  this->setPropertyShowIf("apply=difference", {"keep_live"});
  this->setPropertyGroup("Faces", {"max_faces", "min_face"});
  this->addTriggerProperties();
  this->addDebugProperties();
}

FaceAgeModule::~FaceAgeModule() { this->stopWorker(); }

void FaceAgeModule::stop() {
  this->stopWorker();
  FaceFxBase::stop();
  std::lock_guard<std::mutex> g(this->wm);
  this->results.clear();
  this->shown_delta.clear();
}

void FaceAgeModule::startWorker() {
  if(this->worker.joinable()) return;
  this->quit = false;
  this->has_job = false;
  this->busy = false;
  this->worker = std::thread(&FaceAgeModule::workerLoop, this);
}

void FaceAgeModule::stopWorker() {
  {
    std::lock_guard<std::mutex> g(this->wm);
    this->quit = true;
  }
  this->wcv.notify_all();
  if(this->worker.joinable()) this->worker.join();
}

bool FaceAgeModule::loadModel() {
  this->reload = false;
  std::string file = this->property("model").asString(), quality = this->property("quality").asString();
  this->net_size = FRAN_SIZE;
  if(quality != "original" && file.size() > 5) {
    int size = quality == "fast" ? 768 : 1024;
    std::string rewritten = file.substr(0, file.size() - 5) + "_" + std::to_string(size) + ".onnx";
    if(std::filesystem::exists(Utils::resolvePath(rewritten))) {
      file = rewritten;
      this->net_size = size;
    } else {
      LOGM(MANTLE_WARNING, "no " << rewritten << ", using the slow original: run uv run scripts/optimize-face-age.py");
    }
  }
  if(!this->net.load(file, this->property("backend").asString())) {
    this->setError("Unable to load " + file + " (scripts/download-models.sh edit): " + this->net.error());
    this->property("model_info").setInfo("");
    return false;
  }
  this->property("model_info").setInfo(this->net.describe());
  std::lock_guard<std::mutex> g(this->wm);
  this->engine_name = this->net.engine();
  this->results.clear();
  return true;
}

cv::Mat FaceAgeModule::infer(const Job &j) {
  if(this->reload && !this->loadModel()) return cv::Mat();
  if(this->net.empty()) return cv::Mat();
  cv::Mat small = j.crop;
  if(this->net_size != j.crop.cols) cv::resize(j.crop, small, cv::Size(this->net_size, this->net_size), 0, 0, cv::INTER_AREA);
  cv::Mat blob = cv::dnn::blobFromImage(small, 1.0 / 255, small.size(), cv::Scalar(), true, false, CV_32F);
  int one[1] = {2};
  cv::Mat dir(1, one, CV_32F);
  dir.at<float>(0) = j.dir[0];
  dir.at<float>(1) = j.dir[1];
  cv::Mat out;
  try {
    out = this->net.run({std::make_pair(std::string("target"), blob), std::make_pair(std::string("direction"), dir)});
  } catch(std::exception &e) {
    LOGM(MANTLE_ERROR, "FRAN inference failed: " << e.what());
    this->setError(std::string("FRAN inference failed: ") + e.what());
    this->net.release();
    return cv::Mat();
  }
  if(out.dims != 4 || out.size[1] != 3) return cv::Mat();
  int H = out.size[2], W = out.size[3];
  std::vector<cv::Mat> ch(3);
  for(int c = 0; c < 3; c++) cv::Mat(H, W, CV_32F, out.ptr<float>(0, c)).convertTo(ch[2 - c], CV_8U, 255.0);  // RGB 0..1 -> BGR
  cv::Mat face;
  cv::merge(ch, face);
  if(face.size() != j.crop.size()) {
    cv::Mat change;
    cv::subtract(face, small, change, cv::noArray(), CV_16SC3);
    cv::resize(change, change, j.crop.size(), 0, 0, cv::INTER_LINEAR);
    cv::add(j.crop, change, face, cv::noArray(), CV_8UC3);
  }
  return face;
}

void FaceAgeModule::workerLoop() {
  std::unique_lock<std::mutex> lk(this->wm);
  while(true) {
    this->wcv.wait(lk, [this] { return this->quit || this->has_job; });
    if(this->quit) break;
    Job j = this->job;
    this->busy = true;
    lk.unlock();
    int64 t0 = cv::getTickCount();
    cv::Mat aged = this->infer(j);
    double ms = msSince(t0);
    cv::Mat delta, delta_live, before;
    if(!aged.empty()) {
      before = gray256(j.crop);
      cv::subtract(aged, j.crop, delta, cv::noArray(), CV_16SC3);
      // the same, faded out over the eyes and mouth (FFHQ template spots), for later frames
      if(this->live_mask.empty()) {
        const int N = FRAN_SIZE;
        cv::Mat m(N, N, CV_32F, cv::Scalar(1));
        cv::ellipse(m, cv::Point(377 * N / 1000, 469 * N / 1000), cv::Size(80 * N / 1000, 50 * N / 1000), 0, 0, 360, cv::Scalar(0),
                    cv::FILLED);
        cv::ellipse(m, cv::Point(623 * N / 1000, 469 * N / 1000), cv::Size(80 * N / 1000, 50 * N / 1000), 0, 0, 360, cv::Scalar(0),
                    cv::FILLED);
        cv::ellipse(m, cv::Point(502 * N / 1000, 727 * N / 1000), cv::Size(150 * N / 1000, 80 * N / 1000), 0, 0, 360, cv::Scalar(0),
                    cv::FILLED);
        cv::GaussianBlur(m, m, cv::Size(0, 0), 0.025 * N);
        cv::Mat m3;
        cv::merge(std::vector<cv::Mat>(3, m), m3);
        this->live_mask = m3;
      }
      cv::Mat f;
      delta.convertTo(f, CV_32FC3);
      cv::multiply(f, this->live_mask, f);
      f.convertTo(delta_live, CV_16SC3);
    }
    lk.lock();
    if(!aged.empty()) {
      Result &r = this->results[j.id];
      r.aged = aged;
      r.delta = delta;
      r.before = before;
      r.delta_live = delta_live;
      r.dir[0] = j.dir[0];
      r.dir[1] = j.dir[1];
      r.done = j.frame;
      for(int k = 0; k < 5; k++) r.shape[k] = j.shape[k];
      this->last_ms = ms;
    }
    this->has_job = false;
    this->busy = false;
    this->wcv.notify_all();
  }
}

void FaceAgeModule::render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t) {
  this->startWorker();
  this->frame_no++;
  const int N = FRAN_SIZE;
  double blend = this->property("blend").asDouble();
  bool every = this->property("every_frame").asBool(), diff = this->property("apply").asString() == "difference";
  bool keep_live = this->property("keep_live").asBool();
  float dir[2] = {(float)std::min(1.0, std::max(0.0, this->property("age").asDouble() / 100)),
                  (float)std::min(1.0, std::max(0.0, this->property("target_age").asDouble() / 100))};

  std::vector<const Person *> order = this->largestFaces(people, [](const Person &p) { return p.pose_weight > 0.01; });

  const cv::Mat &paste_mask = this->featherMask(N, this->property("feather").asDouble());

  int pending = 0;
  // aligned crops of this frame
  std::vector<cv::Mat> Ms(order.size()), crops(order.size());
  for(size_t i = 0; i < order.size(); i++) {
    if(!alignFace(*order[i], "ffhq", N, Ms[i])) continue;
    cv::warpAffine(frame, crops[i], Ms[i], cv::Size(N, N), cv::INTER_LINEAR, cv::BORDER_REFLECT);
  }

  std::unique_lock<std::mutex> lk(this->wm);
  for(size_t i = 0; i < order.size(); i++) {
    if(crops[i].empty()) continue;
    const Person &p = *order[i];
    Result &r = this->results[p.id];
    r.seen = (int)this->frame_no;
    bool stale = r.aged.empty() || r.dir[0] != dir[0] || r.dir[1] != dir[1];
    if(every) {
      // run this face now and wait for it
      this->wcv.wait(lk, [this] { return !this->has_job || this->quit; });
      this->job.id = p.id;
      this->job.crop = crops[i];
      this->job.dir[0] = dir[0];
      this->job.dir[1] = dir[1];
      this->job.frame = this->frame_no;
      alignedShape(p, Ms[i], N, this->job.shape);
      this->has_job = true;
      this->wcv.notify_all();
      this->wcv.wait(lk, [this] { return !this->has_job || this->quit; });
    } else if(stale) {
      pending++;
    }
  }
  if(!every && !this->has_job && !order.empty()) {
    // live: hand the worker the face whose result is oldest (or missing / out of date)
    int best = -1;
    long best_done = 0;
    for(size_t i = 0; i < order.size(); i++) {
      if(crops[i].empty()) continue;
      const Result &r = this->results[order[i]->id];
      bool stale = r.aged.empty() || r.dir[0] != dir[0] || r.dir[1] != dir[1];
      long done = stale ? -1 : r.done;
      if(best < 0 || done < best_done) {
        best = (int)i;
        best_done = done;
      }
    }
    if(best >= 0) {
      this->job.id = order[best]->id;
      this->job.crop = crops[best];
      this->job.dir[0] = dir[0];
      this->job.dir[1] = dir[1];
      this->job.frame = this->frame_no;
      alignedShape(*order[best], Ms[best], N, this->job.shape);
      this->has_job = true;
      this->wcv.notify_all();
    }
  }
  // paste the latest result of each face (shared Mats: the worker replaces, never writes into them)
  std::vector<std::pair<size_t, Result> > paste;
  for(size_t i = 0; i < order.size(); i++)
    if(!crops[i].empty()) {
      const Result &r = this->results[order[i]->id];
      if(!r.aged.empty()) paste.push_back(std::make_pair(i, r));
    }
  // forget faces not seen for a while
  for(std::map<int, Result>::iterator it = this->results.begin(); it != this->results.end();) {
    if((int)this->frame_no - it->second.seen > 60)
      this->results.erase(it++);
    else
      ++it;
  }
  for(auto it = this->shown_delta.begin(); it != this->shown_delta.end();)
    it = this->results.count(it->first) ? std::next(it) : this->shown_delta.erase(it);
  double ms = this->last_ms;
  this->shown = (int)paste.size();
  this->pending = pending;
  lk.unlock();

  for(size_t k = 0; k < paste.size(); k++) {
    size_t i = paste[k].first;
    const Result &r = paste[k].second;
    const Person &p = *order[i];
    cv::Mat face;
    bool live = keep_live && r.done != this->frame_no;  // result from an earlier frame
    // a result from another pose or expression (head turned, mouth opened since)
    // no longer fits: move it along, fade it out when too far off until the model has caught up
    double fade = 1;
    if(r.done != this->frame_no) {
      cv::Point2f now[5];
      alignedShape(p, Ms[i], N, now);
      double d = 0;
      for(int k = 0; k < 5; k++) d += cv::norm(now[k] - r.shape[k]) / 5;
      double x = std::min(1.0, std::max(0.0, (d - 0.05) / (0.12 - 0.05)));
      fade = 1 - x * x * (3 - 2 * x);
      if(fade <= 0.01) continue;
    }
    if(diff) {
      cv::Mat delta = live ? r.delta_live : r.delta;
      if(r.done != this->frame_no) {
        delta = moved(delta, flowBetween(gray256(crops[i]), r.before, cv::DISOpticalFlow::PRESET_FAST, 4), 1);
        // glide to a new result within ~0.1 s instead of jumping
        cv::Mat &shown = this->shown_delta[p.id];
        if(!shown.empty()) {
          double step = 1 - std::exp(-dt / 0.06);
          cv::addWeighted(shown, 1 - step, delta, step, 0, delta);
        }
        shown = delta;
      }
      cv::add(crops[i], delta, face, cv::noArray(), CV_8UC3);  // saturates
    } else
      face = r.aged;
    pasteAligned(frame, face, Ms[i], paste_mask, blend * p.pose_weight * fade);
    if(this->debugOn())
      this->debugFace(p, Ms[i], N, r.done == this->frame_no ? DEBUG_RAN : DEBUG_REUSED,
                      "aged " + std::to_string((int)std::lround(ms)) + " ms, " + std::to_string(this->frame_no - r.done) + " frames old");
  }
}

std::string FaceAgeModule::statusText() {
  std::lock_guard<std::mutex> g(this->wm);
  std::string s = std::to_string(this->shown) + (this->shown == 1 ? " face" : " faces") + " aged";
  if(this->pending) s += " · " + std::to_string(this->pending) + " waiting";
  if(this->last_ms > 0) s += " · " + std::to_string((int)std::lround(this->last_ms)) + " ms";
  return s;
}

std::string FaceAgeModule::infoText() {
  std::string eng;
  {
    std::lock_guard<std::mutex> g(this->wm);
    eng = this->engine_name;
  }
  std::string base = Module::infoText();
  return eng.empty() ? base : base + " · " + eng;
}

}  // namespace mantle

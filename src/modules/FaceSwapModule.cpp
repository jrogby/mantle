/*
 * FaceSwap: inswapper-style face swapping (InsightFace inswapper_128, fp32
 * or fp16, and repackaged variants such as moderno-faceswap-core).
 *
 * Input 0 "image": camera image (best: FaceDetector's clean 'source').
 * Input 1 "faces": FaceDetector / MultiPersonTracker 'faces' (needs the 5
 *                  landmarks: eyes, nose, mouth corners).
 * Input 2 "mask" : optional FaceMask 'mask' (frame size): swap only where
 *                  set, so hands/hair in front of the face stay.
 *
 * Source identity ('source'):
 *   image        - the largest face in 'source_image' (detected with YuNet);
 *   capture      - set 'capture' to grab the largest face from the live frame;
 *   swap_people  - everyone gets the identity of the next person (left to
 *                  right, last one gets the first): two people swap faces;
 *   input        - live: the largest face on inputs 3 "source_image" and
 *                  4 "source_faces" (e.g. a camera FaceDetector), refreshed
 *                  every 'source_refresh' frames and smoothed over time, put
 *                  on the faces of input 0/1 (e.g. a video).
 *
 * Per identity: align to ArcFace 112, run the recognizer (w600k_r50) ->
 * 512-d embedding, normalize, multiply by the swapper's 'emap' (read from the
 * model file's last initializer) and normalize again -> latent.
 * Per target face: align to arcface_128 (128 px), run the swapper with the
 * latent, paste back with a feathered mask (x optional input mask).
 *
 * The swapper outputs 128x128: chain FaceRestore (gpen_256 is fast) after
 * this module for a sharper face.
 *
 * Use with consent: only swap faces of people who agreed to it, and do not
 * present the result as real footage.
 */

#include <assert.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/core/utils/logger.hpp>
#include <opencv2/objdetect/face.hpp>
#include "FaceSwapModule.h"
#include "../Log.h"
#include "../Utils.h"

namespace mantle {

MODULE_DECLARE(FaceSwap, "native",
               "Face swap (inswapper_128 / moderno-faceswap-core ONNX + ArcFace): gives every detected face the identity from a source "
               "image, a face captured from the camera, or swaps people with each other. Connect FaceDetector 'faces' and 'source', "
               "optionally FaceMask 'mask'. Chain FaceRestore after it for a sharper face.");

static void fs_model_changed(Property *property, void *userdata) {
  assert(userdata != nullptr);
  static_cast<FaceSwapModule *>(userdata)->requestModelReload();
}

static void fs_source_changed(Property *property, void *userdata) {
  assert(userdata != nullptr);
  static_cast<FaceSwapModule *>(userdata)->requestSourceReload();
}

static void fs_preset_changed(Property *property, void *userdata) {
  assert(userdata != nullptr);
  static_cast<FaceSwapModule *>(userdata)->applyPreset();
}

struct SwapPreset {
  const char *name, *model;
};

static const SwapPreset PRESETS[] = {
    {"inswapper_128_fp16", "data/models/face_swap_inswapper_128_fp16.onnx"},
    {"moderno_core_v1.1", "data/models/face_swap_moderno_core_v1.1.onnx"},
};

static const int SWAP_SIZE = 128;  // inswapper in/out
static const int ARC_SIZE = 112;   // ArcFace input

FaceSwapModule::FaceSwapModule() : FaceFxBase(), msettings(this, {"blend", "feather", "color_match", "interval"}) {
  MODULE_INIT();
  this->model_loaded = false;
  this->source_dirty = true;
  this->frame_no = 0;
  this->paste_mask_key = 0;
  this->input_mask = nullptr;
  this->in_mask_age = 1000;
  this->input_src_image = nullptr;
  this->input_src_faces = nullptr;
  this->src_age = 1000;
  this->src_frames = 1000;

  if(this->output_infos.count(0)) this->output_infos[0]->setDescription("Image with swapped faces (3-channel BGR)");
  this->declareInput(2, &this->input_mask,
                     new DataStreamInfo("mask", "cv::Mat", "Optional FaceMask 'mask' (1-channel, frame size): swap only where set"));
  this->declareInput(
      3, &this->input_src_image,
      new DataStreamInfo("source_image", "cv::Mat", "source = input: frame with the source face (e.g. camera FaceDetector 'source')"));
  this->declareInput(4, &this->input_src_faces,
                     new DataStreamInfo("source_faces", "face",
                                        "source = input: faces of source_image (e.g. camera FaceDetector 'faces'); the largest is used"));

  this->properties["preset"] =
      new Property("inswapper_128_fp16", "Face swap model (inswapper format, 128 px). custom: your own inswapper-format ONNX file");
  this->properties["preset"]->setChoices("inswapper_128_fp16;moderno_core_v1.1;custom");
  this->properties["model"] =
      new Property(PRESETS[0].model, "Your inswapper-format ONNX model (target 1x3x128x128, source identity 1x512)");
  this->properties["recognizer"] = new Property("data/models/face_recognizer_arcface_w600k_r50.onnx",
                                                "ArcFace ONNX model for the identity embedding (1x3x112x112 -> 512)");
  this->properties["backend"] = new Property("coreml", OnnxModel::backendHelp());
  this->properties["backend"]->setChoices(OnnxModel::backendChoices());
  this->properties["model_info"] = new Property("", "Loaded swap model: its inputs (from the file), inference engine and load time");
  this->properties["model_info"]->setReadOnly(true);
  this->properties["model"]->addCallback(fs_model_changed, this);
  this->properties["recognizer"]->addCallback(fs_model_changed, this);
  this->properties["backend"]->addCallback(fs_model_changed, this);
  this->properties["preset"]->addCallback(fs_preset_changed, this);

  this->properties["source"] =
      new Property("image", "Identity to put on the faces: from source_image, captured from the camera, or people swap with each other");
  this->properties["source"]->setChoices("image;capture;swap_people;input");
  this->properties["source_image"] = new Property("", "Image file with the source face (largest face is used)");
  this->properties["source_image"]->addCallback(fs_source_changed, this);
  this->properties["source_detector"] =
      new Property("data/models/face_detection_yunet_2023mar.onnx", "YuNet model used to find the face in source_image");
  this->properties["source_refresh"] = new Property(10, "source = input: recompute the live source identity every N frames");
  this->properties["source_refresh"]->setMin(1);
  this->properties["source_refresh"]->setMax(300);
  this->properties["source_smoothing"] = new Property(
      0.7, "source = input: keep this much of the previous identity on each refresh (0 = follow instantly, stabler when higher)");
  this->properties["capture"] =
      new Property(false, "Set to grab the largest face in the current frame as the source (source = capture); resets itself");

  this->properties["blend"] = new Property(1.0, "Mix of swapped face over the original (0 = original, 1 = fully swapped). Speed: no cost");
  this->properties["blend"]->setMin(0);
  this->properties["blend"]->setMax(1);
  this->properties["feather"] =
      new Property(0.1,
                   "Soft edge of the pasted face square, as a fraction of its size. Without a FaceMask on the 'mask' input this is "
                   "the only blending between the new face and the frame: raise it if the square's edge shows. With a FaceMask, "
                   "the mask shapes the face and this only softens the square's outer edge. Speed: no cost");
  this->properties["color_match"] =
      new Property(1.0,
                   "Match the swapped face's colour and brightness to the original face (LAB mean and contrast of the face centre, "
                   "smoothed over frames). Removes seams on cheeks and forehead when the source face has another skin tone or "
                   "light. 0 = off, 1 = full match. Speed: no noticeable cost (~0.4 ms per face)");
  this->properties["color_match"]->setMin(0);
  this->properties["color_match"]->setMax(1);
  this->properties["interval"] = new Property(
      1,
      "Speed trick for live input the model cannot keep up with: run it on each face only every N frames and re-paste the last "
      "result at the face's new position in between (the face then lags expressions and head turns). 1 = every frame: "
      "keep 1 for video files and recordings. Speed: the model runs 1/N as often");
  this->properties["interval"]->setMin(1);
  this->properties["interval"]->setMax(300);
  this->properties["max_faces"] = new Property(
      2,
      "Swap at most this many faces per frame (largest first). Speed: each face runs the swap model once (~45 ms per face on an M3 Max)");
  this->properties["max_faces"]->setMin(1);
  this->properties["max_faces"]->setMax(32);
  this->properties["min_face"] = new Property(32, "Skip faces narrower than this (px)");
  this->properties["min_face"]->setMin(0);
  this->setPropertyGroup("Model", {"backend", "preset", "model", "recognizer"});
  this->setPropertyGroup("Model settings", {"blend", "feather", "color_match", "interval"});
  this->setPropertyGroup("Source", {"source", "source_image", "capture", "source_refresh", "source_smoothing", "source_detector"});
  this->setPropertyGroup("Faces", {"max_faces", "min_face"});
  this->setPropertyGroup("Internal", {"model_info"});
  this->setPropertyShowIf("preset=custom", {"model", "recognizer"});
  this->setPropertyShowIf("source=image", {"source_image", "source_detector"});
  this->setPropertyShowIf("source=capture", {"capture"});
  this->setPropertyShowIf("source=input", {"source_refresh", "source_smoothing"});
  this->addDebugProperties();
  this->msettings.attach();
}

FaceSwapModule::~FaceSwapModule() {}

void FaceSwapModule::stop() {
  FaceFxBase::stop();
  this->targets.clear();
  this->in_mask.clear();
  this->src_frame.release();
  this->src_people.clear();
  this->src_embedding.release();
  this->src_age = this->src_frames = 1000;
}

void FaceSwapModule::applyPreset() {
  std::string name = this->property("preset").asString();
  for(size_t i = 0; i < sizeof(PRESETS) / sizeof(PRESETS[0]); i++)
    if(name == PRESETS[i].name) this->property("model").set(std::string(PRESETS[i].model));
  this->requestModelReload();
  this->msettings.presetPicked();
}

void FaceSwapModule::notifyData(DataStream *input) {
  // live source streams: copy under our module lock (producers reuse buffers)
  if(input != nullptr && input == this->input_src_faces) {
    readPeople(input, this->src_people);
    return;
  }
  if(input != nullptr && input == this->input_src_image) {
    input->lock();
    cv::Mat *m = static_cast<cv::Mat *>(input->getData());
    if(m != nullptr && !m->empty()) {
      if(m->channels() == 1)
        cv::cvtColor(*m, this->src_frame, cv::COLOR_GRAY2BGR);
      else
        m->copyTo(this->src_frame);
      this->src_age = 0;
    }
    input->unlock();
    return;
  }
  if(input == nullptr || input != this->input_mask) {
    FaceFxBase::notifyData(input);
    return;
  }
  input->lock();
  cv::Mat *m = static_cast<cv::Mat *>(input->getData());
  if(m != nullptr && !m->empty()) {
    // a new buffer each time: readers share the previous one without copying
    cv::Mat fresh;
    if(m->channels() == 1)
      fresh = m->clone();
    else
      cv::cvtColor(*m, fresh, cv::COLOR_BGR2GRAY);
    this->in_mask.add(input->getSeq(), fresh);
    this->in_mask_age = 0;
  }
  input->unlock();
}

void FaceSwapModule::loadModels() {
  this->model_loaded = true;
  this->targets.clear();
  this->emap.release();
  std::string backend = this->property("backend").asString();
  std::string model = this->property("model").asString();
  std::string rec = this->property("recognizer").asString();
  if(!this->swapper.load(model, backend)) {
    this->setError("Unable to load face swap model " + model + ": " + this->swapper.error());
    return;
  }
  try {
    this->emap = OnnxModel::readInitializer(model, -1);
    if(this->emap.rows != 512 || this->emap.cols != 512)
      throw std::runtime_error("last initializer is " + std::to_string(this->emap.rows) + "x" + std::to_string(this->emap.cols) +
                               ", expected the 512x512 emap");
  } catch(std::exception &e) {
    this->emap.release();
    this->swapper.release();
    LOGM(MANTLE_ERROR, "no emap in " << model << ": " << e.what());
    this->setError("Face swap model has no emap (not an inswapper model?)");
    return;
  }
  // the ArcFace recognizer hangs compiling as MLProgram; NeuralNetwork runs it in ~3 ms
  std::string rec_backend = backend == "auto" || backend.rfind("coreml", 0) == 0 ? "coreml_nn" : backend;
  if(!this->recognizer.load(rec, rec_backend)) {
    this->swapper.release();
    this->setError("Unable to load face recognizer " + rec + ": " + this->recognizer.error());
    return;
  }
  this->property("model_info").setInfo(this->swapper.describe());
  // identities depend on the models: recompute
  this->source_dirty = true;
  this->source_latent.release();
  this->src_embedding.release();
  this->src_frames = 1000;
}

cv::Mat FaceSwapModule::embed(const cv::Mat &frame, const Person &p) {
  cv::Mat M;
  if(!alignFace(p, "arcface_112", ARC_SIZE, M)) return cv::Mat();
  cv::Mat crop;
  cv::warpAffine(frame, crop, M, cv::Size(ARC_SIZE, ARC_SIZE), cv::INTER_LINEAR, cv::BORDER_REFLECT);
  cv::Mat blob = cv::dnn::blobFromImage(crop, 1.0 / 127.5, crop.size(), cv::Scalar(127.5, 127.5, 127.5), true);
  cv::Mat e = this->recognizer.run({std::make_pair(std::string(), blob)});
  e = e.reshape(1, 1).clone();
  double n = cv::norm(e);
  if(n <= 0) return cv::Mat();
  return e / n;
}

cv::Mat FaceSwapModule::toLatent(const cv::Mat &embedding) {
  if(embedding.empty() || this->emap.empty()) return cv::Mat();
  cv::Mat l = embedding * this->emap;
  double n = cv::norm(l);
  return n > 0 ? cv::Mat(l / n) : cv::Mat();
}

cv::Mat FaceSwapModule::swap(const cv::Mat &crop, const cv::Mat &latent) {
  cv::Mat blob = cv::dnn::blobFromImage(crop, 1.0 / 255.0, crop.size(), cv::Scalar(), true);
  int shape[2] = {1, 512};
  cv::Mat src(2, shape, CV_32F, (void *)latent.ptr<float>());
  cv::Mat out = this->swapper.run({std::make_pair(std::string("target"), blob), std::make_pair(std::string("source"), src)});
  if(out.dims != 4 || out.size[1] != 3) return cv::Mat();
  int H = out.size[2], W = out.size[3];
  std::vector<cv::Mat> ch(3);
  for(int c = 0; c < 3; c++) {
    cv::Mat plane(H, W, CV_32F, out.ptr<float>(0, c));
    plane.convertTo(ch[c], CV_8U, 255.0);
  }
  std::swap(ch[0], ch[2]);  // RGB -> BGR
  cv::Mat face;
  cv::merge(ch, face);
  return face;
}

void FaceSwapModule::loadSourceImage() {
  this->source_dirty = false;
  this->source_latent.release();
  std::string file = this->property("source_image").asString();
  if(file.empty()) return;
  std::string resolved = Utils::resolvePath(file);
  std::error_code ec;
  if(!std::filesystem::is_regular_file(resolved, ec)) {
    this->setError("source_image not found: " + file);
    return;
  }
  cv::Mat img = cv::imread(resolved);
  if(img.empty()) {
    this->setError("source_image is not a readable image: " + file);
    return;
  }
  cv::Mat det;
  try {
    // FaceDetectorYN sets a dnn target internally: OpenCV 5 warns about it on every create
    cv::utils::logging::LogLevel lvl = cv::utils::logging::setLogLevel(cv::utils::logging::LOG_LEVEL_ERROR);
    cv::Ptr<cv::FaceDetectorYN> yn =
        cv::FaceDetectorYN::create(this->property("source_detector").asString(), "", img.size(), 0.6f, 0.3f, 50);
    cv::utils::logging::setLogLevel(lvl);
    yn->detect(img, det);
  } catch(cv::Exception &e) { LOGM(MANTLE_ERROR, "source face detection failed: " << e.what()); }
  int best = -1;
  float best_area = 0;
  for(int i = 0; i < det.rows; i++) {
    float a = det.at<float>(i, 2) * det.at<float>(i, 3);
    if(a > best_area) {
      best_area = a;
      best = i;
    }
  }
  if(best < 0) {
    this->setError("No face found in source_image " + file);
    return;
  }
  const float *r = det.ptr<float>(best);
  Person p;
  p.box = cv::Rect2f(r[0], r[1], r[2], r[3]);
  // YuNet: subject's right eye first; store by image position like FaceDetector
  cv::Point2f e1(r[4], r[5]), e2(r[6], r[7]), m1(r[10], r[11]), m2(r[12], r[13]);
  p.eye[0] = e1.x <= e2.x ? e1 : e2;
  p.eye[1] = e1.x <= e2.x ? e2 : e1;
  p.nose = cv::Point2f(r[8], r[9]);
  p.mouth[0] = m1.x <= m2.x ? m1 : m2;
  p.mouth[1] = m1.x <= m2.x ? m2 : m1;
  p.has_eyes = p.has_nose = p.has_mouth = true;
  this->source_latent = this->toLatent(this->embed(img, p));
  if(this->source_latent.empty())
    this->setError("Unable to compute the source identity");
  else
    LOGM(MANTLE_INFO, "source identity loaded from " << file);
}

void FaceSwapModule::updateLiveSource() {
  cv::Mat frame;
  std::vector<Person> people;
  this->lock();
  bool fresh = this->src_age++ < 30;
  if(fresh && ++this->src_frames >= std::max(1, this->property("source_refresh").asInteger())) {
    frame = this->src_frame.clone();
    people = this->src_people;
  }
  this->unlock();
  if(!fresh) {
    // source stream stopped: keep the last identity
    return;
  }
  if(frame.empty() || people.empty()) return;
  const Person *best = nullptr;
  for(size_t i = 0; i < people.size(); i++) {
    toPixels(people[i], (float)frame.cols, (float)frame.rows);
    if(people[i].has_eyes && people[i].has_nose && people[i].has_mouth && (!best || people[i].box.area() > best->box.area()))
      best = &people[i];
  }
  if(!best) return;
  cv::Mat e = this->embed(frame, *best);
  if(e.empty()) return;
  this->src_frames = 0;
  double k = std::min(0.98, std::max(0.0, this->property("source_smoothing").asDouble()));
  if(this->src_embedding.empty())
    this->src_embedding = e;
  else {
    cv::Mat m = this->src_embedding * k + e * (1 - k);
    double n = cv::norm(m);
    this->src_embedding = n > 0 ? cv::Mat(m / n) : e;
  }
  this->source_latent = this->toLatent(this->src_embedding);
}

void FaceSwapModule::render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t) {
  if(!this->model_loaded) this->loadModels();
  if(this->swapper.empty() || this->recognizer.empty() || this->emap.empty()) return;
  this->frame_no++;

  std::string mode = this->property("source").asString();
  if(mode == "image" && this->source_dirty) this->loadSourceImage();

  int interval = std::max(1, this->property("interval").asInteger());
  size_t max_faces = (size_t)std::max(1, this->property("max_faces").asInteger());
  float min_face = (float)this->property("min_face").asDouble();
  double blend = this->property("blend").asDouble();

  cv::Mat frame_mask;
  this->lock();
  if(this->in_mask_age++ < 15 && this->in_mask.pick(this->input_seq, frame_mask) && frame_mask.size() != frame.size())
    frame_mask.release();  // shared: notifyData never writes into it
  this->unlock();

  std::vector<const Person *> order;
  for(size_t i = 0; i < people.size(); i++)
    if(people[i].box.width >= min_face && people[i].has_eyes && people[i].has_nose && people[i].has_mouth) order.push_back(&people[i]);
  std::sort(order.begin(), order.end(), [](const Person *a, const Person *b) { return a->box.area() > b->box.area(); });
  if(order.size() > max_faces) order.resize(max_faces);

  try {
    // capture: largest face of this (clean) frame becomes the source
    if(this->property("capture").asBool()) {
      this->property("capture").set(false);
      if(!order.empty()) {
        this->source_latent = this->toLatent(this->embed(frame, *order[0]));
        LOGM(MANTLE_INFO, "captured source identity from face " << order[0]->id);
      }
    }

    if(mode == "input") this->updateLiveSource();

    // identity per face
    std::vector<cv::Mat> latents(order.size());
    if(mode == "swap_people") {
      // own embeddings (refreshed every 15 frames), then rotate left -> right
      for(size_t i = 0; i < order.size(); i++) {
        Target &tg = this->targets[order[i]->id];
        if(tg.embedding.empty() || ++tg.emb_frames >= 15) {
          tg.embedding = this->embed(frame, *order[i]);
          tg.emb_frames = 0;
        }
      }
      std::vector<size_t> lr(order.size());
      for(size_t i = 0; i < lr.size(); i++) lr[i] = i;
      std::sort(lr.begin(), lr.end(), [&](size_t a, size_t b) { return order[a]->box.x < order[b]->box.x; });
      for(size_t k = 0; lr.size() >= 2 && k < lr.size(); k++)
        latents[lr[k]] = this->toLatent(this->targets[order[lr[(k + 1) % lr.size()]]->id].embedding);
    } else {
      for(size_t i = 0; i < order.size(); i++) latents[i] = this->source_latent;
    }

    int key = SWAP_SIZE * 10000 + (int)std::lround(this->property("feather").asDouble() * 1000);
    if(this->paste_mask_key != key) {
      this->paste_mask_key = key;
      this->paste_mask = featherMask(SWAP_SIZE, this->property("feather").asDouble());
    }

    this->debugSkipped(people, order, min_face, true);
    for(size_t i = 0; i < order.size(); i++) {
      const Person &p = *order[i];
      Target &tg = this->targets[p.id];
      tg.seen = this->frame_no;
      if(latents[i].empty()) {
        if(this->debugOn())
          this->debugFace(p, cv::Mat(), 0, DEBUG_SKIPPED,
                          mode == "swap_people" ? "skipped: swap_people needs 2+ faces" : "skipped: no source identity");
        continue;
      }
      cv::Mat M;
      if(!alignFace(p, "arcface_128", SWAP_SIZE, M)) continue;
      if(p.pose_weight <= 0.01) {  // HeadPose: turned too far, keep the original
        if(this->debugOn()) this->debugFace(p, M, SWAP_SIZE, DEBUG_SKIPPED, "skipped: head turned away");
        continue;
      }
      bool new_id = tg.latent.empty() || cv::norm(tg.latent, latents[i]) > 1e-3;
      if(tg.face.empty() || new_id || ++tg.frames >= interval) {
        int64 t0 = cv::getTickCount();
        cv::Mat crop;
        cv::warpAffine(frame, crop, M, cv::Size(SWAP_SIZE, SWAP_SIZE), cv::INTER_LINEAR, cv::BORDER_REFLECT);
        cv::Mat face = this->swap(crop, latents[i]);
        if(face.empty()) continue;
        tg.face = face;
        tg.latent = latents[i].clone();
        tg.frames = 0;
        if(this->debugOn())
          this->debugFace(p, M, SWAP_SIZE, DEBUG_RAN, "swapped, " + std::to_string((int)std::lround(msSince(t0))) + " ms");
      } else if(this->debugOn()) {
        this->debugFace(p, M, SWAP_SIZE, DEBUG_REUSED, "reused " + std::to_string(tg.frames) + "/" + std::to_string(interval));
      }
      cv::Mat face = tg.face;
      double cm = this->property("color_match").asDouble();
      if(cm > 0) {
        cv::Mat orig;
        cv::warpAffine(frame, orig, M, cv::Size(SWAP_SIZE, SWAP_SIZE), cv::INTER_LINEAR, cv::BORDER_REFLECT);
        face = this->colorMatch(tg.face, orig, tg, std::min(1.0, cm));
      }
      pasteAligned(frame, face, M, this->paste_mask, blend * p.pose_weight, frame_mask);
    }
  } catch(std::exception &e) {
    LOGM(MANTLE_ERROR, "face swap failed: " << e.what());
    this->setError("Face swap inference failed");
    this->swapper.release();
    return;
  }

  for(std::map<int, Target>::iterator it = this->targets.begin(); it != this->targets.end();) {
    if(this->frame_no - it->second.seen > 30)
      this->targets.erase(it++);
    else
      ++it;
  }
}

// Shift the swapped face's LAB mean and contrast to the original face's,
// measured on the face centre (skin, not hair or background). The correction
// is smoothed per face so lighting changes do not flicker.
cv::Mat FaceSwapModule::colorMatch(const cv::Mat &face, const cv::Mat &orig, Target &tg, double strength) {
  if(this->cm_weight.empty()) {
    this->cm_weight = cv::Mat::zeros(SWAP_SIZE, SWAP_SIZE, CV_8U);
    cv::ellipse(this->cm_weight, cv::Point(SWAP_SIZE / 2, SWAP_SIZE * 37 / 64), cv::Size(SWAP_SIZE * 5 / 16, SWAP_SIZE * 3 / 8), 0, 0, 360,
                cv::Scalar(255), cv::FILLED);
  }
  cv::Mat flab, olab;
  cv::cvtColor(face, flab, cv::COLOR_BGR2Lab);
  cv::cvtColor(orig, olab, cv::COLOR_BGR2Lab);
  cv::Scalar fm, fs, om, os;
  cv::meanStdDev(flab, fm, fs, this->cm_weight);
  cv::meanStdDev(olab, om, os, this->cm_weight);
  cv::Scalar scale, shift;
  for(int c = 0; c < 3; c++) {
    double k = fs[c] > 1 ? std::min(2.0, std::max(0.5, os[c] / fs[c])) : 1.0;
    k = 1 + (k - 1) * strength;
    scale[c] = k;
    shift[c] = (fm[c] + (om[c] - fm[c]) * strength) - fm[c] * k;  // out = in * k + shift
  }
  if(!tg.cm_valid) {
    tg.cm_scale = scale;
    tg.cm_shift = shift;
    tg.cm_valid = true;
  } else {
    const double a = 0.3;  // smoothing: share of the new frame
    for(int c = 0; c < 3; c++) {
      tg.cm_scale[c] += (scale[c] - tg.cm_scale[c]) * a;
      tg.cm_shift[c] += (shift[c] - tg.cm_shift[c]) * a;
    }
  }
  std::vector<cv::Mat> ch;
  cv::split(flab, ch);
  for(int c = 0; c < 3; c++) ch[c].convertTo(ch[c], CV_8U, tg.cm_scale[c], tg.cm_shift[c]);
  cv::Mat out;
  cv::merge(ch, flab);
  cv::cvtColor(flab, out, cv::COLOR_Lab2BGR);
  return out;
}

std::string FaceSwapModule::infoText() {
  std::string eng = this->swapper.engine() + (this->recognizer.engine().empty() ? "" : " + rec " + this->recognizer.engine());
  std::string base = Module::infoText();
  return eng.empty() ? base : base + " \u00b7 " + eng;
}

}  // namespace mantle

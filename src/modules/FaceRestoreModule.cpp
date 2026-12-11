/*
 * FaceRestore: generic ONNX face restoration (GFPGAN v1.3/v1.4, CodeFormer,
 * GPEN-BFR-256/512, RestoreFormer, ... - any net that maps an aligned NxN face to a
 * restored NxN face: 1x3xNxN input, 1x3xNxN output, plus an optional scalar
 * fidelity input like CodeFormer's 'weight').
 *
 * Input 0 "image": camera image (best: FaceDetector's clean 'source').
 * Input 1 "faces": FaceDetector / MultiPersonTracker 'faces' (needs the 5
 *                  landmarks: eyes, nose, mouth corners).
 * Input 2 "mask" : optional FaceMask 'mask' (8-bit, frame size). Restored
 *                  pixels are only pasted where the mask is set, so hands,
 *                  glasses or hair in front of the face stay untouched.
 *
 * Per face:
 *   1. similarity transform from the 5 landmarks to the face template
 *      (property template: ffhq, or arcface_128 for GPEN-256)
 *      (scaled to input_size), warp the face into an aligned crop;
 *   2. run the network (every 'interval' frames per face ID - restoration is
 *      slow; in between the cached restored face is re-warped with the
 *      current landmarks, so it still follows head motion);
 *   3. warp back with the inverse transform and blend in with a feathered
 *      mask (times the optional input mask).
 *
 * 'preset' fills in model, input_size, normalize, color_order and the input
 * names; pick 'custom' to set them by hand.
 */

#include <assert.h>
#include <algorithm>
#include <cmath>
#include "FaceRestoreModule.h"
#include "../Log.h"

namespace mantle {

MODULE_DECLARE(
    FaceRestore, "native",
    "Restores/enhances faces with an ONNX face restoration network (presets: GFPGAN v1.4, CodeFormer, GPEN-256). Aligns each "
    "face from its 5 landmarks, runs the model and blends the result back. Connect FaceDetector 'faces' and 'source', "
    "optionally FaceMask 'mask' to keep occluders. Live input too slow for the model: 'interval' restores each face only every N frames.");

static void fr_model_changed(Property *property, void *userdata) {
  assert(userdata != nullptr);
  static_cast<FaceRestoreModule *>(userdata)->requestModelReload();
}

static void fr_preset_changed(Property *property, void *userdata) {
  assert(userdata != nullptr);
  static_cast<FaceRestoreModule *>(userdata)->applyPreset();
}

struct RestorePreset {
  const char *name, *model;
  int size;
  const char *normalize, *color_order, *input_name, *fidelity_input, *tmpl;
};

static const RestorePreset PRESETS[] = {
    {"gfpgan_1.4", "data/models/face_restore_gfpgan_v1.4.onnx", 512, "-1..1", "rgb", "", "", "ffhq"},
    {"codeformer", "data/models/face_restore_codeformer.onnx", 512, "-1..1", "rgb", "input", "weight", "ffhq"},
    {"gpen_256", "data/models/face_restore_gpen256.onnx", 256, "-1..1", "rgb", "", "", "arcface_128"},
};

FaceRestoreModule::FaceRestoreModule() : FaceFxBase(), msettings(this, {"template", "blend", "feather", "fidelity", "interval"}) {
  MODULE_INIT();
  this->model_loaded = false;
  this->frame_no = 0;
  this->paste_mask_size = 0;
  this->input_mask = nullptr;
  this->in_mask_age = 1000;

  if(this->output_infos.count(0)) this->output_infos[0]->setDescription("Image with restored faces (3-channel BGR)");
  this->declareInput(2, &this->input_mask,
                     new DataStreamInfo("mask", "cv::Mat", "Optional FaceMask 'mask' (1-channel, frame size): restore only where set"));

  this->properties["preset"] = new Property(
      "gfpgan_1.4",
      "Restoration model. gpen_256: fast (256 px), least flicker. gfpgan_1.4: 512 px, very close to the original face. "
      "codeformer: 512 px, slowest, adjustable with fidelity. custom: your own ONNX file. Speed (swap + mask + restore, M3 Max): "
      "gpen_256 ~17-20 fps, gfpgan_1.4 ~10 fps, codeformer ~6 fps");
  this->properties["preset"]->setChoices("gfpgan_1.4;codeformer;gpen_256;custom");
  this->properties["model"] =
      new Property(PRESETS[0].model, "Your ONNX restoration model (image 1x3xNxN in and out); describe its input under Custom model input");
  this->properties["input_size"] = new Property(512, "Model input/output size N in px");
  this->properties["input_size"]->setMin(64);
  this->properties["input_size"]->setMax(2048);
  this->properties["normalize"] = new Property("-1..1", "Pixel value range the model expects and returns");
  this->properties["normalize"]->setChoices("-1..1;0..1");
  this->properties["color_order"] = new Property("rgb", "Channel order the model expects");
  this->properties["color_order"]->setChoices("rgb;bgr");
  this->properties["template"] =
      new Property("ffhq",
                   "How the face is cut out for the model (where eyes, nose and mouth land in the square). Each model was trained on one: "
                   "ffhq for GFPGAN and CodeFormer, arcface_128 for GPEN-256. Another layout shows the model more or less of the face: "
                   "it can reduce flicker but adds artefacts. Picking a model sets its own layout");
  this->properties["template"]->setChoices(templateChoices());
  this->properties["input_name"] = new Property("", "Name of the image input (empty = first input)");
  this->properties["fidelity_input"] = new Property("", "Name of a scalar fidelity input, e.g. CodeFormer 'weight' (empty = none)");
  this->properties["fidelity"] = new Property(0.7,
                                              "Restoration strength, for models that take one (CodeFormer): 0 = strongest restoration, 1 = "
                                              "closest to the input face. Speed: no cost");
  this->properties["fidelity"]->setMin(0);
  this->properties["fidelity"]->setMax(1);
  this->properties["backend"] = new Property("coreml", OnnxModel::backendHelp());
  this->properties["backend"]->setChoices(OnnxModel::backendChoices());
  this->properties["model_info"] = new Property("", "Loaded model: its inputs (from the file), inference engine and load time");
  this->properties["model_info"]->setReadOnly(true);
  const char *reload[] = {"model", "input_size", "backend"};
  for(int i = 0; i < 3; i++) this->properties[reload[i]]->addCallback(fr_model_changed, this);
  this->properties["preset"]->addCallback(fr_preset_changed, this);

  this->properties["blend"] =
      new Property(1.0, "Mix of restored face over the original (0 = original, 1 = fully restored). Speed: no cost (the model still runs)");
  this->properties["blend"]->setMin(0);
  this->properties["blend"]->setMax(1);
  this->properties["feather"] =
      new Property(0.08,
                   "Soft edge of the pasted face square, as a fraction of its size. Without a FaceMask on the 'mask' input this is "
                   "the only blending between the new face and the frame: raise it if the square's edge shows. With a FaceMask, "
                   "the mask shapes the face and this only softens the square's outer edge");
  this->properties["interval"] = new Property(
      1,
      "Speed trick for live input the model cannot keep up with: run it on each face only every N frames and re-paste the last "
      "result at the face's new position in between (the face then lags expressions and head turns). 1 = every frame: "
      "keep 1 for video files and recordings. Speed: the model runs 1/N as often");
  this->properties["interval"]->setMin(1);
  this->properties["interval"]->setMax(300);
  this->properties["max_faces"] =
      new Property(2, "Restore at most this many faces per frame (largest first). Speed: each face runs the model once");
  this->properties["max_faces"]->setMin(1);
  this->properties["max_faces"]->setMax(32);
  this->properties["min_face"] = new Property(32, "Skip faces narrower than this (px)");
  this->properties["min_face"]->setMin(0);
  this->setPropertyGroup("Model", {"backend", "preset", "model"});
  this->setPropertyGroup("Model settings", {"template", "fidelity", "blend", "feather", "interval"});
  this->setPropertyGroup("Faces", {"max_faces", "min_face"});
  this->setPropertyGroup("Custom model input", {"input_size", "normalize", "color_order", "input_name", "fidelity_input"});
  this->setPropertyGroup("Internal", {"model_info"});
  this->setPropertyShowIf("preset=custom", {"model", "input_size", "normalize", "color_order", "input_name", "fidelity_input"});
  this->setPropertyShowIf("fidelity_input!=", {"fidelity"});
  this->addDebugProperties();
  this->msettings.attach();
}

FaceRestoreModule::~FaceRestoreModule() {}

void FaceRestoreModule::stop() {
  FaceFxBase::stop();
  this->cache.clear();
  this->in_mask.clear();
}

void FaceRestoreModule::applyPreset() {
  std::string name = this->property("preset").asString();
  for(size_t i = 0; i < sizeof(PRESETS) / sizeof(PRESETS[0]); i++) {
    const RestorePreset &p = PRESETS[i];
    if(name != p.name) continue;
    this->property("input_size").set(p.size);
    this->property("normalize").set(std::string(p.normalize));
    this->property("color_order").set(std::string(p.color_order));
    this->property("input_name").set(std::string(p.input_name));
    this->property("fidelity_input").set(std::string(p.fidelity_input));
    // switching the model remembers the old model's values and restores the
    // new one's: per-model values (template) only after it, if none remembered
    this->property("model").set(std::string(p.model));
    if(!this->msettings.remembered("template")) this->property("template").set(std::string(p.tmpl));
  }
  this->requestModelReload();
  this->msettings.presetPicked();
}

void FaceRestoreModule::notifyData(DataStream *input) {
  if(input == nullptr || input != this->input_mask) {
    FaceFxBase::notifyData(input);
    return;
  }
  // copy now: the producer reuses its buffer (called under our module lock)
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

void FaceRestoreModule::loadModel() {
  this->model_loaded = true;
  this->cache.clear();
  std::string model = this->property("model").asString();
  if(!this->net.load(model, this->property("backend").asString())) {
    this->setError("Unable to load face restore model " + model + ": " + this->net.error());
    this->property("model_info").setInfo("");
    return;
  }
  // what the file declares wins over preset/hand-set values: image size, the
  // image input's name and a scalar 'fidelity' input (CodeFormer)
  int size = this->net.imageSize();
  if(size > 0 && size != this->property("input_size").asInteger()) {
    LOGM(MANTLE_INFO, "input_size " << this->property("input_size").asInteger() << " -> " << size << " (from the model)");
    this->property("input_size").set(size);
  }
  std::string image_in, fid_in;
  for(const OnnxModel::Input &in : this->net.inputs()) {
    if(in.shape.size() == 4 && image_in.empty())
      image_in = in.name;
    else if(in.shape.size() <= 1 && fid_in.empty())
      fid_in = in.name;
  }
  if(!this->net.inputs().empty()) {
    if(this->property("input_name").asString() != image_in) this->property("input_name").set(image_in);
    if(this->property("fidelity_input").asString() != fid_in) this->property("fidelity_input").set(fid_in);
  }
  this->model_loaded = true;  // the input_size callback asked for a reload: this is that model
  this->property("model_info").setInfo(this->net.describe());
}

cv::Mat FaceRestoreModule::restore(const cv::Mat &crop) {
  bool sym = this->property("normalize").asString() == "-1..1";
  bool rgb = this->property("color_order").asString() == "rgb";
  cv::Mat blob;
  if(sym)
    blob = cv::dnn::blobFromImage(crop, 1.0 / 127.5, crop.size(), cv::Scalar(127.5, 127.5, 127.5), rgb, false, CV_32F);
  else
    blob = cv::dnn::blobFromImage(crop, 1.0 / 255.0, crop.size(), cv::Scalar(), rgb, false, CV_32F);
  // input names: the properties, but only those the loaded model has (just
  // after a preset change the properties can already describe the next
  // model while this one still runs)
  std::string img = this->property("input_name").asString(), fid = this->property("fidelity_input").asString();
  const std::vector<OnnxModel::Input> &ins = this->net.inputs();
  if(!ins.empty()) {
    auto has = [&](const std::string &n) {
      for(const OnnxModel::Input &i : ins)
        if(i.name == n) return true;
      return false;
    };
    if(!has(img)) img = "";  // first input
    if(!has(fid)) fid = "";
  }
  std::vector<std::pair<std::string, cv::Mat> > in;
  in.push_back(std::make_pair(img, blob));
  if(!fid.empty()) {
    int one[1] = {1};
    in.push_back(std::make_pair(fid, cv::Mat(1, one, CV_64F, cv::Scalar(this->property("fidelity").asDouble()))));
  }
  cv::Mat out = this->net.run(in);
  if(out.dims != 4 || out.size[0] < 1 || out.size[1] != 3) return cv::Mat();

  // 1x3xHxW float -> HxW 8UC3 BGR
  int H = out.size[2], W = out.size[3];
  std::vector<cv::Mat> ch(3);
  for(int c = 0; c < 3; c++) {
    cv::Mat plane(H, W, CV_32F, out.ptr<float>(0, c));
    if(sym)
      plane.convertTo(ch[c], CV_8U, 127.5, 127.5);  // saturates outside -1..1
    else
      plane.convertTo(ch[c], CV_8U, 255.0);
  }
  if(rgb) std::swap(ch[0], ch[2]);
  cv::Mat face;
  cv::merge(ch, face);
  if(face.size() != crop.size()) cv::resize(face, face, crop.size(), 0, 0, cv::INTER_AREA);
  return face;
}

void FaceRestoreModule::paste(cv::Mat &frame, const cv::Mat &face, const cv::Mat &M, double blend, const cv::Mat &frame_mask) {
  // feathered mask in aligned space (rebuilt when size/feather change)
  int N = face.cols;
  double feather = this->property("feather").asDouble();
  int key = N * 10000 + (int)std::lround(feather * 1000);
  if(this->paste_mask_size != key) {
    this->paste_mask_size = key;
    this->paste_mask = featherMask(N, feather);
  }
  pasteAligned(frame, face, M, this->paste_mask, blend, frame_mask);
}

void FaceRestoreModule::render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t) {
  if(!this->model_loaded) this->loadModel();
  if(this->net.empty()) return;
  this->frame_no++;

  int N = this->property("input_size").asInteger();
  int interval = std::max(1, this->property("interval").asInteger());
  size_t max_faces = (size_t)std::max(1, this->property("max_faces").asInteger());
  float min_face = (float)this->property("min_face").asDouble();
  double blend = this->property("blend").asDouble();

  // optional occlusion mask from input 2 (dropped when stale or another size)
  cv::Mat frame_mask;
  this->lock();
  if(this->in_mask_age++ < 15 && this->in_mask.pick(this->input_seq, frame_mask) && frame_mask.size() != frame.size())
    frame_mask.release();  // shared: notifyData never writes into it
  this->unlock();

  // largest faces first
  std::vector<const Person *> order;
  for(size_t i = 0; i < people.size(); i++)
    if(people[i].box.width >= min_face) order.push_back(&people[i]);
  std::sort(order.begin(), order.end(), [](const Person *a, const Person *b) { return a->box.area() > b->box.area(); });
  if(order.size() > max_faces) order.resize(max_faces);

  this->debugSkipped(people, order, min_face, true);
  for(size_t i = 0; i < order.size(); i++) {
    const Person &p = *order[i];
    cv::Mat M;
    if(!alignFace(p, this->property("template").asString(), N, M)) {
      this->debugSkipped({p}, {}, 0, true);
      continue;
    }
    if(p.pose_weight <= 0.01) {  // HeadPose: turned too far, keep the original
      if(this->debugOn()) this->debugFace(p, M, N, DEBUG_SKIPPED, "skipped: head turned away");
      continue;
    }
    Cached &c = this->cache[p.id];
    c.seen = this->frame_no;
    if(c.face.empty() || c.face.cols != N || ++c.frames >= interval) {
      int64 t0 = cv::getTickCount();
      cv::Mat crop;
      cv::warpAffine(frame, crop, M, cv::Size(N, N), cv::INTER_LINEAR, cv::BORDER_REFLECT);
      cv::Mat face;
      try {
        face = this->restore(crop);
      } catch(std::exception &e) {
        LOGM(MANTLE_ERROR, "face restore inference failed: " << e.what());
        this->setError("Face restore inference failed (check preset / input names / input_size)");
        this->net.release();
        return;
      }
      if(face.empty()) continue;
      c.face = face;
      c.frames = 0;
      if(this->debugOn())
        this->debugFace(p, M, N, DEBUG_RAN,
                        "restored " + std::to_string(N) + " px, " + std::to_string((int)std::lround(msSince(t0))) + " ms");
    } else if(this->debugOn()) {
      this->debugFace(p, M, N, DEBUG_REUSED, "reused " + std::to_string(c.frames) + "/" + std::to_string(interval));
    }
    this->paste(frame, c.face, M, blend * p.pose_weight, frame_mask);
  }

  // forget faces not seen for a while
  for(std::map<int, Cached>::iterator it = this->cache.begin(); it != this->cache.end();) {
    if(this->frame_no - it->second.seen > 30)
      this->cache.erase(it++);
    else
      ++it;
  }
}

std::string FaceRestoreModule::infoText() {
  std::string eng = this->net.engine();
  std::string base = Module::infoText();
  return eng.empty() ? base : base + " \u00b7 " + eng;
}

}  // namespace mantle

/*
 * FaceMask: soft per-face masks in frame space.
 *
 * Input 0 "image": camera image (best: FaceDetector's clean 'source').
 * Input 1 "faces": FaceDetector / MultiPersonTracker 'faces' (needs the 5
 *                  landmarks: eyes, nose, mouth corners).
 *
 * Outputs:
 *   0 "image": visualization (see 'display').
 *   1 "mask" : 1-channel 8-bit mask, frame size, 255 = face pixel to keep /
 *              edit, soft edges. Feed it to FaceRestore input 2.
 *
 * Each face is aligned to the FFHQ template (same crop as FaceRestore) at
 * model_size, then masked by:
 *   box       - the aligned crop with padding and a blurred edge;
 *   occlusion - an ONNX occluder network (preset 'occluder': XSeg-style,
 *               1x3xSxS BGR 0..1 in, 1x1xSxS out) that removes hands, hair,
 *               glasses, microphones ... in front of the face;
 * and the selected masks are combined with min(). Masks of all faces are
 * merged with max() and warped back into the frame.
 */

#include <assert.h>
#include <algorithm>
#include <cmath>
#include "FaceMaskModule.h"
#include "../Log.h"

namespace mantle {

MODULE_DECLARE(FaceMask, "native",
               "Soft per-face masks: aligned box and/or an ONNX occlusion model (hands, hair, glasses in front of the face are left out). "
               "Outputs a frame-size mask for FaceRestore input 'mask' and a visualization. Connect FaceDetector 'faces' and 'source'.");

static void fm_model_changed(Property *property, void *userdata) {
  assert(userdata != nullptr);
  static_cast<FaceMaskModule *>(userdata)->requestModelReload();
}

static void fm_preset_changed(Property *property, void *userdata) {
  assert(userdata != nullptr);
  static_cast<FaceMaskModule *>(userdata)->applyPreset();
}

struct MaskPreset {
  const char *name, *model;
  int size;
  const char *normalize, *color_order;
};

static const MaskPreset PRESETS[] = {
    {"occluder", "data/models/face_mask_occluder.onnx", 256, "0..1", "bgr"},
};

FaceMaskModule::FaceMaskModule() : FaceFxBase(), msettings(this, {"threshold", "box_padding", "box_blur"}) {
  MODULE_INIT();
  this->model_loaded = false;

  if(this->output_infos.count(0)) this->output_infos[0]->setDescription("Visualization of the mask (see 'display')");
  this->output_mask = new DataStream("cv::Mat");
  this->declareOutput(
      1, &this->output_mask,
      new DataStreamInfo("mask", "cv::Mat", "Face mask (1-channel 8-bit, frame size, soft edges) - connect to FaceRestore 'mask'"));

  this->properties["mask_type"] =
      new Property("box+occlusion",
                   "Which masks to combine. Speed: box is almost free; occlusion runs a model on each face (fast, but one more model "
                   "competing for the GPU/Neural Engine)");
  this->properties["mask_type"]->setChoices("box;occlusion;box+occlusion");
  this->properties["preset"] = new Property(
      "occluder", "Occlusion model: finds what covers the face (hands, hair, glasses) so it is kept. custom: your own ONNX file");
  this->properties["preset"]->setChoices("occluder;custom");
  this->properties["model"] = new Property(
      PRESETS[0].model, "Your ONNX occlusion model (image 1x3xSxS in, mask 1x1xSxS out); describe its input under Custom model input");
  this->properties["model_size"] = new Property(256, "Occlusion model input size S in px (also the box mask resolution)");
  this->properties["model_size"]->setMin(64);
  this->properties["model_size"]->setMax(1024);
  this->properties["normalize"] = new Property("0..1", "Pixel value range the occlusion model expects");
  this->properties["normalize"]->setChoices("0..1;-1..1");
  this->properties["color_order"] = new Property("bgr", "Channel order the occlusion model expects");
  this->properties["color_order"]->setChoices("bgr;rgb");
  this->properties["backend"] = new Property("coreml", OnnxModel::backendHelp());
  this->properties["backend"]->setChoices(OnnxModel::backendChoices());
  this->properties["model_info"] = new Property("", "Loaded model: its inputs (from the file), inference engine and load time");
  this->properties["model_info"]->setReadOnly(true);
  this->properties["model"]->addCallback(fm_model_changed, this);
  this->properties["backend"]->addCallback(fm_model_changed, this);
  this->properties["preset"]->addCallback(fm_preset_changed, this);

  this->properties["template"] = new Property(
      "ffhq", "How the face is cut out (where eyes, nose and mouth land in the square): use the same as FaceRestore so box masks match");
  this->properties["template"]->setChoices(templateChoices());
  this->properties["box_padding"] = new Property(0.0, "Box mask: shrink the crop by this fraction on every side");
  this->properties["box_blur"] = new Property(0.3, "Box mask: edge softness (fraction of half the crop)");
  this->properties["threshold"] = new Property(0.5, "Occlusion: model output below this counts as occluded");
  this->properties["display"] = new Property(
      "overlay", "Image output: mask tinted over the frame, frame cut out by the mask, the mask itself, or the untouched frame");
  this->properties["display"]->setChoices("overlay;cutout;mask;original");
  this->properties["max_faces"] = new Property(2, "Mask at most this many faces (largest first)");
  this->properties["max_faces"]->setMin(1);
  this->properties["max_faces"]->setMax(32);
  this->properties["min_face"] = new Property(24, "Skip faces narrower than this (px)");
  this->properties["min_face"]->setMin(0);
  this->setPropertyGroup("Mask", {"mask_type", "template"});
  this->setPropertyGroup("Model", {"backend", "preset", "model"});
  this->setPropertyGroup("Model settings", {"threshold"});
  this->setPropertyGroup("Box", {"box_padding", "box_blur"});
  this->setPropertyGroup("Faces", {"max_faces", "min_face"});
  this->setPropertyGroup("Display", {"display"});
  this->setPropertyGroup("Custom model input", {"model_size", "normalize", "color_order"});
  this->setPropertyGroup("Internal", {"model_info"});
  this->setPropertyShowIf("mask_type~occlusion", {"backend", "preset", "threshold"});
  this->setPropertyShowIf("preset=custom", {"model", "model_size", "normalize", "color_order"});
  this->setPropertyShowIf("mask_type~box", {"box_padding", "box_blur"});
  this->addDebugProperties();
  this->msettings.attach();
}

FaceMaskModule::~FaceMaskModule() { delete this->output_mask; }

void FaceMaskModule::stop() { FaceFxBase::stop(); }

void FaceMaskModule::applyPreset() {
  std::string name = this->property("preset").asString();
  for(size_t i = 0; i < sizeof(PRESETS) / sizeof(PRESETS[0]); i++) {
    const MaskPreset &p = PRESETS[i];
    if(name != p.name) continue;
    this->property("model").set(std::string(p.model));
    this->property("model_size").set(p.size);
    this->property("normalize").set(std::string(p.normalize));
    this->property("color_order").set(std::string(p.color_order));
  }
  this->requestModelReload();
  this->msettings.presetPicked();
}

void FaceMaskModule::loadModel() {
  this->model_loaded = true;
  std::string model = this->property("model").asString();
  if(!this->net.load(model, this->property("backend").asString())) {
    this->setError("Unable to load face mask model " + model + ": " + this->net.error());
    this->property("model_info").setInfo("");
    return;
  }
  int size = this->net.imageSize();  // the file's input size wins over preset/hand-set values
  if(size > 0 && size != this->property("model_size").asInteger()) this->property("model_size").set(size);
  this->property("model_info").setInfo(this->net.describe());
}

cv::Mat FaceMaskModule::boxMask(int S) {
  double pad = std::min(0.45, std::max(0.0, this->property("box_padding").asDouble()));
  double blur = std::min(1.0, std::max(0.0, this->property("box_blur").asDouble()));
  int blur_amount = (int)(S * 0.5 * blur);
  int edge = std::max(blur_amount / 2, 1) + (int)(pad * S);
  cv::Mat m = cv::Mat::zeros(S, S, CV_32F);
  if(S - 2 * edge > 0) m(cv::Rect(edge, edge, S - 2 * edge, S - 2 * edge)).setTo(1);
  if(blur_amount > 0) cv::GaussianBlur(m, m, cv::Size(0, 0), blur_amount * 0.25);
  return m;
}

cv::Mat FaceMaskModule::occlusionMask(const cv::Mat &crop) {
  bool sym = this->property("normalize").asString() == "-1..1";
  bool rgb = this->property("color_order").asString() == "rgb";
  cv::Mat blob = sym ? cv::dnn::blobFromImage(crop, 1.0 / 127.5, crop.size(), cv::Scalar(127.5, 127.5, 127.5), rgb, false, CV_32F)
                     : cv::dnn::blobFromImage(crop, 1.0 / 255.0, crop.size(), cv::Scalar(), rgb, false, CV_32F);
  cv::Mat out = this->net.run({std::make_pair(std::string(), blob)});
  if(out.dims < 2) return cv::Mat();
  int H = out.size[out.dims - 2], W = out.size[out.dims - 1];
  cv::Mat m(H, W, CV_32F, out.ptr<float>());
  m = m.clone();
  if(m.size() != crop.size()) cv::resize(m, m, crop.size(), 0, 0, cv::INTER_LINEAR);
  // soft threshold: below threshold -> 0, ramps to 1, blurred edge
  float th = (float)std::min(0.95, std::max(0.0, this->property("threshold").asDouble()));
  cv::max(m, th, m);
  cv::min(m, 1.f, m);
  cv::GaussianBlur(m, m, cv::Size(0, 0), 5);
  m = (m - th) * (1.f / (1.f - th));
  cv::max(m, 0.f, m);
  return m;
}

void FaceMaskModule::render(cv::Mat &frame, const std::vector<Person> &people, double dt, double t) {
  std::string type = this->property("mask_type").asString();
  bool use_box = type.find("box") != std::string::npos;
  bool use_occ = type.find("occlusion") != std::string::npos;
  if(use_occ && !this->model_loaded) this->loadModel();
  if(use_occ && this->net.empty()) use_occ = false;

  int S = this->property("model_size").asInteger();
  size_t max_faces = (size_t)std::max(1, this->property("max_faces").asInteger());
  float min_face = (float)this->property("min_face").asDouble();

  std::vector<const Person *> order;
  for(size_t i = 0; i < people.size(); i++)
    if(people[i].box.width >= min_face) order.push_back(&people[i]);
  std::sort(order.begin(), order.end(), [](const Person *a, const Person *b) { return a->box.area() > b->box.area(); });
  if(order.size() > max_faces) order.resize(max_faces);

  cv::Mat fmask = cv::Mat::zeros(frame.size(), CV_32F);
  cv::Mat box = use_box ? this->boxMask(S) : cv::Mat();
  this->debugSkipped(people, order, min_face, true);
  for(size_t i = 0; i < order.size(); i++) {
    cv::Mat M;
    if(!alignFace(*order[i], this->property("template").asString(), S, M)) {
      this->debugSkipped({*order[i]}, {}, 0, true);
      continue;
    }
    int64 t0 = cv::getTickCount();
    cv::Mat m = use_box ? box.clone() : cv::Mat(S, S, CV_32F, cv::Scalar(1));
    if(use_occ) {
      cv::Mat crop;
      cv::warpAffine(frame, crop, M, cv::Size(S, S), cv::INTER_LINEAR, cv::BORDER_REFLECT);
      cv::Mat occ;
      try {
        occ = this->occlusionMask(crop);
      } catch(std::exception &e) {
        LOGM(MANTLE_ERROR, "face mask inference failed: " << e.what());
        this->setError("Face mask inference failed (check preset / model_size)");
        this->net.release();
        use_occ = false;
      }
      if(!occ.empty()) cv::min(m, occ, m);
    }
    if(this->debugOn())
      this->debugFace(*order[i], M, S, DEBUG_RAN,
                      std::string(use_occ ? "occlusion" : "box") + " mask, " + std::to_string((int)std::lround(msSince(t0))) + " ms");
    // back to the frame, only over the face's bounding box
    cv::Mat IM;
    cv::invertAffineTransform(M, IM);
    std::vector<cv::Point2f> corners = {{0, 0}, {(float)S, 0}, {0, (float)S}, {(float)S, (float)S}}, fc;
    cv::transform(corners, fc, IM);
    cv::Rect roi = cv::boundingRect(fc) & cv::Rect(0, 0, frame.cols, frame.rows);
    if(roi.width <= 1 || roi.height <= 1) continue;
    IM.at<double>(0, 2) -= roi.x;
    IM.at<double>(1, 2) -= roi.y;
    cv::Mat w;
    cv::warpAffine(m, w, IM, roi.size(), cv::INTER_LINEAR, cv::BORDER_CONSTANT, cv::Scalar(0));
    cv::Mat dst = fmask(roi);
    cv::max(dst, w, dst);
  }

  cv::Mat m8;
  fmask.convertTo(m8, CV_8U, 255);
  publishMat(this->output_mask, this->mask, m8);
  this->output_mask->push(&this->mask);

  std::string display = this->property("display").asString();
  if(display == "original") return;
  if(display == "mask") {
    cv::cvtColor(m8, frame, cv::COLOR_GRAY2BGR);
    return;
  }
  cv::Mat f32, m3;
  frame.convertTo(f32, CV_32FC3);
  cv::Mat mm[] = {fmask, fmask, fmask};
  cv::merge(mm, 3, m3);
  if(display == "cutout")
    f32 = f32.mul(m3);
  else {  // overlay: green tint inside, darker outside
    cv::Mat z = cv::Mat::zeros(fmask.size(), CV_32F), green;
    cv::Mat g[] = {z, fmask * 90, z};
    cv::merge(g, 3, green);
    f32 = f32.mul(m3 * 0.4 + cv::Scalar::all(0.6)) + green;
  }
  f32.convertTo(frame, CV_8UC3);
}

std::string FaceMaskModule::infoText() {
  std::string eng = this->net.engine();
  std::string base = Module::infoText();
  return eng.empty() ? base : base + " \u00b7 " + eng;
}

}  // namespace mantle

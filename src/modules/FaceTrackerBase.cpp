/*
 * Shared base for EyeTracker and MultiPersonTracker. See FaceTrackerBase.h.
 * Gaze model ported from JEOresearch/EyeTracker (MIT License, Copyright (c) 2024 JEOresearch).
 */

#include <assert.h>
#include "FaceTrackerBase.h"
#include "../Log.h"

namespace mantle {

LOG_DECLARE("FaceTracker");

static void ft_calibrate(Property *property, void *userdata) {
  assert(userdata != nullptr);
  if(property->asBool()) static_cast<FaceTrackerBase *>(userdata)->requestCalibration();
}

static void ft_reset(Property *property, void *userdata) {
  assert(userdata != nullptr);
  if(property->asBool()) static_cast<FaceTrackerBase *>(userdata)->requestReset();
}

static void ft_cascade_changed(Property *property, void *userdata) {
  assert(userdata != nullptr);
  static_cast<FaceTrackerBase *>(userdata)->requestCascadeReload();
}

FaceTrackerBase::FaceTrackerBase(bool multi) : ImageFilterModule() {
  this->multi = multi;
  this->property("use_thread").set(true);  // heavy: run in parallel by default
  this->cascades_loaded = false;
  this->calibrate_requested = false;
  this->reset_requested = false;
  this->output_data = nullptr;
  this->output_source = nullptr;
  this->input_faces = nullptr;
  this->in_faces_valid = false;
  this->in_faces_age = 0;
  this->declareInput(1, &this->input_faces,
                     new DataStreamInfo("faces", "face",
                                        "Optional face data, e.g. from FaceDetector: used instead of the built-in Haar detector (connect "
                                        "FaceDetector 'source' to 'image' too)"));

  this->setInputType(0, "cv::Mat");
  if(this->input_infos.count(0)) this->input_infos[0]->setDescription("Camera image: color (3-channel BGR) or grayscale, 8-bit");
  if(this->output_infos.count(0)) this->output_infos[0]->setDescription("Input image with tracking markers drawn on top (3-channel BGR)");

  // detection
  this->properties["face_cascade"] =
      new Property("data/haarcascades/haarcascade_frontalface_default.xml", "Haar cascade file used to detect faces");
  this->properties["face_cascade"]->addCallback(ft_cascade_changed, this);
  this->properties["eye_cascade"] =
      new Property("data/haarcascades/haarcascade_eye.xml", "Haar cascade file used to refine eye regions (optional)");
  this->properties["eye_cascade"]->addCallback(ft_cascade_changed, this);
  this->properties["face_source"] = new Property("auto", "auto = use the 'faces' input when connected, else Haar; haar = always built-in");
  this->properties["face_source"]->setChoices("auto;haar");
  this->properties["min_face_size"] = new Property(multi ? 60 : 80, "Smallest face to detect, in pixels");
  this->properties["min_face_size"]->setMin(20);
  this->properties["min_face_size"]->setMax(600);

  // tracking stability
  this->properties["smoothing"] = new Property(0.6, "0 = raw positions, 0.9 = very smooth (adapts to fast moves)");
  this->properties["max_missed"] = new Property(12, "Frames a lost face is held (fading) before it is dropped");
  this->properties["max_missed"]->setMin(0);
  this->properties["max_missed"]->setMax(120);

  // gaze model (JEOresearch/EyeTracker)
  this->properties["track_eyes"] = new Property(true, "Find irises and estimate gaze for each face");
  this->properties["iris_threshold"] = new Property(15, "Iris detection: brightness added to the darkest pixel");
  this->properties["iris_threshold"]->setMin(1);
  this->properties["iris_threshold"]->setMax(80);
  this->properties["eye_radius"] = new Property(0.08, "Eyeball radius as a fraction of face width");
  this->properties["filter_length"] = new Property(10, "Gaze averaging window in frames (higher = steadier, slower)");
  this->properties["filter_length"]->setMin(1);
  this->properties["filter_length"]->setMax(60);
  this->properties["yaw_range"] = new Property(15.0, "Gaze yaw in degrees that reaches the screen's left/right edge");
  this->properties["pitch_range"] = new Property(5.0, "Gaze pitch in degrees that reaches the screen's top/bottom edge");
  this->properties["mirror"] = new Property(true, "Flip gaze left/right (for a mirrored webcam view)");

  // actions (reset themselves)
  this->properties["calibrate"] = new Property(false, "Set while everyone looks at the screen center to lock eyeball positions");
  this->properties["calibrate"]->addCallback(ft_calibrate, this);
  this->properties["reset"] = new Property(false, "Forget all tracked people and calibration");
  this->properties["reset"]->addCallback(ft_reset, this);

  // markers (all optional)
  this->properties["markers"] = new Property(true, "Draw tracking markers on the image output (off = clean image)");
  this->properties["show_face"] = new Property(true, "Marker: corner frame around each face");
  this->properties["show_labels"] =
      new Property(true, multi ? "Marker: ID and gaze angles above each face" : "Marker: gaze angles above the face");
  this->properties["show_eyes"] = new Property(true, "Marker: iris rings (and eyeballs once calibrated)");
  this->properties["show_gaze"] = new Property(true, "Marker: gaze direction arrows");
  this->properties["show_hud"] = new Property(true, "Marker: status panel and mini screen with gaze points");
}

FaceTrackerBase::~FaceTrackerBase() {
  this->clearData();
  delete this->output_data;
  delete this->output_source;
}

void FaceTrackerBase::stop() {
  ImageFilterModule::stop();
  this->tracker.reset();
}

void FaceTrackerBase::notifyData(DataStream *input) {
  if(input == nullptr || input != this->input_faces) {
    ImageFilterModule::notifyData(input);
    return;
  }
  // copy the face list now: the producer reuses its storage next frame
  input->lock();
  this->in_faces.clear();
  DataGenericList *list = static_cast<DataGenericList *>(input->getData());
  if(list) {
    for(size_t i = 0; i < list->size(); i++) {
      DataGenericContainer *c = (*list)[i];
      if(!c->hasProperty("face_x") || !c->hasProperty("width")) continue;
      InFace f;
      f.box = cv::Rect2f((float)c->properties["face_x"]->asDouble(), (float)c->properties["face_y"]->asDouble(),
                         (float)c->properties["width"]->asDouble(), (float)c->properties["height"]->asDouble());
      f.has_eyes = c->hasProperty("landmarks") && c->hasProperty("left_eye_x") && c->hasProperty("right_eye_x");
      if(f.has_eyes) {
        f.eye[0] = cv::Point2f((float)c->properties["left_eye_x"]->asDouble(), (float)c->properties["left_eye_y"]->asDouble());
        f.eye[1] = cv::Point2f((float)c->properties["right_eye_x"]->asDouble(), (float)c->properties["right_eye_y"]->asDouble());
      }
      f.has_nose = c->hasProperty("nose_x") && c->hasProperty("mouth_left_x") && c->hasProperty("mouth_right_x");
      if(f.has_nose) {
        f.nose = cv::Point2f((float)c->properties["nose_x"]->asDouble(), (float)c->properties["nose_y"]->asDouble());
        f.mouth[0] = cv::Point2f((float)c->properties["mouth_left_x"]->asDouble(), (float)c->properties["mouth_left_y"]->asDouble());
        f.mouth[1] = cv::Point2f((float)c->properties["mouth_right_x"]->asDouble(), (float)c->properties["mouth_right_y"]->asDouble());
      }
      this->in_faces.push_back(f);
    }
  }
  input->unlock();
  this->in_faces_valid = true;
  this->in_faces_age = 0;
}

void FaceTrackerBase::clearData() {
  for(DataGenericList::iterator it = this->data.begin(); it != this->data.end(); it++) delete (*it);
  this->data.clear();
}

Face::TrackerConfig FaceTrackerBase::readConfig() {
  Face::TrackerConfig c;
  c.max_people = 1;
  c.min_face_size = this->property("min_face_size").asInteger();
  c.max_missed = this->property("max_missed").asInteger();
  c.smoothing = this->property("smoothing").asDouble();
  c.track_eyes = this->property("track_eyes").asBool();
  c.iris_threshold = this->property("iris_threshold").asInteger();
  c.eye_radius = this->property("eye_radius").asDouble();
  c.filter_length = this->property("filter_length").asInteger();
  c.mirror = this->property("mirror").asBool();
  c.yaw_range = this->property("yaw_range").asDouble();
  c.pitch_range = this->property("pitch_range").asDouble();
  return c;
}

// Common per-person fields (positions normalized 0..1 to the frame)
DataGenericContainer *FaceTrackerBase::newContainer(const Face::TrackedFace &p, const cv::Size &frame) {
  double W = frame.width, H = frame.height;
  DataGenericContainer *c = new DataGenericContainer();
  c->properties["id"] = new Property(p.id);
  c->properties["age"] = new Property(p.age);
  c->properties["x"] = new Property((p.rect.x + p.rect.width / 2) / W);
  c->properties["y"] = new Property((p.rect.y + p.rect.height / 2) / H);
  c->properties["width"] = new Property(p.rect.width / W);
  c->properties["height"] = new Property(p.rect.height / H);
  c->properties["face_x"] = new Property(p.rect.x / W);
  c->properties["face_y"] = new Property(p.rect.y / H);
  const char *names[2][2] = {{"left_eye_x", "left_eye_y"}, {"right_eye_x", "right_eye_y"}};
  for(int i = 0; i < 2; i++) {
    cv::Point2f e =
        p.iris_valid[i] ? p.iris[i] : cv::Point2f(p.eye_box[i].x + p.eye_box[i].width / 2, p.eye_box[i].y + p.eye_box[i].height / 2);
    c->properties[names[i][0]] = new Property(e.x / W);
    c->properties[names[i][1]] = new Property(e.y / H);
  }
  c->properties["eyes"] = new Property(p.eyes);
  c->properties["yaw"] = new Property(p.yaw);
  c->properties["pitch"] = new Property(p.pitch);
  c->properties["gaze_x"] = new Property(p.screen_x);
  c->properties["gaze_y"] = new Property(p.screen_y);
  c->properties["calibrated"] = new Property(p.locked[0] || p.locked[1]);
  c->properties["frame_width"] = new Property(frame.width);
  c->properties["frame_height"] = new Property(frame.height);
  return c;
}

void FaceTrackerBase::applyFilter(cv::Mat &image) {
  if(!this->cascades_loaded) {
    this->cascades_loaded = true;
    std::string err;
    bool ok = this->tracker.loadCascades(this->property("face_cascade").asString(), this->property("eye_cascade").asString(), err);
    if(!ok) {
      LOGM(MANTLE_ERROR, err);
      this->setError("Unable to load face cascade");
    } else if(!err.empty())
      LOGM(MANTLE_WARNING, err);
  }
  if(this->reset_requested) {
    this->reset_requested = false;
    this->tracker.reset();
    this->property("reset").set(false);
    LOGM(MANTLE_INFO, "tracked people reset");
  }

  cv::Mat color, gray;
  Face::prepare(image, color, gray);

  Face::TrackerConfig cfg = this->readConfig();
  bool calibrate = this->calibrate_requested;

  // external faces (FaceDetector) when connected and fresh, else built-in Haar
  std::vector<Face::ExternalFace> ext;
  // in_faces is written by notifyData (producer thread, under the module lock)
  this->lock();
  std::vector<InFace> faces_in = this->in_faces;
  bool faces_valid = this->in_faces_valid;
  int faces_age = this->in_faces_age++;
  this->unlock();
  bool use_ext = this->input_faces != nullptr && faces_valid && faces_age < 15 && this->property("face_source").asString() != "haar";
  if(use_ext) {
    float W = (float)color.cols, H = (float)color.rows;
    for(size_t i = 0; i < faces_in.size(); i++) {
      const InFace &f = faces_in[i];
      Face::ExternalFace e;
      e.box = cv::Rect2f(f.box.x * W, f.box.y * H, f.box.width * W, f.box.height * H);
      e.has_eyes = f.has_eyes;
      e.eye[0] = cv::Point2f(f.eye[0].x * W, f.eye[0].y * H);
      e.eye[1] = cv::Point2f(f.eye[1].x * W, f.eye[1].y * H);
      e.has_nose = f.has_nose;
      e.nose = cv::Point2f(f.nose.x * W, f.nose.y * H);
      e.mouth[0] = cv::Point2f(f.mouth[0].x * W, f.mouth[0].y * H);
      e.mouth[1] = cv::Point2f(f.mouth[1].x * W, f.mouth[1].y * H);
      ext.push_back(e);
    }
  } else if(this->property("face_source").asString() != "haar") {
    use_ext = this->detectFaces(color, ext);  // module's own detector, if any
  }
  if(use_ext) cfg.min_age = 2;  // CNN detections are reliable: confirm faster
  this->tracker.update(gray, cfg, calibrate, use_ext ? &ext : nullptr);
  this->postTrack(color, gray, cfg, calibrate, use_ext ? &ext : nullptr);
  if(calibrate) {
    this->calibrate_requested = false;
    this->property("calibrate").set(false);
    LOGM(MANTLE_INFO, "eye spheres calibrated");
  }

  // publish confirmed, currently visible people
  std::vector<const Face::TrackedFace *> shown;
  for(size_t i = 0; i < this->tracker.people.size(); i++) {
    const Face::TrackedFace &p = this->tracker.people[i];
    if(p.confirmed(cfg) && p.visible()) shown.push_back(&p);
  }
  this->clearData();
  this->publish(shown, color.size());

  cv::Mat out = color;
  if(this->property("markers").asBool()) {
    out = color.clone();
    Face::MarkerStyle st;
    st.face = this->property("show_face").asBool();
    st.labels = this->property("show_labels").asBool();
    st.eyes = this->property("show_eyes").asBool();
    st.gaze = this->property("show_gaze").asBool();
    st.hud = this->property("show_hud").asBool();
    st.show_ids = this->multi;
    st.title = this->markerTitle();
    Face::drawMarkers(out, this->tracker.people, cfg, st);
  }

  // data + clean source first, so consumers of both see a matching pair
  if(this->output_data) this->output_data->push(&this->data);
  if(this->output_source) {
    publishMat(this->output_source, this->source, color);
    this->output_source->push(&this->source);
  }
  *this->output_buffer = out;
}

}  // namespace mantle

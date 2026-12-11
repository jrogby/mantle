/*
 * Shared base for the face analysis modules. See FaceAnalysisBase.h.
 */

#include "FaceAnalysisBase.h"
#include "../DataStream.h"
#include "../Property.h"

namespace mantle {

FaceAnalysisBase::FaceAnalysisBase() : ImageFilterModule() {
  this->input_faces = nullptr;
  this->declareInput(1, &this->input_faces,
                     new DataStreamInfo("faces", "face", "Faces of FaceDetector (or of another face analysis module)"));
  this->output_faces = new DataStream("face");
  this->declareOutput(1, &this->output_faces,
                      new DataStreamInfo("faces", "face", "The input faces with this module's fields added (normalized 0..1)"));
  this->setInputType(0, "cv::Mat");
  if(this->input_infos.count(0))
    this->input_infos[0]->setDescription("Camera image (3-channel BGR): connect FaceDetector 'source' (or the previous module's 'image')");
  if(this->output_infos.count(0)) this->output_infos[0]->setDescription("Input image, with markers when 'markers' is on");
  this->property("use_thread").set(true);  // model inference: next to the detector
}

FaceAnalysisBase::~FaceAnalysisBase() {
  this->clearOut();
  delete this->output_faces;
}

void FaceAnalysisBase::stop() {
  ImageFilterModule::stop();
  this->lock();
  this->in_lists.clear();
  this->unlock();
}

double FaceAnalysisBase::num(DataGenericContainer *c, const char *k, double def) {
  return c->hasProperty(k) ? c->properties[k]->asDouble() : def;
}

void FaceAnalysisBase::set(DataGenericContainer *c, const std::string &k, double v) {
  auto it = c->properties.find(k);
  if(it != c->properties.end()) delete it->second;
  c->properties[k] = new Property(v);
}

void FaceAnalysisBase::setStr(DataGenericContainer *c, const std::string &k, const std::string &v) {
  auto it = c->properties.find(k);
  if(it != c->properties.end()) delete it->second;
  c->properties[k] = new Property(v);
}

void FaceAnalysisBase::erase(DataGenericContainer *c, const std::string &k) {
  auto it = c->properties.find(k);
  if(it == c->properties.end()) return;
  delete it->second;
  c->properties.erase(it);
}

// a copy that keeps the value type (DataGenericContainer::clone turns all into strings)
static Property *copyProperty(Property *p) {
  switch(p->getType()) {
    case MANTLE_PROPERTY_BOOL:
      return new Property(p->asBool());
    case MANTLE_PROPERTY_INTEGER:
      return new Property(p->asInteger());
    case MANTLE_PROPERTY_DOUBLE:
      return new Property(p->asDouble());
    case MANTLE_PROPERTY_POINTLIST:
      return new Property(p->asPointList());
    default:
      return new Property(p->asString());
  }
}

FaceAnalysisBase::ListPtr FaceAnalysisBase::copyList(const DataGenericList &src) {
  ListPtr l(new DataGenericList(), [](DataGenericList *p) {
    for(DataGenericContainer *c : *p) delete c;
    delete p;
  });
  for(DataGenericContainer *c : src) {
    DataGenericContainer *d = new DataGenericContainer();
    for(auto &kv : c->properties) d->properties[kv.first] = copyProperty(kv.second);
    l->push_back(d);
  }
  return l;
}

void FaceAnalysisBase::clearOut() {
  for(DataGenericContainer *c : this->out_faces) delete c;
  this->out_faces.clear();
}

void FaceAnalysisBase::notifyData(DataStream *input) {
  if(input == nullptr || input != this->input_faces) {
    ImageFilterModule::notifyData(input);
    return;
  }
  // copy now: the producer reuses its list next frame
  input->lock();
  long seq = input->getSeq();
  DataGenericList *list = static_cast<DataGenericList *>(input->getData());
  ListPtr l = list ? copyList(*list) : copyList(DataGenericList());
  input->unlock();
  this->in_lists.add(seq, l);
  this->in_age = 0;
}

void FaceAnalysisBase::applyFilter(cv::Mat &image) {
  cv::Mat frame;
  if(image.channels() == 1)
    cv::cvtColor(image, frame, cv::COLOR_GRAY2BGR);
  else
    frame = image;

  this->lock();
  ListPtr in;
  this->in_lists.pick(this->input_seq, in);
  bool fresh = this->in_age++ < 15;  // drop data that stopped arriving
  this->unlock();

  this->clearOut();
  if(in && fresh) {
    ListPtr mine = copyList(*in);  // the history keeps its own copy (paused frames are filtered again)
    this->out_faces.swap(*mine);
  }
  this->faces_in = (int)this->out_faces.size();
  cv::Mat out = frame;
  this->analyze(frame, this->out_faces, out);
  this->output_faces->push(&this->out_faces);
  *this->output_buffer = out;
}

}  // namespace mantle

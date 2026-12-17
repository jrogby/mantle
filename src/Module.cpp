#include <algorithm>
#include <unistd.h>

#include <stdlib.h>
#include <assert.h>
#include <sstream>
#include <iostream>
#include <errno.h>
#include <string.h>

#include "pasync.h"

#include "Module.h"
#include "modules/ModelSettings.h"
#include "Pipeline.h"
#include "DataStream.h"
#include "Log.h"
#include "Thread.h"
#include "Utils.h"
#include "OpenCVCompat.h"

namespace mantle {

LOG_DECLARE("Module");

static unsigned int idcount = 0;

// callback called when the property gui_feedback is changed.
static void module_gui_feedback_cb(Property *property, void *userdata) {
  assert(property != nullptr);
  assert(userdata != nullptr);
  Module *module = nullptr;
  std::vector<std::string> tokens;

  // split the value in 3 (type, x, y)
  std::string s = property->asString();
  if(s.empty()) return;

  tokens = Utils::tokenize(s, ";");
  if(tokens.size() != 3) return;

  module = static_cast<Module *>(userdata);
  module->guiFeedback(tokens[0], atof(tokens[1].c_str()), atof(tokens[2].c_str()));
}

static void stats_init(mo_module_stats_t *s) { s->_last_time = Utils::time(); }

static void stats_wait(mo_module_stats_t *s) {
  double curtime = Utils::time();
  s->_wait_time += curtime - s->_last_time;
  s->_last_time = curtime;
}

// close the current 1 s period: averages over the frames processed in it
static void stats_roll(mo_module_stats_t *s) {
  if((s->_process_time + s->_wait_time) <= 1.) return;
  if(Module::paused) {
    // paused: keep the averages (stats_process sets the time of each re-run frame)
  } else if(s->_process_frame > 0) {
    // average is on the last period
    s->average_process_time = s->_process_time / (double)s->_process_frame;
    s->average_wait_time = s->_wait_time / (double)s->_process_frame;
    s->average_fps = (double)s->_process_frame / (s->_process_time + s->_wait_time);
  } else {
    // a whole period without a frame (source waiting, ended, ...)
    s->average_process_time = 0;
    s->average_wait_time = 0;
    s->average_fps = 0;
  }

  // update totals
  s->total_wait_time += s->_wait_time;
  s->total_process_time += s->_process_time;
  s->total_process_frame += s->_process_frame;

  // reset period
  s->_process_frame = 0;
  s->_process_time = 0;
  s->_wait_time = 0;
}

static void stats_process(mo_module_stats_t *s) {
  double curtime = Utils::time();
  // paused: a frame is re-run now and then, show its own time right away
  if(Module::paused) s->average_process_time = curtime - s->_last_time;
  s->_process_time += curtime - s->_last_time;
  s->_last_time = curtime;
  s->_process_frame++;
  stats_roll(s);
}

std::atomic<bool> Module::export_mode{false};
std::atomic<long> Module::export_epoch{0};
std::atomic<bool> Module::paused{false};
std::atomic<bool> Module::loading{false};
std::atomic<long> Module::refresh_gen{0};
static thread_local long tl_seq = 0;

long Module::currentSeq() { return tl_seq; }

void Module::setCurrentSeq(long seq) { tl_seq = seq; }

static void bypassChanged(Property *prop, void *inst) { static_cast<Module *>(inst)->bypass = prop->asBool(); }

bool Module::isBypassed() {
  // a module without inputs has nothing to pass through
  return this->bypass && this->getInputCount() > 0;
}

void Module::receiveData(DataStream *source) {
  if(!this->isBypassed()) {
    bool exporting = export_mode && !this->is_internal;
    if(exporting) {
      // busy with an earlier frame: deliver after update() so data it
      // copied in notifyData (faces, masks) is not replaced mid-frame
      std::lock_guard<std::mutex> lk(this->defer_mtx);
      if(this->in_update) {
        if(std::find(this->deferred.begin(), this->deferred.end(), source) == this->deferred.end()) this->deferred.push_back(source);
        return;
      }
    }
    this->notifyData(source);
    // every input counts: runUpdate() waits until all of them carry the same frame
    if(exporting && this->is_started) this->notifyUpdate();
    return;
  }
  if(source != nullptr) source->markConsumed(this, source->getSeq());  // passed on synchronously
  if(source == nullptr || source->getFormat() != "cv::Mat") return;    // only images are passed through

  // output for this input: the same index if it has the same type; else the
  // first image output, but only for the first image input (side images such
  // as a mask must not be passed on in place of the picture)
  int in_idx = this->getInputIndex(source);
  int out_idx = -1;
  DataStream *same = in_idx >= 0 && in_idx < this->getOutputCount() ? this->getOutput(in_idx) : nullptr;
  if(same != nullptr && same->getFormat() == source->getFormat()) {
    out_idx = in_idx;
  } else {
    int first_in = -1;
    for(int n = 0; n < this->getInputCount() && first_in < 0; n++) {
      DataStream *in = this->getInput(n);
      if(in != nullptr && in->getFormat() == source->getFormat()) first_in = n;
    }
    if(first_in != in_idx) return;
    for(int n = 0; n < this->getOutputCount() && out_idx < 0; n++) {
      DataStream *out = this->getOutput(n);
      if(out != nullptr && out->getFormat() == source->getFormat()) out_idx = n;
    }
  }
  if(out_idx < 0) return;  // sink (display, writer...): bypass = do nothing
  DataStream *out = this->getOutput(out_idx);

  cv::Mat copy;
  source->lock();
  cv::Mat *src = static_cast<cv::Mat *>(source->getData());
  if(src != nullptr) copy = src->clone();
  source->unlock();
  if(copy.empty()) return;

  cv::Mat *&buf = reinterpret_cast<cv::Mat *&>(this->bypass_bufs[out_idx]);
  if(buf == nullptr) buf = new cv::Mat();
  out->lock();
  *buf = copy;  // swap under the lock: threaded readers never see a half frame
  out->unlock();
  out->push(buf);
}

// Export: all connected inputs that carry a frame number must carry the same
// one, and it must be newer than the last frame processed.
bool Module::inputsInSync(long &seq) {
  if(this->seq_epoch != export_epoch) {
    this->seq_epoch = export_epoch;
    this->last_run_seq = 0;
  }
  long lo = 0, hi = 0;
  for(int n = 0; n < this->getInputCount(); n++) {
    DataStream *in = this->getInput(n);
    if(in == nullptr) continue;
    long s = in->getSeq();
    if(s <= 0) {
      // connected but nothing arrived yet (upstream still starting): wait for it
      if(export_mode && in->getData() == nullptr && in->getObserverCount() > 0) return false;
      continue;  // not part of the frame flow (e.g. a still image)
    }
    if(lo == 0 || s < lo) lo = s;
    if(s > hi) hi = s;
  }
  seq = hi;
  if(hi == 0) return true;  // source module, or no numbered input
  if(export_mode && lo < hi && lo > this->last_run_seq) {
    // an input holds a frame this module never ran while another input
    // already moved past it. Only happens when export starts mid-stream
    // (live mode let modules run ahead): that frame can't be completed
    // any more, drop it so its producer may push the next one.
    for(int n = 0; n < this->getInputCount(); n++) {
      DataStream *in = this->getInput(n);
      if(in == nullptr) continue;
      long s = in->getSeq();
      if(s > this->last_run_seq && s < hi) in->markConsumed(this, s);
    }
  }
  return lo == hi && hi > this->last_run_seq;
}

// Export: may this module produce its next frame, i.e. did every consumer
// copy the previous frame of each output? With 'wait', block (worker threads).
bool Module::outputsConsumed(bool wait) {
  double start = 0;
  bool warned = false;
  for(;;) {
    bool ok = true;
    for(int n = 0; n < this->getOutputCount() && ok; n++) {
      DataStream *out = this->getOutput(n);
      if(out != nullptr && !out->consumedByAll(out->getSeq())) ok = false;
    }
    if(ok || !wait || !export_mode || !this->is_started) return ok;
    if(this->thread != nullptr && this->thread->wantQuit()) return false;
    double now = Utils::time();
    if(start == 0)
      start = now;
    else if(now - start > 60) {
      if(!warned) LOGM(MANTLE_WARNING, "downstream modules did not take the previous frame within 60 s, continuing");
      return true;
    }
    usleep(200);
  }
}

void Module::runUpdate(bool threaded) {
  long seq = 0;
  bool synced = this->inputsInSync(seq);
  if(export_mode) {
    if(!synced) return;  // waiting for the other inputs of this frame
    if(!this->outputsConsumed(threaded)) {
      if(!threaded) this->need_update = true;  // main loop: try again next pass
      return;
    }
  }
  tl_seq = seq;
  {
    std::lock_guard<std::mutex> lk(this->defer_mtx);
    this->in_update = true;
    this->inputs_marked = false;
    this->run_seq = seq;
    if(seq > 0 && export_mode) this->last_run_seq = seq;
  }
  stats_wait(&this->stats);
  this->update();
  this->statsEndUpdate();
  if(!this->inputs_marked) this->inputsCopied();

  // data that arrived meanwhile (next frame)
  std::vector<DataStream *> later;
  {
    std::lock_guard<std::mutex> lk(this->defer_mtx);
    this->in_update = false;
    later.swap(this->deferred);
  }
  for(DataStream *in : later) {
    this->lock();
    this->receiveData(in);
    this->unlock();
  }
}

void Module::inputsCopied() {
  this->inputs_marked = true;
  for(int n = 0; n < this->getInputCount(); n++) {
    DataStream *in = this->getInput(n);
    if(in != nullptr) in->markConsumed(this, this->run_seq > 0 ? this->run_seq : in->getSeq());
  }
}

void Module::statsNoFrame() { this->stats_noframe = true; }

void Module::statsEndUpdate() {
  if(this->stats_noframe) {
    // update() had nothing to do (e.g. a source waiting for its next frame)
    this->stats_noframe = false;
    stats_wait(&this->stats);
    stats_roll(&this->stats);
  } else
    stats_process(&this->stats);
}

std::string Module::statusText() { return ""; }

void Module::captureDefaults() {
  for(auto &kv : this->properties) this->defaults[kv.first] = kv.second->asString();
}

static bool resettable(const std::string &name, Property *p) {
  return p != nullptr && !p->isReadOnly() && p->getGroup() != "Internal" && name != "id" && name != "x" && name != "y" &&
         name != "gui_feedback" && name != "capture" && name != "calibrate" && name != "reset" && name != "detect_again";
}

bool Module::propertyDefault(const std::string &name, std::string &out) {
  auto pit = this->properties.find(name);
  if(pit == this->properties.end() || !resettable(name, pit->second)) return false;
  if(this->model_settings != nullptr && this->model_settings->profileValue(name, out)) return true;
  auto it = this->defaults.find(name);
  if(it == this->defaults.end()) return false;
  out = it->second;
  return true;
}

bool Module::resetProperty(const std::string &name) {
  std::string v;
  if(!this->propertyDefault(name, v)) return false;
  if(this->property(name).asString() != v) this->property(name).set(v);
  return true;
}

void Module::resetAll() {
  std::vector<std::pair<std::string, Property *> > ordered(this->properties.begin(), this->properties.end());
  std::stable_sort(ordered.begin(), ordered.end(),
                   [](const std::pair<std::string, Property *> &a, const std::pair<std::string, Property *> &b) {
                     return a.second->getOrder() < b.second->getOrder();
                   });
  // defaults follow the model chosen first; the second pass catches settings a
  // later one changed (e.g. resetting a lens value switches 'lens' to manual)
  for(int pass = 0; pass < 2; pass++)
    for(auto &kv : ordered) this->resetProperty(kv.first);
  if(this->model_settings != nullptr) this->model_settings->forget();
}

void Module::setPropertyGroup(const std::string &group, std::initializer_list<const char *> keys) {
  // the listed order is the display (and save) order: sections in call order
  for(const char *k : keys) {
    auto it = this->properties.find(k);
    if(it == this->properties.end()) continue;
    it->second->setGroup(group);
    it->second->setOrder(Property::nextOrder());
  }
}

void Module::setPropertyShowIf(const std::string &cond, std::initializer_list<const char *> keys) {
  for(const char *k : keys) {
    auto it = this->properties.find(k);
    if(it != this->properties.end()) it->second->setShowIf(cond);
  }
}

std::string Module::infoText() {
  std::string out;
  for(const char *key : {"preset", "detector", "model", "backend"}) {
    auto it = this->properties.find(key);
    if(it == this->properties.end()) continue;
    std::string v = it->second->asString();
    if(std::string(key) == "model") v = v.substr(v.find_last_of('/') + 1);  // file name only
    if(v.empty() || out.find(v) != std::string::npos) continue;             // e.g. preset == model
    out += (out.empty() ? "" : " \u00b7 ") + v;
  }
  return out;
}

double Module::processTime() { return this->stats.average_process_time; }

double Module::progress() { return -1; }

void Module::statsMarkWait() {
  // reclassify the time spent so far in this update() as waiting (e.g. blocking on a camera)
  stats_wait(&this->stats);
}

bool Module::statsActive(double max_idle) {
  return this->is_started && this->stats._last_time > 0 && (Utils::time() - this->stats._last_time) < max_idle;
}

Module::Module(unsigned int capabilities) {
  this->capabilities = capabilities;
  this->is_started = false;
  this->is_internal = false;
  this->owner = nullptr;
  this->is_error = false;
  this->error_msg = "";
  this->thread = nullptr;
  this->use_thread = false;
  this->need_update = false;
  this->stats_noframe = false;
  this->in_update = false;
  this->inputs_marked = false;
  this->run_seq = 0;
  this->last_run_seq = 0;
  this->seq_epoch = 0;
  this->thread_trigger = nullptr;
  this->need_gui_build = false;
  this->mtx = new pt::mutex();

  memset(&this->stats, 0, sizeof(mo_module_stats_t));

  this->properties["bypass"] = new Property(
      false, "Skip this module: incoming images go through unchanged to the output of the same type (other outputs are not updated)");
  this->properties["bypass"]->addCallback(bypassChanged, this);
  this->properties["use_thread"] = new Property(false,
                                                "Run this module in its own worker thread so heavy modules (trackers, detectors) work in "
                                                "parallel with the rest. Takes effect at the next Start; leave off for light filters");

  // create the default properties used for gui
  // the gui_feedback will be formatted as [down|move|up];x;y
  this->properties["gui_feedback"] = new Property("", "Internal: mouse feedback from module GUIs");
  this->properties["gui_feedback"]->addCallback(module_gui_feedback_cb, this);
  this->properties["bypass"]->setGroup("Module");
  this->properties["use_thread"]->setGroup("Module");
}

Module::~Module() {
  this->stop();

  for(std::map<int, void *>::iterator it = this->bypass_bufs.begin(); it != this->bypass_bufs.end(); it++)
    delete static_cast<cv::Mat *>(it->second);

  if(!this->output_infos.empty()) {
    std::map<int, DataStreamInfo *>::iterator it;
    for(it = this->output_infos.begin(); it != this->output_infos.end(); it++) delete it->second;
  }

  if(!this->input_infos.empty()) {
    std::map<int, DataStreamInfo *>::iterator it;
    for(it = this->input_infos.begin(); it != this->input_infos.end(); it++) delete it->second;
  }

  if(!this->properties.empty()) {
    std::map<std::string, Property *>::iterator it;
    for(it = this->properties.begin(); it != this->properties.end(); it++) {
      delete (*it).second;
      (*it).second = nullptr;
    }
  }

  if(this->thread_trigger != nullptr) delete this->thread_trigger;
  delete this->mtx;
}

std::string Module::createId(std::string base) {
  std::ostringstream oss;
  oss << base << (idcount++);
  return oss.str();
}

unsigned int Module::getCapabilities() { return this->capabilities; }

int Module::getInputCount() { return this->input_infos.size(); }

int Module::getOutputCount() { return this->output_infos.size(); }

int Module::getInputIndex(DataStream *ds) {
  for(int i = 0; i < this->getInputCount(); i++) {
    if(ds == this->getInput(i)) return i;
  }
  return -1;
}

int Module::getOutputIndex(DataStream *ds) {
  for(int i = 0; i < this->getOutputCount(); i++) {
    if(ds == this->getOutput(i)) return i;
  }
  return -1;
}

void Module::notifyData(DataStream *source) {}

void _thread_process(Thread *thread) {
  Module *module = (Module *)thread->getUserData();
  stats_init(&module->stats);
  while(!thread->wantQuit()) {
    if(!module->needUpdate(true)) continue;

    if(module->isBypassed()) continue;  // e.g. a property change asked for a refresh
    module->runUpdate(true);
  }
}

void Module::start() {
  this->clearErrorText();
  this->use_thread = this->property("use_thread").asBool();
  // fresh statistics for every run (no stale averages from the previous run)
  memset(&this->stats, 0, sizeof(mo_module_stats_t));
  stats_init(&this->stats);
  if(this->use_thread) {
    if(this->thread_trigger == nullptr) {
      LOGM(MANTLE_TRACE, "create trigger");
      this->thread_trigger = new pt::trigger(true, false);
    }

    LOGM(MANTLE_TRACE, "start thread");
    this->thread = new Thread(_thread_process, this);
    if(this->thread == nullptr) {
      LOGM(MANTLE_ERROR, "unable to create thread");
      this->setError("Error while creating thread");
      this->use_thread = false;
    } else {
      this->thread->start();
    }
  }

  this->is_started = true;
  LOGM(MANTLE_DEBUG, "start");
}

void Module::stop() {
  if(this->use_thread && this->thread != nullptr) {
    this->thread->stop();
    this->thread_trigger->post();
    this->thread->waitfor();
    delete this->thread;
    this->thread = nullptr;
    this->use_thread = false;
  }

  this->need_update = false;
  this->is_started = false;
  LOG(MANTLE_DEBUG, "stop <" << this->property("id").asString() << ">");
}

void Module::lock() { this->mtx->lock(); }

void Module::unlock() { this->mtx->unlock(); }

bool Module::isStarted() { return this->is_started; }

bool Module::isInternal() { return this->is_internal; }

DataStreamInfo *Module::getInputInfos(int n) {
  std::map<int, DataStreamInfo *>::iterator it;
  it = this->input_infos.find(n);
  if(it == this->input_infos.end()) return nullptr;
  return it->second;
}

DataStreamInfo *Module::getOutputInfos(int n) {
  std::map<int, DataStreamInfo *>::iterator it;
  it = this->output_infos.find(n);
  if(it == this->output_infos.end()) return nullptr;
  return it->second;
}

Property &Module::property(std::string str) {
  std::map<std::string, Property *>::iterator it;
  it = this->properties.find(str);
  if(it == this->properties.end()) {
    this->properties[str] = new Property("", "?? auto created ??");
    return *(this->properties[str]);
  }
  return *it->second;
}

std::map<std::string, Property *> &Module::getProperties() { return this->properties; }

void Module::describe() {
  std::cout << "Module: " << this->getName() << std::endl;
  std::cout << "Author: " << this->getAuthor() << std::endl;
  std::cout << "Description: " << this->getDescription() << std::endl;

  std::cout << "Capabilities: ";
  if(this->getCapabilities() & MANTLE_MODULE_INPUT) std::cout << "input,";
  if(this->getCapabilities() & MANTLE_MODULE_OUTPUT) std::cout << "output,";
  if(this->getCapabilities() & MANTLE_MODULE_GUI) std::cout << "gui,";
  std::cout << std::endl;

  if(!this->properties.empty()) {
    std::cout << std::endl;
    std::cout << "Properties: " << std::endl;

    std::map<std::string, Property *>::iterator it;
    for(it = this->properties.begin(); it != this->properties.end(); it++) {
      std::cout << " " << (*it).first << ": "
                << "type=" << Property::getPropertyTypeName((*it).second->getType()) << ", "
                << "default=" << (*it).second->asString() << std::endl;
    }
  }

  if(this->getCapabilities() & MANTLE_MODULE_INPUT) {
    std::cout << std::endl;
    std::cout << "Input :" << std::endl;
    for(int i = 0; i < this->getInputCount(); i++) {
      std::cout << " " << i << ": name=" << this->getInputInfos(i)->getName() << ", type=" << this->getInputInfos(i)->getType()
                << ", desc=" << this->getInputInfos(i)->getDescription() << std::endl;
    }
  }

  if(this->getCapabilities() & MANTLE_MODULE_OUTPUT) {
    std::cout << std::endl;
    std::cout << "Output :" << std::endl;
    for(int i = 0; i < this->getOutputCount(); i++) {
      std::cout << " " << i << ": name=" << this->getOutputInfos(i)->getName() << ", type=" << this->getOutputInfos(i)->getType()
                << ", desc=" << this->getOutputInfos(i)->getDescription() << std::endl;
    }
  }

  std::cout << std::endl;
}

bool Module::isPipeline() { return false; }

bool Module::haveError() { return this->is_error; }

void Module::setError(const std::string &msg) {
  this->error_msg = msg;
  this->is_error = true;
  std::lock_guard<std::mutex> lk(this->shown_error_mtx);
  this->shown_error = msg;
}

std::string Module::errorText() {
  std::lock_guard<std::mutex> lk(this->shown_error_mtx);
  return this->shown_error;
}

void Module::clearErrorText() {
  std::lock_guard<std::mutex> lk(this->shown_error_mtx);
  this->shown_error.clear();
}

std::string Module::getLastError() {
  std::ostringstream oss;
  this->is_error = false;
  oss << "<" << this->property("id").asString() << "> " << this->error_msg;
  return oss.str();
}

void Module::poll() {
  if(this->use_thread) return;
  if(this->needUpdate() && !this->isBypassed()) this->runUpdate(false);
}

void Module::notifyUpdate() {
  // If a module was added AFTER the pipeline was started,
  // start it manually.
  if(!this->is_started)
    // XXX Is this the right place?
    this->start();
  this->need_update = true;
  if(this->use_thread) this->thread_trigger->post();
}

bool Module::needUpdate(bool lock) {
  if(this->need_update) {
    this->need_update = false;
    return true;
  } else if(lock == false)
    return false;

  // call from a thread
  if(lock) {
    assert(this->thread != nullptr);
    this->thread_trigger->wait();
  }

  if(this->need_update) {
    this->need_update = false;
    return true;
  }

  return false;
}

bool Module::serializeCreation(std::ostringstream &oss, bool do_data) {
  std::string id = this->property("id").asString();
  std::map<std::string, Property *>::iterator it;

  if(do_data == false) {
    oss << "pipeline create " << this->getName() << " " << id << std::endl;

    if(!this->properties.empty()) {
      // creation order: a module creates 'preset'/'model' before the values that
      // depend on them, so loading sets those first and the saved values last
      std::vector<std::pair<std::string, Property *> > ordered(this->properties.begin(), this->properties.end());
      std::stable_sort(ordered.begin(), ordered.end(),
                       [](const std::pair<std::string, Property *> &a, const std::pair<std::string, Property *> &b) {
                         return a.second->getOrder() < b.second->getOrder();
                       });
      for(auto it = ordered.begin(); it != ordered.end(); it++) {
        if(((*it).second)->isReadOnly()) continue;  // module-owned info, set by the module itself
        if(((*it).second)->isText()) {
          oss << "pipeline settext " << id << " " << (*it).first << " " << id << "_" << (*it).first << std::endl;
        } else {
          std::string v = ((*it).second)->asString();
          if(v.find_first_of(" \t") != std::string::npos || v.empty()) v = "\"" + v + "\"";
          oss << "pipeline set " << id << " " << (*it).first << " " << v << std::endl;
        }
      }
    }

    oss << "" << std::endl;

  } else {
    if(this->properties.empty()) return true;

    bool have_text = false;
    for(it = this->properties.begin(); it != this->properties.end(); it++) {
      if(!((*it).second)->isText()) continue;
      have_text = true;
      oss << PIPELINE_BOUNDARY << " " << id << "_" << (*it).first << std::endl << ((*it).second)->asString() << std::endl;
    }
    if(have_text) oss << PIPELINE_BOUNDARY << std::endl;
  }

  return true;
}

bool Module::serializeConnections(std::ostringstream &oss) {
  std::string id = this->property("id").asString();

  // for every Output Connection that we have
  for(int i = 0; i < this->getOutputCount(); i++) {
    DataStream *ds = this->getOutput(i);
    if(ds == nullptr) continue;

    for(unsigned int j = 0; j < ds->getObserverCount(); j++) {
      Module *observer = ds->getObserver(j);
      if(observer->isInternal()) continue;
      oss << "pipeline connect " << id << " " << i << " " << observer->property("id").asString() << " " << observer->getInputIndex(ds)
          << " " << std::endl;
    }
  }

  return true;
}

//
// Feedback part between GUI and Module
//
// Gui is transmit is information with mouse (down/move/up + position)
// with the property gui_feedback.
//
// Module with MANTLE_MODULE_GUI capability are able to send instruction on the GUI
// Theses instructions are taken with the new /pipeline/gui command
//
// Here is a list of possible instructions:
//   viewport w h;
//   color r g b;
//   text x y label;
//   style <filled|stroke>;
//   rect x y w h;
//   circle x y r;
//   line x1 y1 x2 y2;
//
//
// Theses instructions are very basic, but can be understood by any UI.
// Do not add your instruction without having the approbation of the core team.
//

void Module::guiFeedback(const std::string &type, double x, double y) {}

void Module::guiBuild() {}

void Module::notifyGui() { this->need_gui_build = true; }

std::vector<std::string> &Module::getGui() {
  assert(this->getCapabilities() & MANTLE_MODULE_GUI);
  if(this->need_gui_build) {
    this->need_gui_build = false;
    this->guiBuild();
  }
  return this->gui;
}

void Module::declareInput(int n, DataStream **storage, DataStreamInfo *info) {
  // FIXME ensure we are not leaking anything before reassign
  assert(info != nullptr);
  assert(storage != nullptr);
  this->input_map[n] = storage;
  this->input_infos[n] = info;
}

void Module::declareOutput(int n, DataStream **storage, DataStreamInfo *info) {
  // FIXME ensure we are not leaking anything before reassign
  assert(info != nullptr);
  assert(storage != nullptr);
  this->output_map[n] = storage;
  this->output_infos[n] = info;
}

DataStream *Module::getInput(int n) {
  std::map<int, DataStream **>::iterator it;
  it = this->input_map.find(n);
  if(it == this->input_map.end()) return nullptr;
  return *it->second;
}

DataStream *Module::getOutput(int n) {
  std::map<int, DataStream **>::iterator it;
  it = this->output_map.find(n);
  if(it == this->output_map.end()) return nullptr;
  return *it->second;
}

void Module::setOutputType(int n, const std::string &type) {
  DataStream *stream = this->getOutput(n);
  DataStreamInfo *info = this->getOutputInfos(n);
  if(stream) stream->setFormat(type);
  if(info) info->setType(type);
}

void Module::setInputType(int n, const std::string &type) {
  DataStream *stream = this->getInput(n);
  DataStreamInfo *info = this->getInputInfos(n);
  if(stream) stream->setFormat(type);
  if(info) info->setType(type);
}

void Module::setInput(DataStream *stream, int n) {
  std::ostringstream oss;
  std::map<int, DataStream **>::iterator it;
  DataStream **input = nullptr;
  DataStreamInfo *info = nullptr;

  // search if the index is mapped to an input storage
  it = this->input_map.find(n);
  if(it == this->input_map.end()) {
    this->setError("Invalid input index");
    return;
  }

  // deference this input storage
  input = it->second;
  if(input == nullptr) {
    this->setError("Invalid input mapping");
    return;
  }

  // get stream info for this storage
  info = this->input_infos[n];

  if(*input != nullptr) (*input)->removeObserver(this);
  *input = stream;
  if(stream != nullptr) {
    if(!info->isStreamValid(stream)) {
      oss << "Input " << n << " accepts <" << info->getType() << "> but got <" << stream->getFormat() << ">";
      LOG(MANTLE_ERROR, oss.str());
      this->setError(oss.str());
      *input = nullptr;
      return;
    }
  }
  if(*input != nullptr) (*input)->addObserver(this);
}

}  // namespace mantle

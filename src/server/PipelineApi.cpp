#include <algorithm>

#include "../DataStream.h"
#include "../Factory.h"
#include "../Log.h"
#include "../Pipeline.h"
#include "../Property.h"
#include "../modules/VideoModule.h"
#include "../modules/VideoWriterModule.h"
#include "Handlers.h"

#define MANTLE_VERSION "3.0"

namespace mantle {

LOG_DECLARE("Server");

void pipelineCreate(Request &r) {
  if(!r.has("objectname")) return r.error("missing objectname");
  Module *module = Factory::getInstance()->create(r.get("objectname"));
  if(module == nullptr) return r.error("invalid objectname");
  r.pipeline.addElement(module);
  r.message(module->property("id").asString());
}

void pipelineRemove(Request &r) {
  Module *module = r.module();
  if(module == nullptr) return;

  r.pipeline.stop();
  module->stop();
  for(int i = 0; i < module->getInputCount(); i++)
    if(DataStream *ds = module->getInput(i)) ds->removeObserver(module);
  for(int i = 0; i < module->getOutputCount(); i++)
    if(DataStream *ds = module->getOutput(i)) ds->removeObservers();
  r.pipeline.removeElement(module);
  delete module;

  Module::requestRefresh();
  r.message("ok");
}

// ?out=X&outidx=N&in=Y&inidx=M; out=NULL disconnects the input
void pipelineConnect(Request &r) {
  if(!r.has("out")) return r.error("missing out");
  if(!r.has("in")) return r.error("missing in");
  int outidx = (int)r.getInt("outidx"), inidx = (int)r.getInt("inidx");
  Module *in = r.pipeline.getModuleById(r.get("in"));
  Module *out = r.pipeline.getModuleById(r.get("out"));
  if(in == nullptr) return r.error("in object not found");
  if(out == nullptr && r.get("out") != "NULL") return r.error("out object not found");
  if(inidx < 0 || inidx >= in->getInputCount()) return r.error("invalid input index");

  DataStream *stream = nullptr;
  if(out != nullptr) {
    stream = out->getOutput(outidx);
    if(stream == nullptr) return r.error("invalid output index");
    // refused before touching the input: an existing connection stays
    DataStreamInfo *info = in->getInputInfos(inidx);
    if(!info->isStreamValid(stream)) return r.error("input accepts " + info->getType() + ", not " + stream->getFormat());
  }
  in->setInput(stream, inidx);

  Module::requestRefresh();
  r.message("ok");
}

void pipelineGet(Request &r) {
  Module *module = r.module();
  if(module == nullptr) return;
  if(!r.has("name")) return r.error("missing name");
  r.message(module->property(r.get("name")).asString());
}

// ?objectname=X&name=P&value=V, with more name/value pairs to set several properties
void pipelineSet(Request &r) {
  Module *module = r.module();
  if(module == nullptr) return;
  std::vector<std::string> names = r.all("name"), values = r.all("value");
  for(size_t i = 0; i < std::min(names.size(), values.size()); i++) {
    module->property(names[i]).set(values[i]);
    Module::requestRefresh();  // paused: re-run the held frame with the new value
    module->clearErrorText();  // the change may fix it; the module reports again if not
  }
  r.message("ok");
}

// ?objectname=X[&name=P]: P (or every property of X) back to its default
void pipelineReset(Request &r) {
  Module *module = r.module();
  if(module == nullptr) return;
  if(!r.has("name"))
    module->resetAll();
  else if(!module->resetProperty(r.get("name")))
    return r.error("property has no default");
  Module::requestRefresh();
  module->clearErrorText();
  r.message("ok");
}

void pipelineGui(Request &r) {
  Module *module = r.module();
  if(module == nullptr) return;
  if(!(module->getCapabilities() & MANTLE_MODULE_GUI)) return r.error("module has no gui");
  std::string lines;
  for(const std::string &line : module->getGui()) lines += line + "\n";
  r.data(lines, "text/plain");
}

static void addPropertyInfos(cJSON *mod, Module *module) {
  cJSON *infos = cJSON_AddObjectToObject(mod, "propertiesInfos");
  for(const auto &it : module->getProperties()) {
    Property *p = it.second;
    cJSON *info = cJSON_AddObjectToObject(infos, it.first.c_str());
    cJSON_AddStringToObject(info, "type", Property::getPropertyTypeName(p->getType()).c_str());
    cJSON_AddNumberToObject(info, "readonly", p->isReadOnly() ? 1 : 0);
    cJSON_AddStringToObject(info, "description", p->getDescription().c_str());
    if(p->haveMax()) cJSON_AddNumberToObject(info, "max", p->getMax());
    if(p->haveMin()) cJSON_AddNumberToObject(info, "min", p->getMin());
    if(p->haveChoices()) cJSON_AddStringToObject(info, "choices", p->getChoices().c_str());
    if(!p->getGroup().empty()) cJSON_AddStringToObject(info, "group", p->getGroup().c_str());
    if(!p->getShowIf().empty()) cJSON_AddStringToObject(info, "show_if", p->getShowIf().c_str());
    if(!p->getLabel().empty()) cJSON_AddStringToObject(info, "label", p->getLabel().c_str());
    std::string def;
    if(module->propertyDefault(it.first, def)) cJSON_AddStringToObject(info, "default", def.c_str());
    cJSON_AddNumberToObject(info, "order", p->getOrder());
  }
}

// who reads an output
static void addObservers(cJSON *port, DataStream *ds) {
  // legacy: keyed by observer number (NOT the input index)
  cJSON *observers = cJSON_AddObjectToObject(port, "observers");
  // the actual input port each observer uses
  cJSON *links = cJSON_AddArrayToObject(port, "links");
  if(ds == nullptr) return;
  for(unsigned int i = 0; i < ds->getObserverCount(); i++) {
    Module *observer = ds->getObserver(i);
    std::string id = observer->property("id").asString();
    cJSON_AddStringToObject(observers, std::to_string(i).c_str(), id.c_str());
    if(observer->isInternal()) continue;
    cJSON *link = cJSON_CreateObject();
    cJSON_AddItemToArray(links, link);
    cJSON_AddStringToObject(link, "module", id.c_str());
    cJSON_AddNumberToObject(link, "input", observer->getInputIndex(ds));
  }
}

void pipelineStatus(Request &r) {
  cJSON *root = Request::ok();
  cJSON *status = cJSON_AddObjectToObject(root, "status");
  cJSON_AddStringToObject(status, "version", MANTLE_VERSION);
  cJSON_AddNumberToObject(status, "size", r.pipeline.size());
  cJSON_AddNumberToObject(status, "running", r.pipeline.isStarted() ? 1 : 0);
  cJSON_AddNumberToObject(status, "paused", Module::paused ? 1 : 0);
  cJSON *modules = cJSON_AddObjectToObject(status, "modules");

  for(unsigned int i = 0; i < r.pipeline.size(); i++) {
    Module *module = r.pipeline.getModule(i);
    cJSON *mod = cJSON_AddObjectToObject(modules, module->property("id").asString().c_str());
    describeModule(mod, module);
    cJSON_AddNumberToObject(mod, "running", module->isStarted() ? 1 : 0);
    describeProperties(mod, module);
    addPropertyInfos(mod, module);

    cJSON *inputs = cJSON_GetObjectItem(mod, "inputs"), *outputs = cJSON_GetObjectItem(mod, "outputs");
    for(int k = 0; k < module->getInputCount(); k++)
      cJSON_AddNumberToObject(cJSON_GetArrayItem(inputs, k), "used", module->getInput(k) == nullptr ? 0 : 1);
    for(int k = 0; k < module->getOutputCount(); k++) {
      cJSON *port = cJSON_GetArrayItem(outputs, k);
      cJSON_AddNumberToObject(port, "used", module->getOutput(k) == nullptr ? 0 : 1);
      addObservers(port, module->getOutput(k));
    }
  }
  r.json(root);
}

void pipelineStats(Request &r) {
  cJSON *root = Request::ok();
  cJSON_AddNumberToObject(root, "running", r.pipeline.isStarted() ? 1 : 0);
  cJSON *stats = cJSON_AddObjectToObject(root, "stats");

  for(unsigned int i = 0; i < r.pipeline.size(); i++) {
    Module *module = r.pipeline.getModule(i);
    cJSON *mod = cJSON_AddObjectToObject(stats, module->property("id").asString().c_str());

    // a module that stopped receiving frames reports 0 instead of its last average
    // paused: no frames flow, but the numbers of the held frame stay meaningful
    bool active = module->statsActive(2.0) || (Module::paused && module->isStarted());
    cJSON_AddNumberToObject(mod, "active", active ? 1 : 0);
    cJSON_AddNumberToObject(mod, "average_fps", active ? module->stats.average_fps : 0);
    cJSON_AddNumberToObject(mod, "average_process_time", active ? module->processTime() : 0);
    cJSON_AddNumberToObject(mod, "average_wait_time", active ? module->stats.average_wait_time : 0);
    cJSON_AddNumberToObject(mod, "total_process_frame", module->stats.total_process_frame + module->stats._process_frame);
    cJSON_AddNumberToObject(mod, "total_process_time", module->stats.total_process_time);
    cJSON_AddNumberToObject(mod, "total_wait_time", module->stats.total_wait_time);
    std::string status = module->isBypassed() ? "bypassed" : module->statusText();
    if(!status.empty()) cJSON_AddStringToObject(mod, "status", status.c_str());
    double progress = module->progress();
    if(progress >= 0) cJSON_AddNumberToObject(mod, "progress", progress);
    std::string err = module->errorText();
    if(!err.empty()) cJSON_AddStringToObject(mod, "error", err.c_str());
  }
  r.json(root);
}

void pipelineStart(Request &r) {
  LOG(MANTLE_INFO, "Pipeline start requested via API");
  Module::paused = false;
  r.pipeline.start();
  LOG(MANTLE_INFO, "Pipeline started successfully");
  r.message("ok");
}

void pipelineStop(Request &r) {
  LOG(MANTLE_INFO, "Pipeline stop requested via API");
  r.pipeline.stop();
  Module::paused = false;  // stopped is not paused
  LOG(MANTLE_INFO, "Pipeline stopped successfully");
  r.message("ok");
}

// ?state=on|off|toggle (default toggle): sources hold their frame
void pipelinePause(Request &r) {
  std::string state = r.get("state", "toggle");
  if(state == "on" || state == "1")
    Module::paused = true;
  else if(state == "off" || state == "0")
    Module::paused = false;
  else if(state == "toggle")
    Module::paused = !Module::paused;
  else
    return r.error("state must be on, off or toggle");
  LOG(MANTLE_INFO, "Pipeline " << (Module::paused ? "paused" : "resumed"));
  r.message(Module::paused ? "paused" : "running");
}

// runs one transport command; false: an error was sent
static bool transportCommand(Request &r, const std::string &cmd) {
  auto fail = [&r](const char *text) {
    r.error(text);
    return false;
  };
  std::string id = r.get("objectname");
  if(id.empty()) return fail("missing objectname");
  auto *v = dynamic_cast<VideoModule *>(r.pipeline.getModuleById(id));
  if(v == nullptr) return fail("not a video file source");
  if(!v->hasFile()) return fail("no video file open");
  if(v->isExporting()) return fail("recording: stop it first");

  long frame = r.getInt("frame");
  if(cmd == "seek") {
    if(frame < 1) return fail("frame must be >= 1");
    v->requestSeek(frame);
  } else if(cmd == "step") {
    int delta = (int)r.getInt("delta");
    if(delta == 0) return fail("delta must not be 0");
    v->requestStep(delta);
  } else if(cmd == "in" || cmd == "out") {
    long pos = frame > 0 ? frame : std::max(1L, v->framePos());
    std::string other = cmd == "in" ? "out_frame" : "in_frame";
    long o = v->property(other).asInteger();
    // keep in <= out: a mark past the other one clears it
    if(o > 0 && ((cmd == "in" && pos > o) || (cmd == "out" && pos < o))) v->property(other).set(0);
    v->property(cmd + "_frame").set((int)pos);
  } else if(cmd == "clear") {
    v->property("in_frame").set(0);
    v->property("out_frame").set(0);
  } else
    return fail("cmd must be seek, step, in, out or clear");
  return true;
}

// State of the video file sources (not cameras), and commands for one of them:
// ?objectname=X&cmd=seek&frame=N | step&delta=D | in | out (mark the shown
// frame) | clear (no range)
void pipelineTransport(Request &r) {
  std::string cmd = r.get("cmd");
  if(!cmd.empty() && !transportCommand(r, cmd)) return;

  bool recording = false;
  cJSON *root = Request::ok();
  cJSON *videos = cJSON_AddArrayToObject(root, "videos");
  for(unsigned int i = 0; i < r.pipeline.size(); i++) {
    Module *m = r.pipeline.getModule(i);
    auto *w = dynamic_cast<VideoWriterModule *>(m);
    if(w != nullptr && w->isRecording()) recording = true;
    auto *v = dynamic_cast<VideoModule *>(m);
    if(v == nullptr) continue;
    cJSON *o = cJSON_CreateObject();
    cJSON_AddItemToArray(videos, o);
    cJSON_AddStringToObject(o, "id", v->property("id").asString().c_str());
    cJSON_AddStringToObject(o, "file", v->playingFile().c_str());
    cJSON_AddNumberToObject(o, "open", v->hasFile() ? 1 : 0);
    cJSON_AddNumberToObject(o, "frame", (double)v->framePos());
    cJSON_AddNumberToObject(o, "frames", (double)v->frameCount());
    cJSON_AddNumberToObject(o, "fps", v->sourceFps());
    cJSON_AddNumberToObject(o, "in", (double)v->property("in_frame").asInteger());
    cJSON_AddNumberToObject(o, "out", (double)v->property("out_frame").asInteger());
    cJSON_AddNumberToObject(o, "ended", v->ended() ? 1 : 0);
    cJSON_AddNumberToObject(o, "exporting", v->isExporting() ? 1 : 0);
  }
  cJSON_AddNumberToObject(root, "running", r.pipeline.isStarted() ? 1 : 0);
  cJSON_AddNumberToObject(root, "paused", Module::paused ? 1 : 0);
  cJSON_AddNumberToObject(root, "recording", recording ? 1 : 0);
  r.json(root);
}

// the pipeline as a pipeline file; ?download=1: as an attachment
void pipelineDump(Request &r) {
  const char *type = "text/plain";
  if(r.has("download")) {
    type = "application/force-download; name=\"mantle-pipeline.txt\"";
    r.header("Content-Disposition", "attachment; filename=\"mantle-pipeline.txt\"");
  }
  r.data(r.pipeline.serializeCreation(), type);
}

}  // namespace mantle

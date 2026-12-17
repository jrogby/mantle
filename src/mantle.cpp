#include <stdio.h>

#ifdef WIN32
#include <Ws2tcpip.h>
#include <Wspiapi.h>
#include <winsock2.h>
#include <windows.h>
#include <Xgetopt.h>

#else
#include <getopt.h>
#endif

#include <sys/types.h>
#include <sys/stat.h>
#include <sys/queue.h>
#include <signal.h>

#ifndef WIN32
#include <sys/socket.h>
#include <unistd.h>
#include <netdb.h>
#endif

#include <iostream>
#include <sstream>
#include <string>
#include <map>
#include <vector>
#include <fstream>
#include <algorithm>
#include <cctype>
#include <dirent.h>

// opencv (for cvWaitKey)
#include "OpenCVCompat.h"  // OpenCV 5.x headers

// JSON - using system cJSON library
#include <cjson/cJSON.h>

// MANTLE
#include "Log.h"
#include "Daemon.h"
#include "Pipeline.h"
#include "Module.h"
#include "Factory.h"
#include "Frame.h"
#include "Property.h"
#include "DataStream.h"
#include "Utils.h"
#include "modules/WindowSize.h"
#include "modules/VideoModule.h"
#include "modules/VideoWriterModule.h"

// libevent
#include "event.h"
#include "evhttp.h"
#include <event2/buffer.h>
#include <event2/http.h>
#include <climits>
#include <strings.h>

using namespace mantle;

#define MANTLE_DAEMON "mantle"
#define MANTLE_GUIDIR "gui/html"
#define MANTLE_VERSION "0.2"
#define MANTLE_SLOTMAX 10
#define MANTLE_SLOTEXT ".txt"

LOG_DECLARE("App");

static Pipeline *pipeline = nullptr;
static bool want_quit = false;
static struct event_base *base = nullptr;
static bool config_detach = false;
static bool config_syslog = false;
static bool config_httpserver = true;
static int config_port = 7500;
static bool test_mode = false;
static std::string config_pipelinefn = "";
static std::string config_guidir;  // default: <resource root>/gui/html
static std::string config_pidfile = "/var/run/mantle.pid";
static struct evhttp *server = nullptr;
namespace mantle {
int g_config_delay = 5;
}

char *strsep(char **stringp, const char *delim) {
  char *s = *stringp;
  char *e = nullptr;
  if(!s) return nullptr;
  e = strpbrk(s, delim);
  if(e) *e++ = '\0';
  *stringp = e;
  return s;
}

class otStreamModule : public Module {
 public:
  otStreamModule() : Module(MANTLE_MODULE_INPUT) {
    this->is_internal = true;
    this->input = new DataStream("stream");
    this->output_buffer = nullptr;
    this->properties["id"] = new Property(Module::createId("WebStream"));
    this->properties["scale"] = new Property(1);
    this->properties["max"] = new Property(0);  // longest side of the proxy (0: use scale)
    this->declareInput(0, &this->input, new DataStreamInfo("stream", "cv::Mat,Frame", "Image to stream on webbrowser"));
    // FIXME: silence error message that's printed when a module in the web gui
    //		  is clicked that doesn't output cv::Mat images
  }
  void stop() override {
    if(this->output_buffer != nullptr) {
      delete this->output_buffer;
      this->output_buffer = nullptr;
    }
    Module::stop();
  }
  void notifyData(DataStream *source) override {
    // buffer is (re)allocated in copy() on the web thread, under the stream lock
  }

  // proxy size: longest side <= max, else 1/scale
  cv::Size proxySize(int w, int h) {
    int max = (int)this->property("max").asInteger();
    if(max > 0) {
      double f = std::min(1.0, (double)max / std::max(w, h));
      return cv::Size(std::max(1, (int)std::lround(w * f)), std::max(1, (int)std::lround(h * f)));
    }
    int scale = std::max(1, (int)this->property("scale").asInteger());
    return cv::Size(std::max(1, w / scale), std::max(1, h / scale));
  }

  bool copy() {
    cv::Mat *src = nullptr;
    if(this->input == nullptr) return false;
    if(this->input->getFormat() == "Frame") {
      // GPU frame: the proxy is made on the GPU (and cached on the frame)
      FramePtr f;
      this->input->lock();
      if(this->input->getData() != nullptr) f = *static_cast<FramePtr *>(this->input->getData());
      this->input->unlock();
      if(!f) return false;
      cv::Size size = this->proxySize(f->width(), f->height());
      cv::Mat proxy = f->bgr(std::min(1.0, (double)size.width / f->width()));
      if(proxy.empty()) return false;
      if(this->output_buffer == nullptr) this->output_buffer = new cv::Mat();
      *this->output_buffer = proxy;  // shared, read-only
      return true;
    }
    this->input->lock();
    src = static_cast<cv::Mat *>(this->input->getData());
    if(src == nullptr || src->empty()) {
      this->input->unlock();
      return false;
    }
    // resize straight from the source: no full-size copy
    cv::Size size = this->proxySize(src->cols, src->rows);
    if(this->output_buffer == nullptr || this->output_buffer->type() != src->type() || this->output_buffer->size() != size ||
       this->output_buffer->u == nullptr || this->output_buffer->u->refcount > 1) {
      delete this->output_buffer;
      this->output_buffer = new cv::Mat(size, src->type());
    }
    if(size == src->size())
      src->copyTo(*this->output_buffer);
    else
      cv::resize(*src, *this->output_buffer, this->output_buffer->size(), 0, 0, cv::INTER_AREA);
    this->input->unlock();
    return true;
  }

  void update() override {}
  std::string getName() override { return "Stream"; }
  std::string getDescription() override { return ""; }
  std::string getAuthor() override { return ""; }

  DataStream *input;
  cv::Mat *output_buffer;
};

struct chunk_req_state {
  struct evhttp_request *req{};
  otStreamModule *stream{};
  int i{};
  bool closed{};
  int delay{};
  std::string module_id;
  int idx{};
  bool from_input{};  // sink module (e.g. ImageDisplay): stream what it receives
  DataStream *source{};
};

// the watched module may have been deleted (preset load, pipeline clear...)
static bool stream_source_alive(struct chunk_req_state *state) {
  Module *m = pipeline->getModuleById(state->module_id);
  if(m == nullptr) return false;
  if(state->from_input) return state->idx < m->getInputCount() && m->getInput(state->idx) == state->source;
  return state->idx < m->getOutputCount() && m->getOutput(state->idx) == state->source;
}

static void stream_free(struct chunk_req_state *state) {
  if(stream_source_alive(state))
    state->stream->setInput(nullptr);
  else
    state->stream->input = nullptr;  // source already freed: don't touch it
  delete state->stream;
  delete state;
}

static void signal_term(int signal) { want_quit = true; }

//
// WEB CALLBACKS
//

void web_json(struct evhttp_request *req, cJSON *root) {
  struct evbuffer *evb = evbuffer_new();
  char *out = nullptr;

  out = cJSON_Print(root);
  cJSON_Delete(root);

  evbuffer_add(evb, out, strlen(out));
  evhttp_add_header(req->output_headers, "Content-Type", "application/json");
  evhttp_send_reply(req, HTTP_OK, "Everything is fine", evb);
  evbuffer_free(evb);

  free(out);
}

void web_message(struct evhttp_request *req, const char *message, int success = 1) {
  cJSON *root = cJSON_CreateObject();
  cJSON_AddNumberToObject(root, "success", success);
  cJSON_AddStringToObject(root, "message", message);
  web_json(req, root);
}

void web_error(struct evhttp_request *req, const char *message) { return web_message(req, message, 0); }

void web_status(struct evhttp_request *req, void *arg) { web_message(req, "ok"); }

static void web_pipeline_stream_close(struct evhttp_connection *conn, void *arg) {
  struct chunk_req_state *state = static_cast<chunk_req_state *>(arg);
  state->closed = true;
}

static void web_pipeline_stream_trickle(int fd, short events, void *arg) {
  struct evbuffer *evb = nullptr;
  struct chunk_req_state *state = static_cast<chunk_req_state *>(arg);
  struct timeval when = {0, 0};
  long unsigned int outlen = 0;
  std::vector<uchar> outbuf;
  std::vector<int> params;
  cv::Mat *img = nullptr;
  bool convert = false;

  when.tv_usec = state->delay * 1000;

  // stream is closed, clean the state.
  if(state->closed) {
    stream_free(state);
    return;
  }

  // source module gone: end the stream (the browser reconnects to the new one)
  if(!stream_source_alive(state)) {
    evhttp_connection_set_closecb(state->req->evcon, nullptr, nullptr);
    evhttp_send_reply_end(state->req);
    stream_free(state);
    return;
  }

  // nothing to copy, schedule the next event
  if(!state->stream->copy()) goto stream_trickle_end;

  // convert the image from BRG to RGB
  img = state->stream->output_buffer;
  if(img == nullptr) {
    LOG(MANTLE_ERROR, "stream: output_buffer is null !");
    goto stream_trickle_end;
  }

  // imencode takes BGR, like the pipeline: no channel swap
  // if the depth is not CV_8U, create a temporary image, and convert to 8 bytes depth
  if(img->depth() != CV_8U) {
    convert = true;
    cv::Mat *temp_img = new cv::Mat(img->size(), CV_8UC(img->channels()));
    if(temp_img == nullptr) {
      LOG(MANTLE_ERROR, "stream: unable to create a new image");
      goto stream_trickle_end;
    }
    state->stream->output_buffer->convertTo(*temp_img, CV_8U, 255, 0);
    img = temp_img;
  }

  // convert the image to JPEG
  params.push_back(cv::IMWRITE_JPEG_QUALITY);
  params.push_back(100);
  cv::imencode(".jpg", *img, outbuf, params);
  outlen = outbuf.size();

  // release temporary image if created
  if(convert) delete img;

  // create and send the buffer
  evb = evbuffer_new();
  if(evb == nullptr) {
    LOG(MANTLE_ERROR, "stream: unable to create a libevent buffer");
    goto stream_trickle_end;
  }
  evbuffer_add_printf(evb, "--mjpegstream\r\n");
  evbuffer_add_printf(evb, "Content-Type: image/jpeg\r\n");
  evbuffer_add_printf(evb, "Content-Length: %lu\r\n\r\n", outlen);
  evbuffer_add(evb, &outbuf[0], outlen);
  evhttp_send_reply_chunk(state->req, evb);
  evbuffer_free(evb);

  outbuf.clear();
  params.clear();

stream_trickle_end:;
  event_once(-1, EV_TIMEOUT, web_pipeline_stream_trickle, state, &when);
}

void web_pipeline_stream(struct evhttp_request *req, void *arg) {
  const char *uri = nullptr;
  int idx = 0;
  Module *module = nullptr;
  struct chunk_req_state *state = nullptr;
  struct evkeyvalq headers;
  struct timeval when = {0, 20};

  uri = evhttp_request_uri(req);
  if(uri == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "unable to retreive uri");
  }

  evhttp_parse_query(uri, &headers);

  if(evhttp_find_header(&headers, "objectname") == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "missing objectname");
  }

  module = pipeline->getModuleById(evhttp_find_header(&headers, "objectname"));
  if(module == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "object not found");
  }

  // modules without outputs (displays, writers) preview the image they receive
  bool from_input = module->getOutputCount() == 0;
  if(evhttp_find_header(&headers, "index") != nullptr)
    idx = atoi(evhttp_find_header(&headers, "index"));
  else if(!from_input) {
    // prefer a GPU frame output: its proxy is made on the GPU, and the image
    // output is not forced to convert full frames just for the preview
    for(int i = 0; i < module->getOutputCount(); i++)
      if(module->getOutput(i) != nullptr && module->getOutput(i)->getFormat() == "Frame") {
        idx = i;
        break;
      }
  }
  int count = from_input ? module->getInputCount() : module->getOutputCount();
  if(idx < 0 || idx >= count) {
    evhttp_clear_headers(&headers);
    return web_error(req, "invalid index");
  }
  if(from_input && module->getInput(idx) == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "input not connected");
  }

  state = new chunk_req_state();
  state->req = req;
  state->closed = false;
  state->delay = 100;
  state->stream = new otStreamModule();
  if(state->stream == nullptr) {
    evhttp_clear_headers(&headers);
    delete state;
    return web_error(req, "unable to allocate stream module");
  }

  if(evhttp_find_header(&headers, "scale") != nullptr) state->stream->property("scale").set(evhttp_find_header(&headers, "scale"));
  if(evhttp_find_header(&headers, "max") != nullptr) state->stream->property("max").set(evhttp_find_header(&headers, "max"));

  if(evhttp_find_header(&headers, "delay") != nullptr) state->delay = atoi(evhttp_find_header(&headers, "delay"));

  state->module_id = evhttp_find_header(&headers, "objectname");
  state->idx = idx;
  state->from_input = from_input;
  state->source = from_input ? module->getInput(idx) : module->getOutput(idx);
  state->stream->setInput(state->source);

  // prepare connection
  evhttp_add_header(req->output_headers, "Content-Type", "multipart/x-mixed-replace; boundary=mjpegstream");
  evhttp_send_reply_start(req, HTTP_OK, "Everything is fine");
  evhttp_connection_set_closecb(req->evcon, web_pipeline_stream_close, state);

  // reschedule a future event for next call
  event_once(-1, EV_TIMEOUT, web_pipeline_stream_trickle, state, &when);
}

void web_pipeline_create(struct evhttp_request *req, void *arg) {
  Module *module = nullptr;
  struct evkeyvalq headers;
  const char *uri = nullptr;

  uri = evhttp_request_uri(req);
  if(uri == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "unable to retreive uri");
  }

  evhttp_parse_query(uri, &headers);

  if(evhttp_find_header(&headers, "objectname") == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "missing objectname");
  }

  module = Factory::getInstance()->create(evhttp_find_header(&headers, "objectname"));
  if(module == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "invalid objectname");
  }

  pipeline->addElement(module);

  evhttp_clear_headers(&headers);
  web_message(req, module->property("id").asString().c_str());
}

void web_pipeline_stats(struct evhttp_request *req, void *arg) {
  Module *module = nullptr;
  cJSON *root = nullptr, *data = nullptr, *mod = nullptr;

  root = cJSON_CreateObject();
  cJSON_AddNumberToObject(root, "success", 1);
  cJSON_AddStringToObject(root, "message", "ok");
  cJSON_AddNumberToObject(root, "running", pipeline->isStarted() ? 1 : 0);
  cJSON_AddItemToObject(root, "stats", data = cJSON_CreateObject());

  for(unsigned int i = 0; i < pipeline->size(); i++) {
    module = pipeline->getModule(i);

    cJSON_AddItemToObject(data, module->property("id").asString().c_str(), mod = cJSON_CreateObject());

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

  web_json(req, root);
}

void web_pipeline_status(struct evhttp_request *req, void *arg) {
  std::map<std::string, Property *>::iterator it;
  unsigned int i = 0, j = 0;
  int k = 0;
  char buffer[64];
  cJSON *root = nullptr, *data = nullptr, *modules = nullptr, *mod = nullptr, *properties = nullptr, *io = nullptr, *observers = nullptr,
        *array = nullptr, *property = nullptr;
  DataStream *ds = nullptr;

  root = cJSON_CreateObject();
  cJSON_AddNumberToObject(root, "success", 1);
  cJSON_AddStringToObject(root, "message", "ok");
  cJSON_AddItemToObject(root, "status", data = cJSON_CreateObject());
  cJSON_AddStringToObject(data, "version", MANTLE_VERSION);
  cJSON_AddNumberToObject(data, "size", pipeline->size());
  cJSON_AddNumberToObject(data, "running", pipeline->isStarted() ? 1 : 0);
  cJSON_AddNumberToObject(data, "paused", Module::paused ? 1 : 0);
  cJSON_AddItemToObject(data, "modules", modules = cJSON_CreateObject());

  for(i = 0; i < pipeline->size(); i++) {
    Module *module = pipeline->getModule(i);
    assert(module != nullptr);

    cJSON_AddItemToObject(modules, module->property("id").asString().c_str(), mod = cJSON_CreateObject());

    cJSON_AddStringToObject(mod, "name", module->getName().c_str());
    cJSON_AddStringToObject(mod, "description", module->getDescription().c_str());
    cJSON_AddStringToObject(mod, "author", module->getAuthor().c_str());
    cJSON_AddNumberToObject(mod, "running", module->isStarted() ? 1 : 0);
    cJSON_AddNumberToObject(mod, "gui", module->getCapabilities() & MANTLE_MODULE_GUI ? 1 : 0);
    cJSON_AddItemToObject(mod, "properties", properties = cJSON_CreateObject());

    for(it = module->getProperties().begin(); it != module->getProperties().end(); it++) {
      cJSON_AddStringToObject(properties, it->first.c_str(), it->second->asString().c_str());
    }

    cJSON_AddItemToObject(mod, "propertiesInfos", properties = cJSON_CreateObject());

    for(it = module->getProperties().begin(); it != module->getProperties().end(); it++) {
      Property *p = it->second;
      cJSON_AddItemToObject(properties, it->first.c_str(), property = cJSON_CreateObject());
      cJSON_AddStringToObject(property, "type", Property::getPropertyTypeName(p->getType()).c_str());
      cJSON_AddNumberToObject(property, "readonly", p->isReadOnly() ? 1 : 0);
      cJSON_AddStringToObject(property, "description", p->getDescription().c_str());
      if(p->haveMax()) cJSON_AddNumberToObject(property, "max", p->getMax());
      if(p->haveMin()) cJSON_AddNumberToObject(property, "min", p->getMin());
      if(p->haveChoices()) cJSON_AddStringToObject(property, "choices", p->getChoices().c_str());
      if(!p->getGroup().empty()) cJSON_AddStringToObject(property, "group", p->getGroup().c_str());
      if(!p->getShowIf().empty()) cJSON_AddStringToObject(property, "show_if", p->getShowIf().c_str());
      if(!p->getLabel().empty()) cJSON_AddStringToObject(property, "label", p->getLabel().c_str());
      std::string def;
      if(module->propertyDefault(it->first, def)) cJSON_AddStringToObject(property, "default", def.c_str());
      cJSON_AddNumberToObject(property, "order", p->getOrder());
    }

    if(module->getInputCount()) {
      cJSON_AddItemToObject(mod, "inputs", array = cJSON_CreateArray());
      for(k = 0; k < module->getInputCount(); k++) {
        ds = module->getInput(k);
        cJSON_AddItemToArray(array, io = cJSON_CreateObject());
        cJSON_AddNumberToObject(io, "index", k);
        cJSON_AddStringToObject(io, "name", module->getInputInfos(k)->getName().c_str());
        cJSON_AddStringToObject(io, "type", module->getInputInfos(k)->getType().c_str());
        cJSON_AddStringToObject(io, "description", module->getInputInfos(k)->getDescription().c_str());
        cJSON_AddNumberToObject(io, "used", ds == nullptr ? 0 : 1);
      }
    }

    if(module->getOutputCount()) {
      cJSON_AddItemToObject(mod, "outputs", array = cJSON_CreateArray());
      for(k = 0; k < module->getOutputCount(); k++) {
        ds = module->getOutput(k);
        cJSON_AddItemToArray(array, io = cJSON_CreateObject());
        cJSON_AddNumberToObject(io, "index", k);
        cJSON_AddStringToObject(io, "name", module->getOutputInfos(k)->getName().c_str());
        cJSON_AddStringToObject(io, "type", module->getOutputInfos(k)->getType().c_str());
        cJSON_AddStringToObject(io, "description", module->getOutputInfos(k)->getDescription().c_str());
        cJSON_AddNumberToObject(io, "used", ds == nullptr ? 0 : 1);
        // legacy: keyed by observer number (NOT the input index)
        cJSON_AddItemToObject(io, "observers", observers = cJSON_CreateObject());
        if(ds != nullptr) {
          for(j = 0; j < ds->getObserverCount(); j++) {
            snprintf(buffer, sizeof(buffer), "%d", j);
            cJSON_AddStringToObject(observers, buffer, ds->getObserver(j)->property("id").asString().c_str());
          }
        }
        // links: [{ "module": id, "input": index }] - the actual input port each observer uses
        cJSON *links = cJSON_CreateArray();
        cJSON_AddItemToObject(io, "links", links);
        if(ds != nullptr) {
          for(j = 0; j < ds->getObserverCount(); j++) {
            Module *obs = ds->getObserver(j);
            if(obs->isInternal()) continue;
            cJSON *link = cJSON_CreateObject();
            cJSON_AddStringToObject(link, "module", obs->property("id").asString().c_str());
            cJSON_AddNumberToObject(link, "input", obs->getInputIndex(ds));
            cJSON_AddItemToArray(links, link);
          }
        }
      }
    }
  }

  web_json(req, root);
}

void web_factory_list(struct evhttp_request *req, void *arg) {
  std::vector<std::string>::iterator it;
  std::vector<std::string> list = Factory::getInstance()->list();
  int i = 0;
  cJSON *root = nullptr, *data = nullptr, *mod = nullptr, *io = nullptr, *array = nullptr, *details = nullptr;
  Module *module = nullptr;
  DataStream *ds = nullptr;

  root = cJSON_CreateObject();
  cJSON_AddNumberToObject(root, "success", 1);
  cJSON_AddStringToObject(root, "message", "ok");
  cJSON_AddItemToObject(root, "list", data = cJSON_CreateArray());

  for(it = list.begin(); it != list.end(); it++) cJSON_AddItemToArray(data, cJSON_CreateString(it->c_str()));

  cJSON_AddItemToObject(root, "details", details = cJSON_CreateObject());
  for(it = list.begin(); it != list.end(); it++) {
    module = Factory::getInstance()->create(*it);

    cJSON_AddItemToObject(details, module->getName().c_str(), mod = cJSON_CreateObject());
    cJSON_AddStringToObject(mod, "name", module->getName().c_str());
    cJSON_AddStringToObject(mod, "description", module->getDescription().c_str());
    cJSON_AddStringToObject(mod, "author", module->getAuthor().c_str());
    cJSON_AddNumberToObject(mod, "gui", (module->getCapabilities() & MANTLE_MODULE_GUI) ? 1 : 0);

    if(module->getInputCount()) {
      cJSON_AddItemToObject(mod, "inputs", array = cJSON_CreateArray());
      for(i = 0; i < module->getInputCount(); i++) {
        ds = module->getInput(i);
        cJSON_AddItemToArray(array, io = cJSON_CreateObject());
        cJSON_AddNumberToObject(io, "index", i);
        cJSON_AddStringToObject(io, "name", module->getInputInfos(i)->getName().c_str());
        cJSON_AddStringToObject(io, "type", module->getInputInfos(i)->getType().c_str());
        cJSON_AddStringToObject(io, "description", module->getInputInfos(i)->getDescription().c_str());
      }
    }

    if(module->getOutputCount()) {
      cJSON_AddItemToObject(mod, "outputs", array = cJSON_CreateArray());
      for(i = 0; i < module->getOutputCount(); i++) {
        ds = module->getOutput(i);
        cJSON_AddItemToArray(array, io = cJSON_CreateObject());
        cJSON_AddNumberToObject(io, "index", i);
        cJSON_AddStringToObject(io, "name", module->getOutputInfos(i)->getName().c_str());
        cJSON_AddStringToObject(io, "type", module->getOutputInfos(i)->getType().c_str());
        cJSON_AddStringToObject(io, "description", module->getOutputInfos(i)->getDescription().c_str());
      }
    }

    delete module;
  }

  web_json(req, root);
}

void web_factory_describe(struct evhttp_request *req, void *arg) {
  std::map<std::string, Property *>::iterator it;
  cJSON *root = nullptr, *mod = nullptr, *properties = nullptr, *io = nullptr, *array = nullptr;
  DataStream *ds = nullptr;
  Module *module = nullptr;
  struct evkeyvalq headers;
  const char *uri = nullptr;
  int i = 0;

  uri = evhttp_request_uri(req);
  if(uri == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "unable to retreive uri");
  }

  evhttp_parse_query(uri, &headers);

  if(evhttp_find_header(&headers, "name") == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "missing name");
  }

  module = Factory::getInstance()->create(evhttp_find_header(&headers, "name"));
  if(module == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "invalid name");
  }

  root = cJSON_CreateObject();
  cJSON_AddNumberToObject(root, "success", 1);
  cJSON_AddStringToObject(root, "message", "ok");
  cJSON_AddItemToObject(root, "describe", mod = cJSON_CreateObject());

  cJSON_AddStringToObject(mod, "name", module->getName().c_str());
  cJSON_AddStringToObject(mod, "description", module->getDescription().c_str());
  cJSON_AddStringToObject(mod, "author", module->getAuthor().c_str());
  cJSON_AddNumberToObject(mod, "running", module->isStarted() ? 1 : 0);
  cJSON_AddNumberToObject(mod, "gui", (module->getCapabilities() & MANTLE_MODULE_GUI) ? 1 : 0);
  cJSON_AddItemToObject(mod, "properties", properties = cJSON_CreateObject());

  for(it = module->getProperties().begin(); it != module->getProperties().end(); it++) {
    cJSON_AddStringToObject(properties, it->first.c_str(), it->second->asString().c_str());
  }

  if(module->getInputCount()) {
    cJSON_AddItemToObject(mod, "inputs", array = cJSON_CreateArray());
    for(i = 0; i < module->getInputCount(); i++) {
      ds = module->getInput(i);
      cJSON_AddItemToArray(array, io = cJSON_CreateObject());
      cJSON_AddNumberToObject(io, "index", i);
      cJSON_AddStringToObject(io, "name", module->getInputInfos(i)->getName().c_str());
      cJSON_AddStringToObject(io, "type", module->getInputInfos(i)->getType().c_str());
      cJSON_AddStringToObject(io, "description", module->getInputInfos(i)->getDescription().c_str());
    }
  }

  if(module->getOutputCount()) {
    cJSON_AddItemToObject(mod, "outputs", array = cJSON_CreateArray());
    for(i = 0; i < module->getOutputCount(); i++) {
      ds = module->getOutput(i);
      cJSON_AddItemToArray(array, io = cJSON_CreateObject());
      cJSON_AddNumberToObject(io, "index", i);
      cJSON_AddStringToObject(io, "name", module->getOutputInfos(i)->getName().c_str());
      cJSON_AddStringToObject(io, "type", module->getOutputInfos(i)->getType().c_str());
      cJSON_AddStringToObject(io, "description", module->getOutputInfos(i)->getDescription().c_str());
    }
  }

  delete module;

  evhttp_clear_headers(&headers);
  web_json(req, root);
}

void web_pipeline_connect(struct evhttp_request *req, void *arg) {
  Module *in = nullptr, *out = nullptr;
  int inidx = 0, outidx = 0;
  struct evkeyvalq headers;
  const char *uri = nullptr;

  uri = evhttp_request_uri(req);
  if(uri == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "unable to retreive uri");
  }

  evhttp_parse_query(uri, &headers);

  if(evhttp_find_header(&headers, "out") == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "missing out");
  }

  if(evhttp_find_header(&headers, "in") == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "missing in");
  }

  if(evhttp_find_header(&headers, "outidx") != nullptr) outidx = atoi(evhttp_find_header(&headers, "outidx"));
  if(evhttp_find_header(&headers, "inidx") != nullptr) inidx = atoi(evhttp_find_header(&headers, "inidx"));

  in = pipeline->getModuleById(evhttp_find_header(&headers, "in"));
  out = pipeline->getModuleById(evhttp_find_header(&headers, "out"));

  if(in == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "in object not found");
  }

  if(out == nullptr && strcmp(evhttp_find_header(&headers, "out"), "NULL") != 0) {
    evhttp_clear_headers(&headers);
    return web_error(req, "out object not found");
  }

  if(strcmp(evhttp_find_header(&headers, "out"), "NULL") == 0)
    in->setInput(nullptr, inidx);
  else
    in->setInput(out->getOutput(outidx), inidx);

  evhttp_clear_headers(&headers);
  Module::requestRefresh();
  web_message(req, "ok");
}

void web_pipeline_get(struct evhttp_request *req, void *arg) {
  Module *module = nullptr;
  struct evkeyvalq headers;
  const char *uri = nullptr;

  uri = evhttp_request_uri(req);
  if(uri == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "unable to retreive uri");
  }

  evhttp_parse_query(uri, &headers);

  if(evhttp_find_header(&headers, "objectname") == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "missing objectname");
  }

  if(evhttp_find_header(&headers, "name") == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "missing name");
  }

  module = pipeline->getModuleById(evhttp_find_header(&headers, "objectname"));
  if(module == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "object not found");
  }

  web_message(req, module->property(evhttp_find_header(&headers, "name")).asString().c_str());
  evhttp_clear_headers(&headers);
}

void web_pipeline_set(struct evhttp_request *req, void *arg) {
  Module *module = nullptr;
  struct evkeyvalq headers;
  const char *uri = nullptr;

  uri = evhttp_request_uri(req);
  if(uri == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "unable to retreive uri");
  }

  evhttp_parse_query(uri, &headers);

  if(evhttp_find_header(&headers, "objectname") == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "missing objectname");
  }

  module = pipeline->getModuleById(evhttp_find_header(&headers, "objectname"));
  if(module == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "object not found");
  }

  while(true) {
    if(evhttp_find_header(&headers, "name") == nullptr) break;

    if(evhttp_find_header(&headers, "value") == nullptr) break;

    module->property(evhttp_find_header(&headers, "name")).set((const std::string &)evhttp_find_header(&headers, "value"));
    Module::requestRefresh();  // paused: re-run the held frame with the new value
    module->clearErrorText();  // the change may fix it; the module reports again if not

    evhttp_remove_header(&headers, "name");
    evhttp_remove_header(&headers, "value");
  }

  evhttp_clear_headers(&headers);
  web_message(req, "ok");
}

// /pipeline/reset?objectname=X[&name=P]: P (or every property of X) back to its default
void web_pipeline_reset(struct evhttp_request *req, void *arg) {
  struct evkeyvalq headers;
  const char *uri = evhttp_request_uri(req);
  if(uri == nullptr) return web_error(req, "unable to retreive uri");
  evhttp_parse_query(uri, &headers);
  const char *obj = evhttp_find_header(&headers, "objectname");
  Module *module = obj ? pipeline->getModuleById(obj) : nullptr;
  if(module == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, obj ? "object not found" : "missing objectname");
  }
  const char *name = evhttp_find_header(&headers, "name");
  bool ok = true;
  if(name != nullptr)
    ok = module->resetProperty(name);
  else
    module->resetAll();
  evhttp_clear_headers(&headers);
  if(!ok) return web_error(req, "property has no default");
  Module::requestRefresh();
  module->clearErrorText();
  web_message(req, "ok");
}

void web_pipeline_remove(struct evhttp_request *req, void *arg) {
  Module *module = nullptr;
  DataStream *ds = nullptr;
  struct evkeyvalq headers;
  const char *uri = nullptr;

  uri = evhttp_request_uri(req);
  if(uri == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "unable to retreive uri");
  }

  evhttp_parse_query(uri, &headers);

  if(evhttp_find_header(&headers, "objectname") == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "missing objectname");
  }

  module = pipeline->getModuleById(evhttp_find_header(&headers, "objectname"));
  if(module == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "object not found");
  }

  pipeline->stop();
  module->stop();

  // disconnect inputs
  if(module->getInputCount()) {
    for(int i = 0; i < module->getInputCount(); i++) {
      ds = module->getInput(i);
      if(ds == nullptr) continue;
      ds->removeObserver(module);
    }
  }

  // disconnect output
  if(module->getOutputCount()) {
    for(int i = 0; i < module->getOutputCount(); i++) {
      ds = module->getOutput(i);
      if(ds == nullptr) continue;
      ds->removeObservers();
    }
  }

  // remove element from pipeline
  pipeline->removeElement(module);

  delete module;

  Module::requestRefresh();
  web_message(req, "ok");
  evhttp_clear_headers(&headers);
}

void web_pipeline_gui(struct evhttp_request *req, void *arg) {
  Module *module = nullptr;
  struct evkeyvalq headers;
  const char *uri = nullptr;

  uri = evhttp_request_uri(req);
  evhttp_parse_query(uri, &headers);

  if(evhttp_find_header(&headers, "objectname") == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "missing objectname");
  }

  module = pipeline->getModuleById(evhttp_find_header(&headers, "objectname"));
  if(module == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "object not found");
  }

  evhttp_clear_headers(&headers);

  struct evbuffer *evb = evbuffer_new();
  std::vector<std::string> gui = module->getGui();
  std::vector<std::string>::iterator it;
  for(it = gui.begin(); it != gui.end(); it++) evbuffer_add_printf(evb, "%s\n", (*it).c_str());
  evhttp_add_header(req->output_headers, "Content-Type", "text/plain");
  evhttp_send_reply(req, HTTP_OK, "Everything is fine", evb);
  evbuffer_free(evb);
}

void web_pipeline_start(struct evhttp_request *req, void *arg) {
  LOG(MANTLE_INFO, "Pipeline start requested via API");
  Module::paused = false;
  pipeline->start();
  LOG(MANTLE_INFO, "Pipeline started successfully");
  web_message(req, "ok");
}

// /pipeline/pause?state=on|off|toggle (default toggle): sources hold their frame
void web_pipeline_pause(struct evhttp_request *req, void *arg) {
  struct evkeyvalq headers;
  const char *uri = evhttp_request_uri(req);
  if(uri == nullptr) return web_error(req, "unable to retreive uri");
  evhttp_parse_query(uri, &headers);
  const char *st = evhttp_find_header(&headers, "state");
  std::string state = st ? st : "toggle";
  evhttp_clear_headers(&headers);
  if(state == "on" || state == "1")
    Module::paused = true;
  else if(state == "off" || state == "0")
    Module::paused = false;
  else if(state == "toggle")
    Module::paused = !Module::paused;
  else
    return web_error(req, "state must be on, off or toggle");
  LOG(MANTLE_INFO, "Pipeline " << (Module::paused ? "paused" : "resumed"));
  web_message(req, Module::paused ? "paused" : "running");
}

// /pipeline/transport: state of the video file sources (not cameras), and
// commands for one of them: ?objectname=X&cmd=seek&frame=N | step&delta=D |
// in | out (mark the shown frame) | clear (no range)
void web_pipeline_transport(struct evhttp_request *req, void *arg) {
  struct evkeyvalq headers;
  const char *uri = evhttp_request_uri(req);
  if(uri == nullptr) return web_error(req, "unable to retreive uri");
  evhttp_parse_query(uri, &headers);
  const char *obj_c = evhttp_find_header(&headers, "objectname");
  std::string obj = obj_c ? obj_c : "";
  const char *cmd_c = evhttp_find_header(&headers, "cmd");
  std::string cmd = cmd_c ? cmd_c : "";
  const char *frame_c = evhttp_find_header(&headers, "frame");
  const char *delta_c = evhttp_find_header(&headers, "delta");
  long frame = frame_c ? atol(frame_c) : 0;
  int delta = delta_c ? atoi(delta_c) : 0;
  evhttp_clear_headers(&headers);

  if(!cmd.empty()) {
    VideoModule *v = obj.empty() ? nullptr : dynamic_cast<VideoModule *>(pipeline->getModuleById(obj));
    if(v == nullptr) return web_error(req, obj.empty() ? "missing objectname" : "not a video file source");
    if(!v->hasFile()) return web_error(req, "no video file open");
    if(v->isExporting()) return web_error(req, "recording: stop it first");
    if(cmd == "seek") {
      if(frame < 1) return web_error(req, "frame must be >= 1");
      v->requestSeek(frame);
    } else if(cmd == "step") {
      if(delta == 0) return web_error(req, "delta must not be 0");
      v->requestStep(delta);
    } else if(cmd == "in" || cmd == "out") {
      long pos = std::max(1L, v->framePos());
      if(frame > 0) pos = frame;
      std::string other = cmd == "in" ? "out_frame" : "in_frame";
      long o = v->property(other).asInteger();
      // keep in <= out: a mark past the other one clears it
      if(o > 0 && ((cmd == "in" && pos > o) || (cmd == "out" && pos < o))) v->property(other).set(0);
      v->property(cmd + "_frame").set((int)pos);
    } else if(cmd == "clear") {
      v->property("in_frame").set(0);
      v->property("out_frame").set(0);
    } else
      return web_error(req, "cmd must be seek, step, in, out or clear");
  }

  bool recording = false;
  cJSON *root = cJSON_CreateObject();
  cJSON *list = cJSON_CreateArray();
  for(unsigned int i = 0; i < pipeline->size(); i++) {
    Module *m = pipeline->getModule(i);
    auto *w = dynamic_cast<VideoWriterModule *>(m);
    if(w != nullptr && w->isRecording()) recording = true;
    auto *v = dynamic_cast<VideoModule *>(m);
    if(v == nullptr) continue;
    cJSON *o = cJSON_CreateObject();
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
    cJSON_AddItemToArray(list, o);
  }
  cJSON_AddNumberToObject(root, "success", 1);
  cJSON_AddNumberToObject(root, "running", pipeline->isStarted() ? 1 : 0);
  cJSON_AddNumberToObject(root, "paused", Module::paused ? 1 : 0);
  cJSON_AddNumberToObject(root, "recording", recording ? 1 : 0);
  cJSON_AddItemToObject(root, "videos", list);
  web_json(req, root);
}

void web_pipeline_stop(struct evhttp_request *req, void *arg) {
  LOG(MANTLE_INFO, "Pipeline stop requested via API");
  pipeline->stop();
  LOG(MANTLE_INFO, "Pipeline stopped successfully");
  web_message(req, "ok");
}

// Save slots live in the user dir (source tree: presets/slots/)
static std::string slot_path(int idx) {
  std::ostringstream oss;
  oss << Utils::userDir() << "/presets/slots/slot-" << idx << MANTLE_SLOTEXT;
  return oss.str();
}

static void mkdir_p(const std::string &dir) {
  std::string cur;
  for(size_t i = 0; i <= dir.size(); i++) {
    if(i == dir.size() || dir[i] == '/') {
      if(!cur.empty()) mkdir(cur.c_str(), 0755);
    }
    if(i < dir.size()) cur += dir[i];
  }
}

void web_pipeline_slot_refresh(struct evhttp_request *req, void *arg) {
  std::ostringstream oss;
  cJSON *root = nullptr, *slots = nullptr, *slot = nullptr;
  struct stat st{};

  root = cJSON_CreateObject();
  cJSON_AddNumberToObject(root, "success", 1);
  cJSON_AddStringToObject(root, "message", "ok");
  cJSON_AddItemToObject(root, "slots", slots = cJSON_CreateArray());

  for(int i = 1; i <= MANTLE_SLOTMAX; i++) {
    oss.str("");
    oss << slot_path(i);
    cJSON_AddItemToArray(slots, slot = cJSON_CreateObject());
    if(stat(oss.str().c_str(), &st) == 0) {
      cJSON_AddNumberToObject(slot, "lastmod", st.st_mtime);
    } else {
      cJSON_AddNumberToObject(slot, "lastmod", 0);
    }
  }

  web_json(req, root);
}

void web_pipeline_slot_load(struct evhttp_request *req, void *arg) {
  std::ostringstream oss;
  struct evkeyvalq headers;
  const char *uri = nullptr, *s_idx = nullptr;
  int slotidx = 0;

  uri = evhttp_request_uri(req);
  if(uri == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "unable to retreive uri");
  }

  evhttp_parse_query(uri, &headers);

  if(evhttp_find_header(&headers, "idx") == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "missing idx");
  }

  s_idx = evhttp_find_header(&headers, "idx");
  slotidx = atoi(s_idx);
  evhttp_clear_headers(&headers);

  if(slotidx < 1 || slotidx > MANTLE_SLOTMAX) return web_error(req, "invalid idx");

  oss << slot_path(slotidx);

  pipeline->clear();
  if(pipeline->parse(oss.str()) == false) return web_error(req, "unable to parse slot");

  evhttp_clear_headers(&headers);
  web_message(req, "ok");
}

void web_pipeline_slot_save(struct evhttp_request *req, void *arg) {
  std::string sout = pipeline->serializeCreation();
  std::ostringstream oss;
  struct evkeyvalq headers;
  const char *uri = nullptr, *s_idx = nullptr;
  int slotidx = 0;
  struct stat st{};
  FILE *fd = nullptr;

  uri = evhttp_request_uri(req);
  if(uri == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "unable to retreive uri");
  }

  evhttp_parse_query(uri, &headers);

  if(evhttp_find_header(&headers, "idx") == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "missing idx");
  }

  s_idx = evhttp_find_header(&headers, "idx");
  slotidx = atoi(s_idx);
  evhttp_clear_headers(&headers);

  if(slotidx < 1 || slotidx > MANTLE_SLOTMAX) return web_error(req, "invalid idx");

  oss << slot_path(slotidx);

  mkdir_p(Utils::userDir() + "/presets/slots");
  fd = fopen(oss.str().c_str(), "w");
  if(fd == nullptr) return web_error(req, "unable to open slot for writing");

  fwrite(sout.c_str(), sout.length(), 1, fd);
  fclose(fd);

  web_message(req, "ok");
}

//
// Named presets: <resource root>/presets/*.txt plus <user dir>/presets/*.txt
// (a user preset with the same name wins). First lines may contain
// "# title: ...", "# category: ..." and "# description: ..." used by the GUI.
//
static std::vector<std::string> preset_dirs() {
  std::vector<std::string> dirs;
  dirs.push_back(Utils::userDir() + "/presets/");
  std::string builtin = Utils::resourceRoot() + "/presets/";
  if(builtin != dirs[0]) dirs.push_back(builtin);
  return dirs;
}

// first directory holding <name>.txt, or "" if none
static std::string preset_path(const std::string &name) {
  struct stat st{};
  for(const std::string &d : preset_dirs()) {
    std::string p = d + name + ".txt";
    if(stat(p.c_str(), &st) == 0) return p;
  }
  return "";
}

static bool preset_name_valid(const std::string &name) {
  if(name.empty() || name.size() > 64) return false;
  for(size_t i = 0; i < name.size(); i++) {
    char c = name[i];
    if(!(isalnum((unsigned char)c) || c == '-' || c == '_')) return false;
  }
  return true;
}

void web_pipeline_preset_list(struct evhttp_request *req, void *arg) {
  cJSON *root = nullptr, *presets = nullptr, *preset = nullptr;
  std::vector<std::string> names;

  for(const std::string &d : preset_dirs()) {
    DIR *dir = opendir(d.c_str());
    if(dir == nullptr) continue;
    struct dirent *ent = nullptr;
    while((ent = readdir(dir)) != nullptr) {
      std::string fn = ent->d_name;
      if(fn.size() > 4 && fn.compare(fn.size() - 4, 4, ".txt") == 0) {
        std::string name = fn.substr(0, fn.size() - 4);
        if(preset_name_valid(name)) names.push_back(name);
      }
    }
    closedir(dir);
  }
  std::sort(names.begin(), names.end());
  names.erase(std::unique(names.begin(), names.end()), names.end());

  root = cJSON_CreateObject();
  cJSON_AddNumberToObject(root, "success", 1);
  cJSON_AddStringToObject(root, "message", "ok");
  cJSON_AddItemToObject(root, "presets", presets = cJSON_CreateArray());

  for(size_t i = 0; i < names.size(); i++) {
    std::string title = names[i], description, category = "Other";
    std::ifstream f(preset_path(names[i]).c_str());
    std::string line;
    while(std::getline(f, line) && !line.empty() && line[0] == '#') {
      if(line.compare(0, 9, "# title: ") == 0)
        title = line.substr(9);
      else if(line.compare(0, 12, "# category: ") == 0)
        category = line.substr(12);
      else if(line.compare(0, 15, "# description: ") == 0)
        description = line.substr(15);
    }
    cJSON_AddItemToArray(presets, preset = cJSON_CreateObject());
    cJSON_AddStringToObject(preset, "name", names[i].c_str());
    cJSON_AddStringToObject(preset, "title", title.c_str());
    cJSON_AddStringToObject(preset, "description", description.c_str());
    cJSON_AddStringToObject(preset, "category", category.c_str());
  }

  web_json(req, root);
}

void web_pipeline_preset_load(struct evhttp_request *req, void *arg) {
  struct evkeyvalq headers;
  const char *uri = nullptr, *s_name = nullptr;
  std::string name;

  uri = evhttp_request_uri(req);
  if(uri == nullptr) return web_error(req, "unable to retreive uri");

  evhttp_parse_query(uri, &headers);
  s_name = evhttp_find_header(&headers, "name");
  if(s_name != nullptr) name = s_name;
  evhttp_clear_headers(&headers);

  if(!preset_name_valid(name)) return web_error(req, "invalid preset name");

  std::string path = preset_path(name);
  if(path.empty()) return web_error(req, "preset not found");

  pipeline->clear();
  if(pipeline->parse(path) == false) return web_error(req, "unable to parse preset");

  web_message(req, "ok");
}

void web_pipeline_dump(struct evhttp_request *req, void *arg) {
  struct evbuffer *evb = evbuffer_new();
  std::string sout = pipeline->serializeCreation();
  const char *out = sout.c_str();
  struct evkeyvalq headers;
  const char *uri = nullptr;

  uri = evhttp_request_uri(req);
  if(uri == nullptr) {
    evhttp_clear_headers(&headers);
    return web_error(req, "unable to retreive uri");
  }

  evhttp_parse_query(uri, &headers);

  if(evhttp_find_header(&headers, "download") != nullptr) {
    evhttp_add_header(req->output_headers, "Content-Type", "application/force-download; name=\"mantle-pipeline.txt\"");
    evhttp_add_header(req->output_headers, "Content-Disposition", "attachment; filename=\"mantle-pipeline.txt\"");
  } else
    evhttp_add_header(req->output_headers, "Content-Type", "text/plain");

  evbuffer_add(evb, out, strlen(out));
  evhttp_send_reply(req, HTTP_OK, "OK", evb);
  evbuffer_free(evb);

  evhttp_clear_headers(&headers);
}

//
// File picking for the GUI. A browser never sees real paths of dropped or
// picked files, so the GUI either browses the server's filesystem (/fs/list,
// returns real paths, nothing copied). A dropped file is located on disk by
// name + size (/fs/locate) and used in place; only if it cannot be found is it
// uploaded (/fs/upload) to a cache outside the project.
//

static void makedirs_p(const std::string &path) {
  for(size_t i = 1; i <= path.size(); i++)
    if(i == path.size() || path[i] == '/') mkdir(path.substr(0, i).c_str(), 0755);
}

static std::string lower_ext(const std::string &name) {
  size_t dot = name.find_last_of('.');
  if(dot == std::string::npos || name.find('/', dot) != std::string::npos) return "";
  std::string e = name.substr(dot + 1);
  for(size_t i = 0; i < e.size(); i++) e[i] = (char)tolower((unsigned char)e[i]);
  return e;
}

static const char *fs_kind_of(const std::string &ext) {
  static const char *video[] = {"mp4", "mov", "m4v", "avi", "mkv", "webm", "mpg", "mpeg", nullptr};
  static const char *image[] = {"jpg", "jpeg", "png", "bmp", "webp", "tif", "tiff", nullptr};
  static const char *model[] = {"onnx", "xml", "caffemodel", "prototxt", "pb", "tflite", "dat", "yml", "yaml", nullptr};
  for(int i = 0; video[i]; i++)
    if(ext == video[i]) return "video";
  for(int i = 0; image[i]; i++)
    if(ext == image[i]) return "image";
  for(int i = 0; model[i]; i++)
    if(ext == model[i]) return "model";
  return "";
}

static std::string fs_cwd() {
  char buf[PATH_MAX];
  return getcwd(buf, sizeof(buf)) ? std::string(buf) : std::string(".");
}

// path relative to the working directory when inside it (presets use those)
static std::string fs_display_path(const std::string &abs) {
  std::string cwd = fs_cwd() + "/";
  if(abs.compare(0, cwd.size(), cwd) == 0) return abs.substr(cwd.size());
  return abs;
}

static std::string fs_query(struct evhttp_request *req, const char *key) {
  struct evkeyvalq headers;
  std::string v;
  evhttp_parse_query(evhttp_request_uri(req), &headers);
  const char *s = evhttp_find_header(&headers, key);
  if(s != nullptr) v = s;
  evhttp_clear_headers(&headers);
  return v;
}

void web_fs_list(struct evhttp_request *req, void *arg) {
  std::string path = fs_query(req, "path");
  std::string kind = fs_query(req, "kind");  // video / image / model / media / "" = all
  if(path.empty()) path = ".";
  if(path[0] == '~' && getenv("HOME") != nullptr) path = std::string(getenv("HOME")) + path.substr(1);

  char resolved[PATH_MAX];
  struct stat st{};
  if(realpath(path.c_str(), resolved) == nullptr) return web_error(req, "path not found");
  std::string dirpath = resolved;
  if(stat(resolved, &st) == 0 && !S_ISDIR(st.st_mode)) {
    size_t slash = dirpath.find_last_of('/');
    dirpath = slash == 0 ? "/" : dirpath.substr(0, slash);
  }

  DIR *dir = opendir(dirpath.c_str());
  if(dir == nullptr) return web_error(req, "unable to open directory");

  struct entry {
    std::string name;
    bool isdir;
    long long size;
  };
  std::vector<entry> entries;
  struct dirent *ent = nullptr;
  while((ent = readdir(dir)) != nullptr) {
    std::string name = ent->d_name;
    if(name.empty() || name[0] == '.') continue;
    std::string full = dirpath + (dirpath == "/" ? "" : "/") + name;
    if(stat(full.c_str(), &st) != 0) continue;
    bool isdir = S_ISDIR(st.st_mode);
    if(!isdir) {
      std::string k = fs_kind_of(lower_ext(name));
      if(k.empty()) continue;
      if(!kind.empty() && kind != k && !(kind == "media" && (k == "video" || k == "image"))) continue;
    }
    entries.push_back(entry{name, isdir, (long long)st.st_size});
  }
  closedir(dir);
  std::sort(entries.begin(), entries.end(), [](const entry &a, const entry &b) {
    if(a.isdir != b.isdir) return a.isdir;
    return strcasecmp(a.name.c_str(), b.name.c_str()) < 0;
  });

  cJSON *root = cJSON_CreateObject(), *arr = nullptr, *item = nullptr;
  cJSON_AddNumberToObject(root, "success", 1);
  cJSON_AddStringToObject(root, "message", "ok");
  cJSON_AddStringToObject(root, "path", dirpath.c_str());
  cJSON_AddStringToObject(root, "display", fs_display_path(dirpath).c_str());
  cJSON_AddStringToObject(root, "cwd", fs_cwd().c_str());
  if(dirpath != "/") {
    size_t slash = dirpath.find_last_of('/');
    cJSON_AddStringToObject(root, "parent", slash == 0 ? "/" : dirpath.substr(0, slash).c_str());
  }
  cJSON_AddItemToObject(root, "entries", arr = cJSON_CreateArray());
  for(size_t i = 0; i < entries.size(); i++) {
    std::string full = dirpath + (dirpath == "/" ? "" : "/") + entries[i].name;
    cJSON_AddItemToArray(arr, item = cJSON_CreateObject());
    cJSON_AddStringToObject(item, "name", entries[i].name.c_str());
    cJSON_AddStringToObject(item, "path", fs_display_path(full).c_str());
    cJSON_AddNumberToObject(item, "dir", entries[i].isdir ? 1 : 0);
    cJSON_AddNumberToObject(item, "size", (double)entries[i].size);
  }
  web_json(req, root);
}

static std::string fs_shell_quote(const std::string &s) {
  std::string out = "'";
  for(size_t i = 0; i < s.size(); i++) {
    if(s[i] == '\'')
      out += "'\\''";
    else
      out += s[i];
  }
  return out + "'";
}

// Find a dropped file on disk by name + size, so it can be used in place.
// Looks in the usual folders first, then asks Spotlight (macOS).
void web_fs_locate(struct evhttp_request *req, void *arg) {
  std::string name = fs_query(req, "name");
  long long size = atoll(fs_query(req, "size").c_str());
  if(name.empty() || name.find('/') != std::string::npos || size <= 0) return web_error(req, "invalid name or size");

  std::vector<std::string> hits;
  const char *home = getenv("HOME");
  std::vector<std::string> dirs = {"media", "data/models", "data/haarcascades"};
  if(home != nullptr)
    for(const char *d : {"Downloads", "Desktop", "Movies", "Pictures", "Documents"}) dirs.push_back(std::string(home) + "/" + d);
  struct stat st{};
  for(size_t i = 0; i < dirs.size(); i++) {
    std::string p = dirs[i] + "/" + name;
    if(stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode) && st.st_size == size) hits.push_back(p);
  }
#ifdef __APPLE__
  if(hits.empty()) {
    std::string cmd = "/usr/bin/mdfind -name " + fs_shell_quote(name) + " 2>/dev/null";
    FILE *fp = popen(cmd.c_str(), "r");
    if(fp != nullptr) {
      char line[PATH_MAX + 2];
      while(fgets(line, sizeof(line), fp) != nullptr) {
        std::string p = line;
        while(!p.empty() && (p.back() == '\n' || p.back() == '\r')) p.pop_back();
        size_t slash = p.find_last_of('/');
        if(slash == std::string::npos || p.substr(slash + 1) != name) continue;
        if(stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode) && st.st_size == size) hits.push_back(p);
      }
      pclose(fp);
    }
  }
#endif

  cJSON *root = cJSON_CreateObject(), *arr = nullptr;
  cJSON_AddNumberToObject(root, "success", 1);
  cJSON_AddStringToObject(root, "message", hits.empty() ? "not found" : "ok");
  if(hits.size() == 1) cJSON_AddStringToObject(root, "path", fs_display_path(hits[0]).c_str());
  cJSON_AddItemToObject(root, "matches", arr = cJSON_CreateArray());
  for(size_t i = 0; i < hits.size() && i < 20; i++) cJSON_AddItemToArray(arr, cJSON_CreateString(fs_display_path(hits[i]).c_str()));
  web_json(req, root);
}

void web_fs_upload(struct evhttp_request *req, void *arg) {
  if(evhttp_request_get_command(req) != EVHTTP_REQ_POST) return web_error(req, "POST required");
  // custom header: a cross-site page cannot send it without a CORS preflight,
  // which this server never grants
  const char *h = evhttp_find_header(evhttp_request_get_input_headers(req), "X-MANTLE-Upload");
  if(h == nullptr) return web_error(req, "missing upload header");

  // keep only a safe base name
  std::string name = fs_query(req, "name");
  size_t slash = name.find_last_of("/\\");
  if(slash != std::string::npos) name = name.substr(slash + 1);
  for(size_t i = 0; i < name.size(); i++) {
    char c = name[i];
    if(!(isalnum((unsigned char)c) || c == '.' || c == '-' || c == '_')) name[i] = '_';
  }
  while(!name.empty() && name[0] == '.') name.erase(0, 1);
  std::string ext = lower_ext(name);
  std::string kind = fs_kind_of(ext);
  if(name.empty() || kind.empty()) return web_error(req, "unsupported file type");

  // last resort for drops that could not be located: a cache outside the
  // project, so media/ and data/ only hold files the user put there
  std::string dir = getenv("HOME") ? std::string(getenv("HOME")) + "/Library/Caches/mantle/uploads" : "/tmp/mantle-uploads";
  makedirs_p(dir);

  struct evbuffer *body = evhttp_request_get_input_buffer(req);
  size_t len = evbuffer_get_length(body);
  if(len == 0) return web_error(req, "empty upload");

  // never overwrite: same name and size = same file, reuse it; else add a suffix
  std::string stem = name.substr(0, name.size() - ext.size() - 1);
  std::string path = dir + "/" + name;
  struct stat st{};
  for(int n = 1; stat(path.c_str(), &st) == 0; n++) {
    if((size_t)st.st_size == len) {
      cJSON *root = cJSON_CreateObject();
      cJSON_AddNumberToObject(root, "success", 1);
      cJSON_AddStringToObject(root, "message", "already present");
      cJSON_AddStringToObject(root, "path", path.c_str());
      return web_json(req, root);
    }
    std::ostringstream oss;
    oss << dir << "/" << stem << "-" << n << "." << ext;
    path = oss.str();
  }

  FILE *fd = fopen(path.c_str(), "wb");
  if(fd == nullptr) return web_error(req, "unable to write file");
  bool ok = true;
  while(evbuffer_get_length(body) > 0) {
    struct evbuffer_iovec v{};
    if(evbuffer_peek(body, -1, nullptr, &v, 1) < 1) break;
    if(fwrite(v.iov_base, 1, v.iov_len, fd) != v.iov_len) {
      ok = false;
      break;
    }
    evbuffer_drain(body, v.iov_len);
  }
  if(fclose(fd) != 0 || !ok) {
    unlink(path.c_str());
    return web_error(req, "write failed");
  }
  LOG(MANTLE_INFO, "web: uploaded " << path << " (" << len << " bytes)");

  cJSON *root = cJSON_CreateObject();
  cJSON_AddNumberToObject(root, "success", 1);
  cJSON_AddStringToObject(root, "message", "ok");
  cJSON_AddStringToObject(root, "path", path.c_str());
  web_json(req, root);
}

void web_pipeline_quit(struct evhttp_request *req, void *arg) {
  web_message(req, "bye");
  want_quit = true;
}

void web_index(struct evhttp_request *req, void *arg) {
  evhttp_add_header(req->output_headers, "Location", "/gui/index.html");
  evhttp_send_reply(req, HTTP_MOVETEMP, "Everything is fine", nullptr);
}

void web_file(struct evhttp_request *req, void *arg) {
  FILE *fd = nullptr;
  int readidx = 0, ret = 0;
  long filesize = 0;
  struct evbuffer *evb = nullptr;
  char filename[256], *buf = nullptr, *uri = nullptr, *baseuri = nullptr;

  /* web_file accept only file from gui
	 */
  if(strstr(req->uri, "/gui/") != req->uri) {
    evhttp_send_error(req, 404, "Not found");
    return;
  }

  if(strstr(req->uri, "..") != nullptr) {
    evhttp_send_error(req, 403, "Security error");
    return;
  }

  uri = strdup(req->uri);
  if(uri == nullptr) {
    LOG(MANTLE_ERROR, "unable to duplicate uri, memory missing ?");
    evhttp_send_error(req, 500, "Memory error");
    return;
  }

  baseuri = strsep(&uri, "?");

  snprintf(filename, sizeof(filename), "%s/%s", config_guidir.c_str(), baseuri + sizeof("/gui/") - 1);

  free(baseuri);

  LOG(MANTLE_INFO, "web: GET " << filename);
  fd = fopen(filename, "rb");
  if(fd == nullptr) {
    evhttp_send_error(req, 404, "Not found");
    return;
  }

  fseek(fd, 0, SEEK_END);
  filesize = ftell(fd);
  fseek(fd, 0, SEEK_SET);

  buf = (char *)malloc(filesize);
  if(buf == nullptr) {
    fclose(fd);
    web_error(req, "memory error");
    return;
  }

  while(readidx < filesize) {
    ret = fread(&buf[readidx], 1, filesize - readidx, fd);
    if(ret <= 0) {
      perror("guifile");
      return;
    }
    readidx += ret;
  }
  fclose(fd);

  if(strncmp(filename + strlen(filename) - 2, "js", 2) == 0)
    evhttp_add_header(req->output_headers, "Content-Type", "application/javascript");
  else if(strncmp(filename + strlen(filename) - 3, "css", 3) == 0)
    evhttp_add_header(req->output_headers, "Content-Type", "text/css");
  else if(strncmp(filename + strlen(filename) - 3, "png", 3) == 0)
    evhttp_add_header(req->output_headers, "Content-Type", "image/png");
  else
    evhttp_add_header(req->output_headers, "Content-Type", "text/html");

  evb = evbuffer_new();
  evbuffer_add(evb, buf, filesize);

  evhttp_send_reply(req, HTTP_OK, "Everything is fine", evb);
  evbuffer_free(evb);
  free(buf);
}

void usage() {
  printf(
      "Usage: %s [options...]                                              \n"
      "                                                                \n"
      "  -t  --test                  Test mode, stop on the first error\n"
      "  -i  --info <modulename>     Show infos on a module            \n"
      "  -s  --syslog                Send loggings to syslog           \n"
      "  -d  --detach                Detach from console               \n"
      "  -p  --pidfile <filename>    Write PID into this file          \n"
      "  -n  --no_http               No webserver                      \n"
      "  -g  --guidir <filename>     Directory for GUI                 \n"
      "  -l  --pipeline <filename>   Read a pipeline from filename     \n"
      "  -P  --port <port>           HTTP port (default 7500)          \n",
      MANTLE_DAEMON);
}

void describe(const char *name) {
  Module *module = nullptr;
  module = Factory::getInstance()->create(name);
  if(module == nullptr) {
    LOG(MANTLE_ERROR, "error: unable to found object named <" << name << ">");
    return;
  }
  module->describe();
  delete module;
}

int parse_options(int *argc, char ***argv) {
  int ch = 0;
#ifndef WIN32
  static struct option options[] = {{"info", 1, nullptr, 'i'},    {"pipeline", 1, nullptr, 'l'}, {"syslog", 0, nullptr, 's'},
                                    {"detach", 0, nullptr, 'd'},  {"pidfile", 1, nullptr, 'p'},  {"guidir", 1, nullptr, 'g'},
                                    {"no_http", 0, nullptr, 'n'}, {"test", 0, nullptr, 't'},     {"port", 1, nullptr, 'P'},
                                    {"help", 0, nullptr, 'h'},    {nullptr, 0, nullptr, 0}};
#endif
  while(1) {
    int option_index = 0;
#ifndef WIN32
    ch = getopt_long(*argc, *argv, "hp:g:l:sdni:tP:", options, &option_index);
#else
    ch = getopt(*argc, *argv, "hp:g:l:sdni:tP:");
#endif
    if(ch == -1) break;
    switch(ch) {
      case 's':
        config_syslog = true;
        Log::init(config_syslog);
        break;
      case 'd':
        config_detach = true;
        break;
      case 'p':
        config_pidfile = std::string(optarg);
        break;
      case 'g':
        config_guidir = std::string(optarg);
        break;
      case 'n':
        config_httpserver = false;
        break;
      case 'l':
        config_pipelinefn = std::string(optarg);
        break;
      case 'i':
        Daemon::init();
        describe(optarg);
        return 0; /* leave properly */
      case 't':
        test_mode = true;
        break;
      case 'P':
        config_port = atoi(optarg);
        if(config_port <= 0 || config_port > 65535) {
          printf("invalid port: %s\n", optarg);
          return 1;
        }
        break;
      case 'h':
      case '?':
      default:
        usage();
        return 0;
    }
  }

  (*argc) -= optind;
  (*argv) -= optind;

  return -1; /* no error */
}

int main(int argc, char **argv) {
  int ret = 0, exit_ret = 0;

#ifdef __APPLE__
  // no Dock icon until an ImageDisplay window is open
  setDockIcon(false);
#endif

  // initialize all signals
#ifndef _WIN32
  signal(SIGPIPE, SIG_IGN);
#endif
  signal(SIGTERM, signal_term);
  signal(SIGINT, signal_term);

  // initialize log
  Log::init(config_syslog);

  // parse options
  ret = parse_options(&argc, &argv);
  if(ret >= 0) {
    Daemon::cleanup();
    return ret;
  }

  if(config_guidir.empty()) config_guidir = Utils::resolvePath(MANTLE_GUIDIR);
  LOG(MANTLE_INFO, "resources: " << Utils::resourceRoot() << ", user data: " << Utils::userDir());

  // initialize daemon (factory, network...)
  Daemon::init();

  // detach from console
  if(config_detach)
    if(!Daemon::detach(config_pidfile)) return exit_ret;

  // parse pipeline passed in parameters
  if(!config_pipelinefn.empty()) {
    pipeline = new Pipeline();
    if(pipeline == nullptr) goto exit_critical;
    if(pipeline->parse(config_pipelinefn) == false) goto exit_critical;
    pipeline->start();
  } else if(config_httpserver == false) {
    LOG(MANTLE_CRITICAL, "no pipeline or webserver to start !");
    goto exit_critical;
  }

  // no default pipeline ? create one !
  if(pipeline == nullptr) pipeline = new Pipeline();
  if(pipeline == nullptr) {
    LOG(MANTLE_CRITICAL, "unable to create default pipeline");
    goto exit_critical;
  }

  // if an http server is asked, start it !
  if(config_httpserver) {
    base = event_init();
    server = evhttp_new(nullptr);

    if(server == nullptr) {
      LOG(MANTLE_CRITICAL, "unable to create http server");
      goto exit_critical;
    }

    do {
      ret = evhttp_bind_socket(server, "127.0.0.1", config_port);
      if(ret == -1) {
        perror("HTTP server");
        LOG(MANTLE_ERROR, "unable to open socket for 127.0.0.1:" << config_port << "... retry in 3s");

#ifdef WIN32
        Sleep(3);
#endif
#ifndef WIN32
        sleep(3);
#endif

        // Ctrl+C / SIGTERM while waiting for the port: give up
        if(want_quit) goto exit_standard;
      }
    } while(ret == -1);

    LOG(MANTLE_INFO, "Http server running at http://127.0.0.1:" << config_port << "/");

    evhttp_set_cb(server, "/", web_index, nullptr);
    evhttp_set_cb(server, "/factory/list", web_factory_list, nullptr);
    evhttp_set_cb(server, "/factory/describe", web_factory_describe, nullptr);
    evhttp_set_cb(server, "/pipeline/create", web_pipeline_create, nullptr);
    evhttp_set_cb(server, "/pipeline/remove", web_pipeline_remove, nullptr);
    evhttp_set_cb(server, "/pipeline/status", web_pipeline_status, nullptr);
    evhttp_set_cb(server, "/pipeline/connect", web_pipeline_connect, nullptr);
    evhttp_set_cb(server, "/pipeline/set", web_pipeline_set, nullptr);
    evhttp_set_cb(server, "/pipeline/reset", web_pipeline_reset, nullptr);
    evhttp_set_cb(server, "/pipeline/get", web_pipeline_get, nullptr);
    evhttp_set_cb(server, "/pipeline/gui", web_pipeline_gui, nullptr);
    evhttp_set_cb(server, "/pipeline/stream", web_pipeline_stream, nullptr);
    evhttp_set_cb(server, "/pipeline/start", web_pipeline_start, nullptr);
    evhttp_set_cb(server, "/pipeline/stop", web_pipeline_stop, nullptr);
    evhttp_set_cb(server, "/pipeline/pause", web_pipeline_pause, nullptr);
    evhttp_set_cb(server, "/pipeline/transport", web_pipeline_transport, nullptr);
    evhttp_set_cb(server, "/pipeline/quit", web_pipeline_quit, nullptr);
    evhttp_set_cb(server, "/pipeline/dump", web_pipeline_dump, nullptr);
    evhttp_set_cb(server, "/pipeline/stats", web_pipeline_stats, nullptr);
    evhttp_set_cb(server, "/pipeline/slot/refresh", web_pipeline_slot_refresh, nullptr);
    evhttp_set_cb(server, "/pipeline/slot/load", web_pipeline_slot_load, nullptr);
    evhttp_set_cb(server, "/pipeline/slot/save", web_pipeline_slot_save, nullptr);
    evhttp_set_cb(server, "/pipeline/preset/list", web_pipeline_preset_list, nullptr);
    evhttp_set_cb(server, "/pipeline/preset/load", web_pipeline_preset_load, nullptr);
    evhttp_set_cb(server, "/fs/list", web_fs_list, nullptr);
    evhttp_set_cb(server, "/fs/upload", web_fs_upload, nullptr);
    evhttp_set_cb(server, "/fs/locate", web_fs_locate, nullptr);

    evhttp_set_gencb(server, web_file, nullptr);
  }

  // main loop
  while(want_quit == false) {
    // FIXME remove this hack !!!
    // waitKey initializes Cocoa (and a dock icon): only pump it while a window is open
    if(imageDisplayWindowCount() > 0)
      cv::waitKey(g_config_delay);
    else
      usleep(g_config_delay * 1000);
    if(pipeline->isStarted()) {
      pipeline->poll();

      // check for error in pipeline
      while(pipeline->haveError()) {
        LOG(MANTLE_ERROR, "Pipeline error: " << pipeline->getLastError());
        if(test_mode) want_quit = true;
      }
    }

    // got a server, update
    if(server != nullptr) event_base_loop(base, EVLOOP_ONCE | EVLOOP_NONBLOCK);
  }

exit_standard:
  if(server != nullptr) {
    event_base_loop(base, EVLOOP_NONBLOCK);  // send pending replies (e.g. quit's "bye")
    evhttp_free(server);
  }
  if(base != nullptr) event_base_free(base);

  if(pipeline != nullptr) delete pipeline;
  Daemon::cleanup();

  return exit_ret;

exit_critical:
  exit_ret = 1;
  goto exit_standard;
}

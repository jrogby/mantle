#include "Server.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <utility>

#include <event2/event.h>
#include <event2/http.h>

#include "../Log.h"
#include "Handlers.h"

namespace mantle {

LOG_DECLARE("Server");

Server::Server(Pipeline &pipeline, std::string gui_dir, std::function<void()> on_quit)
    : pipeline(pipeline), gui_dir(std::move(gui_dir)), base(event_base_new()), http(evhttp_new(base)) {
  this->route("/", [](Request &r) { r.redirect("/gui/index.html"); }, false);
  this->route("/factory/list", factoryList);
  this->route("/factory/describe", factoryDescribe);
  this->route("/pipeline/create", pipelineCreate);
  this->route("/pipeline/remove", pipelineRemove);
  this->route("/pipeline/status", pipelineStatus);
  this->route("/pipeline/connect", pipelineConnect);
  this->route("/pipeline/set", pipelineSet);
  this->route("/pipeline/reset", pipelineReset);
  this->route("/pipeline/get", pipelineGet);
  this->route("/pipeline/gui", pipelineGui);
  this->route("/pipeline/stream", previewStream);
  this->route("/pipeline/start", pipelineStart);
  this->route("/pipeline/stop", pipelineStop);
  this->route("/pipeline/pause", pipelinePause);
  this->route("/pipeline/transport", pipelineTransport);
  this->route("/pipeline/dump", pipelineDump);
  this->route("/pipeline/stats", pipelineStats);
  this->route("/pipeline/slot/refresh", slotRefresh);
  this->route("/pipeline/slot/load", slotLoad);
  this->route("/pipeline/slot/save", slotSave);
  this->route("/pipeline/preset/list", presetList);
  this->route("/pipeline/preset/load", presetLoad);
  this->route("/fs/list", filesList);
  this->route("/fs/upload", filesUpload);
  this->route("/fs/locate", filesLocate);
  this->route("/pipeline/quit", [on_quit = std::move(on_quit)](Request &r) {
    r.message("bye");
    on_quit();
  });
  evhttp_set_gencb(this->http, Server::sendFile, this);
}

Server::~Server() {
  {
    std::lock_guard<std::mutex> lock(this->mtx);
    this->stopping = true;  // a handler waiting for the main thread gives up
  }
  this->cv.notify_all();
  if(this->thread.joinable()) this->thread.join();  // onTick() breaks the loop
  // server thread gone: send pending answers (e.g. quit's "bye") from here
  for(int i = 0; i < 3; i++) event_base_loop(this->base, EVLOOP_NONBLOCK);
  previewShutdown(this->pipeline);
  if(this->tick) event_free(this->tick);
  evhttp_free(this->http);
  event_base_free(this->base);
}

bool Server::listen(int port) { return evhttp_bind_socket(this->http, "127.0.0.1", port) == 0; }

static double nowSec() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

void Server::start() {
  // housekeeping every 20 ms: the stop request, preview streams to check
  this->tick = event_new(this->base, -1, EV_PERSIST, Server::onTick, this);
  timeval every = {0, 20000};
  event_add(this->tick, &every);
  this->thread = std::thread([this] { event_base_loop(this->base, EVLOOP_NO_EXIT_ON_EMPTY); });
}

void Server::onTick(int, short, void *server) {
  auto *self = static_cast<Server *>(server);
  if(self->stopping) {
    event_base_loopbreak(self->base);
    return;
  }
  // closed / ended streams are freed and moved sources followed on the main
  // thread, which also does it after every API call
  double now = nowSec();
  if(previewCount() > 0 && now - self->maintained_at > 0.2) {
    self->maintained_at = now;
    self->onMain([self] { previewMaintain(self->pipeline); });
  }
}

bool Server::onMain(const std::function<void()> &fn) {
  Task task{fn};
  std::unique_lock<std::mutex> lock(this->mtx);
  if(this->stopping) return false;
  this->tasks.push_back(&task);
  this->cv.notify_all();
  this->cv.wait(lock, [&] { return task.done || this->stopping; });
  if(!task.done) {
    // stopping before the main thread got to it: take it back
    for(auto it = this->tasks.begin(); it != this->tasks.end(); ++it)
      if(*it == &task) {
        this->tasks.erase(it);
        return false;
      }
    this->cv.wait(lock, [&] { return task.done; });  // running right now
  }
  return true;
}

bool Server::runOne(std::unique_lock<std::mutex> &lock) {
  if(this->tasks.empty()) return false;
  Task *task = this->tasks.front();
  this->tasks.pop_front();
  lock.unlock();
  task->fn();
  lock.lock();
  task->done = true;
  this->cv.notify_all();
  return true;
}

void Server::runPending() {
  std::unique_lock<std::mutex> lock(this->mtx);
  while(this->runOne(lock)) {}
}

void Server::runFor(int ms) {
  auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  std::unique_lock<std::mutex> lock(this->mtx);
  while(true) {
    while(this->runOne(lock)) {}
    if(!this->cv.wait_until(lock, until, [this] { return !this->tasks.empty(); })) return;
  }
}

void Server::route(const char *path, std::function<void(Request &)> handler, bool on_main) {
  this->routes.push_back(std::make_unique<Route>(Route{this, std::move(handler), on_main}));
  evhttp_set_cb(this->http, path, Server::dispatch, this->routes.back().get());
}

// server thread
void Server::dispatch(evhttp_request *req, void *route) {
  auto *rt = static_cast<Route *>(route);
  Server *self = rt->server;
  Request r(req, self->pipeline);
  if(!rt->on_main)
    rt->handler(r);
  else if(!self->onMain([&] {
            rt->handler(r);
            previewMaintain(self->pipeline);  // the call may have removed what a stream shows
          }))
    r.error("server stopping");
  r.finish();
}

static const char *contentType(const std::string &ext) {
  if(ext == ".js") return "application/javascript";
  if(ext == ".css") return "text/css";
  if(ext == ".png") return "image/png";
  return "text/html";
}

// any other path: a file of the GUI
void Server::sendFile(evhttp_request *req, void *server) {
  auto *self = static_cast<Server *>(server);
  static const std::string prefix = "/gui/";
  std::string uri = evhttp_request_get_uri(req);
  if(uri.compare(0, prefix.size(), prefix) != 0) return evhttp_send_error(req, HTTP_NOTFOUND, "Not found");
  if(uri.find("..") != std::string::npos) return evhttp_send_error(req, 403, "Security error");

  std::filesystem::path file = self->gui_dir + "/" + uri.substr(prefix.size(), uri.find('?') - prefix.size());
  LOG(MANTLE_INFO, "web: GET " << file.string());
  std::error_code ec;
  std::ifstream in(file, std::ios::binary);
  if(!std::filesystem::is_regular_file(file, ec) || !in) return evhttp_send_error(req, HTTP_NOTFOUND, "Not found");
  std::string body((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  Request r(req, self->pipeline);
  r.data(body, contentType(file.extension().string()));
  r.finish();
}

}  // namespace mantle

#include "Server.h"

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
  this->route("/", [](Request &r) {
    r.header("Location", "/gui/index.html");
    evhttp_send_reply(r.raw, HTTP_MOVETEMP, "Found", nullptr);
  });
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
  event_base_loop(this->base, EVLOOP_NONBLOCK);  // send pending answers (e.g. quit's "bye")
  evhttp_free(this->http);
  event_base_free(this->base);
}

bool Server::listen(int port) { return evhttp_bind_socket(this->http, "127.0.0.1", port) == 0; }

void Server::poll() { event_base_loop(this->base, EVLOOP_ONCE | EVLOOP_NONBLOCK); }

void Server::route(const char *path, std::function<void(Request &)> handler) {
  this->routes.push_back(std::make_unique<Route>(Route{this, std::move(handler)}));
  evhttp_set_cb(this->http, path, Server::dispatch, this->routes.back().get());
}

void Server::dispatch(evhttp_request *req, void *route) {
  auto *rt = static_cast<Route *>(route);
  Request r(req, rt->server->pipeline);
  rt->handler(r);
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
  Request(req, self->pipeline).data(body, contentType(file.extension().string()));
}

}  // namespace mantle

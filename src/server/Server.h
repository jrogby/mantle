#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

struct event_base;
struct evhttp;
struct evhttp_request;

namespace mantle {

class Pipeline;
class Request;

// The web server (GUI files and HTTP API), on 127.0.0.1 only. Runs on the
// thread that calls poll().
class Server {
 public:
  // on_quit is called by /pipeline/quit; gui_dir holds the files served below /gui/
  Server(Pipeline &pipeline, std::string gui_dir, std::function<void()> on_quit);
  ~Server();
  Server(const Server &) = delete;
  Server &operator=(const Server &) = delete;

  bool listen(int port);
  void poll();

 private:
  struct Route {
    Server *server;
    std::function<void(Request &)> handler;
  };

  void route(const char *path, std::function<void(Request &)> handler);
  static void dispatch(evhttp_request *req, void *route);
  static void sendFile(evhttp_request *req, void *server);

  Pipeline &pipeline;
  std::string gui_dir;
  std::vector<std::unique_ptr<Route>> routes;
  event_base *base;
  evhttp *http;
};

}  // namespace mantle

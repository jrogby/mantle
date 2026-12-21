#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct event;
struct event_base;
struct evhttp;
struct evhttp_request;

namespace mantle {

class Pipeline;
class Request;

// The web server (GUI files and HTTP API), on 127.0.0.1 only.
//
// Threads: the network (libevent), GUI files and preview stream writes run on
// the server's own thread, so they never wait for the pipeline. Every handler
// that touches the pipeline runs on the main thread, in runFor() / runPending(),
// while the server thread waits for it: the pipeline stays single-threaded
// for the API (no locks), and the request stays valid until it is answered.
class Server {
 public:
  // on_quit is called by /pipeline/quit; gui_dir holds the files served below /gui/
  Server(Pipeline &pipeline, std::string gui_dir, std::function<void()> on_quit);
  ~Server();  // main thread: stops the server thread, sends what is left
  Server(const Server &) = delete;
  Server &operator=(const Server &) = delete;

  bool listen(int port);  // then start()
  void start();           // starts the server thread

  // main thread: run the handlers that are waiting; runFor() also waits up to
  // ms for more (instead of sleeping)
  void runPending();
  void runFor(int ms);

 private:
  struct Route {
    Server *server;
    std::function<void(Request &)> handler;
    bool on_main;  // touches the pipeline: run on the main thread
  };
  struct Task {
    std::function<void()> fn;
    bool done = false;
  };

  void route(const char *path, std::function<void(Request &)> handler, bool on_main = true);
  static void dispatch(evhttp_request *req, void *route);
  static void sendFile(evhttp_request *req, void *server);
  static void onTick(int fd, short events, void *server);
  // server thread: run fn on the main thread and wait for it; false when stopping
  bool onMain(const std::function<void()> &fn);
  bool runOne(std::unique_lock<std::mutex> &lock);  // main thread, lock held

  Pipeline &pipeline;
  std::string gui_dir;
  std::vector<std::unique_ptr<Route>> routes;
  event_base *base;
  evhttp *http;
  event *tick = nullptr;
  double maintained_at = 0;  // s, last preview stream check (server thread)

  std::thread thread;
  std::mutex mtx;
  std::condition_variable cv;
  std::deque<Task *> tasks;
  std::atomic<bool> stopping{false};
};

}  // namespace mantle

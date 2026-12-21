#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include <cjson/cJSON.h>

struct evhttp_request;

namespace mantle {

class Module;
class Pipeline;

// One HTTP request: its query parameters and the ways to answer it.
// Every handler gives exactly one answer. The answer is kept and sent by
// finish() on the server thread (handlers run on the main thread, see Server.h).
class Request {
 public:
  Request(evhttp_request *req, Pipeline &pipeline);

  bool has(const char *key) const;
  std::string get(const char *key, const std::string &def = "") const;
  long getInt(const char *key, long def = 0) const;
  // every value of a repeated parameter, in order
  std::vector<std::string> all(const char *key) const;

  // module named by ?objectname=; answers with an error and returns nullptr if there is none
  Module *module();

  // {"success": 1, "message": ...}: start of a JSON answer
  static cJSON *ok(const char *message = "ok");

  void json(cJSON *root);  // takes ownership of root
  void message(const std::string &text);
  void error(const std::string &text);
  void data(const std::string &body, const char *content_type);
  void header(const char *name, const char *value);
  void redirect(const char *location);
  // instead of an answer: run this on the server thread (e.g. start a stream)
  void then(std::function<void()> fn) { this->after = std::move(fn); }

  // server thread: send the answer
  void finish();

  evhttp_request *raw;  // input (method, headers, body) may be read by handlers
  Pipeline &pipeline;

 private:
  void reply(const std::string &text, int success);

  std::vector<std::pair<std::string, std::string>> params;
  int code = 0;  // 0: no answer yet
  std::string reason, body;
  std::vector<std::pair<std::string, std::string>> headers;
  std::function<void()> after;
};

}  // namespace mantle

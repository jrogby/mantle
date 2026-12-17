#pragma once

#include <string>
#include <utility>
#include <vector>

#include <cjson/cJSON.h>

struct evhttp_request;

namespace mantle {

class Module;
class Pipeline;

// One HTTP request: its query parameters and the ways to answer it.
// Every handler sends exactly one answer.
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

  evhttp_request *raw;
  Pipeline &pipeline;

 private:
  void reply(const std::string &text, int success);

  std::vector<std::pair<std::string, std::string>> params;
};

}  // namespace mantle

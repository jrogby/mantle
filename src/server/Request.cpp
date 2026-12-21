#include "Request.h"

#include <cstdlib>
#include <strings.h>
#include <sys/queue.h>

#include <event2/buffer.h>
#include <event2/http.h>
#include <event2/keyvalq_struct.h>

#include "../Pipeline.h"

namespace mantle {

Request::Request(evhttp_request *req, Pipeline &pipeline) : raw(req), pipeline(pipeline) {
  const evhttp_uri *uri = evhttp_request_get_evhttp_uri(req);
  const char *query = uri ? evhttp_uri_get_query(uri) : nullptr;
  if(query == nullptr) return;
  evkeyvalq list;
  if(evhttp_parse_query_str(query, &list) != 0) return;
  for(evkeyval *kv = list.tqh_first; kv != nullptr; kv = kv->next.tqe_next) this->params.emplace_back(kv->key, kv->value);
  evhttp_clear_headers(&list);
}

bool Request::has(const char *key) const {
  for(const auto &p : this->params)
    if(strcasecmp(p.first.c_str(), key) == 0) return true;
  return false;
}

std::string Request::get(const char *key, const std::string &def) const {
  for(const auto &p : this->params)
    if(strcasecmp(p.first.c_str(), key) == 0) return p.second;
  return def;
}

long Request::getInt(const char *key, long def) const { return this->has(key) ? atol(this->get(key).c_str()) : def; }

std::vector<std::string> Request::all(const char *key) const {
  std::vector<std::string> values;
  for(const auto &p : this->params)
    if(strcasecmp(p.first.c_str(), key) == 0) values.push_back(p.second);
  return values;
}

Module *Request::module() {
  if(!this->has("objectname")) {
    this->error("missing objectname");
    return nullptr;
  }
  Module *module = this->pipeline.getModuleById(this->get("objectname"));
  if(module == nullptr) this->error("object not found");
  return module;
}

cJSON *Request::ok(const char *message) {
  cJSON *root = cJSON_CreateObject();
  cJSON_AddNumberToObject(root, "success", 1);
  cJSON_AddStringToObject(root, "message", message);
  return root;
}

void Request::json(cJSON *root) {
  char *out = cJSON_Print(root);
  cJSON_Delete(root);
  this->data(out, "application/json");
  cJSON_free(out);
}

void Request::reply(const std::string &text, int success) {
  cJSON *root = cJSON_CreateObject();
  cJSON_AddNumberToObject(root, "success", success);
  cJSON_AddStringToObject(root, "message", text.c_str());
  this->json(root);
}

void Request::message(const std::string &text) { this->reply(text, 1); }

void Request::error(const std::string &text) { this->reply(text, 0); }

void Request::data(const std::string &body, const char *content_type) {
  this->header("Content-Type", content_type);
  this->body = body;
  this->code = HTTP_OK;
  this->reason = "OK";
}

void Request::header(const char *name, const char *value) { this->headers.emplace_back(name, value); }

void Request::redirect(const char *location) {
  this->header("Location", location);
  this->code = HTTP_MOVETEMP;
  this->reason = "Found";
}

void Request::finish() {
  if(this->after) return this->after();
  if(this->code == 0) return evhttp_send_error(this->raw, HTTP_INTERNAL, "No answer");
  evkeyvalq *out = evhttp_request_get_output_headers(this->raw);
  for(const auto &h : this->headers) evhttp_add_header(out, h.first.c_str(), h.second.c_str());
  evbuffer *evb = evbuffer_new();
  evbuffer_add(evb, this->body.data(), this->body.size());
  evhttp_send_reply(this->raw, this->code, this->reason.c_str(), evb);
  evbuffer_free(evb);
}

}  // namespace mantle

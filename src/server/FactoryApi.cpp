#include <map>
#include <memory>

#include "../DataStream.h"
#include "../Factory.h"
#include "../Module.h"
#include "../Property.h"
#include "Handlers.h"

namespace mantle {

static cJSON *describePort(cJSON *ports, int index, DataStreamInfo *info) {
  cJSON *port = cJSON_CreateObject();
  cJSON_AddItemToArray(ports, port);
  cJSON_AddNumberToObject(port, "index", index);
  cJSON_AddStringToObject(port, "name", info->getName().c_str());
  cJSON_AddStringToObject(port, "type", info->getType().c_str());
  cJSON_AddStringToObject(port, "description", info->getDescription().c_str());
  return port;
}

static std::vector<std::string> splitTags(const std::string &tags) {
  std::vector<std::string> out;
  size_t start = 0;
  while(start < tags.size()) {
    size_t end = tags.find(',', start);
    if(end == std::string::npos) end = tags.size();
    std::string tag = tags.substr(start, end - start);
    tag.erase(0, tag.find_first_not_of(' '));
    tag.erase(tag.find_last_not_of(' ') + 1);
    if(!tag.empty()) out.push_back(tag);
    start = end + 1;
  }
  return out;
}

void describeModule(cJSON *mod, Module *module) {
  cJSON_AddStringToObject(mod, "name", module->getName().c_str());
  cJSON_AddStringToObject(mod, "description", module->getDescription().c_str());
  cJSON_AddStringToObject(mod, "author", module->getAuthor().c_str());
  cJSON_AddStringToObject(mod, "category", module->getCategory().c_str());
  cJSON_AddStringToObject(mod, "engine", module->getEngine().c_str());
  cJSON *tags = cJSON_AddArrayToObject(mod, "tags");
  for(const std::string &tag : splitTags(module->getTags())) cJSON_AddItemToArray(tags, cJSON_CreateString(tag.c_str()));
  cJSON_AddNumberToObject(mod, "gui", (module->getCapabilities() & MANTLE_MODULE_GUI) ? 1 : 0);
  if(module->getInputCount()) {
    cJSON *ports = cJSON_AddArrayToObject(mod, "inputs");
    for(int i = 0; i < module->getInputCount(); i++) describePort(ports, i, module->getInputInfos(i));
  }
  if(module->getOutputCount()) {
    cJSON *ports = cJSON_AddArrayToObject(mod, "outputs");
    for(int i = 0; i < module->getOutputCount(); i++) describePort(ports, i, module->getOutputInfos(i));
  }
}

void describeProperties(cJSON *mod, Module *module) {
  cJSON *values = cJSON_AddObjectToObject(mod, "properties");
  for(const auto &p : module->getProperties()) cJSON_AddStringToObject(values, p.first.c_str(), p.second->asString().c_str());
}

void factoryList(Request &r) {
  std::vector<std::string> names = Factory::getInstance()->list();
  cJSON *root = Request::ok();
  cJSON *list = cJSON_AddArrayToObject(root, "list");
  for(const std::string &name : names) cJSON_AddItemToArray(list, cJSON_CreateString(name.c_str()));
  cJSON *details = cJSON_AddObjectToObject(root, "details");
  for(const std::string &name : names) {
    std::unique_ptr<Module> module(Factory::getInstance()->create(name));
    describeModule(cJSON_AddObjectToObject(details, module->getName().c_str()), module.get());
  }
  r.json(root);
}

void factoryDescribe(Request &r) {
  if(!r.has("name")) return r.error("missing name");
  std::unique_ptr<Module> module(Factory::getInstance()->create(r.get("name")));
  if(module == nullptr) return r.error("invalid name");
  cJSON *root = Request::ok();
  cJSON *mod = cJSON_AddObjectToObject(root, "describe");
  describeModule(mod, module.get());
  cJSON_AddNumberToObject(mod, "running", module->isStarted() ? 1 : 0);
  describeProperties(mod, module.get());
  r.json(root);
}

}  // namespace mantle

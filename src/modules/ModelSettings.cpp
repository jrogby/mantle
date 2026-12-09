#include "ModelSettings.h"
#include <cjson/cJSON.h>
#include <fstream>
#include <sstream>
#include "../Log.h"
#include "../Module.h"
#include "../Utils.h"

namespace mantle {

LOG_DECLARE("ModelSettings");

ModelSettings::ModelSettings(Module *m, std::vector<std::string> keys) : module(m), tuned(std::move(keys)) {
  this->module->model_settings = this;
  Property *p = new Property("{}", "Internal: tuned settings remembered per model (JSON)");
  p->setGroup("Internal");
  this->module->properties["model_settings"] = p;
}

std::string ModelSettings::key(const std::string &model) { return model.substr(model.find_last_of('/') + 1); }

void ModelSettings::attach() {
  this->current = this->module->property("model").asString();
  this->module->properties["model"]->addCallback(
      [](Property *p, void *self) { static_cast<ModelSettings *>(self)->switchTo(p->asString()); }, this);
  this->module->properties["model_settings"]->addCallback(
      [](Property *, void *self) {
        ModelSettings *ms = static_cast<ModelSettings *>(self);
        if(!ms->applying) ms->loadMemory();
      },
      this);
  this->applyProfile(this->current, true, false);
}

void ModelSettings::loadMemory() {
  this->memory.clear();
  cJSON *root = cJSON_Parse(this->module->property("model_settings").asString().c_str());
  if(root == nullptr) return;
  for(cJSON *m = root->child; m != nullptr; m = m->next) {
    if(m->string == nullptr || !cJSON_IsObject(m)) continue;
    for(cJSON *v = m->child; v != nullptr; v = v->next) {
      if(v->string == nullptr) continue;
      if(cJSON_IsString(v))
        this->memory[m->string][v->string] = v->valuestring;
      else if(cJSON_IsNumber(v)) {
        std::ostringstream o;
        o << v->valuedouble;
        this->memory[m->string][v->string] = o.str();
      } else if(cJSON_IsBool(v))
        this->memory[m->string][v->string] = cJSON_IsTrue(v) ? "1" : "0";
    }
  }
  cJSON_Delete(root);
}

void ModelSettings::saveMemory() {
  cJSON *root = cJSON_CreateObject();
  for(auto &m : this->memory) {
    cJSON *o = cJSON_CreateObject();
    for(auto &kv : m.second) cJSON_AddStringToObject(o, kv.first.c_str(), kv.second.c_str());
    cJSON_AddItemToObject(root, m.first.c_str(), o);
  }
  char *s = cJSON_PrintUnformatted(root);
  this->applying = true;
  this->module->property("model_settings").set(std::string(s ? s : "{}"));
  this->applying = false;
  free(s);
  cJSON_Delete(root);
}

void ModelSettings::switchTo(const std::string &model) {
  if(this->applying || model == this->current) return;
  // remember the values the old model was used with (not while a file loads:
  // the old model is then only the module's default, never tuned)
  if(!this->current.empty() && !Module::loading) {
    auto &mem = this->memory[key(this->current)];
    for(const std::string &k : this->tuned)
      if(this->module->properties.count(k)) mem[k] = this->module->property(k).asString();
  }
  this->current = model;
  this->applyProfile(model, true, false);
  auto it = this->memory.find(key(model));
  if(it != this->memory.end()) {
    this->applying = true;
    for(auto &kv : it->second)
      if(this->module->properties.count(kv.first)) this->module->property(kv.first).set(kv.second);
    this->applying = false;
    LOG(MANTLE_INFO, "<" << this->module->property("id").asString() << "> settings remembered for " << key(model) << " restored");
  }
  this->saveMemory();
}

void ModelSettings::presetPicked() {
  if(Module::loading) return;  // the file's own values follow
  if(this->memory.count(key(this->current))) return;
  this->applyProfile(this->current, false, true);
}

void ModelSettings::applyProfile(const std::string &model, bool facts, bool defaults) {
  std::ifstream f(Utils::resolvePath(model) + ".json");
  if(!f) {
    // also next to the symlink's name in data/models when the model lives elsewhere
    f.open(Utils::resolvePath("data/models/" + key(model)) + ".json");
    if(!f) return;
  }
  std::stringstream ss;
  ss << f.rdbuf();
  cJSON *root = cJSON_Parse(ss.str().c_str());
  if(root == nullptr) {
    LOG(MANTLE_WARNING, "model profile " << key(model) << ".json: not valid JSON");
    return;
  }
  this->applying = true;
  for(const char *section : {"model", "defaults"}) {
    if((section[0] == 'm' && !facts) || (section[0] == 'd' && !defaults)) continue;
    cJSON *sec = cJSON_GetObjectItem(root, section);
    for(cJSON *v = sec ? sec->child : nullptr; v != nullptr; v = v->next) {
      if(v->string == nullptr || !this->module->properties.count(v->string)) continue;
      Property &p = this->module->property(v->string);
      if(cJSON_IsString(v))
        p.set(std::string(v->valuestring));
      else if(cJSON_IsBool(v))
        p.set(cJSON_IsTrue(v) ? true : false);
      else if(cJSON_IsNumber(v)) {
        if(p.getType() == MANTLE_PROPERTY_INTEGER)
          p.set((int)v->valueint);
        else
          p.set(v->valuedouble);
      }
    }
  }
  this->applying = false;
  cJSON_Delete(root);
}

bool ModelSettings::remembered(const std::string &name) {
  auto it = this->memory.find(key(this->current));
  return it != this->memory.end() && it->second.count(name) > 0;
}

void ModelSettings::forget() {
  this->memory.clear();
  this->saveMemory();
}

const std::map<std::string, std::string> &ModelSettings::profile(const std::string &model) {
  std::string k = key(model);
  auto it = this->profiles.find(k);
  if(it != this->profiles.end()) return it->second;
  std::map<std::string, std::string> &out = this->profiles[k];
  std::ifstream f(Utils::resolvePath(model) + ".json");
  if(!f) f.open(Utils::resolvePath("data/models/" + k) + ".json");
  if(!f) return out;
  std::stringstream ss;
  ss << f.rdbuf();
  cJSON *root = cJSON_Parse(ss.str().c_str());
  for(const char *section : {"model", "defaults"}) {
    cJSON *sec = root ? cJSON_GetObjectItem(root, section) : nullptr;
    for(cJSON *v = sec ? sec->child : nullptr; v != nullptr; v = v->next) {
      if(v->string == nullptr || !this->module->properties.count(v->string)) continue;
      // format like the property itself (e.g. 1.0 -> "1.000000")
      PropertyType t = this->module->properties[v->string]->getType();
      Property *tmp = t == MANTLE_PROPERTY_DOUBLE    ? new Property(0.0)
                      : t == MANTLE_PROPERTY_INTEGER ? new Property(0)
                      : t == MANTLE_PROPERTY_BOOL    ? new Property(false)
                                                     : new Property("");
      if(cJSON_IsString(v))
        tmp->set(std::string(v->valuestring));
      else if(cJSON_IsBool(v))
        tmp->set(cJSON_IsTrue(v) ? true : false);
      else if(cJSON_IsNumber(v)) {
        if(t == MANTLE_PROPERTY_INTEGER)
          tmp->set((int)v->valueint);
        else
          tmp->set(v->valuedouble);
      }
      out[v->string] = tmp->asString();
      delete tmp;
    }
  }
  cJSON_Delete(root);
  return out;
}

bool ModelSettings::profileValue(const std::string &name, std::string &out) {
  const std::map<std::string, std::string> &p = this->profile(this->current);
  auto it = p.find(name);
  if(it == p.end()) return false;
  out = it->second;
  return true;
}

std::string ModelSettings::title() {
  std::ifstream f(Utils::resolvePath("data/models/" + key(this->current)) + ".json");
  if(!f) return "";
  std::stringstream ss;
  ss << f.rdbuf();
  cJSON *root = cJSON_Parse(ss.str().c_str());
  std::string t;
  cJSON *ti = root ? cJSON_GetObjectItem(root, "title") : nullptr;
  if(ti && cJSON_IsString(ti)) t = ti->valuestring;
  cJSON_Delete(root);
  return t;
}

}  // namespace mantle

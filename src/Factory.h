
#pragma once

#include <vector>
#include <map>
#include <string>

#include "Module.h"

namespace mantle {

typedef Module *(*FactoryCreateCallback)();

class Factory {
 public:
  ~Factory();

  static Factory *getInstance();
  static void init();
  static void cleanup();

  void registerModule(const std::string &name, FactoryCreateCallback callback);

  Module *create(const std::string &name);
  std::vector<std::string> list();

 protected:
  Factory();

  std::map<std::string, FactoryCreateCallback> database;
};

}  // namespace mantle

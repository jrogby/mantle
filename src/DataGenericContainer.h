
#pragma once

#include <string>
#include <map>
#include <vector>

namespace mantle {

class Property;

class DataGenericContainer {
 public:
  DataGenericContainer();
  virtual ~DataGenericContainer();

  bool hasProperty(const std::string& name);

  std::map<std::string, Property*> properties;

  DataGenericContainer* clone();
};

typedef std::vector<DataGenericContainer*> DataGenericList;

}  // namespace mantle

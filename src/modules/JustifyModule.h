
#pragma once

#include "../Module.h"

namespace mantle {

class JustifyModule : public Module {
 public:
  JustifyModule();
  virtual ~JustifyModule();

  virtual void notifyData(DataStream *input);

  void update();

 private:
  DataStream *input;
  DataStream *output;
  DataGenericList blobs;

  MODULE_INTERNALS();
};

}  // namespace mantle

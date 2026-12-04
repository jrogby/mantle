
#pragma once

#include "../Module.h"

namespace mantle {

class DataStream;

class DumpModule : public Module {
 public:
  DumpModule();
  virtual ~DumpModule();

  virtual void notifyData(DataStream *stream);
  void update();

 private:
  DataStream *stream;
  MODULE_INTERNALS();
};

}  // namespace mantle


#pragma once

#include <string>
#include "../Module.h"
#include "../OSC.h"

namespace mantle {

class DataStream;

class TuioModule : public Module {
 public:
  TuioModule();
  virtual ~TuioModule();

  void notifyData(DataStream *stream);
  void update();

  void start();
  void stop();

 private:
  DataStream *input;
  OSC *osc;
  int fseq;
  int type;

  MODULE_INTERNALS();
};

}  // namespace mantle

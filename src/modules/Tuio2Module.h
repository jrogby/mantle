
#pragma once

#include <string>
#include <lo/lo.h>
#include "../Module.h"
#include "../OSC.h"

namespace mantle {

class DataStream;

class Tuio2Module : public Module {
 public:
  Tuio2Module();
  virtual ~Tuio2Module();

  void notifyData(DataStream *stream);
  void update();

  void start();
  void stop();

 private:
  DataStream *input;
  OSC *osc;

  bool packBlob(lo_bundle bundle);
  bool packFiducial(lo_bundle bundle);
  int probe();

  int frame;

  MODULE_INTERNALS();
};

}  // namespace mantle

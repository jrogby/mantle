
#pragma once

#include "../Module.h"

namespace movid {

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

}  // namespace movid


#pragma once

#include "../Module.h"

namespace mantle {

class BlobJustifyModule : public Module {
 public:
  BlobJustifyModule();
  virtual ~BlobJustifyModule();

  virtual void notifyData(DataStream *input);

  void update();

 private:
  DataStream *input;
  DataStream *output;
  DataGenericList blobs;
  void clearBlobs();

  MODULE_INTERNALS();
};

}  // namespace mantle

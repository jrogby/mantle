
#pragma once

#include "BlobTrackerBaseModule.h"
extern "C" {
#include "match.h"
}

namespace mantle {

class BlobTrackerMunkresModule : public BlobTrackerBaseModule {
 public:
  BlobTrackerMunkresModule();

 protected:
  virtual void trackBlobs();
  MODULE_INTERNALS();
};

}  // namespace mantle

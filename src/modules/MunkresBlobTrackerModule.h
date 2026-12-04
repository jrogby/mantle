
#pragma once

#include "AbstractBlobTrackerModule.h"
extern "C" {
#include "match.h"
}

namespace mantle {

class MunkresBlobTrackerModule : public AbstractBlobTrackerModule {
 public:
  MunkresBlobTrackerModule();

 protected:
  virtual void trackBlobs();
  MODULE_INTERNALS();
};

}  // namespace mantle

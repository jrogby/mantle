
#pragma once

#include "AbstractBlobTrackerModule.h"
extern "C" {
#include "match.h"
}

namespace movid {

class MunkresBlobTrackerModule : public AbstractBlobTrackerModule {
 public:
  MunkresBlobTrackerModule();

 protected:
  virtual void trackBlobs();
  MODULE_INTERNALS();
};

}  // namespace movid

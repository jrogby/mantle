
#pragma once

#include "BlobTrackerBaseModule.h"

namespace mantle {

class BlobTrackerGreedyModule : public BlobTrackerBaseModule {
 public:
  BlobTrackerGreedyModule();

 protected:
  std::vector<int> reused;
  virtual void trackBlobs();
  MODULE_INTERNALS();
};

}  // namespace mantle
